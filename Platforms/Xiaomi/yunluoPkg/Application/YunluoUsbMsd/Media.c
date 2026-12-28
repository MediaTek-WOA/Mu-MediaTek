/* SPDX-License-Identifier: GPL-2.0-or-later
 * Physical UFS LUN cache synchronization for the USB mass-storage adapter.
 */
#include "UsbMsd.h"

EFI_STATUS MsdSynchronizeCache (USB_MSD *M)
{
  EFI_SCSI_IO_SCSI_REQUEST_PACKET Packet;
  EFI_STATUS Status;
  UINT8 Cdb[10];

  if (M->ScsiIo==NULL || M->Data==NULL) return EFI_UNSUPPORTED;
  ZeroMem(&Packet,sizeof(Packet));ZeroMem(Cdb,sizeof(Cdb));
  Cdb[0]=0x35; /* SYNCHRONIZE CACHE(10), IMMED=0, all blocks. */
  Packet.Cdb=Cdb;Packet.CdbLength=sizeof(Cdb);
  Packet.Timeout=30ULL*10000000ULL; /* UEFI uses 100 ns units. */
  Packet.DataDirection=EFI_SCSI_IO_DATA_DIRECTION_READ;
  /* Both data lengths are zero: UfsPassThru constructs a no-data UPIU.
   * The command is synchronous and runs only after the WRITE data has been
   * submitted or for a no-data/eject command. Reuse the aligned, idle data
   * buffer for sense; UfsPassThru also enforces IoAlign for this pointer. */
  Packet.SenseData=M->Data;Packet.SenseDataLength=32;
  ZeroMem(M->Data,Packet.SenseDataLength);
  Status=M->ScsiIo->ExecuteScsiCommand(M->ScsiIo,&Packet,NULL);
  if (EFI_ERROR(Status)) return Status;
  if (Packet.HostAdapterStatus!=EFI_SCSI_IO_STATUS_HOST_ADAPTER_OK ||
      Packet.TargetStatus!=EFI_SCSI_IO_STATUS_TARGET_GOOD) return EFI_DEVICE_ERROR;
  return EFI_SUCCESS;
}
