/** @file
  yunluo DeviceBootManagerLib: hold Volume Down at boot to launch YunluoUsbMsd.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DeviceBootManagerLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/FirmwareVolume2.h>
#include <Library/YunluoKeys.h>

STATIC EFI_GUID mYunluoUsbMsdGuid = {
  0x8B2E6F41, 0x5C3A, 0x4E91, { 0x9D, 0x72, 0x3A, 0x1F, 0x0B, 0x8C, 0x6E, 0x24 }
};

// Sample the real KPD state for a bounded boot window, not a single read of
// a guessed GPIO. Six low samples 20 ms apart reject a transient press.
#define YUNLUO_KEY_POLL_US     20000
#define YUNLUO_KEY_POLLS       150
#define YUNLUO_KEY_HELD_POLLS  6

STATIC
BOOLEAN
IsVolumeDownHeld (
  VOID
  )
{
  UINTN   Index;
  UINTN   HeldSamples;
  UINT16  Enable;
  UINT16  Mem1;
  UINT16  PreviousMem1;

  Print (L"\n[YUNLUO MSD KPD1] Hold Volume Down for USB storage (3 seconds).\n");
  YunluoEnableKeypad ();
  Enable = MmioRead16 (YUNLUO_KPD_BASE + YUNLUO_KPD_ENABLE);
  if ((Enable & BIT0) == 0 || Enable == MAX_UINT16) {
    Print (L"KPD1: keypad enable readback invalid: 0x%04x\n", Enable);
    gBS->Stall (3000000);
    return FALSE;
  }

  HeldSamples = 0;
  PreviousMem1 = 0;
  for (Index = 0; Index < YUNLUO_KEY_POLLS; Index++) {
    Mem1 = YunluoReadKeypadMem1 ();
    if (Index == 0 || Mem1 != PreviousMem1) {
      Print (L"KPD1: EN=%04x MEM1=%04x Volume Down=%s\n",
             Enable, Mem1, YunluoVolumeDownFromMem1 (Mem1) ? L"pressed" : L"released");
      PreviousMem1 = Mem1;
    }

    if (YunluoVolumeDownFromMem1 (Mem1)) {
      HeldSamples++;
      if (HeldSamples >= YUNLUO_KEY_HELD_POLLS) {
        Print (L"KPD1: Volume Down confirmed; launching YunluoUsbMsd.\n");
        return TRUE;
      }
    } else {
      HeldSamples = 0;
    }

    gBS->Stall (YUNLUO_KEY_POLL_US);
  }

  Print (L"KPD1: no held Volume Down; continuing normal boot.\n");
  return FALSE;
}

STATIC
EFI_STATUS
LaunchYunluoUsbMsd (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_STATUS                    UnloadStatus;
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
    Print (L"KPD1: firmware volume enumeration failed: %r\n", Status);
    return Status;
  }

  Status = EFI_NOT_FOUND;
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
      if (Status != EFI_NOT_FOUND) {
        Print (L"KPD1: MSD firmware file read failed: %r\n", Status);
      }
      continue;
    }

    Print (L"KPD1: MSD firmware file found in FV %u.\n", (UINT32)Index);
    FvDevicePath = DevicePathFromHandle (FvHandles[Index]);
    if (FvDevicePath == NULL) {
      Print (L"KPD1: MSD firmware volume has no device path.\n");
      Status = EFI_NOT_FOUND;
      continue;
    }

    EfiInitializeFwVolDevicepathNode (&FvFileNode, &mYunluoUsbMsdGuid);
    FileDevicePath = AppendDevicePathNode (FvDevicePath, (EFI_DEVICE_PATH_PROTOCOL *)&FvFileNode);
    if (FileDevicePath == NULL) {
      Status = EFI_OUT_OF_RESOURCES;
      break;
    }

    ImageHandle = NULL;
    Status      = gBS->LoadImage (FALSE, gImageHandle, FileDevicePath, NULL, 0, &ImageHandle);
    FreePool (FileDevicePath);
    Print (L"KPD1: MSD LoadImage: %r\n", Status);
    if (!EFI_ERROR (Status) && ImageHandle != NULL) {
      Print (L"KPD1: starting MSD application.\n");
      Status = gBS->StartImage (ImageHandle, NULL, NULL);
      Print (L"KPD1: MSD StartImage returned: %r\n", Status);
      UnloadStatus = gBS->UnloadImage (ImageHandle);
      if (EFI_ERROR (UnloadStatus)) {
        DEBUG ((DEBUG_WARN, "YunluoUsbMsd UnloadImage: %r\n", UnloadStatus));
      }
    }
    break;
  }

  FreePool (FvHandles);
  return Status;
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
  EFI_STATUS Status;

  if (IsVolumeDownHeld ()) {
    // ConIn is lazy-connected on this platform. The common Boot Manager
    // connects the keypad only after this hook returns, too late for MSD exit.
    Status = EfiBootManagerConnectConsoleVariable (ConIn);
    Print (L"KPD1: input console connection: %r\n", Status);
    if (!EFI_ERROR (Status)) {
      Status = LaunchYunluoUsbMsd ();
    }

    if (EFI_ERROR (Status)) {
      Print (L"KPD1: MSD launch failed: %r; continuing boot in 5 seconds.\n", Status);
      gBS->Stall (5000000);
    }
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
