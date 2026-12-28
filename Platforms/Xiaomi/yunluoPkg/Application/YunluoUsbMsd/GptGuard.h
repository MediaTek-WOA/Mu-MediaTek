/* SPDX-License-Identifier: GPL-2.0-or-later
 * LUN2 GPT write guard for YunluoUsbMsd (MT6789).
 *
 * Allows Windows / DiskGenius to create, resize, and persist partitions on
 * LUN2, while silently blocking the GPT corruptions observed on yunluo:
 *   1. Moving primary PartitionEntryLBA away from LBA 2 (e.g. to empty LBA 30/31).
 *   2. Raising FirstUsableLBA above 8 (which orphans misc at LBA 8..1031).
 *   3. Shrinking NumberOfPartitionEntries below 71 or changing entry size != 128.
 *   4. Writing a GPT header with an invalid signature, revision, or header CRC32.
 *   5. Dropping or overwriting entry 0 (misc, LBA 8..1031).
 */
#ifndef YUNLUO_GPT_GUARD_H
#define YUNLUO_GPT_GUARD_H

#include "UsbMsd.h"

STATIC UINT32 GptGuardCrc32 (
  CONST UINT8 *Data,
  UINT32      Bytes,
  UINT32      ZeroOffset,
  UINT32      ZeroBytes
  )
{
  UINT32 Crc = 0xFFFFFFFFU;
  UINT32 I, Bit;
  for (I = 0; I < Bytes; I++) {
    UINT32 Byte = (I >= ZeroOffset && I - ZeroOffset < ZeroBytes) ? 0U : Data[I];
    Crc ^= Byte;
    for (Bit = 0; Bit < 8; Bit++) {
      Crc = (Crc >> 1) ^ (0xEDB88320U & (0U - (Crc & 1U)));
    }
  }
  return ~Crc;
}

STATIC BOOLEAN GptGuardCheckHeader (
  CONST UINT8 *H,
  UINT32      BlockBytes,
  BOOLEAN     IsPrimary
  )
{
  STATIC CONST UINT8 Sig[8] = { 'E', 'F', 'I', ' ', 'P', 'A', 'R', 'T' };
  UINT32 I, HdrSize, HdrCrc, NumParts, EntrySize;
  UINT64 CurLba, FirstUsable, LastUsable, PartLba, TableBlocks;

  for (I = 0; I < 8; I++) {
    if (H[I] != Sig[I]) return FALSE;
  }
  if (GetLe32 (H + 8) != 0x00010000U) return FALSE;
  HdrSize = GetLe32 (H + 12);
  if (HdrSize < 92U || HdrSize > BlockBytes) return FALSE;
  if (GetLe32 (H + 20) != 0U) return FALSE;
  HdrCrc = GetLe32 (H + 16);
  if (GptGuardCrc32 (H, HdrSize, 16U, 4U) != HdrCrc) return FALSE;

  CurLba      = (UINT64)GetLe32 (H + 24) | ((UINT64)GetLe32 (H + 28) << 32);
  FirstUsable = (UINT64)GetLe32 (H + 40) | ((UINT64)GetLe32 (H + 44) << 32);
  LastUsable  = (UINT64)GetLe32 (H + 48) | ((UINT64)GetLe32 (H + 52) << 32);
  PartLba     = (UINT64)GetLe32 (H + 72) | ((UINT64)GetLe32 (H + 76) << 32);
  NumParts    = GetLe32 (H + 80);
  EntrySize   = GetLe32 (H + 84);

  if (EntrySize != 128U || NumParts < 71U) return FALSE;
  if (FirstUsable < 2ULL || FirstUsable > 8ULL || FirstUsable >= LastUsable) return FALSE;

  TableBlocks = ((UINT64)NumParts * EntrySize + BlockBytes - 1U) / BlockBytes;
  if (IsPrimary) {
    if (CurLba != 1ULL || PartLba != 2ULL) return FALSE;
  } else {
    if (CurLba <= LastUsable) return FALSE;
    if (PartLba <= LastUsable || PartLba + TableBlocks > CurLba) return FALSE;
  }
  return TRUE;
}

STATIC BOOLEAN GptGuardCheckEntry0Misc (
  CONST UINT8 *E
  )
{
  STATIC CONST UINT8 Name[4] = { 'm', 'i', 's', 'c' };
  UINT32 I;
  UINT64 First, Last;

  First = (UINT64)GetLe32 (E + 32) | ((UINT64)GetLe32 (E + 36) << 32);
  Last  = (UINT64)GetLe32 (E + 40) | ((UINT64)GetLe32 (E + 44) << 32);
  if (First != 8ULL || Last != 1031ULL) return FALSE;
  for (I = 0; I < 4; I++) {
    if (E[56 + 2 * I] != Name[I] || E[57 + 2 * I] != 0) return FALSE;
  }
  return (E[56 + 8] == 0 && E[56 + 9] == 0);
}

STATIC BOOLEAN MsdGptWriteAllow (
  CONST UINT8 *Data,
  UINT32      Bytes,
  UINT64      FirstLba,
  UINT32      BlockBytes,
  UINT64      LastLba
  )
{
  UINT64 Blocks, EndLba, Off;

  if (Data == NULL || Bytes == 0 || BlockBytes != 4096U) return TRUE;
  Blocks = Bytes / BlockBytes;
  if (Blocks == 0) return TRUE;
  EndLba = FirstLba + Blocks;

  /* Primary GPT header at LBA 1 */
  if (FirstLba <= 1ULL && EndLba > 1ULL) {
    Off = (1ULL - FirstLba) * BlockBytes;
    if (!GptGuardCheckHeader (Data + Off, BlockBytes, TRUE)) return FALSE;
  }
  /* Primary GPT entry 0 (misc) at start of LBA 2 */
  if (FirstLba <= 2ULL && EndLba > 2ULL) {
    Off = (2ULL - FirstLba) * BlockBytes;
    if (!GptGuardCheckEntry0Misc (Data + Off)) return FALSE;
  }
  /* Backup GPT header and entry 0 */
  if (LastLba > 10ULL) {
    UINT64 BakHdr = LastLba;
    UINT64 BakArr = LastLba - 4ULL; /* standard 128*128 / 4096 = 4 blocks */
    if (FirstLba <= BakHdr && EndLba > BakHdr) {
      Off = (BakHdr - FirstLba) * BlockBytes;
      if (!GptGuardCheckHeader (Data + Off, BlockBytes, FALSE)) return FALSE;
    }
    if (FirstLba <= BakArr && EndLba > BakArr) {
      Off = (BakArr - FirstLba) * BlockBytes;
      if (!GptGuardCheckEntry0Misc (Data + Off)) return FALSE;
    }
  }
  return TRUE;
}

#endif
