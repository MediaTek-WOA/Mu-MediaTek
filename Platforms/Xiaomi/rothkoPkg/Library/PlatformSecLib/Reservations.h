// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef ROTHKO_SEC_RESERVATIONS_H
#define ROTHKO_SEC_RESERVATIONS_H

#include <Library/MemoryMapLib.h>

UINT64 EFIAPI RothkoGetEntryArg (VOID);
VOID RothkoSetSecMap (IN EFI_MEMORY_REGION_DESCRIPTOR *Map, IN UINT8 Count);
VOID RothkoPrepareMemoryMap (IN UINT64 Dtb);
RETURN_STATUS RothkoPublishReservations (VOID);

#endif
