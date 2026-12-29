/* SPDX-License-Identifier: GPL-2.0-or-later
 * SCSI transparent command set over an existing UEFI physical UFS Block I/O.
 * USB LUN0 maps directly to physical UFS LUN2. Sector contents are unchanged.
 */
#include "UsbMsd.h"

VOID MsdGptInit (USB_MSD *M)
{
  unsigned long long Lba;
  unsigned int Blocks;
  UINT32 Block;
  EFI_STATUS Status;
  ZeroMem (&M->Gpt, sizeof (M->Gpt));
  if (!M->GptStorage || !M->Disk || !M->Disk->Media) return;
  Block = M->Disk->Media->BlockSize;
  if (!mtk_gpt_init (&M->Gpt, M->GptStorage, Block, M->Disk->Media->LastBlock)) return;
  while (mtk_gpt_next_read (&M->Gpt, &Lba, &Blocks)) {
    UINT32 Bytes = Blocks * Block;
    if (Bytes > MSD_BUFFER_SIZE) { mtk_gpt_supply (&M->Gpt, NULL, 0, 0); continue; }
    Status = M->Disk->ReadBlocks (M->Disk, M->MediaId, Lba, Bytes, M->Data);
    mtk_gpt_supply (&M->Gpt, M->Data, Bytes, !EFI_ERROR (Status));
  }
}

VOID ScsiSense (USB_MSD *M, UINT8 Key, UINT8 Asc, UINT8 Ascq)
{
  M->SenseKey=Key; M->Asc=Asc; M->Ascq=Ascq; M->Status=1;
}

VOID ScsiUnitAttention (USB_MSD *M, UINT8 Asc, UINT8 Ascq)
{
  /* Unit attention survives unrelated successful commands and BOT resets.
   * It is not the saved sense of a command that has already completed. */
  M->UnitAttentionPending=TRUE;
  M->UnitAttentionAsc=Asc;M->UnitAttentionAscq=Ascq;
}

STATIC VOID ObserveMediaChange (USB_MSD *M)
{
  if (M->Disk->Media->MediaPresent && M->Disk->Media->MediaId!=M->MediaId) {
    /* Adopt an unchanged geometry once. A new geometry requires a fresh
     * USB session and therefore keeps reporting the unresolved change. */
    if (M->Disk->Media->BlockSize==M->BlockSize &&
        M->Disk->Media->LastBlock==M->LastBlock) {
      M->MediaId=M->Disk->Media->MediaId;
      MsdGptInit(M);
    }
    ScsiUnitAttention(M,0x28,0);
  }
}

STATIC BOOLEAN ReportUnitAttention (USB_MSD *M)
{
  if (!M->UnitAttentionPending) return FALSE;
  M->UnitAttentionPending=FALSE;
  ScsiSense(M,6,M->UnitAttentionAsc,M->UnitAttentionAscq);
  return TRUE;
}

STATIC BOOLEAN Ready (USB_MSD *M)
{
  ObserveMediaChange(M);
  if (ReportUnitAttention(M)) return FALSE;
  if (M->Ejected || !M->Disk->Media->MediaPresent) {
    ScsiSense(M,2,0x3a,0); return FALSE;
  }
  return TRUE;
}

BOOLEAN ScsiFlush (USB_MSD *M)
{
  /* ScsiDiskDxe's Block I/O FlushBlocks is a success stub. Send a real
   * SYNCHRONIZE CACHE through the physical LUN's SCSI I/O protocol. */
  if (EFI_ERROR(MsdSynchronizeCache(M))) {
    ScsiSense(M,3,0x0c,2); return FALSE;
  }
  return TRUE;
}

STATIC VOID Reply (USB_MSD *M, UINT32 Size, UINT32 Allocation)
{
  M->Operation=ScsiReply;
  M->DeviceLength=MIN(Size,Allocation);
  M->ChunkLength=M->DeviceLength;
}

STATIC VOID BlockCommand (USB_MSD *M, CONST UINT8 *C, UINT8 N)
{
  UINT64 Blocks, Bytes;
  BOOLEAN Write=(C[0]==0x0a || C[0]==0x2a || C[0]==0xaa || C[0]==0x8a);
  if (C[0]==0x08 || C[0]==0x0a) {
    if (N!=6) goto Invalid;
    M->Lba=((UINT32)(C[1]&31)<<16)|((UINT32)C[2]<<8)|C[3];
    Blocks=C[4]?C[4]:256;
  } else if (C[0]==0x28 || C[0]==0x2a) {
    if (N!=10 || (C[1]&~0x18U)) goto Invalid;
    M->Lba=GetBe32(C+2); Blocks=GetBe16(C+7); M->Fua=(C[1]&8)!=0;
  } else if (C[0]==0xa8 || C[0]==0xaa) {
    if (N!=12 || (C[1]&~0x18U)) goto Invalid;
    M->Lba=GetBe32(C+2); Blocks=GetBe32(C+6); M->Fua=(C[1]&8)!=0;
  } else {
    if (N!=16 || (C[1]&~0x18U)) goto Invalid;
    M->Lba=GetBe64(C+2); Blocks=GetBe32(C+10); M->Fua=(C[1]&8)!=0;
  }
  if (!Ready(M)) return;
  if (Write && M->Disk->Media->ReadOnly) { ScsiSense(M,7,0x27,0); return; }
  if (Blocks==0) return;
  if (M->Lba>M->Disk->Media->LastBlock || Blocks-1>M->Disk->Media->LastBlock-M->Lba) {
    ScsiSense(M,5,0x21,0); return;
  }
  Bytes=Blocks*M->Disk->Media->BlockSize;
  if (Bytes>MAX_UINT32) goto Invalid;
  M->DeviceLength=(UINT32)Bytes;
  M->Operation=Write?ScsiWrite:ScsiRead;
  return;
Invalid:
  ScsiSense(M,5,0x24,0);
}

STATIC UINT8 CdbSize (UINT8 Op)
{
  switch (Op) {
  case 0x00: case 0x03: case 0x12: case 0x1a: case 0x1b: case 0x1e:
  case 0x08: case 0x0a: return 6;
  case 0x25: case 0x23: case 0x5a: case 0x35: case 0x28: case 0x2a: return 10;
  case 0xa0: case 0xa8: case 0xaa: return 12;
  case 0x9e: case 0x91: case 0x88: case 0x8a: return 16;
  default: return 0;
  }
}

VOID ScsiPrepare (USB_MSD *M, CONST UINT8 *C, UINT8 N, UINT8 Lun)
{
  UINT32 Size, Allocation;
  UINT8 Expected, I;
  UINT8 *D=M->Data;
  M->Operation=ScsiNone; M->DeviceLength=0; M->ChunkLength=0;
  M->ChunkPosition=0; M->Fua=FALSE;
  ZeroMem(D,256);
  if (C[0]!=0x03) M->SenseKey=M->Asc=M->Ascq=0;
  if (Lun!=0) { ScsiSense(M,5,0x25,0); return; }
  /* Windows can pad a 6-byte REQUEST SENSE CDB to 12 bytes (documented in
   * stock f_mass_storage.check_command). Accept a zero-padded longer CDB,
   * while still rejecting truncation and nonzero unsupported tail fields. */
  Expected=CdbSize(C[0]);
  if (Expected && N>=Expected) {
    for (I=Expected;I<N;I++) if (C[I]) goto Invalid;
    N=Expected;
  }
  ObserveMediaChange(M);
  /* INQUIRY and REPORT LUNS leave pending unit attention intact.
   * REQUEST SENSE may consume it directly; other commands report it once
   * as CHECK CONDITION, with the saved sense available to REQUEST SENSE. */
  if (C[0]!=0x12 && C[0]!=0xa0 && C[0]!=0x03 && ReportUnitAttention(M)) return;
  switch (C[0]) {
  case 0x00: /* TEST UNIT READY */
    if (N!=6) goto Invalid;
    (VOID)Ready(M); break;
  case 0x03: /* fixed-format REQUEST SENSE */
    if (N!=6 || C[1]!=0) goto Invalid;
    if (M->UnitAttentionPending) {
      M->SenseKey=6;M->Asc=M->UnitAttentionAsc;M->Ascq=M->UnitAttentionAscq;
      M->UnitAttentionPending=FALSE;
    }
    D[0]=0x70;D[2]=M->SenseKey;D[7]=10;D[12]=M->Asc;D[13]=M->Ascq;
    Reply(M,18,C[4]);M->SenseKey=M->Asc=M->Ascq=0;break;
  case 0x12: /* INQUIRY, including supported VPD pages */
    if (N!=6 || (C[1]&~1U)) goto Invalid;
    Allocation=GetBe16(C+3);
    if (!(C[1]&1)) {
      if (C[2]) goto Invalid;
      D[0]=0;D[1]=0x80;D[2]=6;D[3]=2;D[4]=31;
      CopyMem(D+8,"YUNLUO  ",8);CopyMem(D+16,"UFS LUN2        ",16);CopyMem(D+32,"1100",4);
      Reply(M,36,Allocation);
    } else {
      D[1]=C[2];
      if (C[2]==0) { D[3]=3;D[4]=0;D[5]=0x80;D[6]=0x83;Reply(M,7,Allocation); }
      else if (C[2]==0x80) { D[3]=12;CopyMem(D+4,"YUNLUO-UFS2",11);D[15]=' ';Reply(M,16,Allocation); }
      else if (C[2]==0x83) {
        D[3]=24;D[4]=2;D[5]=1;D[7]=20;
        CopyMem(D+8,"YUNLUO  UFS-LUN2    ",20);Reply(M,28,Allocation);
      } else goto Invalid;
    }
    break;
  case 0x25: /* READ CAPACITY(10) */
    if (N!=10 || (C[8]&~1U) || (!(C[8]&1) && GetBe32(C+2))) goto Invalid;
    if (!Ready(M)) break;
    PutBe32(D,(UINT32)MIN(M->Disk->Media->LastBlock,MAX_UINT32));
    PutBe32(D+4,M->Disk->Media->BlockSize);Reply(M,8,8);break;
  case 0x9e: /* READ CAPACITY(16) */
    if (N!=16 || C[1]!=0x10 || (C[14]&~1U)) goto Invalid;
    if (!Ready(M)) break;
    PutBe64(D,M->Disk->Media->LastBlock);PutBe32(D+8,M->Disk->Media->BlockSize);
    Reply(M,32,GetBe32(C+10));break;
  case 0x23: /* READ FORMAT CAPACITIES */
    if (N!=10) goto Invalid;
    if (!Ready(M)) break;
    D[3]=8;PutBe32(D+4,(UINT32)MIN(M->Disk->Media->LastBlock+1,MAX_UINT32));
    PutBe32(D+8,M->Disk->Media->BlockSize);D[8]=2;Reply(M,12,GetBe16(C+7));break;
  case 0x1a: case 0x5a: /* MODE SENSE: no write cache, no block descriptors */
    if (N!=(C[0]==0x1a?6:10) || (C[1]&~8U) || C[3]!=0 || (C[2]&0xc0)!=0 ||
        ((C[2]&63)!=0 && (C[2]&63)!=8 && (C[2]&63)!=63)) goto Invalid;
    Size=C[0]==0x1a?4:8;
    if ((C[2]&63)!=0) { D[Size]=8;D[Size+1]=18;Size+=20; }
    if (C[0]==0x1a) { D[0]=(UINT8)(Size-1);D[2]=M->Disk->Media->ReadOnly?0x80:0;Allocation=C[4]; }
    else { D[1]=(UINT8)(Size-2);D[3]=M->Disk->Media->ReadOnly?0x80:0;Allocation=GetBe16(C+7); }
    Reply(M,Size,Allocation);break;
  case 0xa0: /* REPORT LUNS */
    if (N!=12 || (C[2]!=0 && C[2]!=2) || GetBe32(C+6)<16) goto Invalid;
    D[3]=8;Reply(M,16,GetBe32(C+6));break;
  case 0x08: case 0x0a: case 0x28: case 0x2a:
  case 0xa8: case 0xaa: case 0x88: case 0x8a:
    BlockCommand(M,C,N);break;
  case 0x35: case 0x91: /* SYNCHRONIZE CACHE, synchronous completion */
    if (N!=(C[0]==0x35?10:16) || (C[1]&~2U)!=0) goto Invalid;
    if (Ready(M)) (VOID)ScsiFlush(M);
    break;
  case 0x1e: /* PREVENT ALLOW MEDIUM REMOVAL */
    if (N!=6 || (C[4]&~1U)) goto Invalid;
    M->Prevent=(C[4]&1)!=0;break;
  case 0x1b: /* START STOP UNIT */
    if (N!=6 || (C[1]&~1U) || (C[4]&~3U)) goto Invalid;
    if (C[4]&1) M->Ejected=FALSE;
    else if ((C[4]&2) && M->Prevent) ScsiSense(M,5,0x53,2);
    else if (ScsiFlush(M) && (C[4]&2)) M->Ejected=TRUE;
    break;
  default: ScsiSense(M,5,0x20,0);break;
  }
  return;
Invalid:
  ScsiSense(M,5,0x24,0);
}

BOOLEAN ScsiReadChunk (USB_MSD *M)
{
  UINT32 Block=M->Disk->Media->BlockSize;
  UINT32 Bytes=MIN(M->Remaining,MSD_BUFFER_SIZE);
  Bytes=(Bytes+Block-1)/Block*Block;
  if (!Ready(M)) return FALSE;
  if (EFI_ERROR(M->Disk->ReadBlocks(M->Disk,M->MediaId,M->Lba,Bytes,M->Data))) {
    ScsiSense(M,3,0x11,0);return FALSE;
  }
  mtk_gpt_patch_read(&M->Gpt,M->Data,Bytes,M->Lba);
  M->Lba+=Bytes/Block;M->ChunkLength=MIN(Bytes,M->Remaining);M->ChunkPosition=0;
  return TRUE;
}

BOOLEAN ScsiWriteChunk (USB_MSD *M)
{
  UINT32 Bytes=M->ChunkPosition;
  if (!Ready(M)) return FALSE;
  if (Bytes==0 || Bytes%M->Disk->Media->BlockSize) { ScsiSense(M,5,0x24,0);return FALSE; }
  mtk_gpt_on_write(&M->Gpt,M->Data,Bytes,M->Lba);
  if (EFI_ERROR(M->Disk->WriteBlocks(M->Disk,M->MediaId,M->Lba,Bytes,M->Data))) {
    ScsiSense(M,3,0x0c,2);return FALSE;
  }
  M->Lba+=Bytes/M->Disk->Media->BlockSize;
  M->Residue-=Bytes;M->WrittenBytes+=Bytes;M->ChunkPosition=0;
  return TRUE;
}
