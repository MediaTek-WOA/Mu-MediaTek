/** @file
  LK physical reservations shared by the SEC memory map and high-memory DXE.
  All intervals are page-aligned and end-exclusive.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef ROTHKO_RESERVATIONS_H
#define ROTHKO_RESERVATIONS_H

#include <Uefi.h>

#define ROTHKO_MAX_RESERVED  128

typedef struct {
  UINT64  Base;
  UINT64  End;
} ROTHKO_INTERVAL;

typedef struct {
  UINT64           Count;
  ROTHKO_INTERVAL  Range[ROTHKO_MAX_RESERVED];
} ROTHKO_RESERVATIONS;

// Return successive gaps in the union of LK's reservations. Order, duplicate
// entries, nesting and overlaps between /memreserve/ and reg do not matter.
STATIC inline BOOLEAN
RothkoNextFree (
  IN     CONST ROTHKO_RESERVATIONS  *Reserved,
  IN OUT UINT64                     *Cursor,
  IN     UINT64                     Limit,
  OUT    UINT64                     *Base,
  OUT    UINT64                     *Size
  )
{
  while (*Cursor < Limit) {
    UINT64 Start = *Cursor;
    UINT64 End   = Limit;
    for (UINTN Index = 0; Index < Reserved->Count; Index++) {
      CONST ROTHKO_INTERVAL *Hole = &Reserved->Range[Index];
      if (Hole->End <= Start) {
        continue;
      }
      if (Hole->Base <= Start) {
        *Cursor = Hole->End;
        break;
      }
      End = MIN (End, Hole->Base);
    }
    if (*Cursor == Start) {
      *Base   = Start;
      *Size   = End - Start;
      *Cursor = End;
      return TRUE;
    }
  }
  return FALSE;
}

#endif
