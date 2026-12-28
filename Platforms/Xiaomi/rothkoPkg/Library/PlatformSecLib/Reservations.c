/** @file
  Subtract LK reservations before MemoryPeim constructs the MMU and RAM HOBs.
  The static board map is an upper bound, never a source of additional RAM.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/RothkoReservations.h>
#include "Reservations.h"

// MemoryPeim needs a terminating zero entry in its translation table.
STATIC EFI_MEMORY_REGION_DESCRIPTOR mLowMap[MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT - 1];
STATIC ROTHKO_RESERVATIONS         mReserved;
STATIC UINT64                      mExcluded;

STATIC BOOLEAN
Reserve (IN UINT64 Base, IN UINT64 Size)
{
  if (Size == 0) {
    return TRUE;
  }
  if ((mReserved.Count >= ARRAY_SIZE (mReserved.Range)) || (Size > MAX_UINT64 - Base) ||
      (Base + Size > MAX_UINT64 - EFI_PAGE_MASK)) {
    return FALSE;
  }
  ROTHKO_INTERVAL *Hole = &mReserved.Range[mReserved.Count++];
  Hole->Base = Base & ~(UINT64)EFI_PAGE_MASK;
  Hole->End  = ALIGN_VALUE (Base + Size, EFI_PAGE_SIZE);
  return TRUE;
}

STATIC UINT64
ReadCells (IN CONST UINT32 *Cells, IN INT32 Count)
{
  UINT64 Value = Fdt32ToCpu (Cells[0]);
  return (Count == 2) ? ((Value << 32) | Fdt32ToCpu (Cells[1])) : Value;
}

STATIC BOOLEAN
ReadReservations (IN UINT64 Dtb)
{
  EFI_MEMORY_REGION_DESCRIPTOR Window;
  CONST VOID *Fdt = (CONST VOID *)(UINTN)Dtb;
  INT32 Parent, Node, AddressCells, SizeCells, Length;
  INTN  Entries;

  if (EFI_ERROR (LocateMemoryRegionByName ("LK DTB", &Window)) ||
      ((Dtb & 7U) != 0) || (Dtb < Window.Address) || (Window.Length < sizeof (FDT_HEADER)) ||
      (Dtb - Window.Address > Window.Length - sizeof (FDT_HEADER)) ||
      (FdtTotalSize (Fdt) > Window.Length - (Dtb - Window.Address)) ||
      (FdtCheckHeader (Fdt) != 0)) {
    return FALSE;
  }

  Entries = FdtGetNumberOfReserveMapEntries (Fdt);
  if ((Entries < 0) || (Entries > ROTHKO_MAX_RESERVED)) {
    return FALSE;
  }
  for (INTN Index = 0; Index < Entries; Index++) {
    UINT64 Base, Size;
    if ((FdtGetReserveMapEntry (Fdt, Index, &Base, &Size) != 0) || !Reserve (Base, Size)) {
      return FALSE;
    }
  }

  Parent = FdtPathOffset (Fdt, "/reserved-memory");
  if (Parent < 0) {
    return FALSE;
  }
  AddressCells = FdtAddressCells (Fdt, Parent);
  SizeCells    = FdtSizeCells (Fdt, Parent);
  FdtGetProp (Fdt, Parent, "ranges", &Length);
  if ((AddressCells < 1) || (AddressCells > 2) || (SizeCells < 1) || (SizeCells > 2) ||
      ((Length != 0) && (Length != -FDT_ERR_NOTFOUND))) {
    return FALSE;
  }
  INT32 Width = AddressCells + SizeCells;
  for (Node = FdtFirstSubnode (Fdt, Parent); Node >= 0; Node = FdtNextSubnode (Fdt, Node)) {
    CONST UINT32 *Reg = FdtGetProp (Fdt, Node, "reg", &Length);
    if ((Reg == NULL) && (Length == -FDT_ERR_NOTFOUND)) {
      // Size-only CMA requests have no physical placement until Linux runs.
      continue;
    }
    if ((Reg == NULL) || (Length <= 0) || ((Length % (Width * sizeof (UINT32))) != 0)) {
      return FALSE;
    }
    for (INT32 Cell = 0; Cell < Length / (INT32)sizeof (UINT32); Cell += Width) {
      if (!Reserve (ReadCells (Reg + Cell, AddressCells),
                    ReadCells (Reg + Cell + AddressCells, SizeCells))) {
        return FALSE;
      }
    }
  }
  return (Node == -FDT_ERR_NOTFOUND) && (mReserved.Count != 0);
}

VOID
RothkoPrepareMemoryMap (IN UINT64 Dtb)
{
  EFI_MEMORY_REGION_DESCRIPTOR *Map;
  UINT8 Count;
  UINTN Used = 0;

  mExcluded = 0;
  mReserved.Count = 0;
  if (!ReadReservations (Dtb)) {
    // Do not fall back to exposing unverified peripheral or high memory.
    // Preserve the fixed boot arena for diagnostics and firmware recovery.
    mReserved.Count = 0;
    Reserve (0x48080000ULL, 0x640000000ULL - 0x48080000ULL);
    DEBUG ((DEBUG_ERROR, "ROTHKO-MEM: invalid LK reservations, boot arena only\n"));
  }

  GetMemoryMap (&Map, &Count);
  for (UINTN Index = 0; Index < Count; Index++) {
    CONST EFI_MEMORY_REGION_DESCRIPTOR *Region = &Map[Index];
    UINT64 Cursor = Region->Address;
    UINT64 Limit  = Cursor + Region->Length;
    UINT64 Base, Size;

    if (Region->ResourceType != SYS_MEM) {
      mLowMap[Used++] = *Region;
      continue;
    }
    // BootShim, FD, stack and the HOB arena already have physical users.
    // A collision here cannot be fixed by trimming a descriptor afterwards.
    BOOLEAN Fixed = (Region->MemoryType != Conv) || (AsciiStrCmp (Region->Name, "DXE Heap") == 0);
    UINT64 Remaining = Region->Length;
    while (RothkoNextFree (&mReserved, &Cursor, Limit, &Base, &Size)) {
      // Leave room for one descriptor for every remaining board entry.
      if (Used + (Count - Index) > ARRAY_SIZE (mLowMap)) {
        break;
      }
      mLowMap[Used]         = *Region;
      mLowMap[Used].Address = Base;
      mLowMap[Used].Length  = Size;
      Used++;
      Remaining -= Size;
    }
    if (Remaining != 0) {
      DEBUG ((DEBUG_ERROR, "ROTHKO-MEM: %a excluded %lx bytes\n", Region->Name, Remaining));
      if (Fixed) {
        CpuDeadLoop ();
      }
      mExcluded += Remaining;
    }
  }
  RothkoSetSecMap (mLowMap, (UINT8)Used);
}

// The SEC constructor runs after MemoryPeim, when HOB allocation is available.
RETURN_STATUS
RothkoPublishReservations (VOID)
{
  UINTN Length = OFFSET_OF (ROTHKO_RESERVATIONS, Range) + mReserved.Count * sizeof (ROTHKO_INTERVAL);
  DEBUG ((DEBUG_WARN, "ROTHKO-MEM: LK ranges=%u low extra excluded=%lx bytes\n",
          (UINT32)mReserved.Count, mExcluded));
  if (BuildGuidDataHob (&gRothkoReservationsHobGuid, &mReserved, Length) == NULL) {
    return RETURN_OUT_OF_RESOURCES;
  }
  return RETURN_SUCCESS;
}
