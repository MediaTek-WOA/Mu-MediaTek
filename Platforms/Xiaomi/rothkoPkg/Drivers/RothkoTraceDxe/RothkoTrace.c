// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/PartitionInfo.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/PrintLib.h>
#include <Library/SerialPortLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC VOID *Registration;
STATIC VOID EFIAPI OnPartition (EFI_EVENT Event, VOID *Context)
{
  EFI_HANDLE Handle;
  EFI_PARTITION_INFO_PROTOCOL *Info;
  EFI_BLOCK_IO_PROTOCOL *Io;
  CHAR8 Line[160];
  CHAR16 Name[37];
  UINTN Len, Size, Index;
  EFI_STATUS Status;

  for (;;) {
    Size = sizeof (Handle);
    Status = gBS->LocateHandle (ByRegisterNotify, NULL, Registration, &Size, &Handle);
    if (EFI_ERROR (Status)) {
      return;
    }
    Status = gBS->HandleProtocol (Handle, &gEfiPartitionInfoProtocolGuid, (VOID **)&Info);
    if (EFI_ERROR (Status) || (Info->Type != PARTITION_TYPE_GPT)) {
      continue;
    }
    for (Index = 0; Index < 36; Index++) {
      Name[Index] = Info->Info.Gpt.PartitionName[Index];
    }
    Name[36] = 0;
    if (StrCmp (Name, L"SegFault") && StrCmp (Name, L"virtual_sd") && StrCmp (Name, L"userdata")) {
      continue;
    }
    Status = gBS->HandleProtocol (Handle, &gEfiBlockIoProtocolGuid, (VOID **)&Io);
    Len = AsciiSPrint (Line, sizeof (Line), "ROTHKO-SEG-D GPT %s LBA=%Lu..%Lu BlockIo=%r bytes/block=%u\r\n",
                       Name, Info->Info.Gpt.StartingLBA, Info->Info.Gpt.EndingLBA, Status,
                       EFI_ERROR (Status) ? 0 : Io->Media->BlockSize);
    SerialPortWrite ((UINT8 *)Line, Len);
  }
}

EFI_STATUS EFIAPI TraceEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  CHAR8 Line[128];
  UINTN Len;
  EFI_EVENT Event;
  EFI_STATUS Status;

  Len = AsciiSPrint (Line, sizeof (Line), "ROTHKO-SEG-D UFS-RO WDT-120S WDT mode=%08x length=%08x status=%08x\r\n",
                     MmioRead32 (0x1C00B000), MmioRead32 (0x1C00B004), MmioRead32 (0x1C00B00C));
  SerialPortWrite ((UINT8 *)Line, Len);
  Status = gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, OnPartition, NULL, &Event);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Status = gBS->RegisterProtocolNotify (&gEfiPartitionInfoProtocolGuid, Event, &Registration);
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (Event);
    return Status;
  }
  gBS->SignalEvent (Event);
  return EFI_SUCCESS;
}
