/* SPDX-License-Identifier: BSD-2-Clause
 * Generic MediaTek GPT read/write compatibility layer.
 *
 * Translates non-standard or mismatched primary/backup GPT layouts (misplaced
 * primary PartitionEntryLBA, block-padded entry array CRC32, mismatched
 * FirstUsableLBA/LastUsableLBA/DiskGUID/ArrayCRC) into a standard, consistent
 * GPT view for Windows and Linux, and normalizes GPT writes in-place.
 *
 * Device-agnostic: no hardcoded GUIDs, partition names, counts, or LBAs.
 * Already-standard GPT disks pass through with zero modification.
 */
#ifndef MTK_GPT_COMPAT_H
#define MTK_GPT_COMPAT_H

#define MTK_GPT_MAX_BLOCK_BYTES 4096u
#define MTK_GPT_MAX_ENTRIES     128u
#define MTK_GPT_ENTRY_BYTES     128u
#define MTK_GPT_TABLE_BYTES     (MTK_GPT_MAX_ENTRIES * MTK_GPT_ENTRY_BYTES)
#define MTK_GPT_STORAGE_BYTES   (2u * MTK_GPT_MAX_BLOCK_BYTES + MTK_GPT_TABLE_BYTES)

typedef struct MTK_GPT_COMPAT {
    unsigned char *header[2]; /* 0: canonical primary, 1: canonical backup */
    unsigned char *table;     /* canonical 128-entry table (16 KiB) */
    unsigned long long lastLba;
    unsigned long long srcPartLba[2];
    unsigned long long firstUsable;
    unsigned long long lastUsable;
    unsigned long long minUsedLba;
    unsigned long long maxUsedLba;
    unsigned int blockBytes;
    unsigned int stdArrayBlocks;
    unsigned int srcCount[2];
    unsigned int srcBlocks[2];
    unsigned int srcCrc[2];
    unsigned int stage;       /* 1..6 discovery, 7 done */
    unsigned int active;      /* 1 = translation active, 0 = pass-through */
    unsigned int sideValid[2];
    unsigned int sideExact[2];
    unsigned int sideStd[2];
    unsigned int chosen;      /* 0 = none, 1 = primary, 2 = backup */
    unsigned char diskGuid[16];
    unsigned char tmpHdr[2][92];
} MTK_GPT_COMPAT;

static inline unsigned int mtk_gpt_le32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static inline unsigned long long mtk_gpt_le64(const unsigned char *p)
{
    return (unsigned long long)mtk_gpt_le32(p) |
           ((unsigned long long)mtk_gpt_le32(p + 4) << 32);
}

static inline void mtk_gpt_put32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

static inline void mtk_gpt_put64(unsigned char *p, unsigned long long v)
{
    mtk_gpt_put32(p, (unsigned int)v);
    mtk_gpt_put32(p + 4, (unsigned int)(v >> 32));
}

static inline void mtk_gpt_zero(unsigned char *p, unsigned int n)
{
    while (n--) *p++ = 0;
}

static inline void mtk_gpt_copy(unsigned char *d, const unsigned char *s, unsigned int n)
{
    while (n--) *d++ = *s++;
}

static inline int mtk_gpt_eq(const unsigned char *a, const unsigned char *b, unsigned int n)
{
    while (n--) {
        if (*a++ != *b++) return 0;
    }
    return 1;
}

static inline int mtk_gpt_nonzero(const unsigned char *p, unsigned int n)
{
    while (n--) {
        if (*p++) return 1;
    }
    return 0;
}

static inline unsigned int mtk_gpt_crc32(const unsigned char *data, unsigned int bytes,
                                  unsigned int zeroOff, unsigned int zeroLen)
{
    unsigned int crc = 0xffffffffu, i, bit;
    for (i = 0; i < bytes; i++) {
        unsigned int b = (i >= zeroOff && i - zeroOff < zeroLen) ? 0u : data[i];
        crc ^= b;
        for (bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static inline void mtk_gpt_scan_bounds(MTK_GPT_COMPAT *g)
{
    unsigned int i;
    unsigned long long lo = ~0ULL, hi = 0ULL;
    for (i = 0; i < MTK_GPT_MAX_ENTRIES; i++) {
        const unsigned char *e = g->table + i * MTK_GPT_ENTRY_BYTES;
        unsigned long long f, l;
        if (!mtk_gpt_nonzero(e, 16u)) continue;
        f = mtk_gpt_le64(e + 32);
        l = mtk_gpt_le64(e + 40);
        if (f > l || l >= g->lastLba) continue;
        if (f < lo) lo = f;
        if (l > hi) hi = l;
    }
    g->minUsedLba = (lo == ~0ULL) ? 0ULL : lo;
    g->maxUsedLba = hi;
}

static inline void mtk_gpt_build_header(MTK_GPT_COMPAT *g, unsigned int side, unsigned int arrayCrc)
{
    static const unsigned char sig[8] = {'E','F','I',' ','P','A','R','T'};
    unsigned char *h = g->header[side];
    mtk_gpt_zero(h, g->blockBytes);
    mtk_gpt_copy(h, sig, 8u);
    mtk_gpt_put32(h + 8, 0x00010000u);
    mtk_gpt_put32(h + 12, 92u);
    mtk_gpt_put64(h + 24, side ? g->lastLba : 1ULL);
    mtk_gpt_put64(h + 32, side ? 1ULL : g->lastLba);
    mtk_gpt_put64(h + 40, g->firstUsable);
    mtk_gpt_put64(h + 48, g->lastUsable);
    mtk_gpt_copy(h + 56, g->diskGuid, 16u);
    mtk_gpt_put64(h + 72, side ? (g->lastLba - g->stdArrayBlocks) : 2ULL);
    mtk_gpt_put32(h + 80, MTK_GPT_MAX_ENTRIES);
    mtk_gpt_put32(h + 84, MTK_GPT_ENTRY_BYTES);
    mtk_gpt_put32(h + 88, arrayCrc);
    mtk_gpt_put32(h + 16, mtk_gpt_crc32(h, 92u, 16u, 4u));
}

static inline void mtk_gpt_rebuild_headers(MTK_GPT_COMPAT *g)
{
    unsigned int crc = mtk_gpt_crc32(g->table, MTK_GPT_TABLE_BYTES, 0u, 0u);
    mtk_gpt_build_header(g, 0u, crc);
    mtk_gpt_build_header(g, 1u, crc);
}

static inline int mtk_gpt_init(MTK_GPT_COMPAT *g, unsigned char *storage,
                        unsigned int blockBytes, unsigned long long lastLba)
{
    mtk_gpt_zero((unsigned char *)g, (unsigned int)sizeof(*g));
    if (!storage || blockBytes < 512u || blockBytes > MTK_GPT_MAX_BLOCK_BYTES ||
        (blockBytes & (blockBytes - 1u))) return 0;
    g->blockBytes = blockBytes;
    g->stdArrayBlocks = (MTK_GPT_TABLE_BYTES + blockBytes - 1u) / blockBytes;
    if (lastLba < (unsigned long long)(2u * g->stdArrayBlocks + 4u) ||
        lastLba > (~0ULL / blockBytes) - 1ULL) return 0;
    g->lastLba = lastLba;
    g->header[0] = storage;
    g->header[1] = storage + MTK_GPT_MAX_BLOCK_BYTES;
    g->table = storage + 2u * MTK_GPT_MAX_BLOCK_BYTES;
    g->stage = 1u;
    return 1;
}

static inline int mtk_gpt_parse_hdr(MTK_GPT_COMPAT *g, unsigned int side, const unsigned char *h)
{
    static const unsigned char sig[8] = {'E','F','I',' ','P','A','R','T'};
    unsigned int hSize, count, eSize;
    unsigned long long myLba, altLba, firstU, lastU;
    if (!mtk_gpt_eq(h, sig, 8u) || mtk_gpt_le32(h + 8) != 0x00010000u) return 0;
    hSize = mtk_gpt_le32(h + 12);
    if (hSize < 92u || hSize > g->blockBytes || mtk_gpt_le32(h + 20) != 0u) return 0;
    if (mtk_gpt_crc32(h, hSize, 16u, 4u) != mtk_gpt_le32(h + 16)) return 0;
    myLba = mtk_gpt_le64(h + 24);
    altLba = mtk_gpt_le64(h + 32);
    if (myLba != (side ? g->lastLba : 1ULL) || altLba != (side ? 1ULL : g->lastLba)) return 0;
    firstU = mtk_gpt_le64(h + 40);
    lastU = mtk_gpt_le64(h + 48);
    if (firstU < 2ULL || firstU > lastU || lastU >= g->lastLba) return 0;
    count = mtk_gpt_le32(h + 80);
    eSize = mtk_gpt_le32(h + 84);
    if (!count || count > MTK_GPT_MAX_ENTRIES || eSize != MTK_GPT_ENTRY_BYTES) return 0;
    mtk_gpt_copy(g->tmpHdr[side], h, 92u);
    g->srcPartLba[side] = mtk_gpt_le64(h + 72);
    g->srcCount[side] = count;
    g->srcBlocks[side] = (count * MTK_GPT_ENTRY_BYTES + g->blockBytes - 1u) / g->blockBytes;
    g->srcCrc[side] = mtk_gpt_le32(h + 88);
    return 1;
}

static inline int mtk_gpt_lba_plausible(const MTK_GPT_COMPAT *g, unsigned int side)
{
    unsigned long long lba = g->srcPartLba[side];
    if (lba < 2ULL || lba > g->lastLba || g->srcBlocks[side] > g->lastLba - lba) return 0;
    return side ? (lba >= g->lastLba - 64ULL) : (lba <= 64ULL);
}

/* Discovery stages:
 * 1: primary header (LBA 1)
 * 2: primary declared array
 * 3: primary fallback array (LBA 2)
 * 4: backup header (lastLba)
 * 5: backup declared array
 * 6: backup fallback array (lastLba - srcBlocks)
 * 7: done
 */
static inline int mtk_gpt_next_read(const MTK_GPT_COMPAT *g, unsigned long long *lba, unsigned int *blocks)
{
    unsigned int side;
    if (g->stage < 1u || g->stage > 6u) return 0;
    side = (g->stage >= 4u) ? 1u : 0u;
    if (g->stage == 1u || g->stage == 4u) {
        *lba = side ? g->lastLba : 1ULL;
        *blocks = 1u;
    } else if (g->stage == 3u) {
        *lba = 2ULL;
        *blocks = g->srcBlocks[0];
    } else if (g->stage == 6u) {
        *lba = g->lastLba - g->srcBlocks[1];
        *blocks = g->srcBlocks[1];
    } else {
        *lba = g->srcPartLba[side];
        *blocks = g->srcBlocks[side];
    }
    return 1;
}

static inline void mtk_gpt_finalize(MTK_GPT_COMPAT *g)
{
    unsigned int c = g->chosen;
    const unsigned char *h;
    unsigned long long minAllowed, maxAllowed, fu, lu;
    if (!c) { g->active = 0u; return; }
    h = g->tmpHdr[c - 1u];
    mtk_gpt_scan_bounds(g);
    minAllowed = 2ULL + g->stdArrayBlocks;
    maxAllowed = g->lastLba - 1ULL - g->stdArrayBlocks;

    /* Check if disk is already completely standard and consistent -> pass-through. */
    if (g->sideStd[0] && g->sideStd[1] &&
        mtk_gpt_eq(g->tmpHdr[0] + 40, g->tmpHdr[1] + 40, 32u) &&
        g->srcCount[0] == g->srcCount[1] && g->srcCrc[0] == g->srcCrc[1]) {
        fu = mtk_gpt_le64(g->tmpHdr[0] + 40);
        lu = mtk_gpt_le64(g->tmpHdr[0] + 48);
        if ((!g->minUsedLba || (g->minUsedLba >= fu && g->maxUsedLba <= lu)) &&
            fu >= 2ULL + g->srcBlocks[0] && lu <= g->lastLba - 1ULL - g->srcBlocks[1]) {
            g->active = 0u;
            return;
        }
    }

    fu = mtk_gpt_le64(h + 40);
    lu = mtk_gpt_le64(h + 48);
    if (g->minUsedLba && g->minUsedLba < fu) fu = g->minUsedLba;
    if (fu < minAllowed) fu = minAllowed;
    if (g->maxUsedLba && g->maxUsedLba > lu) lu = g->maxUsedLba;
    if (lu > maxAllowed) lu = maxAllowed;
    if (fu > lu) { g->active = 0u; return; }

    g->firstUsable = fu;
    g->lastUsable = lu;
    if (mtk_gpt_nonzero(h + 56, 16u)) {
        mtk_gpt_copy(g->diskGuid, h + 56, 16u);
    } else if (g->sideValid[2u - c] && mtk_gpt_nonzero(g->tmpHdr[2u - c] + 56, 16u)) {
        mtk_gpt_copy(g->diskGuid, g->tmpHdr[2u - c] + 56, 16u);
    }
    mtk_gpt_rebuild_headers(g);
    g->active = 1u;
}

static inline void mtk_gpt_supply(MTK_GPT_COMPAT *g, const unsigned char *data,
                           unsigned int bytes, int ok)
{
    unsigned int side, expected, exact = 0u, padded = 0u, hasEntries = 0u;
    unsigned int i;
    if (g->stage < 1u || g->stage > 6u) return;
    side = (g->stage >= 4u) ? 1u : 0u;

    if (g->stage == 1u || g->stage == 4u) {
        if (ok && data && bytes == g->blockBytes && mtk_gpt_parse_hdr(g, side, data)) {
            g->stage += mtk_gpt_lba_plausible(g, side) ? 1u : 2u;
            return;
        }
    } else {
        expected = g->srcBlocks[side] * g->blockBytes;
        if (ok && data && bytes == expected && bytes <= MTK_GPT_TABLE_BYTES) {
            unsigned int declaredBytes = g->srcCount[side] * MTK_GPT_ENTRY_BYTES;
            exact = (mtk_gpt_crc32(data, declaredBytes, 0u, 0u) == g->srcCrc[side]);
            padded = (!exact && bytes != declaredBytes &&
                      mtk_gpt_crc32(data, bytes, 0u, 0u) == g->srcCrc[side]);
            for (i = 0; i < g->srcCount[side]; i++) {
                if (mtk_gpt_nonzero(data + i * MTK_GPT_ENTRY_BYTES, 16u)) { hasEntries = 1u; break; }
            }
            if ((exact || padded) && hasEntries) {
                unsigned long long expectedLba = side ? (g->lastLba - g->srcBlocks[side]) : 2ULL;
                g->sideValid[side] = 1u;
                g->sideExact[side] = exact;
                if (exact && (g->stage == 2u || g->stage == 5u) &&
                    g->srcPartLba[side] == expectedLba) {
                    g->sideStd[side] = 1u;
                }
                if (!g->chosen) {
                    mtk_gpt_zero(g->table, MTK_GPT_TABLE_BYTES);
                    mtk_gpt_copy(g->table, data, declaredBytes);
                    g->chosen = side + 1u;
                }
            }
        }
        if (!g->sideValid[side] && (g->stage == 2u || g->stage == 5u)) {
            unsigned long long fb = side ? (g->lastLba - g->srcBlocks[side]) : 2ULL;
            if (g->srcPartLba[side] != fb) {
                g->stage++;
                return;
            }
        }
    }
    g->stage = side ? 7u : 4u;
    if (g->stage == 7u) mtk_gpt_finalize(g);
}

static inline void mtk_gpt_xfer(unsigned char *buf, unsigned int bytes, unsigned long long firstLba,
                         unsigned int blockBytes, unsigned long long regLba,
                         unsigned char *reg, unsigned int regBytes, int toReg)
{
    unsigned long long off = firstLba * blockBytes;
    unsigned long long start = regLba * blockBytes, delta;
    unsigned int bOff = 0u, rOff = 0u, n;
    if (off >= start) {
        delta = off - start;
        if (delta >= regBytes) return;
        rOff = (unsigned int)delta;
    } else {
        delta = start - off;
        if (delta >= bytes) return;
        bOff = (unsigned int)delta;
    }
    n = bytes - bOff;
    if (n > regBytes - rOff) n = regBytes - rOff;
    if (toReg) mtk_gpt_copy(reg + rOff, buf + bOff, n);
    else mtk_gpt_copy(buf + bOff, reg + rOff, n);
}

static inline void mtk_gpt_patch_read(const MTK_GPT_COMPAT *g, unsigned char *data,
                               unsigned int bytes, unsigned long long firstLba)
{
    if (!g || !g->active || !data || !bytes) return;
    mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes, 1ULL, g->header[0], g->blockBytes, 0);
    mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes, 2ULL, g->table, MTK_GPT_TABLE_BYTES, 0);
    mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes,
                 g->lastLba - g->stdArrayBlocks, g->table, MTK_GPT_TABLE_BYTES, 0);
    mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes, g->lastLba, g->header[1], g->blockBytes, 0);
}

/* Called before writing host data to physical storage.
 * Normalizes any non-standard GPT header fields in-place and keeps the
 * canonical view in sync with written headers/entries.
 */
static inline void mtk_gpt_on_write(MTK_GPT_COMPAT *g, unsigned char *data,
                             unsigned int bytes, unsigned long long firstLba)
{
    static const unsigned char sig[8] = {'E','F','I',' ','P','A','R','T'};
    unsigned long long endLba, blocks;
    unsigned int side, tableTouched = 0u;
    if (!g || !g->active || !data || !bytes || (bytes % g->blockBytes) != 0u) return;
    blocks = bytes / g->blockBytes;
    if (!blocks || firstLba > g->lastLba || blocks - 1ULL > g->lastLba - firstLba) return;
    endLba = firstLba + blocks;

    /* Update cached table if primary or backup entry array is written. */
    if (firstLba < 2ULL + g->stdArrayBlocks && endLba > 2ULL) {
        mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes, 2ULL, g->table, MTK_GPT_TABLE_BYTES, 1);
        tableTouched = 1u;
    }
    if (firstLba < g->lastLba && endLba > g->lastLba - g->stdArrayBlocks) {
        mtk_gpt_xfer(data, bytes, firstLba, g->blockBytes,
                     g->lastLba - g->stdArrayBlocks, g->table, MTK_GPT_TABLE_BYTES, 1);
        tableTouched = 1u;
    }
    if (tableTouched) {
        mtk_gpt_scan_bounds(g);
        if (g->minUsedLba && g->minUsedLba < g->firstUsable &&
            g->minUsedLba >= 2ULL + g->stdArrayBlocks) {
            g->firstUsable = g->minUsedLba;
        }
        if (g->maxUsedLba && g->maxUsedLba > g->lastUsable &&
            g->maxUsedLba <= g->lastLba - 1ULL - g->stdArrayBlocks) {
            g->lastUsable = g->maxUsedLba;
        }
        mtk_gpt_rebuild_headers(g);
    }

    /* Normalize and sync primary/backup GPT header writes in-place. */
    for (side = 0u; side < 2u; side++) {
        unsigned long long hdrLba = side ? g->lastLba : 1ULL;
        unsigned char *h;
        unsigned int hSize, changed = 0u;
        unsigned long long fu, lu, partLba, stdPartLba;
        if (firstLba > hdrLba || endLba <= hdrLba) continue;
        h = data + (unsigned int)(hdrLba - firstLba) * g->blockBytes;
        if (!mtk_gpt_eq(h, sig, 8u) || mtk_gpt_le32(h + 8) != 0x00010000u) continue;
        hSize = mtk_gpt_le32(h + 12);
        if (hSize < 92u || hSize > g->blockBytes) continue;
        if (mtk_gpt_crc32(h, hSize, 16u, 4u) != mtk_gpt_le32(h + 16)) continue;

        stdPartLba = side ? (g->lastLba - g->stdArrayBlocks) : 2ULL;
        partLba = mtk_gpt_le64(h + 72);
        fu = mtk_gpt_le64(h + 40);
        lu = mtk_gpt_le64(h + 48);

        if (partLba != stdPartLba) {
            mtk_gpt_put64(h + 72, stdPartLba);
            changed = 1u;
        }
        if (g->minUsedLba && fu > g->minUsedLba && g->minUsedLba >= 2ULL + g->stdArrayBlocks) {
            fu = g->minUsedLba;
            mtk_gpt_put64(h + 40, fu);
            changed = 1u;
        }
        if (g->maxUsedLba && lu < g->maxUsedLba && g->maxUsedLba <= g->lastLba - 1ULL - g->stdArrayBlocks) {
            lu = g->maxUsedLba;
            mtk_gpt_put64(h + 48, lu);
            changed = 1u;
        }
        if (changed) {
            mtk_gpt_put32(h + 16, mtk_gpt_crc32(h, hSize, 16u, 4u));
        }
        if (mtk_gpt_nonzero(h + 56, 16u)) {
            mtk_gpt_copy(g->diskGuid, h + 56, 16u);
        }
        g->firstUsable = fu;
        g->lastUsable = lu;
        mtk_gpt_copy(g->header[side], h, g->blockBytes);
        mtk_gpt_build_header(g, 1u - side, mtk_gpt_le32(h + 88));
    }
}

#endif /* MTK_GPT_COMPAT_H */
