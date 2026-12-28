/** @file
  Platform boot options for the Redmi K50 (rubens).

  Exposes the UEFI Shell as a boot option so the UFS stack, the FAT driver
  and the Windows PE boot files can be inspected from the Shell when the
  Windows Boot Manager refuses to start.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>

#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PlatformBootOptionsLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>

extern EFI_GUID  gUefiShellFileGuid;

STATIC
VOID
LogStorageSummary (
  VOID
  )
{
  EFI_STATUS             Status;
  EFI_HANDLE             *Handles;
  UINTN                  Count;
  UINTN                  FsCount;
  UINTN                  Index;
  EFI_BLOCK_IO_PROTOCOL  *Blk;

  FsCount = 0;
  Handles = NULL;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsCount, &Handles);
  if (!EFI_ERROR (Status) && (Handles != NULL)) {
    FreePool (Handles);
  }

  Count   = 0;
  Handles = NULL;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "RUBENS-UFS: BlockIo=%r SimpleFs=%u\n", Status, FsCount));
    return;
  }

  DEBUG ((DEBUG_ERROR, "RUBENS-UFS: BlockIo=%u SimpleFs=%u\n", Count, FsCount));
  for (Index = 0; Index < Count; Index++) {
    Status = gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&Blk);
    if (!EFI_ERROR (Status) && (Blk != NULL) && (Blk->Media != NULL)) {
      if (!Blk->Media->LogicalPartition || (Blk->Media->LastBlock >= 131072)) {
        DEBUG ((
          DEBUG_ERROR,
          "RUBENS-UFS: blk[%u] part=%u bs=%u last=%lu\n",
          Index,
          Blk->Media->LogicalPartition ? 1 : 0,
          Blk->Media->BlockSize,
          Blk->Media->LastBlock
          ));
      }
    }
  }

  FreePool (Handles);
}

/**
  Return the platform-specific boot options.

  @param[out] BootOption       Allocated array of boot options.
  @param[out] BootOptionCount  Number of entries in BootOption.
**/
VOID
GetPlatformBootOptions (
  OUT EFI_PLATFORM_BOOT_OPTION  **BootOption,
  OUT UINT8                     *BootOptionCount
  )
{
  EFI_PLATFORM_BOOT_OPTION  *Option;

  if ((BootOption == NULL) || (BootOptionCount == NULL)) {
    return;
  }

  *BootOption      = NULL;
  *BootOptionCount = 0;

  LogStorageSummary ();

  Option = AllocateZeroPool (sizeof (*Option));
  if (Option == NULL) {
    return;
  }

  Option->AppName       = L"UEFI Shell";
  Option->AppGuid       = &gUefiShellFileGuid;
  Option->LoadAttribute = LOAD_OPTION_ACTIVE;

  *BootOption      = Option;
  *BootOptionCount = 1;
}
