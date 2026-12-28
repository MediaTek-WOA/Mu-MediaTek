/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Rothko N12 CSOT: GT9916 Berlin D, SPI6/pad 1. Register and protocol
 * reference: ws-6.18 goodix_berlin_{spi,core}.c and spi-mt65xx.c.
 * No OS headers, allocation, DMA, interrupts, firmware uploads or global state.
 * The caller serializes all transactions and supplies ordered MMIO.
 */
#ifndef ROTHKO_GT9916_CORE_H
#define ROTHKO_GT9916_CORE_H

typedef struct {
    void *ctx;
    unsigned (*read32)(void *, unsigned, unsigned);
    void (*write32)(void *, unsigned, unsigned, unsigned);
    void (*delay_us)(void *, unsigned);
} rt_bus;
typedef struct { unsigned id, x, y; } rt_point;
typedef struct { unsigned count; rt_point points[10]; } rt_frame;
typedef struct {
    rt_bus bus;
    unsigned cmd, touch, config, pid, last_ack, ready, io_errors;
} rt_device;

enum { RT_TIMEOUT = -1, RT_ID = -2, RT_INFO = -3, RT_ACK = -4,
       RT_FRAME = -5, RT_RESET = -6, RT_OFFLINE = -7 };

typedef unsigned char rt_u8;
static inline unsigned rt_le16(const rt_u8 *p) { return p[0] | ((unsigned)p[1] << 8); }
static inline unsigned rt_le32(const rt_u8 *p) { return rt_le16(p) | (rt_le16(p+2) << 16); }
static inline int rt_checksum(const rt_u8 *p, unsigned n) {
    unsigned i, sum = 0;
    if (n < 2) return 0;
    for (i = 0; i < n-2; i++) sum += p[i];
    return (sum & 65535u) == rt_le16(p+n-2);
}
static inline void rt_wr(rt_device *d, unsigned reg, unsigned value) {
    d->bus.write32(d->bus.ctx, 0, reg, value);
}
static inline unsigned rt_rd(rt_device *d, unsigned reg) {
    return d->bus.read32(d->bus.ctx, 0, reg);
}
static inline void rt_wait(rt_device *d, unsigned us) { d->bus.delay_us(d->bus.ctx, us); }

/* IPM mode 0, tick delay 2, MSB-first, non-idle, manual chip select.
 * Reissue ACT for each FIFO load without pulsing CS between fragments. */
#define RT_SPI_MODE ((2u << 22) | (1u << 19) | (3u << 12))
#define RT_CS_SW (1u << 18)
#define RT_CS_ASSERT (1u << 7)
static inline void rt_end(rt_device *d) {
    rt_wr(d, 0x18, RT_SPI_MODE | RT_CS_SW);
    rt_wr(d, 0x18, RT_SPI_MODE | RT_CS_SW | 4u);
    rt_wr(d, 0x18, RT_SPI_MODE);
}
static inline int rt_transfer(rt_device *d, unsigned addr, rt_u8 *data, unsigned n, int read) {
    unsigned pos = 0, prefix = read ? 8u : 5u, total = prefix+n;
    unsigned command = RT_SPI_MODE | RT_CS_SW | RT_CS_ASSERT;
    unsigned i, j, k, part, word, action = 1, wait;
    rt_u8 header[8];
    if (!n || n > 1024) return RT_INFO;
    header[0] = read ? 0xf1 : 0xf0;
    for (i = 0; i < 4; i++) header[1+i] = (rt_u8)(addr >> (24-8*i));
    header[5] = header[6] = header[7] = 0xff;
    rt_wr(d, 0x24, 1);          /* pad */
    rt_wr(d, 0x40, 0);          /* single lane full duplex */
    rt_wr(d, 0x00, 0x001f001f); /* CS hold/setup */
    rt_wr(d, 0x28, 0x00090009); /* SCK = parent / 20, below 15 MHz */
    rt_wr(d, 0x68, 0);
    rt_wr(d, 0x18, RT_SPI_MODE | RT_CS_SW);
    (void)rt_rd(d, 0x1c);
    rt_wr(d, 0x18, command);
    while (pos < total) {
        part = total-pos > 32 ? 32 : total-pos;
        rt_wr(d, 4, ((part-1) << 16) | 31u);
        for (i = 0; i < part; i += 4) {
            word = 0;
            for (j = 0; j < 4 && i+j < part; j++) {
                k = pos+i+j;
                word |= (unsigned)(k < prefix ? header[k] : read ? 0 : data[k-prefix]) << (8*j);
            }
            rt_wr(d, 0x10, word);
        }
        rt_wr(d, 0x18, command | action);
        for (wait = 0; wait < 1000; wait++) {
            if (rt_rd(d, 0x20) != 0) break;
            rt_wait(d, 1);
        }
        if (wait == 1000) {
            rt_end(d);
            d->io_errors++;
            return RT_TIMEOUT;
        }
        action = (rt_rd(d, 0x1c) & 2) ? 2u : 1u;
        for (i = 0; i < part; i += 4) {
            word = rt_rd(d, 0x14);
            for (j = 0; read && j < 4 && i+j < part; j++) {
                k = pos+i+j;
                if (k >= prefix) data[k-prefix] = (rt_u8)(word >> (8*j));
            }
        }
        pos += part;
    }
    rt_end(d);
    return 0;
}

static inline int rt_parse_info(rt_device *d, const rt_u8 *info, unsigned n) {
    unsigned off = 32, i, cmd, touch;
    if (n < 83 || n > 1024 || rt_le16(info) != n || !rt_checksum(info,n)) return RT_INFO;
    /* Five counted arrays of little endian u16 precede the packed misc block. */
    for (i = 0; i < 5; i++) {
        if (off >= n-2) return RT_INFO;
        off += 1u + 2u*info[off];
    }
    if (off+48 > n-2) return RT_INFO;
    cmd = rt_le32(info+off);
    touch = rt_le32(info+off+44);
    if (cmd < 0x10000 || cmd > 0xffff0 || touch < 0x10000 || touch > 0xfffa6 ||
        (cmd < touch+90 && touch < cmd+16)) return RT_INFO;
    d->config = rt_le32(info+6);
    d->cmd = cmd;
    d->touch = touch;
    return 0;
}

static inline int rt_command(rt_device *d, rt_u8 op, rt_u8 arg, rt_u8 second, unsigned len) {
    rt_u8 request[16] = {0}, reply[16];
    unsigned attempt, poll, sum;
    if (len != 5 && len != 6) return RT_ACK;
    request[2] = (rt_u8)len; request[3] = op; request[4] = arg;
    if (len == 6) request[5] = second;
    sum = len + op + arg + request[5];
    request[len] = (rt_u8)sum; request[len+1] = (rt_u8)(sum >> 8);
    for (attempt = 0; attempt < 6; attempt++) {
        if (rt_transfer(d,d->cmd,request,16,0)) return RT_TIMEOUT;
        for (poll = 0; poll < 6; poll++) {
            if (rt_transfer(d,d->cmd,reply,16,1)) return RT_TIMEOUT;
            d->last_ack = reply[1];
            if (reply[1] == 0x80) { rt_wait(d,4000); return 0; }
            rt_wait(d,reply[1] == 3 ? 10000 : 1000);
            if (reply[1] != 0 && reply[1] != 2) break;
        }
    }
    return RT_ACK;
}

static inline int rt_init(rt_device *d) {
    rt_u8 v[28], info[1024];
    unsigned n;
    int rc;
    d->ready = 0;
    rt_end(d);
    if (rt_transfer(d,0x10014,v,sizeof(v),1)) return RT_TIMEOUT;
    d->pid = rt_le32(v+10);
    if (!rt_checksum(v,sizeof(v)) || !d->pid || d->pid == 0xffffffffu) return RT_ID;
    if (rt_transfer(d,0x10070,info,2,1)) return RT_TIMEOUT;
    n = rt_le16(info);
    if (n < 83 || n > sizeof(info)) return RT_INFO;
    if (rt_transfer(d,0x10070,info,n,1)) return RT_TIMEOUT;
    rc = rt_parse_info(d,info,n);
    if (rc) return rc;
    /* The stock N12 firmware defaults to HTC raw frames, not contacts. */
    rc = rt_command(d,0x90,0,0,5);
    if (!rc) rc = rt_command(d,0x91,0x81,0,5);
    if (rc) return rc;
    if (d->config == 0x6653f916u) (void)rt_command(d,0x17,0x9b,0x1b,6);
    d->ready = 1;
    return 0;
}

static inline int rt_decode(const rt_u8 *p, unsigned len, rt_frame *f) {
    unsigned count, i, id, mask = 0, x, y;
    f->count = 0;
    if (len < 8 || !rt_checksum(p,8)) return RT_FRAME;
    if ((p[0] & 0x40) && p[2] == 3) return RT_RESET;
    if (!(p[0] & 0x80)) return 0;
    count = p[2] & 15;
    if (count > 10 || (count && (len < 10+8*count || !rt_checksum(p+8,8*count+2)))) return RT_FRAME;
    for (i = 0; i < count; i++) {
        const rt_u8 *contact = p + 8 + i*8;
        id = contact[0] >> 4;
        if (id >= 10 || (mask & (1u << id))) return RT_FRAME;
        mask |= 1u << id;
        /* Direct coordinates are pixels. Linux multiplies both axes and
         * their advertised range by 100; neither OS here needs that scale. */
        x = rt_le16(contact+2); y = rt_le16(contact+4);
        f->points[i].id = id;
        f->points[i].x = x < 1220 ? x : 1219;
        f->points[i].y = y < 2712 ? y : 2711;
    }
    f->count = count;
    return 1;
}

static inline int rt_poll(rt_device *d, rt_frame *f) {
    rt_u8 event[90], zero = 0;
    unsigned retry, count, bytes;
    int rc = RT_FRAME;
    if (!d->ready) return RT_OFFLINE;
    for (retry = 0; retry < 2; retry++) {
        if (rt_transfer(d,d->touch,event,26,1)) return RT_TIMEOUT;
        if (!event[0]) return 0;
        if (!rt_checksum(event,8)) continue;
        count = event[2] & 15;
        bytes = 26;
        if ((event[0] & 0x80) && count > 2 && count <= 10) {
            bytes = 10 + 8*count;
            if (rt_transfer(d,d->touch+26,event+26,bytes-26,1)) return RT_TIMEOUT;
        }
        rc = rt_decode(event,bytes,f);
        if (rc != RT_FRAME) break;
    }
    if (rt_transfer(d,d->touch,&zero,1,0)) return RT_TIMEOUT;
    return rc;
}
#endif
