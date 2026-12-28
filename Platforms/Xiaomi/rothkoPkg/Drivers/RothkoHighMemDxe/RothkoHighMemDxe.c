/** @file
  Publish high DRAM from the 24 GB rothko OS3.0.303 memory layout.

  Map the high ranges in DXE before publishing them to the page allocator.
  The low memory map covers the early page tables and firmware allocations.

  System RAM is an upper bound. Exclude LK reservations before mapping or
  adding any pages to GCD, including log_store at the end of rank 1.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>

#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/PcdLib.h>
#include <Library/HobLib.h>
#include <Library/RothkoReservations.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/Cpu.h>

typedef struct {
  UINT64  Base;
  UINT64  Size;
} ROTHKO_HIGH_RANGE;

STATIC CONST ROTHKO_HIGH_RANGE  mRanges[] = {
  { 0x0000000130000000ULL, 0x000000010FFFD000ULL },   //  4.25 GiB  130000000-23fffd000
  { 0x0000000240000000ULL, 0x00000000FFE00000ULL },   // ~4.00 GiB  240000000-33fdfffff
  { 0x0000000340000000ULL, 0x00000002CC000000ULL },   // 11.20 GiB  340000000-60bffffff
  { 0x000000060FE00000ULL, 0x00000000301BE000ULL }     // ends before log_store at 0x63ffbe000
};

#define ROTHKO_DRAM_END  (FixedPcdGet64 (PcdSystemMemoryBase) + FixedPcdGet64 (PcdSystemMemorySize))

EFI_STATUS
EFIAPI
RothkoHighMemEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  EFI_CPU_ARCH_PROTOCOL  *Cpu;
  UINTN                  Index;
  UINT64                 TotalAdded;
  UINT64                 Excluded = 0;
  EFI_HOB_GUID_TYPE      *Hob;
  CONST ROTHKO_RESERVATIONS *Reserved;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  Hob = GetFirstGuidHob (&gRothkoReservationsHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) < OFFSET_OF (ROTHKO_RESERVATIONS, Range))) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: missing reservation HOB, skipped\n"));
    return EFI_NOT_FOUND;
  }
  Reserved = GET_GUID_HOB_DATA (Hob);
  if ((Reserved->Count == 0) || (Reserved->Count > ROTHKO_MAX_RESERVED) ||
      (GET_GUID_HOB_DATA_SIZE (Hob) != OFFSET_OF (ROTHKO_RESERVATIONS, Range) +
       Reserved->Count * sizeof (ROTHKO_INTERVAL))) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: invalid reservation HOB, skipped\n"));
    return EFI_COMPROMISED_DATA;
  }

  Status = gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: no CPU arch protocol (%r), skipped\n", Status));
    return Status;
  }

  TotalAdded = 0;
  for (Index = 0; Index < ARRAY_SIZE (mRanges); Index++) {
    UINT64  Base = mRanges[Index].Base;
    UINT64  Size = mRanges[Index].Size;

    if (((Base | Size) & EFI_PAGE_MASK) != 0) {
      DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: skip 0x%lx+0x%lx (not page aligned)\n", Base, Size));
      continue;
    }

    if ((Base >= ROTHKO_DRAM_END) || (Size > ROTHKO_DRAM_END - Base)) {
      DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: skip 0x%lx+0x%lx outside DRAM\n", Base, Size));
      continue;
    }

    UINT64 Cursor = Base;
    UINT64 Limit  = Base + Size;
    Excluded += Size;
    while (RothkoNextFree (Reserved, &Cursor, Limit, &Base, &Size)) {
      Excluded -= Size;
      // AddMemorySpace immediately exposes conventional pages to DXE. Build
      // their translations first, while page tables still use mapped memory.
      Status = Cpu->SetMemoryAttributes (Cpu, Base, Size, EFI_MEMORY_WB);
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: SetMemoryAttributes 0x%lx+0x%lx failed %r\n", Base, Size, Status));
        continue;
      }

      Status = gDS->AddMemorySpace (
                      EfiGcdMemoryTypeSystemMemory,
                      Base,
                      Size,
                      EFI_MEMORY_UC | EFI_MEMORY_WC | EFI_MEMORY_WT |
                      EFI_MEMORY_WB | EFI_MEMORY_WP | EFI_MEMORY_XP
                      );
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: AddMemorySpace 0x%lx+0x%lx failed %r\n", Base, Size, Status));
        continue;
      }

      Status = gDS->SetMemorySpaceAttributes (Base, Size, EFI_MEMORY_WB);
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: GCD attributes 0x%lx+0x%lx failed %r\n", Base, Size, Status));
      }

      TotalAdded += Size;
      DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: added 0x%lx + 0x%lx (%lu MiB)\n",
              Base, Size, Size >> 20));
    }
  }

  DEBUG ((DEBUG_WARN, "ROTHKO-MEM: high extra excluded=%lx bytes, log_store fenced\n", Excluded));
  DEBUG ((DEBUG_ERROR, "ROTHKO-HIMEM: total added %lu MiB\n", TotalAdded >> 20));
  return EFI_SUCCESS;
}
