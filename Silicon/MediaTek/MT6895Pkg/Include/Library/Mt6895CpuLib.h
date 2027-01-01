/** @file
  Shared MediaTek MT6895/MT6896 CPU helpers.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef MT6895_CPU_LIB_H_
#define MT6895_CPU_LIB_H_

#include <Uefi.h>

/**
  Enable the three CPU DVFS hardware domains and select the highest OPP from
  each domain's hardware LUT.  Safe to call on both MT6895 (Dimensity 8100)
  and MT6896 (Dimensity 8200): both use the same 4+3+1 csram performance
  domains at 0x11BC10 / 0x11BD30 / 0x11BE50.
**/
VOID
Mt6895CpuBoostFreq (
  VOID
  );

#endif
