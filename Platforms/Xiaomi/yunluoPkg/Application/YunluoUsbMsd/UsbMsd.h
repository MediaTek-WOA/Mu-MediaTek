/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef YUNLUO_USB_MSD_H
#define YUNLUO_USB_MSD_H
#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/ScsiIo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/MtkGptCompat.h>

#define MSD_BUFFER_SIZE 65536U
#define MSD_PACKET_SIZE 512U
typedef enum { BotCbw, BotIn, BotOut, BotCsw, BotCswWait, BotRecovery } BOT_STATE;
typedef enum { ScsiNone, ScsiReply, ScsiRead, ScsiWrite } SCSI_OPERATION;
typedef enum { BotTxNone, BotTxData, BotTxZlp, BotTxStatus } BOT_TX_KIND;
typedef struct {
  EFI_BLOCK_IO_PROTOCOL *Disk;
  EFI_SCSI_IO_PROTOCOL *ScsiIo;
  EFI_HANDLE HostHandle;
  UINT32 MediaId;
  UINT8 *Data;
  VOID *Allocation;
  MTK_GPT_COMPAT Gpt;
  UINT8 *GptStorage;
  UINT8 SenseKey, Asc, Ascq;
  BOOLEAN UnitAttentionPending;
  UINT8 UnitAttentionAsc, UnitAttentionAscq;
  BOOLEAN Ejected, Prevent, Fua;
  SCSI_OPERATION Operation;
  UINT64 Lba;
  UINT32 DeviceLength;
  UINT32 ChunkLength, ChunkPosition;
  BOT_STATE State;
  UINT32 Tag, HostLength, Residue, Remaining, HostRemaining;
  UINT8 Status;
  BOOLEAN HostIn, PhaseError, NeedZlp, InHalt, OutHalt, DiscardOut;
  BOOLEAN RecoveryReset;
  UINT8 RecoveryClear;
  UINT16 PacketSize;
  BOT_TX_KIND PendingTx;
  UINT16 PendingTxBytes;
  UINT32 BlockSize;
  UINT64 LastBlock;
  UINT64 ReadBytes, WrittenBytes;
} USB_MSD;

STATIC inline UINT16 GetBe16 (CONST UINT8 *P) { return (UINT16)((P[0] << 8) | P[1]); }
STATIC inline UINT32 GetBe32 (CONST UINT8 *P) { return ((UINT32)P[0]<<24)|((UINT32)P[1]<<16)|((UINT32)P[2]<<8)|P[3]; }
STATIC inline UINT64 GetBe64 (CONST UINT8 *P) { return ((UINT64)GetBe32(P)<<32)|GetBe32(P+4); }
STATIC inline UINT32 GetLe32 (CONST UINT8 *P) { return (UINT32)P[0]|((UINT32)P[1]<<8)|((UINT32)P[2]<<16)|((UINT32)P[3]<<24); }
STATIC inline VOID PutBe32 (UINT8 *P, UINT32 V) { P[0]=(UINT8)(V>>24);P[1]=(UINT8)(V>>16);P[2]=(UINT8)(V>>8);P[3]=(UINT8)V; }
STATIC inline VOID PutBe64 (UINT8 *P, UINT64 V) { PutBe32(P,(UINT32)(V>>32));PutBe32(P+4,(UINT32)V); }
STATIC inline VOID PutLe32 (UINT8 *P, UINT32 V) { P[0]=(UINT8)V;P[1]=(UINT8)(V>>8);P[2]=(UINT8)(V>>16);P[3]=(UINT8)(V>>24); }

VOID ScsiSense (USB_MSD *M, UINT8 Key, UINT8 Asc, UINT8 Ascq);
VOID ScsiUnitAttention (USB_MSD *M, UINT8 Asc, UINT8 Ascq);
VOID ScsiPrepare (USB_MSD *M, CONST UINT8 *Cdb, UINT8 Length, UINT8 Lun);
BOOLEAN ScsiReadChunk (USB_MSD *M);
BOOLEAN ScsiWriteChunk (USB_MSD *M);
BOOLEAN ScsiFlush (USB_MSD *M);
EFI_STATUS MsdSynchronizeCache (USB_MSD *M);
VOID MsdGptInit (USB_MSD *M);
VOID BotReset (USB_MSD *M);
VOID BotClassReset (USB_MSD *M);
VOID BotClearHalt (USB_MSD *M, BOOLEAN In);
VOID BotReceive (USB_MSD *M, CONST UINT8 *Packet, UINTN Length);
BOOLEAN BotTransmit (USB_MSD *M, UINT8 *Packet, UINTN *Length);
VOID BotTxComplete (USB_MSD *M);
VOID BotTxAbort (USB_MSD *M);
EFI_STATUS MusbStart (USB_MSD *M);
VOID MusbPoll (USB_MSD *M);
VOID MusbStop (VOID);
EFI_STATUS YunluoRunUsbMassStorage (VOID);
#endif
