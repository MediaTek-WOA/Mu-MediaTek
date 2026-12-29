/** @file
  yunluo Volume Down hardware access shared by BDS and the console keypad.

  The stock DT maps KPD hardware key 0 to KEY_VOLUMEDOWN. Historical yunluo
  captures show MEM1=0xfdfe while held and 0xffff after release. Do not replace
  this with the unverified GPIO 66 mapping from the MT6789 reference board.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef YUNLUO_KEYS_H_
#define YUNLUO_KEYS_H_

#include <Uefi.h>
#include <Library/IoLib.h>

#define YUNLUO_KPD_BASE          0x10010000U
#define YUNLUO_KPD_MEM1          0x04U
#define YUNLUO_KPD_DEBOUNCE      0x18U
#define YUNLUO_KPD_ENABLE        0x24U
#define YUNLUO_VOLUME_DOWN_MASK  BIT0

STATIC
inline
VOID
YunluoEnableKeypad (
  VOID
  )
{
  UINT16 Enable;

  Enable = MmioRead16 (YUNLUO_KPD_BASE + YUNLUO_KPD_ENABLE);
  if ((Enable & BIT0) == 0) {
    // Preserve an already enabled LK scanner and its pinmux/KP_SEL settings.
    // When disabled, use the debounce value from the stock yunluo DT.
    MmioWrite16 (YUNLUO_KPD_BASE + YUNLUO_KPD_DEBOUNCE, 0x400);
    MmioWrite16 (YUNLUO_KPD_BASE + YUNLUO_KPD_ENABLE, Enable | BIT0);
  }
}

STATIC
inline
UINT16
YunluoReadKeypadMem1 (
  VOID
  )
{
  return MmioRead16 (YUNLUO_KPD_BASE + YUNLUO_KPD_MEM1);
}

STATIC
inline
BOOLEAN
YunluoVolumeDownFromMem1 (
  IN UINT16 Mem1
  )
{
  return (Mem1 & YUNLUO_VOLUME_DOWN_MASK) == 0;
}

#endif
