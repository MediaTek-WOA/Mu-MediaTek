/** @file
  Rothko N12 CSOT GT9916: initialize the panel-side SPI device, expose UEFI
  Absolute Pointer and leave it powered for the Windows HID minidriver.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/DevicePath.h>
#include "rt_core.h"

#define SPI6      0x11016000U
#define GPIO      0x10005000U
#define TM4       0x11F90000U
#define PERI_AO   0x11036000U
#define PMIF_P    0x1C014000U
#define PMIC_CMD  ((3U << 30) | (5U << 24))

STATIC rt_device mDevice;
STATIC EFI_ABSOLUTE_POINTER_MODE mMode = {0, 0, 0, 1219, 2711, 0, 0};
STATIC EFI_ABSOLUTE_POINTER_STATE mState;
STATIC BOOLEAN mPending, mStopped;
STATIC UINT32 mFrames, mErrors, mMissed;
STATIC EFI_EVENT mTimer, mExit;
STATIC EFI_ABSOLUTE_POINTER_PROTOCOL mPointer;

#pragma pack (1)
STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof (VENDOR_DEVICE_PATH), 0}},
   {0x34a10a83,0x2943,0x46eb,{0xa5,0x09,0xd1,0x13,0x80,0x6f,0x77,0x87}}},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof (EFI_DEVICE_PATH_PROTOCOL), 0}}
};
#pragma pack ()

// Both panel variants share xiaomi,touch-spi. The selected LK panel, not
// mere existence of the Goodix properties, distinguishes 0a from FT3683.
STATIC BOOLEAN
CsotPanel (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR Window;
  VOID *Hob = GetFirstGuidHob (&gRothkoEntryArgHobGuid);
  UINT64 Address;
  STATIC CONST CHAR8 Model[] = "n12_42_02_0a";
  INT32 Chosen, Length;
  CONST UINT8 *Tag;
  CONST VOID *Fdt;
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) < sizeof (Address)) ||
      EFI_ERROR (LocateMemoryRegionByName ("LK DTB", &Window))) return FALSE;
  Address = ReadUnaligned64 (GET_GUID_HOB_DATA (Hob));
  if ((Address & 7) || (Address < Window.Address) || (Window.Length < sizeof (FDT_HEADER)) ||
      (Address - Window.Address > Window.Length - sizeof (FDT_HEADER))) return FALSE;
  Fdt = (VOID *)(UINTN)Address;
  if ((FdtTotalSize (Fdt) > Window.Length - (Address - Window.Address)) || FdtCheckHeader (Fdt)) return FALSE;
  Chosen = FdtPathOffset (Fdt, "/chosen");
  if (Chosen < 0) return FALSE;
  Tag = FdtGetProp (Fdt, Chosen, "atag,videolfb", &Length);
  if ((Tag == NULL) || (Length <= 0)) return FALSE;
  for (UINTN I = 0; I + sizeof (Model) - 1 <= (UINTN)Length; I++) {
    if (CompareMem (Tag + I, Model, sizeof (Model)-1) == 0) return TRUE;
  }
  return FALSE;
}

// MT6989 spmi-dev-mask 0x85e0 routes MT6373 (SID5) to PMIF-P, not the
// PMIF-M channel used by the volume/power keys. Use SWINF2, byte accesses.
STATIC BOOLEAN
WaitPmic (UINT32 State)
{
  for (UINTN I = 0; I < 10000; I++) {
    if (((MmioRead32 (PMIF_P + 0x8A8) >> 1) & 7) == State) return TRUE;
    MicroSecondDelay (1);
  }
  return FALSE;
}

STATIC BOOLEAN
PmicRead (UINT16 Reg, UINT8 *Value)
{
  if (!WaitPmic (0)) return FALSE;
  MmioWrite32 (PMIF_P + 0x880, PMIC_CMD | Reg);
  if (!WaitPmic (6)) return FALSE;
  *Value = (UINT8)MmioRead32 (PMIF_P + 0x894);
  MmioWrite32 (PMIF_P + 0x8A4, 1);
  return TRUE;
}

STATIC BOOLEAN
UpdatePmic (UINT16 Reg, UINT8 Mask, UINT8 Value)
{
  UINT8 Old, Check;
  if (!PmicRead (Reg, &Old)) return FALSE;
  if ((Old & Mask) == Value) return TRUE;
  if (!WaitPmic (0)) return FALSE;
  MmioWrite32 (PMIF_P + 0x884, (Old & ~Mask) | Value);
  MmioWrite32 (PMIF_P + 0x880, PMIC_CMD | BIT29 | Reg);
  MicroSecondDelay (10);
  return PmicRead (Reg, &Check) && ((Check & Mask) == Value);
}

STATIC BOOLEAN
EnableRail (UINT16 En, UINT16 Sel, UINT8 Voltage)
{
  UINT8 Enabled, Level;
  if (!PmicRead (En, &Enabled) || !PmicRead (Sel, &Level)) return FALSE;
  // Never retune an already running shared rail.
  if ((Enabled & BIT0) != 0) return (Level & 15) == Voltage;
  return UpdatePmic (Sel, 15, Voltage) && UpdatePmic (En, BIT0, BIT0);
}

STATIC EFI_STATUS
PreparePanel (VOID)
{
  // Only ungate SPI6. Preserve the bootloader's parent and all UFS clocks.
  // MT6989 PERICFG_AO peraop0_cg_regs: clr 0x28, sta 0x10, SPI6 bit 18.
  if (MmioRead32 (PERI_AO + 0x10) & BIT18) {
    MmioWrite32 (PERI_AO + 0x28, BIT18);
    MicroSecondDelay (10);
  }
  if (MmioRead32 (PERI_AO + 0x10) & BIT18) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-TP: SPI6 gated peri=%08x\n", MmioRead32 (PERI_AO + 0x10)));
    return EFI_NOT_READY;
  }
  // MT6989 GPIO map: DIR 0x000, DOUT 0x100, MODE 0x300 (bank 0),
  // mode 224..231 0x4C0, mode 232..239 0x4D0. GPIO3 reset low (output);
  // GPIO4 input. SCK=GPIO231, CS=GPIO232, MOSI=GPIO233, MISO=GPIO234, mode 2.
  MmioAnd32 (GPIO + 0x300, ~(0xFFU << 12)); // pins 3,4 mode 0
  MmioAnd32 (GPIO + 0x000, ~(BIT3 | BIT4)); // pin3 output, pin4 input
  MmioAnd32 (GPIO + 0x100, ~BIT3);          // reset asserted low
  MmioOr32 (GPIO + 0x000, BIT3);            // GPIO3 output
  MmioAndThenOr32 (GPIO + 0x4C0, 0x0FFFFFFFU, 0x20000000U);
  MmioAndThenOr32 (GPIO + 0x4D0, ~0xFFFU, 0x222U);
  // GPIO4 input-enable (IES) is IOCFG_TM4 + 0x50 bit 3; pin3 does not need read.
  MmioAndThenOr32 (TM4 + 0x50, ~BIT2, BIT3);
  // MT6373 VANT18 = 1.8 V (table3[12]); VCN33_3 = 3.3 V (table4[13]).
  if (!EnableRail (0x1C87, 0x1E99, 12)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-TP: VANT18 not confirmed\n"));
    return EFI_DEVICE_ERROR;
  }
  MicroSecondDelay (3100);
  if (!EnableRail (0x1C23, 0x1E19, 13)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-TP: VCN33_3 not confirmed\n"));
    return EFI_DEVICE_ERROR;
  }
  MicroSecondDelay (15100);
  MmioOr32 (GPIO + 0x100, BIT3);
  MicroSecondDelay (100000);
  return EFI_SUCCESS;
}

STATIC unsigned ReadReg (void *Ctx, unsigned Bank, unsigned Offset)
{
  return MmioRead32 ((Bank ? GPIO : SPI6) + Offset);
}
STATIC void WriteReg (void *Ctx, unsigned Bank, unsigned Offset, unsigned Value)
{
  MmioWrite32 ((Bank ? GPIO : SPI6) + Offset, Value);
}
STATIC void Delay (void *Ctx, unsigned Us) { MicroSecondDelay (Us); }

STATIC EFI_STATUS EFIAPI
Reset (EFI_ABSOLUTE_POINTER_PROTOCOL *This, BOOLEAN Verify)
{
  EFI_TPL Old = gBS->RaiseTPL (TPL_NOTIFY);
  mPending = FALSE;
  ZeroMem (&mState, sizeof (mState));
  gBS->RestoreTPL (Old);
  return mStopped ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
GetState (EFI_ABSOLUTE_POINTER_PROTOCOL *This, EFI_ABSOLUTE_POINTER_STATE *State)
{
  EFI_STATUS Status = EFI_NOT_READY;
  EFI_TPL Old;
  if (!State) return EFI_INVALID_PARAMETER;
  Old = gBS->RaiseTPL (TPL_NOTIFY);
  if (mPending) {
    *State = mState;
    mPending = FALSE;
    Status = EFI_SUCCESS;
  }
  gBS->RestoreTPL (Old);
  return Status;
}

STATIC VOID EFIAPI WaitInput (EFI_EVENT Event, VOID *Context)
{
  if (mPending) gBS->SignalEvent (Event);
}

STATIC VOID EFIAPI Poll (EFI_EVENT Event, VOID *Context)
{
  rt_frame Frame;
  INT32 Rc;
  if (mStopped) return;
  Rc = rt_poll (&mDevice, &Frame);
  if (Rc == 1) {
    mFrames++;
    mMissed = 0;
    if (Frame.count) {
      mState.CurrentX = Frame.points[0].x;
      mState.CurrentY = Frame.points[0].y;
    }
    mState.ActiveButtons = Frame.count ? EFI_ABSP_TouchActive : 0;
    mPending = TRUE;
  } else {
    if (Rc < 0) mErrors++;
    if (mState.ActiveButtons && ++mMissed >= 15) {
      mState.ActiveButtons = 0;
      mPending = TRUE;
    }
    if (mDevice.io_errors >= 3 || Rc == RT_RESET) mStopped = TRUE;
  }
}

STATIC VOID EFIAPI Handoff (EFI_EVENT Event, VOID *Context)
{
  mStopped = TRUE;
  DEBUG ((DEBUG_ERROR, "ROTHKO-TP: EBS frames=%u errors=%u timeouts=%u\n",
          mFrames, mErrors, mDevice.io_errors));
}

EFI_STATUS EFIAPI RothkoTouchEntry (EFI_HANDLE Image, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_HANDLE Handle = NULL;
  EFI_STATUS Status;
  INT32 Rc;
  if (!CsotPanel ()) {
    DEBUG ((DEBUG_WARN, "ROTHKO-TP: no CSOT 0a panel, skipping GT9916\n"));
    return EFI_UNSUPPORTED;
  }
  Status = PreparePanel ();
  if (EFI_ERROR (Status)) return Status;
  mDevice.bus.read32 = ReadReg;
  mDevice.bus.write32 = WriteReg;
  mDevice.bus.delay_us = Delay;
  Rc = rt_init (&mDevice);
  DEBUG ((DEBUG_ERROR, "ROTHKO-TP: GT9916 rc=%d pid=%08x cfg=%08x cmd=%x touch=%x ack=%x\n",
          Rc, mDevice.pid, mDevice.config, mDevice.cmd, mDevice.touch, mDevice.last_ack));
  if (Rc != 0) return EFI_DEVICE_ERROR;
  mPointer.Reset = Reset;
  mPointer.GetState = GetState;
  mPointer.Mode = &mMode;
  Status = gBS->CreateEvent (EVT_NOTIFY_WAIT, TPL_NOTIFY, WaitInput, NULL, &mPointer.WaitForInput);
  if (EFI_ERROR (Status)) return Status;
  Status = gBS->CreateEvent (EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_NOTIFY, Handoff, NULL, &mExit);
  if (EFI_ERROR (Status)) goto Failed;
  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, Poll, NULL, &mTimer);
  if (EFI_ERROR (Status)) goto Failed;
  Status = gBS->SetTimer (mTimer, TimerPeriodic, 80000);
  if (EFI_ERROR (Status)) goto Failed;
  Status = gBS->InstallMultipleProtocolInterfaces (&Handle,
                &gEfiDevicePathProtocolGuid, &mPath,
                &gEfiAbsolutePointerProtocolGuid, &mPointer, NULL);
  if (!EFI_ERROR (Status)) return EFI_SUCCESS;
Failed:
  if (mTimer) gBS->CloseEvent (mTimer);
  if (mExit) gBS->CloseEvent (mExit);
  gBS->CloseEvent (mPointer.WaitForInput);
  return Status;
}
