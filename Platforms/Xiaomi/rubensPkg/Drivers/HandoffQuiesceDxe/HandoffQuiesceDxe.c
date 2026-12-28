/** @file
  Redmi K50 (rubens / MT6895) platform handoff driver:
    - Boosts all three CPU DVFS hardware domains (A55 / A78 / A78 prime) to max OPP.
    - Ensures SSUSB IPPC software reset and xsphy U2 PHY host-mode state are clean
      even on warm reboots directly from Android (without passing through fastboot).
    - Masks every GIC interrupt source and disarms both EL1 architected timers just
      before ExitBootServices, so the OS inherits a CPU with nothing armed.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/ArmLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>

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
//   Domain 2 (1x A78):       0x0011BE50 (+0xE50 from 0x11B000)
#define CPUFREQ_LUT_MAX_ENTRIES  32U
#define CPUFREQ_REG_ENABLE       0x84U
#define CPUFREQ_REG_PERF_STATE   0x88U
#define CPUFREQ_REG_HW_STATE     0x8CU

STATIC
UINTN
RegionBase (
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
BoostCpuFreq (
  VOID
  )
{
  STATIC CONST UINT32  DomainOffsets[3] = { 0xC10U, 0xD30U, 0xE50U };
  UINTN                DvfsBase;
  UINT32               Dom;

  DvfsBase = RegionBase ("CPU DVFS");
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
      DEBUG ((DEBUG_WARN, "CPUFREQ: dom%u LUT empty\n", Dom));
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
      DEBUG_INFO,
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
RubensUsbHostFixup (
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

    // Enable U2 port 0 in Host mode (rubens exposes USB 2.0 only).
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

  // Clear xsphy U2PHYDTM0 forced device/pulldown overrides (phy-mtk-xsphy.c).
  Val  = MmioRead32 (U2Com + 0x68U);
  Val &= ~((1U << 26) | (1U << 23) | (1U << 21) | (1U << 20) |
           (1U << 19) | (1U << 18) | (1U << 17) | 0x0000FFFFU);
  MmioWrite32 (U2Com + 0x68U, Val);

  Val  = MmioRead32 (U2Com + 0x18U);
  Val |= (1U << 20);   // P2A6_RG_OTG_VBUSCMP_EN
  Val &= ~(1U << 23);  // P2A6_RG_BC11_SW_EN
  MmioWrite32 (U2Com + 0x18U, Val);

  Val  = MmioRead32 (U2Com + 0x6CU);
  Val |= (1U << 9) | (1U << 5) | (1U << 2);
  Val &= ~((1U << 1) | (1U << 4) | (1U << 16));
  MmioWrite32 (U2Com + 0x6CU, Val);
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

  Gicd  = RegionBase ("GIC Distributor");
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
  Gicr = RegionBase ("GIC Redistributors");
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
  EFI_EVENT   Event;
  EFI_STATUS  Status;

  DEBUG ((DEBUG_ERROR, "QUIESCE: running on mpidr=0x%lx\n", ArmReadMpidr ()));
  BoostCpuFreq ();
  RubensUsbHostFixup ();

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
