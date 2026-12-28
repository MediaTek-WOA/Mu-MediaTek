/* SPDX-License-Identifier: GPL-2.0-or-later
 * USB Mass Storage Bulk-Only Transport. One CBW at a time, bounded packets,
 * explicit 13-case phase handling and mandatory reset recovery on bad CBW.
 */
#include "UsbMsd.h"

VOID BotReset (USB_MSD *M)
{
  M->State=BotCbw;M->Status=0;M->Remaining=M->HostRemaining=0;M->ChunkPosition=0;
  M->InHalt=M->OutHalt=FALSE;M->PhaseError=M->NeedZlp=FALSE;
  M->DiscardOut=FALSE;
  M->PendingTx=BotTxNone;M->PendingTxBytes=0;
  M->RecoveryReset=FALSE;M->RecoveryClear=0;M->Prevent=FALSE;
}

STATIC VOID InvalidCbw (USB_MSD *M)
{
  M->State=BotRecovery;M->InHalt=M->OutHalt=TRUE;
  M->RecoveryReset=FALSE;M->RecoveryClear=0;
}

VOID BotClassReset (USB_MSD *M)
{
  BotTxAbort(M);
  M->HostRemaining=0;
  if (M->State==BotRecovery || M->PhaseError) {
    M->State=BotRecovery;M->RecoveryReset=TRUE;M->RecoveryClear=0;
  } else {
    M->State=BotCbw;M->Remaining=0;M->ChunkPosition=0;M->NeedZlp=FALSE;
    M->DiscardOut=FALSE;
  }
}

VOID BotClearHalt (USB_MSD *M, BOOLEAN In)
{
  if (M->State==BotRecovery) {
    if (!M->RecoveryReset) return;
    M->RecoveryClear|=In?1:2;
    if (In) M->InHalt=FALSE; else M->OutHalt=FALSE;
    if (M->RecoveryClear==3) BotReset(M);
  } else {
    if (In) M->InHalt=FALSE; else M->OutHalt=FALSE;
  }
}

STATIC VOID PrepareCbw (USB_MSD *M, CONST UINT8 *P, UINTN N)
{
  BOOLEAN DeviceIn;
  UINT32 Transfer;
  if (N!=31 || GetLe32(P)!=0x43425355 || (P[12]&0x7f) || (P[13]&0xf0) ||
      P[14]==0 || P[14]>16) { InvalidCbw(M);return; }
  M->Tag=GetLe32(P+4);M->HostLength=GetLe32(P+8);M->Residue=M->HostLength;
  M->HostIn=(P[12]&0x80)!=0;M->Status=0;M->PhaseError=M->NeedZlp=FALSE;
  /* Track all host OUT bytes independently of the CDB's device length.
   * In case11 a failed WRITE still has to drain the Ho-Do tail. */
  M->HostRemaining=M->HostIn?0:M->HostLength;
  M->DiscardOut=FALSE;
  ScsiPrepare(M,P+15,P[14],P[13]);
  DeviceIn=(M->Operation==ScsiReply || M->Operation==ScsiRead);
  Transfer=M->DeviceLength;
  M->State=BotCsw;
  if (M->HostLength==0) {
    if (Transfer) M->PhaseError=TRUE; /* cases 2,3 */
  } else if (Transfer==0) {
    if (M->HostIn) M->InHalt=TRUE; /* case4 */
    else {
      /* Case9: finish the host's OUT data before returning the failed CSW.
       * MUSB may already have ACKed packets after the CBW; halting here races
       * those packets and can leave data mistaken for the next CBW. Stock
       * f_mass_storage.finish_reply() drains OUT residue for this reason. */
      M->Remaining=M->HostLength;M->DiscardOut=TRUE;M->State=BotOut;
    }
  } else if (M->HostIn!=DeviceIn) {
    M->PhaseError=TRUE;
    if (M->HostIn) M->InHalt=TRUE; else M->OutHalt=TRUE; /* cases 8,10 */
  } else {
    M->Remaining=MIN(Transfer,M->HostLength);
    if (M->HostLength<Transfer) M->PhaseError=TRUE; /* cases 7,13 */
    M->State=DeviceIn?BotIn:BotOut;
    /* A short IN stage needs a zero packet only when its last packet is full. */
    M->NeedZlp=DeviceIn && M->HostLength>Transfer && Transfer%M->PacketSize==0;
  }
}

VOID BotReceive (USB_MSD *M, CONST UINT8 *P, UINTN N)
{
  if (M->State==BotCbw) { PrepareCbw(M,P,N);return; }
  if (M->State!=BotOut || N>M->Remaining || N>M->HostRemaining || N>M->PacketSize) {
    InvalidCbw(M);return;
  }
  if (!M->PhaseError && !M->DiscardOut) {
    if (M->ChunkPosition+N>MSD_BUFFER_SIZE) { InvalidCbw(M);return; }
    CopyMem(M->Data+M->ChunkPosition,P,N);M->ChunkPosition+=(UINT32)N;
  }
  M->Remaining-=(UINT32)N;
  M->HostRemaining-=(UINT32)N;
  if (N<M->PacketSize && M->HostRemaining!=0) {
    /* Short OUT: never commit this incomplete chunk. */
    M->PhaseError=TRUE;M->ChunkPosition=0;M->OutHalt=TRUE;M->State=BotCsw;return;
  }
  if (M->DiscardOut) {
    /* Discarded bytes are not processed bytes: keep dCSWDataResidue intact. */
    if (!M->Remaining) M->State=BotCsw;
    return;
  }
  if (!M->PhaseError && (M->ChunkPosition==MSD_BUFFER_SIZE || M->Remaining==0)) {
    if (!ScsiWriteChunk(M)) {
      M->ChunkPosition=0;M->DiscardOut=TRUE;
      /* No more bytes may reach Block I/O, but all remaining host bytes
       * belong to this command, including bytes beyond DeviceLength. */
      M->Remaining=M->HostRemaining;
      M->State=M->Remaining?BotOut:BotCsw;return;
    }
  }
  if (M->Remaining==0) {
    /* Case13 is drained without writing any blocks. Residue remains full. */
    if (!M->PhaseError) {
      /* Advertise no volatile cache: every successful WRITE is flushed. */
      (VOID)ScsiFlush(M);
    }
    if (!M->PhaseError && M->HostRemaining) {
      /* Case11: process the device length, then drain the host's excess. */
      M->Remaining=M->HostRemaining;
      M->DiscardOut=TRUE;M->State=BotOut;return;
    }
    M->State=BotCsw;
  }
}

BOOLEAN BotTransmit (USB_MSD *M, UINT8 *P, UINTN *N)
{
  UINT32 Bytes;
  if (M->InHalt || M->PendingTx!=BotTxNone) return FALSE;
  if (M->State==BotIn) {
    if (M->Remaining) {
      if (M->ChunkPosition==M->ChunkLength && M->Operation==ScsiRead) {
        if (!ScsiReadChunk(M)) { M->InHalt=TRUE;M->State=BotCsw;return FALSE; }
      }
      Bytes=MIN(M->Remaining,M->PacketSize);
      Bytes=MIN(Bytes,M->ChunkLength-M->ChunkPosition);
      if (!Bytes) { InvalidCbw(M);return FALSE; }
      CopyMem(P,M->Data+M->ChunkPosition,Bytes);
      /* Submission does not mean the host accepted the packet. Keep the
       * offset until MUSB reports completion, so a flushed/aborted FIFO can
       * resend these same bytes after CLEAR_FEATURE(ENDPOINT_HALT). */
      M->PendingTx=BotTxData;M->PendingTxBytes=(UINT16)Bytes;
      *N=Bytes;return TRUE;
    }
    if (M->NeedZlp) { M->PendingTx=BotTxZlp;*N=0;return TRUE; }
    M->State=BotCsw;
  }
  if (M->State!=BotCsw) return FALSE;
  PutLe32(P,0x53425355);PutLe32(P+4,M->Tag);PutLe32(P+8,M->Residue);
  P[12]=M->PhaseError?2:M->Status;*N=13;M->State=BotCswWait;
  M->PendingTx=BotTxStatus;
  return TRUE;
}

VOID BotTxComplete (USB_MSD *M)
{
  BOT_TX_KIND Kind=M->PendingTx;
  UINT16 Bytes=M->PendingTxBytes;
  M->PendingTx=BotTxNone;M->PendingTxBytes=0;
  if (Kind==BotTxData) {
    M->ChunkPosition+=Bytes;M->Remaining-=Bytes;M->Residue-=Bytes;
    if (M->Operation==ScsiRead) M->ReadBytes+=Bytes;
    return;
  }
  if (Kind==BotTxZlp) { M->NeedZlp=FALSE;return; }
  if (Kind!=BotTxStatus) return;
  if (M->State!=BotCswWait) return;
  if (M->PhaseError) {
    M->State=BotRecovery;M->RecoveryReset=FALSE;M->RecoveryClear=0;
    M->InHalt=M->OutHalt=TRUE;
  } else M->State=BotCbw;
}

VOID BotTxAbort (USB_MSD *M)
{
  if (M->PendingTx==BotTxStatus && M->State==BotCswWait) M->State=BotCsw;
  M->PendingTx=BotTxNone;M->PendingTxBytes=0;
}
