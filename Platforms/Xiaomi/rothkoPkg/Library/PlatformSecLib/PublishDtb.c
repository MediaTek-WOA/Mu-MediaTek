/** @file
  Publish the LK FDT pointer before DXE consumes the board entry-argument HOB.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiPei.h>
#include <Library/HobLib.h>

#include "Reservations.h"

RETURN_STATUS
EFIAPI
RothkoPublishDtb (VOID)
{
  UINT64 Dtb = RothkoGetEntryArg ();

  if ((Dtb != 0) && (BuildGuidDataHob (&gRothkoEntryArgHobGuid, &Dtb, sizeof (Dtb)) == NULL)) {
    return RETURN_OUT_OF_RESOURCES;
  }

  return RothkoPublishReservations ();
}
