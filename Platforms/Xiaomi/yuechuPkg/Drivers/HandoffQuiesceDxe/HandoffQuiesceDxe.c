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

// MT6895 mediatek,cpufreq-hw (CSRAM hardware DVFS domains):
//   Domain 0 (4x A55):       0x0011BC10 (+0xC10 from 0x11B000)
//   Domain 1 (3x A78):       0x0011BD30 (+0xD30 from 0x11B000)
//   Domain 2 (1x A78 Prime): 0x0011BE50 (+0xE50 from 0x11B000)
#define CPUFREQ_LUT_MAX_ENTRIES  32U
#define CPUFREQ_REG_ENABLE       0x84U
#define CPUFREQ_REG_PERF_STATE   0x88U
#define CPUFREQ_REG_HW_STATE     0x8CU

STATIC
UINTN
GicBase (
  IN CHAR8  *Name
  );

STATIC
VOID
BoostCpuFreq (
  VOID
  )
{
  STATIC CONST UINT32  DomainOffsets[3] = { 0xC10U, 0xD30U, 0xE50U };
  UINTN                DvfsBase;
  UINT32               Dom;

  DvfsBase = GicBase ("CPU DVFS");
  if (DvfsBase == 0) {
    return;
  }

  for (Dom = 0; Dom < 3; Dom++) {
    UINTN   Base     = DvfsBase + DomainOffsets[Dom];
    UINT32  PrevFreq = 0;
    UINT32  BestFreq = 0;
    UINT32  BestIdx  = 0;
    UINT32  Count    = 0;
    UINT32  OldIdx;
    UINT32  Idx;

    for (Idx = 0; Idx < CPUFREQ_LUT_MAX_ENTRIES; Idx++) {
      UINT32  FreqMhz = MmioRead32 (Base + (Idx * 4U)) & 0xFFFU;
      if ((FreqMhz == 0) || (FreqMhz == PrevFreq)) {
        break;
      }

      if (FreqMhz > BestFreq) {
        BestFreq = FreqMhz;
        BestIdx  = Idx;
      }

      PrevFreq = FreqMhz;
      Count++;
    }

    if (Count == 0) {
      DEBUG ((DEBUG_ERROR, "CPUFREQ: dom%u LUT empty\n", Dom));
      continue;
    }

    OldIdx = MmioRead32 (Base + CPUFREQ_REG_PERF_STATE);
    MmioWrite32 (Base + CPUFREQ_REG_ENABLE, 1U);
    for (Idx = 0; Idx < 5000; Idx++) {
      if (MmioRead32 (Base + CPUFREQ_REG_HW_STATE) != 0) {
        break;
      }
      gBS->Stall (1);
    }

    MmioWrite32 (Base + CPUFREQ_REG_PERF_STATE, BestIdx);
    DEBUG ((
      DEBUG_ERROR,
      "CPUFREQ: dom%u opps=%u old=%u -> idx=%u (%u MHz) hw=%u\n",
      Dom,
      Count,
      OldIdx,
      BestIdx,
      BestFreq,
      MmioRead32 (Base + CPUFREQ_REG_HW_STATE)
      ));
  }
}

STATIC
VOID
YuechuUsbHostFixup (
  VOID
  )
{
  UINTN   Perao = 0x11036040U;
  UINTN   Ippc  = 0x11203E00U;
  UINTN   U2Com = 0x11E40300U;
  UINTN   Xhci  = 0x11200000U;
  UINT32  Val;
  UINT32  T;

  // Ensure PERICFG_AO USB gates are unmasked (0 = enabled).
  Val  = MmioRead32 (Perao);
  Val &= ~((1U << 8) | (1U << 10) | (1U << 11));
  MmioWrite32 (Perao, Val);
  gBS->Stall (100);

  // If XHCI is still held in reset (direct reboot from Android without fastboot),
  // pulse IPPC_IP_PW_CTRL0 BIT0 (SW_RST) and bring U2 port 0 up in Host mode.
  if (((MmioRead32 (Ippc + 0x00U) & 1U) != 0) || (MmioRead32 (Xhci + 0x00U) == 0)) {
    Val = MmioRead32 (Ippc + 0x00U);
    MmioWrite32 (Ippc + 0x00U, Val | 1U);
    gBS->Stall (50);
    MmioWrite32 (Ippc + 0x00U, Val & ~1U);
    gBS->Stall (50);

    // Power down device IP, power on host IP.
    MmioWrite32 (Ippc + 0x08U, MmioRead32 (Ippc + 0x08U) | 1U);
    MmioWrite32 (Ippc + 0x04U, MmioRead32 (Ippc + 0x04U) & ~1U);

    // Enable U2 port 0 in Host mode.
    Val  = MmioRead32 (Ippc + 0x50U);
    Val &= ~((1U << 1) | (1U << 0)); // !PDN, !DIS
    Val |= (1U << 2);                // HOST_SEL
    MmioWrite32 (Ippc + 0x50U, Val);

    for (T = 0; T < 200; T++) {
      if ((MmioRead32 (Ippc + 0x10U) & ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11))) ==
          ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11)))
      {
        break;
      }

      gBS->Stall (100);
    }
  }

  // Xiaomi Civi 3 (yuechu) USB 2.0 High-Speed PHY tuning from live yuechu.dts (u2port0@11e40000):
  //   USBPHYACR0 (+0x00): RG_USB20_INTR_EN (bit 5)
  //   USBPHYACR1 (+0x04): eye-vrt=7 (bits[14:12]), eye-term=3 (bits[10:8])
  //   USBPHYACR6 (+0x18): rev6=2 (bits[31:30]), OTG_VBUSCMP_EN (bit 20),
  //                       !BC11_SW_EN (bit 23), discth=0xB (bits[7:4])
  Val  = MmioRead32 (U2Com + 0x00U);
  Val |= (1U << 5);
  MmioWrite32 (U2Com + 0x00U, Val);

  Val  = MmioRead32 (U2Com + 0x04U);
  Val &= ~((0x7U << 12) | (0x7U << 8));
  Val |= (7U << 12) | (3U << 8);
  MmioWrite32 (U2Com + 0x04U, Val);

  // Release forced device/suspend/UART bits in U2PHYDTM0 (matching phy-mtk-xsphy)
  Val  = MmioRead32 (U2Com + 0x68U);
  Val &= 0xFB41C303U;
  MmioWrite32 (U2Com + 0x68U, Val);

  Val  = MmioRead32 (U2Com + 0x18U);
  Val &= ~((0x3U << 30) | (1U << 23) | (0xFU << 4));
  Val |= (2U << 30) | (1U << 20) | (0xBU << 4);
  MmioWrite32 (U2Com + 0x18U, Val);

  Val  = MmioRead32 (U2Com + 0x6CU);
  Val |= (1U << 9) | (1U << 5) | (1U << 2);
  Val &= ~((1U << 1) | (1U << 4) | (1U << 16));
  MmioWrite32 (U2Com + 0x6CU, Val);

  // Run xsphy High-Speed TX slew-rate calibration (u2_phy_slew_rate_calibrate)
  {
    UINTN   FmBase = 0x11E40100U;
    UINT32  FmVal  = 0;
    UINT32  SrVal  = 3U;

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
      "YUECHU-U2HS: fm=%u sr=%u acr1=0x%08x acr5=0x%08x acr6=0x%08x\n",
      FmVal,
      SrVal,
      MmioRead32 (U2Com + 0x04U),
      MmioRead32 (U2Com + 0x14U),
      MmioRead32 (U2Com + 0x18U)
      ));
  }
}

// MT6895 PMIF SPMI (SWINF2) to power on MT6368 VTP (3.0V touch AVDD) and VRF18_AIF (1.8V IOVDD)
#define PMIF_BASE_ADDR           0x1C804000U
#define PMIF_SWINF2_ACC          0x0880U
#define PMIF_SWINF2_WDATA        0x0884U
#define PMIF_SWINF2_VLD_CLR      0x08A4U
#define PMIF_SWINF2_STA          0x08A8U
#define PMIF_CMD_EXT_REG_LONG    3U
#define MT6368_SPMI_SID          5U
#define MT6368_RG_LDO_VRF18_EN   0x1C15U
#define MT6368_RG_LDO_VTP_EN     0x1C87U
#define MT6368_RG_VTP_VOCAL      0x1DA4U
#define MT6368_RG_VTP_VOSEL      0x1DA5U
#define MT6368_VTP_VOSEL_3V0     0x0CU

STATIC
VOID
SpmiWriteByte (
  IN UINT8   Sid,
  IN UINT16  Addr,
  IN UINT8   Val
  )
{
  UINT32  St;
  UINT32  T;

  St = MmioRead32 (PMIF_BASE_ADDR + PMIF_SWINF2_STA);
  if (((St >> 1) & 0x7U) == 6U) {
    MmioWrite32 (PMIF_BASE_ADDR + PMIF_SWINF2_VLD_CLR, 1U);
  }

  for (T = 0; T < 2000; T++) {
    St = MmioRead32 (PMIF_BASE_ADDR + PMIF_SWINF2_STA);
    if (((St >> 1) & 0x7U) == 0U) {
      break;
    }
    gBS->Stall (5);
  }

  if (T == 2000) {
    return;
  }

  MmioWrite32 (PMIF_BASE_ADDR + PMIF_SWINF2_WDATA, (UINT32)Val);
  MmioWrite32 (
    PMIF_BASE_ADDR + PMIF_SWINF2_ACC,
    (PMIF_CMD_EXT_REG_LONG << 30) | (1U << 29) | ((UINT32)Sid << 24) | (UINT32)Addr
    );
  gBS->Stall (50);
}

STATIC
VOID
EnableTouchPower (
  VOID
  )
{
  // MT6368 VTP boots at 1.8V disabled; Synaptics S3907 requires 3.0V AVDD
  // (VTP_VOCAL=0x1DA4, VTP_VOSEL=0x1DA5 -> 0x0C = 3.0V; VRF18_AIF=1.8V IOVDD).
  SpmiWriteByte (MT6368_SPMI_SID, MT6368_RG_LDO_VRF18_EN, 0x01U);
  SpmiWriteByte (MT6368_SPMI_SID, MT6368_RG_VTP_VOCAL, 0x00U);
  SpmiWriteByte (MT6368_SPMI_SID, MT6368_RG_VTP_VOSEL, MT6368_VTP_VOSEL_3V0);
  SpmiWriteByte (MT6368_SPMI_SID, MT6368_RG_LDO_VTP_EN, 0x01U);
  DEBUG ((DEBUG_ERROR, "TOUCHPWR: MT6368 VTP=3.0V + VRF18_AIF enabled\n"));
}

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
  BoostCpuFreq ();
  YuechuUsbHostFixup ();
  EnableTouchPower ();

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
