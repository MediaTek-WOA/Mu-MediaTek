// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Guid/Acpi.h>
#include <Guid/EventGroup.h>
#include <IndustryStandard/Acpi20.h>
#include <Library/DebugLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/PartitionInfo.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/PrintLib.h>
#include <Library/SerialPortLib.h>
#include <Library/UefiBootServicesTableLib.h>

// Inspect what the OS will actually receive, after ACPI platform and BGRT
// installation. XSDT pointers start at offset 36 and are not 64-bit aligned.
STATIC BOOLEAN
TraceTable (IN EFI_ACPI_DESCRIPTION_HEADER *Table)
{
  if ((Table == NULL) || (Table->Length < sizeof (*Table)) || (Table->Length > SIZE_1MB)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-ACPI: invalid table at %p\n", Table));
    return FALSE;
  }
  CHAR8 Signature[5];
  AsciiSPrint (Signature, sizeof (Signature), "%c%c%c%c", Table->Signature & 0xFF,
               (Table->Signature >> 8) & 0xFF, (Table->Signature >> 16) & 0xFF,
               Table->Signature >> 24);
  UINT8 Sum = CalculateSum8 ((UINT8 *)Table, Table->Length);
  DEBUG ((DEBUG_ERROR, "ROTHKO-ACPI: %a addr=%p len=%u sum=%02x\n",
          Signature, Table, Table->Length, Sum));
  return Sum == 0;
}

STATIC VOID EFIAPI
OnAfterReady (IN EFI_EVENT Event, IN VOID *Context)
{
  EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *Rsdp;
  EFI_ACPI_DESCRIPTION_HEADER *Xsdt;
  EFI_ACPI_DESCRIPTION_HEADER *Table;
  UINTN Offset;

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gEfiAcpiTableGuid, (VOID **)&Rsdp)) ||
      (Rsdp == NULL) || (Rsdp->Signature != EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER_SIGNATURE) ||
      (Rsdp->Revision < 2) || (Rsdp->Length != sizeof (*Rsdp)) ||
      (CalculateSum8 ((UINT8 *)Rsdp, 20) != 0) ||
      (CalculateSum8 ((UINT8 *)Rsdp, Rsdp->Length) != 0)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-ACPI: missing or invalid RSDP\n"));
    return;
  }
  Xsdt = (VOID *)(UINTN)Rsdp->XsdtAddress;
  if (!TraceTable (Xsdt) || (Xsdt->Signature != EFI_ACPI_2_0_EXTENDED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE)) {
    return;
  }
  for (Offset = sizeof (*Xsdt); Offset + sizeof (UINT64) <= Xsdt->Length; Offset += sizeof (UINT64)) {
    Table = (VOID *)(UINTN)ReadUnaligned64 ((UINT64 *)((UINT8 *)Xsdt + Offset));
    if (TraceTable (Table) && (Table->Signature == EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE) &&
        (Table->Length >= sizeof (EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE))) {
      EFI_ACPI_2_0_FIXED_ACPI_DESCRIPTION_TABLE *Fadt = (VOID *)Table;
      DEBUG ((DEBUG_ERROR, "ROTHKO-PM: FADT flags=%08x low-power-S0=%u\n",
              Fadt->Flags, (UINT32)((Fadt->Flags & BIT21) != 0)));
      TraceTable ((VOID *)(UINTN)(Fadt->XDsdt != 0 ? Fadt->XDsdt : Fadt->Dsdt));
    }
  }
}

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

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, OnAfterReady, NULL,
                               &gEfiEventAfterReadyToBootGuid, &Event);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "ROTHKO-ACPI: trace event failed %r\n", Status));
  }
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
