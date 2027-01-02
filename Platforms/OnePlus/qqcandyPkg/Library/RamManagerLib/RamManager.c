/** @file
  qqcandy-local RamManagerLib.

  The shared MediaTekPkg RamManagerLib derives the DRAM size from the EMI
  registers (EMI_CONA / EMI_CONH, 2 channels x 2 ranks, 256 MiB nibble units)
  and then RamManagerDxe maps every gap up to that computed end as
  EfiConventionalMemory.  That decode is only valid for the channel/rank
  layout it was written for: on MT6895Z the rank-size nibbles and the
  dual-rank enable bits of CONA decode to a size that can exceed the real
  DRAM (the 4-channel layout has extra rank entries that are all summed and
  then multiplied by the quad-channel factor), which makes RamManagerDxe
  publish conventional memory beyond the end of DRAM.  Windows then builds
  page frames over non-existent addresses in Phase 0 and bugchecks with
  PANIC_STACK_SWITCH (0x2B) right after the kernel is entered.

  qqcandy's MemoryMapLib already describes the complete DRAM layout, so the
  only usable range this library reports is the PcdSystemMemorySize window
  that MemoryMapLib was built from.  RamManagerDxe then finds no gap and
  adds no extra memory.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/RamManagerLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>

EFI_STATUS
GetUsableMemoryRanges (
  OUT EFI_MEMORY_RANGE **Range,
  OUT UINT8             *RangeCount
  )
{
  EFI_MEMORY_RANGE *LocalRange;

  LocalRange = AllocateZeroPool (sizeof (EFI_MEMORY_RANGE));
  if (LocalRange == NULL) {
    DEBUG ((DEBUG_ERROR, "Failed to Allocate Memory for usable memory ranges!\n"));
    return EFI_OUT_OF_RESOURCES;
  }

  LocalRange->Address = FixedPcdGet64 (PcdSystemMemoryBase);
  LocalRange->Length  = FixedPcdGet64 (PcdSystemMemorySize);

  DEBUG ((
    DEBUG_ERROR,
    "QQCANDY-RAM: usable range 0x%lx - 0x%lx (from PcdSystemMemorySize)\n",
    (UINTN)LocalRange->Address,
    (UINTN)(LocalRange->Address + LocalRange->Length)
    ));

  *Range      = LocalRange;
  *RangeCount = 1;
  return EFI_SUCCESS;
}
