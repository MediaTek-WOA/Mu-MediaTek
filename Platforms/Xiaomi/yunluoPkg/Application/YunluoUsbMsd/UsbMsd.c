/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "UsbMsd.h"
#include <Protocol/DevicePath.h>
#include <Protocol/UfsHostController.h>
#include <Library/DevicePathLib.h>
#include <Library/TimerLib.h>

STATIC
EFI_STATUS
ConnectUfsControllers (
  VOID
  )
{
  EFI_HANDLE *Handles;
  UINTN      Count;
  UINTN      Index;
  EFI_STATUS Status;
  EFI_STATUS Result;

  Handles = NULL;
  Count = 0;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEdkiiUfsHostControllerProtocolGuid,
                                   NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    Print (L"USB MSD: UFS host enumeration failed: %r\n", Status);
    return Status;
  }

  Result = EFI_NOT_FOUND;
  for (Index = 0; Index < Count; Index++) {
    // Bind UfsPassThru -> ScsiBus -> ScsiDisk before looking for LUN2 Block I/O.
    // Merely dispatching these DXE drivers does not create their disk handles.
    Status = gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
    Print (L"USB MSD: UFS controller %u connection: %r\n", (UINT32)Index, Status);
    if (!EFI_ERROR (Status)) {
      Result = EFI_SUCCESS;
    } else if (EFI_ERROR (Result)) {
      Result = Status;
    }
  }

  FreePool (Handles);
  return Result;
}

STATIC EFI_STATUS FindLun2 (USB_MSD *M)
{
  EFI_HANDLE *Handles=NULL;
  UINTN Count=0,I,Matches=0;
  EFI_STATUS Status;
  EFI_BLOCK_IO_PROTOCOL *Disk;
  EFI_DEVICE_PATH_PROTOCOL *Node;
  Status=gBS->LocateHandleBuffer(ByProtocol,&gEfiBlockIoProtocolGuid,NULL,&Count,&Handles);
  if (EFI_ERROR(Status)) return Status;
  for (I=0;I<Count;I++) {
    Status=gBS->HandleProtocol(Handles[I],&gEfiBlockIoProtocolGuid,(VOID **)&Disk);
    if (EFI_ERROR(Status) || !Disk->Media || Disk->Media->LogicalPartition || !Disk->Media->MediaPresent) continue;
    Node=DevicePathFromHandle(Handles[I]);
    if (!Node) continue;
    while (!IsDevicePathEnd(Node)) {
      if (DevicePathType(Node)==MESSAGING_DEVICE_PATH && DevicePathSubType(Node)==MSG_UFS_DP &&
          DevicePathNodeLength(Node)==sizeof(UFS_DEVICE_PATH) &&
          ((UFS_DEVICE_PATH *)Node)->Pun==0 && ((UFS_DEVICE_PATH *)Node)->Lun==2 &&
          IsDevicePathEnd(NextDevicePathNode(Node))) {
        EFI_DEVICE_PATH_PROTOCOL *Parent=DevicePathFromHandle(Handles[I]);
        Status=gBS->LocateDevicePath(&gEdkiiUfsHostControllerProtocolGuid,&Parent,&M->HostHandle);
        if (EFI_ERROR(Status)) break;
        /* ScsiDiskDxe installs Block I/O on this same physical SCSI handle.
         * Bind it for real SYNCHRONIZE CACHE; its FlushBlocks is a stub. */
        Status=gBS->HandleProtocol(Handles[I],&gEfiScsiIoProtocolGuid,(VOID **)&M->ScsiIo);
        if (EFI_ERROR(Status)) break;
        M->Disk=Disk;Matches++;break;
      }
      Node=NextDevicePathNode(Node);
    }
  }
  FreePool(Handles);
  if (Matches!=1) return Matches?EFI_NO_MAPPING:EFI_NOT_FOUND;
  if (M->Disk->Media->BlockSize<512 || M->Disk->Media->BlockSize>MSD_BUFFER_SIZE ||
      (M->Disk->Media->BlockSize&(M->Disk->Media->BlockSize-1)) ||
      M->Disk->Media->LastBlock==MAX_UINT64) return EFI_UNSUPPORTED;
  M->MediaId=M->Disk->Media->MediaId;
  M->BlockSize=M->Disk->Media->BlockSize;M->LastBlock=M->Disk->Media->LastBlock;
  return EFI_SUCCESS;
}

EFI_STATUS YunluoRunUsbMassStorage (VOID)
{
  USB_MSD M;
  EFI_STATUS Status,ConnectionStatus;
  EFI_INPUT_KEY Key;
  UINTN Alignment,Polls=0;
  ZeroMem(&M,sizeof(M));
  Print(L"\nUSB MSD: application entered.\n");
  Status=FindLun2(&M);
  if (Status==EFI_NOT_FOUND) {
    ConnectionStatus=ConnectUfsControllers();
    /* CoreConnectController can report NOT_FOUND for an already bound parent
     * even when its recursive child connections created the missing disk. */
    Status=FindLun2(&M);
    if (Status==EFI_NOT_FOUND && EFI_ERROR(ConnectionStatus)) Status=ConnectionStatus;
  }
  if (EFI_ERROR(Status)) { Print(L"USB MSD: physical UFS LUN2 unavailable: %r\n",Status);return Status; }
  Alignment=MAX((UINTN)M.Disk->Media->IoAlign,(UINTN)64);
  Alignment=MAX(Alignment,(UINTN)M.ScsiIo->IoAlign);
  if ((Alignment&(Alignment-1)) || Alignment>SIZE_1MB) return EFI_UNSUPPORTED;
  M.Allocation=AllocatePool(MSD_BUFFER_SIZE+Alignment-1);
  if (!M.Allocation) return EFI_OUT_OF_RESOURCES;
  M.Data=(UINT8 *)ALIGN_VALUE((UINTN)M.Allocation,Alignment);
  M.GptStorage=AllocatePool(MTK_GPT_STORAGE_BYTES);
  MsdGptInit(&M);
  Print(L"\nUSB Mass Storage - physical UFS LUN2\n");
  Print(L"%lu blocks, %u bytes/block, %s\n",M.Disk->Media->LastBlock+1,
        M.Disk->Media->BlockSize,M.Disk->Media->ReadOnly?L"read-only":L"read/write");
  Print(L"Eject the disk on the PC, then press Power to exit and continue boot.\n");
  gBS->SetWatchdogTimer(0,0,0,NULL);
  if (gST->ConIn) gST->ConIn->Reset(gST->ConIn,FALSE);
  Status=MusbStart(&M);
  if (!EFI_ERROR(Status)) {
    for (;;) {
      MusbPoll(&M);
      if ((++Polls&1023)==0 && gST->ConIn &&
          !EFI_ERROR(gST->ConIn->ReadKeyStroke(gST->ConIn,&Key)) &&
          (Key.UnicodeChar==CHAR_CARRIAGE_RETURN || Key.ScanCode==SCAN_ESC || Key.UnicodeChar==L'q')) {
        /* Disconnect first: no new host requests during final flush. */
        MusbStop();
        Status=MsdSynchronizeCache(&M);break;
      }
      CpuPause();
    }
  }
  MusbStop();if (M.GptStorage) FreePool(M.GptStorage);FreePool(M.Allocation);
  Print(L"USB MSD stopped: %r; read %lu bytes, written %lu bytes\n",Status,M.ReadBytes,M.WrittenBytes);
  if (M.WrittenBytes) {
    EFI_STATUS Reconnect;
    /* Host writes can change GPT and filesystem metadata. Discard UEFI's old
     * partition/FAT handles before the menu opens any OS loader again. All USB
     * requests have stopped and no Block I/O pointer is used after disconnect. */
    Reconnect=gBS->DisconnectController(M.HostHandle,NULL,NULL);
    if (!EFI_ERROR(Reconnect)) Reconnect=gBS->ConnectController(M.HostHandle,NULL,NULL,TRUE);
    if (EFI_ERROR(Reconnect)) {
      Print(L"USB MSD: storage reconnect failed: %r\n",Reconnect);
      Status=Reconnect;
    }
  }
  return Status;
}
