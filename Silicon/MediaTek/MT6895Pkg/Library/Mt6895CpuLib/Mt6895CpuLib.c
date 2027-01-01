/** @file
  Shared MediaTek MT6895/MT6896 CPU helpers.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/Mt6895CpuLib.h>
#include <Library/UefiBootServicesTableLib.h>

// MT6895/MT6896 mediatek,cpufreq-hw (CSRAM hardware DVFS domains):
//   Domain 0 (4x A55):       0x0011BC10 (+0xC10 from 0x11B000)
//   Domain 1 (3x A78):       0x0011BD30 (+0xD30 from 0x11B000)
//   Domain 2 (1x A78 Prime): 0x0011BE50 (+0xE50 from 0x11B000)
#define CPUFREQ_LUT_MAX_ENTRIES  32U
#define CPUFREQ_REG_ENABLE       0x84U
#define CPUFREQ_REG_PERF_STATE   0x88U
#define CPUFREQ_REG_HW_STATE     0x8CU

VOID
Mt6895CpuBoostFreq (
  VOID
  )
{
  STATIC CONST UINT32  DomainOffsets[3] = { 0xC10U, 0xD30U, 0xE50U };
  EFI_MEMORY_REGION_DESCRIPTOR  Region;
  UINTN                DvfsBase;
  UINT32               Dom;

  if (EFI_ERROR (LocateMemoryRegionByName ("CPU DVFS", &Region))) {
    return;
  }

  DvfsBase = (UINTN)Region.Address;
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
