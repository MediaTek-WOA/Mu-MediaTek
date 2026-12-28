/** @file
  Redmi Pad SEC initialization using the existing MT6789 watchdog resource.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformSecLib.h>

VOID
PlatformInitialize (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR Watchdog;

  if (!EFI_ERROR (LocateMemoryRegionByName ("WatchDog Timer", &Watchdog))) {
    MmioWrite32 (Watchdog.Address, 0x22000000);
  }
}
