/** @file
  yunluo DeviceBootManagerLib: hold Volume Up at boot to launch YunluoUsbMsd.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DeviceBootManagerLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/MtkPmic.h>

STATIC EFI_GUID mYunluoUsbMsdGuid = {
  0x8B2E6F41, 0x5C3A, 0x4E91, { 0x9D, 0x72, 0x3A, 0x1F, 0x0B, 0x8C, 0x6E, 0x24 }
};

STATIC
BOOLEAN
IsVolumeUpHeld (
  VOID
  )
{
  EFI_STATUS         Status;
  MTK_PMIC_PROTOCOL  *Pmic;
  BOOLEAN            Pressed;

  Status = gBS->LocateProtocol (&gMediaTekPmicProtocolGuid, NULL, (VOID **)&Pmic);
  if (EFI_ERROR (Status) || Pmic == NULL || Pmic->HomeButtonPressed == NULL) {
    return FALSE;
  }

  Pressed = FALSE;
  Pmic->HomeButtonPressed (&Pressed);

  return Pressed;
}

STATIC
VOID
LaunchYunluoUsbMsd (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_HANDLE                    *FvHandles;
  UINTN                         FvCount;
  UINTN                         Index;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *Fv;
  VOID                          *Buffer;
  UINTN                         Size;
  EFI_FV_FILETYPE               FoundType;
  EFI_FV_FILE_ATTRIBUTES        FileAttributes;
  UINT32                        AuthStatus;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH FvFileNode;
  EFI_DEVICE_PATH_PROTOCOL      *FvDevicePath;
  EFI_DEVICE_PATH_PROTOCOL      *FileDevicePath;
  EFI_HANDLE                    ImageHandle;

  FvHandles = NULL;
  FvCount   = 0;
  Status    = gBS->LocateHandleBuffer (
                     ByProtocol,
                     &gEfiFirmwareVolume2ProtocolGuid,
                     NULL,
                     &FvCount,
                     &FvHandles
                     );
  if (EFI_ERROR (Status)) {
    return;
  }

  for (Index = 0; Index < FvCount; Index++) {
    Status = gBS->HandleProtocol (
                    FvHandles[Index],
                    &gEfiFirmwareVolume2ProtocolGuid,
                    (VOID **)&Fv
                    );
    if (EFI_ERROR (Status)) {
      continue;
    }

    Buffer = NULL;
    Size   = 0;
    Status = Fv->ReadFile (
                   Fv,
                   &mYunluoUsbMsdGuid,
                   &Buffer,
                   &Size,
                   &FoundType,
                   &FileAttributes,
                   &AuthStatus
                   );
    if (Buffer != NULL) {
      FreePool (Buffer);
    }

    if (EFI_ERROR (Status)) {
      continue;
    }

    FvDevicePath = DevicePathFromHandle (FvHandles[Index]);
    if (FvDevicePath == NULL) {
      continue;
    }

    EfiInitializeFwVolDevicepathNode (&FvFileNode, &mYunluoUsbMsdGuid);
    FileDevicePath = AppendDevicePathNode (FvDevicePath, (EFI_DEVICE_PATH_PROTOCOL *)&FvFileNode);
    if (FileDevicePath == NULL) {
      continue;
    }

    ImageHandle = NULL;
    Status      = gBS->LoadImage (FALSE, gImageHandle, FileDevicePath, NULL, 0, &ImageHandle);
    FreePool (FileDevicePath);
    if (!EFI_ERROR (Status) && ImageHandle != NULL) {
      (VOID)gBS->StartImage (ImageHandle, NULL, NULL);
      (VOID)gBS->UnloadImage (ImageHandle);
    } else {
      Print (L"USB MSD: LoadImage failed: %r\n", Status);
    }
    break;
  }

  FreePool (FvHandles);
}

EFI_HANDLE
EFIAPI
DeviceBootManagerBeforeConsole (
  OUT EFI_DEVICE_PATH_PROTOCOL   **DevicePath,
  OUT BDS_CONSOLE_CONNECT_ENTRY  **PlatformConsoles
  )
{
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerAfterConsole (
  VOID
  )
{
  if (IsVolumeUpHeld ()) {
    LaunchYunluoUsbMsd ();
    if (gST->ConIn != NULL) {
      gST->ConIn->Reset (gST->ConIn, FALSE);
    }
  }
  return NULL;
}

EFI_DEVICE_PATH_PROTOCOL **
EFIAPI
DeviceBootManagerOnDemandConInConnect (
  VOID
  )
{
  return NULL;
}

VOID
EFIAPI
DeviceBootManagerProcessBootCompletion (
  OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption
  )
{
  return;
}

EFI_STATUS
EFIAPI
DeviceBootManagerPriorityBoot (
  IN OUT EFI_BOOT_MANAGER_LOAD_OPTION  *BootOption
  )
{
  return EFI_SUCCESS;
}

VOID
EFIAPI
DeviceBootManagerUnableToBoot (
  VOID
  )
{
  return;
}

VOID
EFIAPI
DeviceBootManagerBdsEntry (
  VOID
  )
{
  return;
}
