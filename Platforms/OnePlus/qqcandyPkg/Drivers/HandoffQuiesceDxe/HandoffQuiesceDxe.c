/** @file
  Mask every GIC interrupt source and disarm both EL1 architected timers just
  before ExitBootServices, so the OS inherits a CPU with nothing armed.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/ArmLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/Mt6895CpuLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DevicePath.h>

#define GICD_TYPER      0x004
#define GICD_ICENABLER  0x180
#define GICD_ICPENDR    0x280
#define GICD_ICACTIVER  0x380
// The SGI/PPI bank sits in the 64 KiB SGI_base frame after RD_base; without
// this offset the three writes below land on reserved addresses and mask
// nothing at all.
#define GICR_SGI_FRAME  0x10000
#define GICR_ICENABLER  (GICR_SGI_FRAME + 0x180)
#define GICR_ICPENDR    (GICR_SGI_FRAME + 0x280)
#define GICR_ICACTIVER  (GICR_SGI_FRAME + 0x380)

#define GIC_MAX_BANKS   32

// qqcandy USB 2.0 High-Speed PHY tuning from the live device tree
// (usb2-phy0@11e40000):
//   mediatek,eye-vrt-host  = 5
//   mediatek,eye-term-host = 7
//   mediatek,rev6-host     = 1
//   mediatek,discth        = 0xF
//   mediatek,efuse-intr    = 0x26 (EFUSE internal reference, left at LK value)
// The UEFI USB stack runs the port in host mode, so the host eye/rev6 values
// apply.  These differ from both pearl (eye-vrt=3, eye-term=3, rev6=3,
// discth=0xB) and yuechu (eye-vrt=7, eye-term=3, rev6=2, discth=0xB).
#define PERAOP1_USB_FRMC   (1U << 8)
#define PERAOP1_USB_SYS    (1U << 10)
#define PERAOP1_USB_XHCI   (1U << 11)
#define PERAOP1_USB_GATES  (PERAOP1_USB_FRMC | PERAOP1_USB_SYS | PERAOP1_USB_XHCI)

#define IPPC_PW_CTRL0      0x000U
#define IPPC_PW_CTRL1      0x004U
#define IPPC_PW_CTRL2      0x008U
#define IPPC_PW_STS1       0x010U
#define IPPC_U2_CTRL0      0x050U

#define QQCANDY_EYE_VRT      5U
#define QQCANDY_EYE_TERM     7U
#define QQCANDY_DISCTH       0xFU
#define QQCANDY_REV6_HOST    1U

STATIC
VOID
QqcandyUsbHostFixup (
  VOID
  )
{
  UINTN   Perao;
  UINTN   Ippc;
  UINTN   Xhci;
  UINTN   U2Com;
  UINTN   FmBase;
  UINT32  Val;
  UINT32  T;

  Perao  = (UINTN)FixedPcdGet32 (PcdPericfgAoBase) + 0x040U;
  Ippc   = (UINTN)FixedPcdGet32 (PcdIppcBase);
  Xhci   = (UINTN)FixedPcdGet32 (PcdXhciBase);
  U2Com  = (UINTN)FixedPcdGet32 (PcdU2PhyBase) + 0x300U;
  FmBase = (UINTN)FixedPcdGet32 (PcdU2PhyBase) + 0x100U;

  // Ensure PERICFG_AO USB gates are unmasked (0 = enabled).
  Val  = MmioRead32 (Perao);
  Val &= ~PERAOP1_USB_GATES;
  MmioWrite32 (Perao, Val);
  gBS->Stall (100);

  // If XHCI is still held in reset (direct reboot from Android without
  // fastboot), pulse IPPC SW_RST and bring U2 port 0 up in Host mode.
  if (((MmioRead32 (Ippc + IPPC_PW_CTRL0) & 1U) != 0) ||
      (MmioRead32 (Xhci) == 0))
  {
    Val  = MmioRead32 (Ippc + IPPC_PW_CTRL0);
    MmioWrite32 (Ippc + IPPC_PW_CTRL0, Val | 1U);
    gBS->Stall (50);
    MmioWrite32 (Ippc + IPPC_PW_CTRL0, Val & ~1U);
    gBS->Stall (50);

    // Power down device IP, power on host IP.
    MmioWrite32 (Ippc + IPPC_PW_CTRL2,
                 MmioRead32 (Ippc + IPPC_PW_CTRL2) | 1U);
    MmioWrite32 (Ippc + IPPC_PW_CTRL1,
                 MmioRead32 (Ippc + IPPC_PW_CTRL1) & ~1U);

    // Enable U2 port 0 in Host mode.
    Val  = MmioRead32 (Ippc + IPPC_U2_CTRL0);
    Val &= ~((1U << 1) | (1U << 0)); // !PDN, !DIS
    Val |= (1U << 2);                // HOST_SEL
    MmioWrite32 (Ippc + IPPC_U2_CTRL0, Val);

    for (T = 0; T < 200; T++) {
      if ((MmioRead32 (Ippc + IPPC_PW_STS1) &
           ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11))) ==
          ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11)))
      {
        break;
      }
      gBS->Stall (100);
    }
  }

  // USBPHYACR0 (+0x00): RG_USB20_INTR_EN (bit 5).
  Val  = MmioRead32 (U2Com + 0x00U);
  Val |= (1U << 5);
  MmioWrite32 (U2Com + 0x00U, Val);

  // USBPHYACR1 (+0x04): host eye-vrt=5 (bits[14:12]), eye-term=7 (bits[10:8]).
  Val  = MmioRead32 (U2Com + 0x04U);
  Val &= ~((0x7U << 12) | (0x7U << 8));
  Val |= (QQCANDY_EYE_VRT << 12) | (QQCANDY_EYE_TERM << 8);
  MmioWrite32 (U2Com + 0x04U, Val);

  // U2PHYDTM0 (+0x68): release forced UART/data/PD/XCVRSEL/suspend/term bits.
  Val  = MmioRead32 (U2Com + 0x68U);
  Val &= ~((1U << 26) | (1U << 23) | (1U << 21) | (1U << 20) | (1U << 19) |
           (1U << 18) | (1U << 17) | (0xFU << 10) | (1U << 7) | (1U << 6) |
           (3U << 4) | (1U << 2));
  MmioWrite32 (U2Com + 0x68U, Val);

  // USBPHYACR6 (+0x18): rev6-host=1 (bits[31:30]), OTG_VBUSCMP_EN (bit 20),
  // !BC11_SW_EN (bit 23), discth=0xF (bits[7:4]), SQTH=2 (bits[3:0]).
  Val  = MmioRead32 (U2Com + 0x18U);
  Val &= ~((0x3U << 30) | (1U << 23) | 0xFFU);
  Val |= (QQCANDY_REV6_HOST << 30) | (1U << 20) | (QQCANDY_DISCTH << 4) | 2U;
  MmioWrite32 (U2Com + 0x18U, Val);

  // U2PHYDTM1 (+0x6c): host IDDIG/VBUSVALID/AVALID, clear UART/SESSEND/RG_IDDIG.
  Val  = MmioRead32 (U2Com + 0x6CU);
  Val |= (1U << 9) | (1U << 5) | (1U << 2);
  Val &= ~((1U << 1) | (1U << 4) | (1U << 16));
  MmioWrite32 (U2Com + 0x6CU, Val);

  // Run xsphy High-Speed TX slew-rate calibration (u2_phy_slew_rate_calibrate).
  {
    UINT32  FmVal = 0;
    UINT32  SrVal = 3U;

    MmioWrite32 (U2Com + 0x14U, MmioRead32 (U2Com + 0x14U) | (1U << 15));
    gBS->Stall (1000);
    MmioWrite32 (FmBase + 0x10U, MmioRead32 (FmBase + 0x10U) | (1U << 8));
    MmioWrite32 (FmBase + 0x00U, (MmioRead32 (FmBase + 0x00U) & 0xFF000000U) | 0x400U);
    MmioWrite32 (FmBase + 0x00U, MmioRead32 (FmBase + 0x00U) | (1U << 24));

    for (T = 0; T < 200; T++) {
      if ((MmioRead32 (FmBase + 0x10U) & 1U) != 0) {
        break;
      }
      gBS->Stall (10);
    }

    FmVal = MmioRead32 (FmBase + 0x0CU);
    MmioWrite32 (FmBase + 0x00U, MmioRead32 (FmBase + 0x00U) & ~(1U << 24));
    MmioWrite32 (FmBase + 0x10U, MmioRead32 (FmBase + 0x10U) & ~(1U << 8));

    if (FmVal != 0) {
      SrVal = (((26U * 28U * 1024U) / FmVal) + 500U) / 1000U;
      SrVal &= 0x7U;
    }

    Val  = MmioRead32 (U2Com + 0x14U);
    Val &= ~((0x7U << 12) | (1U << 15));
    Val |= (SrVal << 12);
    MmioWrite32 (U2Com + 0x14U, Val);
    DEBUG ((
      DEBUG_ERROR,
      "QQCANDY-U2HS: fm=%u sr=%u acr1=0x%08x acr5=0x%08x acr6=0x%08x\n",
      FmVal,
      SrVal,
      MmioRead32 (U2Com + 0x04U),
      MmioRead32 (U2Com + 0x14U),
      MmioRead32 (U2Com + 0x18U)
      ));
  }
}

// Note: qqcandy's Novatek NT36672C / ILI7807S touch on SPI2 is left powered by
// LK; like pearl it does not require yuechu's MT6368 VTP 3.0V / VRF18_AIF SPMI
// power sequence for the Synaptics S3907, so no SWINF2 touch-power write is
// performed here.

STATIC
UINTN
GicBase (
  IN CHAR8  *Name
  )
{
  EFI_MEMORY_REGION_DESCRIPTOR  Region;

  if (EFI_ERROR (LocateMemoryRegionByName (Name, &Region))) {
    return 0;
  }

  return (UINTN)Region.Address;
}

STATIC
VOID
QuiesceGic (
  VOID
  )
{
  UINTN   Gicd;
  UINTN   Gicr;
  UINT32  Banks;
  UINT32  Index;

  Gicd  = GicBase ("GIC Distributor");
  Banks = ((MmioRead32 (Gicd + GICD_TYPER) & 0x1F) + 1);
  if (Banks > GIC_MAX_BANKS) {
    Banks = GIC_MAX_BANKS;
  }

  for (Index = 0; Index < Banks; Index++) {
    MmioWrite32 (Gicd + GICD_ICENABLER + (Index * 4), 0xFFFFFFFF);
    MmioWrite32 (Gicd + GICD_ICPENDR + (Index * 4), 0xFFFFFFFF);
    MmioWrite32 (Gicd + GICD_ICACTIVER + (Index * 4), 0xFFFFFFFF);
  }

  // Frame 0 carries the SGI/PPI bank, which is where the four architected
  // timer interrupts named by GTDT live.
  Gicr = GicBase ("GIC Redistributors");
  MmioWrite32 (Gicr + GICR_ICENABLER, 0xFFFFFFFF);
  MmioWrite32 (Gicr + GICR_ICPENDR, 0xFFFFFFFF);
  MmioWrite32 (Gicr + GICR_ICACTIVER, 0xFFFFFFFF);
}
STATIC
VOID
EFIAPI
QuiesceOnBeforeExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  DEBUG ((
    DEBUG_ERROR,
    "QUIESCE: EBS event fired, MPIDR=0x%lx CNTFRQ=%lu CNTPCT=%lu; masking GIC and timers\n",
    ArmReadMpidr (),
    (UINT64)ArmReadCntFrq (),
    ArmReadCntPct ()
    ));
  if (ArmReadCntFrq () == 0) {
    ArmWriteCntFrq (13000000);
    DEBUG ((DEBUG_ERROR, "QUIESCE: CNTFRQ was zero; set to 13000000 Hz\n"));
  }

  ArmWriteCntpCtl (ARM_ARCH_TIMER_IMASK);
  ArmWriteCntpCval (0x7FFFFFFFFFFFFFFFULL);
  ArmWriteCntvCtl (ARM_ARCH_TIMER_IMASK);
  ArmWriteCntvCval (0x7FFFFFFFFFFFFFFFULL);
  QuiesceGic ();
}

EFI_STATUS
EFIAPI
HandoffQuiesceEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT  Event;
  EFI_STATUS Status;

  DEBUG ((DEBUG_ERROR, "QUIESCE: running on mpidr=0x%lx\n", ArmReadMpidr ()));
  Mt6895CpuBoostFreq ();
  QqcandyUsbHostFixup ();

  Event  = NULL;
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  QuiesceOnBeforeExitBootServices,
                  NULL,
                  &gEfiEventBeforeExitBootServicesGuid,
                  &Event
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "QUIESCE: event registration %r\n", Status));
  }

  return Status;
}
