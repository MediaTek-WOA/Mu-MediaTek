/** @file
  Reset the LK display handoff and debug cursor before SEC uses the console.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformSecLib.h>
#include <Library/FrameBufferHandoff.h>
#include "Reservations.h"

VOID
PlatformInitialize (VOID)
{
  EFI_MEMORY_REGION_DESCRIPTOR  Display;
  UINTN                         End;

  RothkoPrepareMemoryMap (RothkoGetEntryArg ());

  if (!EFI_ERROR (LocateMemoryRegionByName ("Display Reserved", &Display)) &&
      (Display.Length >= FB_HANDOFF_OFFSET))
  {
    End = (UINTN)(Display.Address + Display.Length);
    ((volatile FB_HANDOFF *)(End - FB_HANDOFF_OFFSET))->Magic = 0;
    *(volatile UINT64 *)(End - sizeof (UINT64)) = 0;
  }
}
