/*
 * Synaptics S3907 TouchComm (TCM) SPI2 WDM HID Multi-Touch Miniport (syna3907.sys)
 * Matches ACPI\SYNA3907 on MediaTek MT6895 platforms.
 *
 * Hardware resources from DSDT TCH0:
 *   BAR 0: SPI2       @ 0x11012000 (mediatek,mt6983-spi / IPM)
 *   BAR 1: PIO        @ 0x10005000 (IRQ = GPIO135 active-low, RST = GPIO3)
 *   BAR 2: PERICFG_AO @ 0x11036000 (SPI2 clock gate = +0x3C bit 19)
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include "win_wdm.h"

/* ---- HIDClass ABI definitions (verified against WDK hidport.h) ---- */

#define HID_REVISION 1

typedef struct _HID_MINIDRIVER_REGISTRATION {
    ULONG           Revision;
    PDRIVER_OBJECT  DriverObject;
    PUNICODE_STRING RegistryPath;
    ULONG           DeviceExtensionSize;
    BOOLEAN         DevicesArePolled;
    UCHAR           Reserved[3];
} HID_MINIDRIVER_REGISTRATION, *PHID_MINIDRIVER_REGISTRATION;

typedef struct _HID_DEVICE_EXTENSION {
    PDEVICE_OBJECT  PhysicalDeviceObject;
    PDEVICE_OBJECT  NextDeviceObject;
    PVOID           MiniDeviceExtension;
} HID_DEVICE_EXTENSION, *PHID_DEVICE_EXTENSION;

typedef struct _HID_DEVICE_ATTRIBUTES {
    ULONG   Size;
    USHORT  VendorID;
    USHORT  ProductID;
    USHORT  VersionNumber;
    USHORT  Reserved[11];
} HID_DEVICE_ATTRIBUTES, *PHID_DEVICE_ATTRIBUTES;

#pragma pack(push, 1)
typedef struct _HID_DESCRIPTOR {
    UCHAR   bLength;
    UCHAR   bDescriptorType;
    USHORT  bcdHID;
    UCHAR   bCountry;
    UCHAR   bNumDescriptors;
    struct {
        UCHAR   bReportType;
        USHORT  wReportLength;
    } DescriptorList[1];
} HID_DESCRIPTOR, *PHID_DESCRIPTOR;

typedef struct _HID_XFER_PACKET {
    PUCHAR  reportBuffer;
    ULONG   reportBufferLen;
    UCHAR   reportId;
} HID_XFER_PACKET, *PHID_XFER_PACKET;
#pragma pack(pop)

#define HID_HID_DESCRIPTOR_TYPE         0x21
#define HID_REPORT_DESCRIPTOR_TYPE      0x22

#define IOCTL_HID_GET_DEVICE_DESCRIPTOR 0x000B0003u
#define IOCTL_HID_GET_REPORT_DESCRIPTOR 0x000B0007u
#define IOCTL_HID_READ_REPORT           0x000B000Bu
#define IOCTL_HID_WRITE_REPORT          0x000B000Fu
#define IOCTL_HID_GET_STRING            0x000B0013u
#define IOCTL_HID_ACTIVATE_DEVICE       0x000B001Fu
#define IOCTL_HID_DEACTIVATE_DEVICE     0x000B0023u
#define IOCTL_HID_GET_DEVICE_ATTRIBUTES 0x000B0027u
#define IOCTL_HID_GET_FEATURE           0x000B0192u
#define IOCTL_HID_SET_FEATURE           0x000B0191u

DECLSPEC_IMPORT NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION Registration);

/* ---- MT6895 SPI2 (mt6983-spi / IPM) & PIO Registers ---- */

#define SPI_CFG0_REG            0x0000
#define SPI_CFG1_REG            0x0004
#define SPI_TX_DATA_REG         0x0010
#define SPI_RX_DATA_REG         0x0014
#define SPI_CMD_REG             0x0018
#define SPI_STATUS0_REG         0x001C
#define SPI_PAD_SEL_REG         0x0024
#define SPI_CFG2_REG            0x0028
#define SPI_CFG3_IPM_REG        0x0040

#define SPI_CMD_ACT             (1u << 0)
#define SPI_CMD_RESUME          (1u << 1)
#define SPI_CMD_RST             (1u << 2)
#define SPI_CMD_PAUSE_EN        (1u << 4)
#define SPI_CMD_SAMPLE_SEL      (1u << 6)
#define SPI_CMD_CPHA            (1u << 8)
#define SPI_CMD_CPOL            (1u << 9)
#define SPI_CMD_TXMSBF          (1u << 12)
#define SPI_CMD_RXMSBF          (1u << 13)
#define SPI_CMD_IPM_NONIDLE     (1u << 19)
#define SPI_CMD_IPM_TICKDLY(n)  (((n) & 0x7u) << 22)

#define SPI_MAX_FIFO            32u

#define PIO_DIR_SET(p)          (0x0004u + ((p) / 32u) * 0x10u)
#define PIO_DIR_CLR(p)          (0x0008u + ((p) / 32u) * 0x10u)
#define PIO_DOUT_SET(p)         (0x0104u + ((p) / 32u) * 0x10u)
#define PIO_DOUT_CLR(p)         (0x0108u + ((p) / 32u) * 0x10u)
#define PIO_DIN(p)              (0x0200u + ((p) / 32u) * 0x10u)
#define PIO_MODE(p)             (0x0300u + ((p) / 8u)  * 0x10u)
#define PIO_MODE_SHIFT(p)       (((p) % 8u) * 4u)

#define SYNA_IRQ_GPIO           135u
#define SYNA_RST_GPIO           3u

#define PERICFG_AO_SPI_GATE     0x003Cu
#define PERICFG_SPI2_BIT        (1u << 19)

/* ---- Synaptics TouchComm (TCM) Protocol ---- */

#define TCM_MARKER              0xA5u
#define TCM_PADDING             0x5Au
#define TCM_STATUS_OK           0x01u
#define TCM_STATUS_CONTINUED    0x03u
#define TCM_REPORT_IDENTIFY     0x10u
#define TCM_REPORT_TOUCH        0x11u
#define TCM_CMD_IDENTIFY        0x02u
#define TCM_CMD_SET_TOUCH_CFG   0x26u

/* Touch report entity codes (from synaptics_tcm_touch.c) */
#define TOUCH_END                   0
#define TOUCH_FOREACH_ACTIVE_OBJECT 1
#define TOUCH_FOREACH_END           3
#define TOUCH_OBJECT_N_INDEX        6
#define TOUCH_OBJECT_N_CLASS        7
#define TOUCH_OBJECT_N_X_POS        8
#define TOUCH_OBJECT_N_Y_POS        9

/* ---- Windows Multi-Touch HID Report Descriptor (5 contacts, 1080x2400) ---- */

#define MAX_CONTACTS            5
#define REPORT_ID_TOUCH         1
#define REPORT_ID_MAX_CONTACTS  2

#define FINGER_COLLECTION \
    0x09, 0x22,       /* Usage (Finger) */ \
    0xA1, 0x02,       /* Collection (Logical) */ \
    0x09, 0x42,       /*   Usage (Tip Switch) */ \
    0x15, 0x00,       /*   Logical Minimum (0) */ \
    0x25, 0x01,       /*   Logical Maximum (1) */ \
    0x75, 0x01,       /*   Report Size (1) */ \
    0x95, 0x01,       /*   Report Count (1) */ \
    0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
    0x75, 0x07,       /*   Report Size (7) - padding */ \
    0x95, 0x01,       /*   Report Count (1) */ \
    0x81, 0x03,       /*   Input (Const, Var, Abs) */ \
    0x75, 0x08,       /*   Report Size (8) */ \
    0x09, 0x51,       /*   Usage (Contact Identifier) */ \
    0x25, 0x7F,       /*   Logical Maximum (127) */ \
    0x95, 0x01,       /*   Report Count (1) */ \
    0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
    0x05, 0x01,       /*   Usage Page (Generic Desktop) */ \
    0x26, 0x37, 0x04, /*   Logical Maximum (1079) */ \
    0x75, 0x10,       /*   Report Size (16) */ \
    0x09, 0x30,       /*   Usage (X) */ \
    0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
    0x26, 0x5F, 0x09, /*   Logical Maximum (2399) */ \
    0x09, 0x31,       /*   Usage (Y) */ \
    0x81, 0x02,       /*   Input (Data, Var, Abs) */ \
    0x05, 0x0D,       /*   Usage Page (Digitizer) */ \
    0xC0              /* End Collection */

static const UCHAR g_HidReportDescriptor[] = {
    0x05, 0x0D,       /* Usage Page (Digitizer) */
    0x09, 0x04,       /* Usage (Touch Screen) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, REPORT_ID_TOUCH, /* Report ID (1) */
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    0x05, 0x0D,       /* Usage Page (Digitizer) */
    0x09, 0x54,       /* Usage (Contact Count) */
    0x15, 0x00,       /* Logical Minimum (0) */
    0x25, MAX_CONTACTS, /* Logical Maximum (5) */
    0x75, 0x08,       /* Report Size (8) */
    0x95, 0x01,       /* Report Count (1) */
    0x81, 0x02,       /* Input (Data, Var, Abs) */
    0x85, REPORT_ID_MAX_CONTACTS, /* Report ID (2) */
    0x09, 0x55,       /* Usage (Contact Count Maximum) */
    0x25, MAX_CONTACTS,
    0xB1, 0x02,       /* Feature (Data, Var, Abs) */
    0xC0              /* End Collection */
};

#pragma pack(push, 1)
typedef struct _TOUCH_CONTACT_HID {
    UCHAR  TipSwitch;
    UCHAR  ContactId;
    USHORT X;
    USHORT Y;
} TOUCH_CONTACT_HID;

typedef struct _TOUCH_INPUT_REPORT {
    UCHAR             ReportId;
    TOUCH_CONTACT_HID Contacts[MAX_CONTACTS];
    UCHAR             ContactCount;
} TOUCH_INPUT_REPORT; /* 1 + 5*6 + 1 = 32 bytes */
#pragma pack(pop)

typedef struct _SYNA_DEV_EXT {
    volatile void  *SpiBase;
    volatile void  *PioBase;
    volatile void  *PeriBase;
    SIZE_T          SpiLen;
    SIZE_T          PioLen;
    SIZE_T          PeriLen;
    KSPIN_LOCK      Lock;
    PIRP            PendingReadIrp;
    KEVENT          StopEvent;
    PVOID           WorkerThread;
    BOOLEAN         Started;
    BOOLEAN         PrevTouched;
    uint32_t        SpiCmdFlags;
    TOUCH_INPUT_REPORT LastReport;
    BOOLEAN         HasBufferedReport;
} SYNA_DEV_EXT;

static void zero_mem(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = 0;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
}

static void sleep_ms(ULONG ms) {
    LARGE_INTEGER interval;
    interval.QuadPart = -(LONGLONG)ms * 10000LL;
    KeDelayExecutionThread(KernelMode, FALSE, &interval);
}

/* ---- MT6895 SPI2 Polled FIFO Transfer ---- */

static void MtkGpioSetMode(volatile void *pio, uint32_t pin, uint32_t mode)
{
    uint32_t reg = PIO_MODE(pin);
    uint32_t shift = PIO_MODE_SHIFT(pin);
    uint32_t val = mmio_read32(pio, reg);
    val = (val & ~(0xFu << shift)) | ((mode & 0xFu) << shift);
    mmio_write32(pio, reg, val);
}

static void MtkSpiInit(SYNA_DEV_EXT *ext)
{
    volatile void *base = ext->SpiBase;

    /* Configure SPI2 pinmux (GPIO109..112 -> FUNC 1 = SPI2_A_MI/CSB/MO/CLK),
     * GPIO3 (RST) -> FUNC 0, GPIO135 (IRQ) -> FUNC 0 input. */
    if (ext->PioBase) {
        MtkGpioSetMode(ext->PioBase, 109, 1);
        MtkGpioSetMode(ext->PioBase, 110, 1);
        MtkGpioSetMode(ext->PioBase, 111, 1);
        MtkGpioSetMode(ext->PioBase, 112, 1);
        MtkGpioSetMode(ext->PioBase, SYNA_RST_GPIO, 0);
        MtkGpioSetMode(ext->PioBase, SYNA_IRQ_GPIO, 0);
        mmio_write32(ext->PioBase, PIO_DIR_CLR(SYNA_IRQ_GPIO), 1u << (SYNA_IRQ_GPIO % 32u));
    }

    /* Ungate SPI2 clock in PERICFG_AO (0 = enabled) */
    if (ext->PeriBase) {
        uint32_t gate = mmio_read32(ext->PeriBase, PERICFG_AO_SPI_GATE);
        mmio_write32(ext->PeriBase, PERICFG_AO_SPI_GATE, gate & ~PERICFG_SPI2_BIT);
    }

    /* Reset SPI controller */
    mmio_write32(base, SPI_CMD_REG, SPI_CMD_RST);
    KeStallExecutionProcessor(10);
    mmio_write32(base, SPI_CMD_REG, 0);

    mmio_write32(base, SPI_PAD_SEL_REG, 0);
    mmio_write32(base, SPI_CFG3_IPM_REG, 0);

    /* ~4.3 MHz from 26 MHz BCLK: div=6 -> sck_high=2, sck_low=2 */
    mmio_write32(base, SPI_CFG2_REG, (2u << 16) | 2u);
    /* enhance_timing: CS_SETUP=4 ([31:16]), CS_HOLD=4 ([15:0]) */
    mmio_write32(base, SPI_CFG0_REG, (4u << 16) | 4u);
}

static BOOLEAN MtkSpiXfer(SYNA_DEV_EXT *ext, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    volatile void *base = ext->SpiBase;
    if (len == 0) return TRUE;

    uint32_t offset = 0;
    BOOLEAN first = TRUE;

    while (offset < len) {
        uint32_t chunk = len - offset;
        if (chunk > SPI_MAX_FIFO) chunk = SPI_MAX_FIFO;
        BOOLEAN last = (offset + chunk >= len);

        /* Configure packet length (1 loop of `chunk` bytes) */
        uint32_t cfg1 = ((chunk - 1u) << 16) | (0u << 8) | 2u;
        mmio_write32(base, SPI_CFG1_REG, cfg1);

        /* Load TX FIFO (32-bit words, fill 0xFF if tx==NULL) */
        uint32_t words = (chunk + 3u) / 4u;
        for (uint32_t w = 0; w < words; w++) {
            uint32_t val = 0xFFFFFFFFu;
            if (tx) {
                val = 0;
                for (uint32_t b = 0; b < 4; b++) {
                    uint32_t idx = offset + w * 4 + b;
                    if (idx < offset + chunk) {
                        val |= ((uint32_t)tx[idx]) << (b * 8);
                    }
                }
            }
            mmio_write32(base, SPI_TX_DATA_REG, val);
        }

        /* Start or resume transfer; keep CS asserted via PAUSE_EN until last chunk */
        uint32_t cmd = SPI_CMD_TXMSBF | SPI_CMD_RXMSBF | ext->SpiCmdFlags;
        if (!last) {
            cmd |= SPI_CMD_PAUSE_EN;
        }
        cmd |= first ? SPI_CMD_ACT : SPI_CMD_RESUME;
        mmio_write32(base, SPI_CMD_REG, cmd);

        /* Poll STATUS0 (bit 0 = FINISH, bit 1 = PAUSE) */
        uint32_t timeout = 5000;
        uint32_t st = 0;
        while (timeout--) {
            st = mmio_read32(base, SPI_STATUS0_REG);
            if (st & 0x3u) break;
            KeStallExecutionProcessor(2);
        }
        if ((st & 0x3u) == 0) {
            mmio_write32(base, SPI_CMD_REG, SPI_CMD_RST);
            mmio_write32(base, SPI_CMD_REG, 0);
            return FALSE;
        }

        /* Drain RX FIFO */
        for (uint32_t w = 0; w < words; w++) {
            uint32_t val = mmio_read32(base, SPI_RX_DATA_REG);
            if (rx) {
                for (uint32_t b = 0; b < 4; b++) {
                    uint32_t idx = offset + w * 4 + b;
                    if (idx < offset + chunk) {
                        rx[idx] = (uint8_t)(val >> (b * 8));
                    }
                }
            }
        }

        offset += chunk;
        first = FALSE;
    }

    return TRUE;
}

/* ---- Synaptics TCM Helpers ---- */

static BOOLEAN SynaIrqAsserted(SYNA_DEV_EXT *ext)
{
    uint32_t din = mmio_read32(ext->PioBase, PIO_DIN(SYNA_IRQ_GPIO));
    return ((din & (1u << (SYNA_IRQ_GPIO % 32u))) == 0); /* active-low */
}

static void SynaHwReset(SYNA_DEV_EXT *ext)
{
    if (!ext->PioBase) return;
    /* Set GPIO3 as output, pulse low 15ms, then high + wait 200ms */
    mmio_write32(ext->PioBase, PIO_DIR_SET(SYNA_RST_GPIO), 1u << (SYNA_RST_GPIO % 32u));
    mmio_write32(ext->PioBase, PIO_DOUT_CLR(SYNA_RST_GPIO), 1u << (SYNA_RST_GPIO % 32u));
    sleep_ms(15);
    mmio_write32(ext->PioBase, PIO_DOUT_SET(SYNA_RST_GPIO), 1u << (SYNA_RST_GPIO % 32u));
    sleep_ms(200);
}

static void MtkSpiCsReset(SYNA_DEV_EXT *ext)
{
    mmio_write32(ext->SpiBase, SPI_CMD_REG, SPI_CMD_RST | ext->SpiCmdFlags);
    KeStallExecutionProcessor(5);
    mmio_write32(ext->SpiBase, SPI_CMD_REG, ext->SpiCmdFlags);
}

static BOOLEAN SynaSendCmd(SYNA_DEV_EXT *ext, uint8_t cmd, const uint8_t *payload, uint16_t len)
{
    uint8_t buf[64];
    if (len + 3 > sizeof(buf)) return FALSE;
    buf[0] = cmd;
    buf[1] = (uint8_t)(len & 0xFFu);
    buf[2] = (uint8_t)(len >> 8);
    if (len > 0 && payload) {
        copy_mem(&buf[3], payload, len);
    }
    BOOLEAN ok = MtkSpiXfer(ext, buf, NULL, (uint32_t)len + 3u);
    MtkSpiCsReset(ext);
    KeStallExecutionProcessor(100);
    return ok;
}

static BOOLEAN SynaReadMessage(SYNA_DEV_EXT *ext, uint8_t *code_out, uint8_t *payload, uint16_t max_len, uint16_t *len_out)
{
    uint8_t hdr[4] = {0, 0, 0, 0};
    BOOLEAN xfer_ok = MtkSpiXfer(ext, NULL, hdr, 4);
    MtkSpiCsReset(ext);

    static uint32_t hdr_logged = 0;
    if (hdr_logged < 5) {
        hdr_logged++;
        char b[96], *p = b;
        p = mtk_append_str(p, "syna: spi_ok="); p = mtk_append_hex(p, xfer_ok ? 1 : 0, 1);
        p = mtk_append_str(p, " irq="); p = mtk_append_hex(p, SynaIrqAsserted(ext) ? 1 : 0, 1);
        p = mtk_append_str(p, " hdr=");
        p = mtk_append_hex(p, hdr[0], 2); p = mtk_append_hex(p, hdr[1], 2);
        p = mtk_append_hex(p, hdr[2], 2); p = mtk_append_hex(p, hdr[3], 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    if (!xfer_ok || hdr[0] != TCM_MARKER) return FALSE;

    uint8_t code = hdr[1];
    uint16_t plen = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);
    *code_out = code;
    *len_out  = plen;

    if (code == 0x00u || code == 0xFFu || plen == 0xFFFFu) return FALSE;
    if (plen == 0) return TRUE;
    if (plen > max_len) plen = max_len;

    /* Continued read: [0xA5][0x03][payload...][0x5A] */
    uint8_t tmp[260];
    uint16_t xlen = (uint16_t)(plen + 3u);
    if (xlen > sizeof(tmp)) xlen = sizeof(tmp);
    KeStallExecutionProcessor(50);
    if (!MtkSpiXfer(ext, NULL, tmp, xlen)) return FALSE;
    MtkSpiCsReset(ext);
    if (tmp[0] == TCM_MARKER && tmp[1] == TCM_STATUS_CONTINUED) {
        copy_mem(payload, &tmp[2], plen);
        return TRUE;
    }
    return FALSE;
}

static void SynaConfigureTouchReport(SYNA_DEV_EXT *ext)
{
    /* Verified on yuechu MT6895 SPI2: SPI_CMD_CPHA (0x100) locks cleanly onto 0xA5 marker! */
    ext->SpiCmdFlags = SPI_CMD_CPHA;

    uint8_t code = 0, resp[64];
    uint16_t rlen = 0;
    uint8_t mode = 0;

    /* Wait up to 500ms for S3907 boot IDENTIFY IRQ after hardware reset */
    for (int w = 0; w < 100 && !SynaIrqAsserted(ext); w++) {
        sleep_ms(5);
    }

    /* Read boot IDENTIFY report (struct syna_tcm_identification: [0]=ver, [1]=mode, [2..17]=part_number) */
    for (int i = 0; i < 4 && SynaIrqAsserted(ext); i++) {
        zero_mem(resp, sizeof(resp));
        if (SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen)) {
            if (code == TCM_REPORT_IDENTIFY && rlen >= 2) {
                mode = resp[1];
            }
            char b[96], *p = b;
            p = mtk_append_str(p, "syna: boot c=0x"); p = mtk_append_hex(p, code, 2);
            p = mtk_append_str(p, " m=0x"); p = mtk_append_hex(p, mode, 2);
            p = mtk_append_str(p, " l=0x"); p = mtk_append_hex(p, rlen, 2);
            p = mtk_append_str(p, " p=");
            for (int k = 2; k < 7 && k < rlen; k++) p = mtk_append_hex(p, resp[k], 2);
            p = mtk_append_str(p, "\r\n");
            mtk_klog(b);
        }
        sleep_ms(5);
    }

    /* If not in Application mode (0x01), send CMD_RUN_APPLICATION_FIRMWARE (0x14) */
    if (mode != 0x01u) {
        SynaSendCmd(ext, 0x14u, NULL, 0);
        for (int w = 0; w < 60 && !SynaIrqAsserted(ext); w++) sleep_ms(5);
        zero_mem(resp, sizeof(resp));
        if (SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen)) {
            char b[64], *p = b;
            p = mtk_append_str(p, "syna: runapp c=0x"); p = mtk_append_hex(p, code, 2);
            p = mtk_append_str(p, " l=0x"); p = mtk_append_hex(p, rlen, 2);
            p = mtk_append_str(p, "\r\n");
            mtk_klog(b);
        }
        sleep_ms(20);
        for (int w = 0; w < 60 && !SynaIrqAsserted(ext); w++) sleep_ms(5);
        if (SynaIrqAsserted(ext)) {
            SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen);
        }
    }

    /* Lock to verified Mode 3 (CPOL | CPHA = 0x300) which woke S3907 IRQ cleanly */
    ext->SpiCmdFlags = SPI_CMD_CPOL | SPI_CMD_CPHA;
    MtkSpiCsReset(ext);
    sleep_ms(10);

    /* Drain any leftover boot/pending reports */
    for (int i = 0; i < 4 && SynaIrqAsserted(ext); i++) {
        SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen);
        sleep_ms(5);
    }

    /* Send CMD_IDENTIFY (0x02) cleanly in Mode 3 and log exact header */
    SynaSendCmd(ext, TCM_CMD_IDENTIFY, NULL, 0);
    {
        uint8_t ir = 0;
        for (int w = 0; w < 20; w++) {
            sleep_ms(5);
            if (SynaIrqAsserted(ext)) { ir = 1; break; }
        }
        uint8_t hdr[4] = {0, 0, 0, 0};
        MtkSpiXfer(ext, NULL, hdr, 4);
        MtkSpiCsReset(ext);
        char b[96], *p = b;
        p = mtk_append_str(p, "syna: id3 irq="); p = mtk_append_hex(p, ir, 1);
        p = mtk_append_str(p, " hdr=");
        p = mtk_append_hex(p, hdr[0], 2); p = mtk_append_hex(p, hdr[1], 2);
        p = mtk_append_hex(p, hdr[2], 2); p = mtk_append_hex(p, hdr[3], 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
        if (hdr[0] == TCM_MARKER && hdr[1] == TCM_STATUS_OK) {
            uint16_t plen = (uint16_t)hdr[2] | ((uint16_t)hdr[3] << 8);
            if (plen > 0 && plen < 256) {
                uint8_t tmp[260];
                KeStallExecutionProcessor(50);
                MtkSpiXfer(ext, NULL, tmp, (uint32_t)plen + 3u);
                MtkSpiCsReset(ext);
            }
        }
    }

    /* Enable REPORT_TOUCH (0x11) via CMD_ENABLE_REPORT (0x05) */
    uint8_t en_rep = TCM_REPORT_TOUCH;
    SynaSendCmd(ext, 0x05u, &en_rep, 1);
    BOOLEAN en_ok = FALSE;
    for (int w = 0; w < 20; w++) {
        sleep_ms(10);
        zero_mem(resp, sizeof(resp));
        if (SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen)) {
            en_ok = TRUE;
            break;
        }
    }
    {
        char b[64], *p = b;
        p = mtk_append_str(p, "syna: en_touch ok="); p = mtk_append_hex(p, en_ok ? 1 : 0, 1);
        p = mtk_append_str(p, " c=0x"); p = mtk_append_hex(p, code, 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    /* Send CMD_GET_TOUCH_REPORT_CONFIG (0x25) to see default layout */
    SynaSendCmd(ext, 0x25u, NULL, 0);
    BOOLEAN g_ok = FALSE;
    for (int w = 0; w < 20; w++) {
        sleep_ms(10);
        zero_mem(resp, sizeof(resp));
        if (SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen)) {
            g_ok = TRUE;
            break;
        }
    }
    {
        char b[96], *p = b;
        p = mtk_append_str(p, "syna: getcfg ok="); p = mtk_append_hex(p, g_ok ? 1 : 0, 1);
        p = mtk_append_str(p, " c=0x"); p = mtk_append_hex(p, code, 2);
        p = mtk_append_str(p, " l=0x"); p = mtk_append_hex(p, rlen, 2);
        p = mtk_append_str(p, " d=");
        for (int k = 0; k < 8 && k < rlen; k++) p = mtk_append_hex(p, resp[k], 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    /* Send compact CMD_SET_TOUCH_REPORT_CONFIG (11 bytes) */
    const uint8_t cfg[] = {
        TOUCH_FOREACH_ACTIVE_OBJECT,
        TOUCH_OBJECT_N_INDEX, 8,
        TOUCH_OBJECT_N_CLASS, 8,
        TOUCH_OBJECT_N_X_POS, 16,
        TOUCH_OBJECT_N_Y_POS, 16,
        TOUCH_FOREACH_END,
        TOUCH_END
    };
    SynaSendCmd(ext, TCM_CMD_SET_TOUCH_CFG, cfg, (uint16_t)sizeof(cfg));
    BOOLEAN cfg_ok = FALSE;
    for (int w = 0; w < 20; w++) {
        sleep_ms(10);
        zero_mem(resp, sizeof(resp));
        if (SynaReadMessage(ext, &code, resp, sizeof(resp), &rlen)) {
            cfg_ok = TRUE;
            break;
        }
    }
    {
        char b[64], *p = b;
        p = mtk_append_str(p, "syna: cfg ok="); p = mtk_append_hex(p, cfg_ok ? 1 : 0, 1);
        p = mtk_append_str(p, " c=0x"); p = mtk_append_hex(p, code, 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }
}

/* ---- Complete Pending HID Read Report ---- */

static void SynaDeliverReport(SYNA_DEV_EXT *ext, const TOUCH_INPUT_REPORT *rep)
{
    KIRQL irql;
    PIRP irp = NULL;

    KeAcquireSpinLock(&ext->Lock, &irql);
    if (ext->PendingReadIrp != NULL) {
        irp = ext->PendingReadIrp;
        ext->PendingReadIrp = NULL;
    } else {
        ext->LastReport = *rep;
        ext->HasBufferedReport = TRUE;
    }
    KeReleaseSpinLock(&ext->Lock, irql);

    if (irp) {
        PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
        ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
        if (outLen >= sizeof(TOUCH_INPUT_REPORT) && irp->UserBuffer) {
            copy_mem(irp->UserBuffer, rep, sizeof(TOUCH_INPUT_REPORT));
            irp->IoStatus.Status = STATUS_SUCCESS;
            irp->IoStatus.Information = sizeof(TOUCH_INPUT_REPORT);
        } else {
            irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            irp->IoStatus.Information = 0;
        }
        IoCompleteRequest(irp, IO_NO_INCREMENT);
    }
}

static VOID SynaWorkerThread(PVOID Context)
{
    SYNA_DEV_EXT *ext = (SYNA_DEV_EXT *)Context;
    uint8_t payload[256];

    MtkSpiInit(ext);
    SynaHwReset(ext);
    SynaConfigureTouchReport(ext);

    LARGE_INTEGER pollWait;
    pollWait.QuadPart = -40000LL; /* 4 ms */

    while (KeWaitForSingleObject(&ext->StopEvent, Executive, KernelMode, FALSE, &pollWait) == 0x102 /* STATUS_TIMEOUT */) {
        if (!SynaIrqAsserted(ext)) {
            continue;
        }

        uint8_t code = 0;
        uint16_t plen = 0;
        if (!SynaReadMessage(ext, &code, payload, sizeof(payload), &plen)) {
            continue;
        }
        if (code != TCM_REPORT_TOUCH) {
            continue;
        }

        TOUCH_INPUT_REPORT rep;
        zero_mem(&rep, sizeof(rep));
        rep.ReportId = REPORT_ID_TOUCH;

        uint32_t count = plen / 6u;
        if (count > MAX_CONTACTS) count = MAX_CONTACTS;

        UCHAR active = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint8_t id  = payload[i * 6 + 0];
            uint8_t cls = payload[i * 6 + 1];
            uint16_t x  = (uint16_t)payload[i * 6 + 2] | ((uint16_t)payload[i * 6 + 3] << 8);
            uint16_t y  = (uint16_t)payload[i * 6 + 4] | ((uint16_t)payload[i * 6 + 5] << 8);

            if (cls == 0) continue; /* lifted / no object */
            if (x > 1079) x = 1079;
            if (y > 2399) y = 2399;

            rep.Contacts[active].TipSwitch = 1;
            rep.Contacts[active].ContactId = id;
            rep.Contacts[active].X = x;
            rep.Contacts[active].Y = y;
            active++;
        }

        rep.ContactCount = active;
        if (active > 0 || ext->PrevTouched) {
            ext->PrevTouched = (active > 0);
            SynaDeliverReport(ext, &rep);
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ---- WDM / HIDClass Dispatch Routines ---- */

static SYNA_DEV_EXT *GetExt(PDEVICE_OBJECT DevObj) {
    PHID_DEVICE_EXTENSION hde = (PHID_DEVICE_EXTENSION)DevObj->DeviceExtension;
    return (SYNA_DEV_EXT *)hde->MiniDeviceExtension;
}

static PDEVICE_OBJECT GetLowerDev(PDEVICE_OBJECT DevObj) {
    PHID_DEVICE_EXTENSION hde = (PHID_DEVICE_EXTENSION)DevObj->DeviceExtension;
    return hde->NextDeviceObject;
}

static NTSTATUS SyncCompletion(PDEVICE_OBJECT DevObj, PIRP Irp, PVOID Ctx) {
    KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return (NTSTATUS)0xC0000016L; /* STATUS_MORE_PROCESSING_REQUIRED */
}

static NTSTATUS ForwardSync(PDEVICE_OBJECT DevObj, PIRP Irp) {
    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, SyncCompletion, &ev, TRUE, TRUE, TRUE);
    NTSTATUS st = IoCallDriver(GetLowerDev(DevObj), Irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = Irp->IoStatus.Status;
    }
    return st;
}

static NTSTATUS SynaAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT FunctionalDeviceObject)
{
    SYNA_DEV_EXT *ext = GetExt(FunctionalDeviceObject);
    zero_mem(ext, sizeof(*ext));
    KeInitializeSpinLock(&ext->Lock);
    KeInitializeEvent(&ext->StopEvent, NotificationEvent, FALSE);
    FunctionalDeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS SynaStartDevice(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    SYNA_DEV_EXT *ext = GetExt(DevObj);
    NTSTATUS st = ForwardSync(DevObj, Irp);
    if (!NT_SUCCESS(st)) {
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    }

    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PCM_RESOURCE_LIST res = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    int memIdx = 0;

    if (res && res->Count > 0) {
        PCM_PARTIAL_RESOURCE_LIST list = &res->List[0].PartialResourceList;
        for (ULONG i = 0; i < list->Count; i++) {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &list->PartialDescriptors[i];
            if (d->Type == CmResourceTypeMemory) {
                PVOID va = MmMapIoSpace(d->u.Memory.Start, d->u.Memory.Length, MmNonCached);
                if (memIdx == 0) { ext->SpiBase  = va; ext->SpiLen  = d->u.Memory.Length; }
                else if (memIdx == 1) { ext->PioBase  = va; ext->PioLen  = d->u.Memory.Length; }
                else if (memIdx == 2) { ext->PeriBase = va; ext->PeriLen = d->u.Memory.Length; }
                memIdx++;
            }
        }
    }

    if (!ext->SpiBase || !ext->PioBase) {
        DbgPrint("syna3907: missing MMIO resources (memIdx=%d)\n", memIdx);
        Irp->IoStatus.Status = STATUS_INSUFFICIENT_RESOURCES;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    PVOID th = NULL;
    st = PsCreateSystemThread(&th, 0x001F03FFu, NULL, NULL, NULL, SynaWorkerThread, ext);
    if (NT_SUCCESS(st)) {
        ObReferenceObjectByHandle(th, 0x001F03FFu, NULL, KernelMode, &ext->WorkerThread, NULL);
        ZwClose(th);
        ext->Started = TRUE;
    }

    Irp->IoStatus.Status = st;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static void SynaStopResources(SYNA_DEV_EXT *ext)
{
    if (ext->Started) {
        KeSetEvent(&ext->StopEvent, IO_NO_INCREMENT, FALSE);
        if (ext->WorkerThread) {
            KeWaitForSingleObject(ext->WorkerThread, Executive, KernelMode, FALSE, NULL);
            ObfDereferenceObject(ext->WorkerThread);
            ext->WorkerThread = NULL;
        }
        ext->Started = FALSE;
    }
    if (ext->SpiBase)  { MmUnmapIoSpace((PVOID)ext->SpiBase,  ext->SpiLen);  ext->SpiBase  = NULL; }
    if (ext->PioBase)  { MmUnmapIoSpace((PVOID)ext->PioBase,  ext->PioLen);  ext->PioBase  = NULL; }
    if (ext->PeriBase) { MmUnmapIoSpace((PVOID)ext->PeriBase, ext->PeriLen); ext->PeriBase = NULL; }
}

static NTSTATUS SynaPnp(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    SYNA_DEV_EXT *ext = GetExt(DevObj);

    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        return SynaStartDevice(DevObj, Irp);
    case IRP_MN_REMOVE_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_STOP_DEVICE:
        SynaStopResources(ext);
        break;
    default:
        break;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(GetLowerDev(DevObj), Irp);
}

static NTSTATUS SynaPower(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(GetLowerDev(DevObj), Irp);
}

static NTSTATUS SynaInternalIoctl(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    SYNA_DEV_EXT *ext = GetExt(DevObj);
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG_PTR info = 0;

    switch (code) {
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR:
        if (outLen < sizeof(HID_DESCRIPTOR)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            PHID_DESCRIPTOR desc = (PHID_DESCRIPTOR)Irp->UserBuffer;
            desc->bLength = sizeof(HID_DESCRIPTOR);
            desc->bDescriptorType = HID_HID_DESCRIPTOR_TYPE;
            desc->bcdHID = 0x0100;
            desc->bCountry = 0;
            desc->bNumDescriptors = 1;
            desc->DescriptorList[0].bReportType = HID_REPORT_DESCRIPTOR_TYPE;
            desc->DescriptorList[0].wReportLength = (USHORT)sizeof(g_HidReportDescriptor);
            info = sizeof(HID_DESCRIPTOR);
        }
        break;

    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        if (outLen < sizeof(g_HidReportDescriptor)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            copy_mem(Irp->UserBuffer, g_HidReportDescriptor, sizeof(g_HidReportDescriptor));
            info = sizeof(g_HidReportDescriptor);
        }
        break;

    case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
        if (outLen < sizeof(HID_DEVICE_ATTRIBUTES)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            PHID_DEVICE_ATTRIBUTES attr = (PHID_DEVICE_ATTRIBUTES)Irp->UserBuffer;
            zero_mem(attr, sizeof(*attr));
            attr->Size = sizeof(HID_DEVICE_ATTRIBUTES);
            attr->VendorID = 0x06CB;
            attr->ProductID = 0x3907;
            attr->VersionNumber = 0x0100;
            info = sizeof(HID_DEVICE_ATTRIBUTES);
        }
        break;

    case IOCTL_HID_GET_FEATURE: {
        PHID_XFER_PACKET pkt = (PHID_XFER_PACKET)Irp->UserBuffer;
        if (pkt && pkt->reportId == REPORT_ID_MAX_CONTACTS && pkt->reportBuffer && pkt->reportBufferLen >= 2) {
            pkt->reportBuffer[0] = REPORT_ID_MAX_CONTACTS;
            pkt->reportBuffer[1] = MAX_CONTACTS;
            info = 2;
        } else {
            st = STATUS_INVALID_DEVICE_REQUEST;
        }
        break;
    }

    case IOCTL_HID_READ_REPORT: {
        KIRQL irql;
        BOOLEAN immediate = FALSE;
        TOUCH_INPUT_REPORT rep;

        KeAcquireSpinLock(&ext->Lock, &irql);
        if (ext->HasBufferedReport) {
            rep = ext->LastReport;
            ext->HasBufferedReport = FALSE;
            immediate = TRUE;
        } else {
            IoMarkIrpPending(Irp);
            ext->PendingReadIrp = Irp;
        }
        KeReleaseSpinLock(&ext->Lock, irql);

        if (!immediate) {
            return STATUS_PENDING;
        }
        if (outLen >= sizeof(TOUCH_INPUT_REPORT) && Irp->UserBuffer) {
            copy_mem(Irp->UserBuffer, &rep, sizeof(TOUCH_INPUT_REPORT));
            info = sizeof(TOUCH_INPUT_REPORT);
        } else {
            st = STATUS_BUFFER_TOO_SMALL;
        }
        break;
    }

    case IOCTL_HID_ACTIVATE_DEVICE:
    case IOCTL_HID_DEACTIVATE_DEVICE:
        st = STATUS_SUCCESS;
        break;

    default:
        st = STATUS_NOT_SUPPORTED;
        break;
    }

    Irp->IoStatus.Status = st;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS SynaPassThrough(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(GetLowerDev(DevObj), Irp);
}

static VOID SynaUnload(PDRIVER_OBJECT DriverObject) { (void)DriverObject; }

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    HID_MINIDRIVER_REGISTRATION reg;
    zero_mem(&reg, sizeof(reg));

    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = SynaInternalIoctl;
    DriverObject->MajorFunction[IRP_MJ_PNP]                     = SynaPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER]                   = SynaPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL]          = SynaPassThrough;
    DriverObject->DriverExtension->AddDevice                    = SynaAddDevice;
    DriverObject->DriverUnload                                  = SynaUnload;

    reg.Revision            = HID_REVISION;
    reg.DriverObject        = DriverObject;
    reg.RegistryPath        = RegistryPath;
    reg.DeviceExtensionSize = sizeof(SYNA_DEV_EXT);
    reg.DevicesArePolled    = FALSE;

    NTSTATUS st = HidRegisterMinidriver(&reg);
    DbgPrint("syna3907: DriverEntry HidRegisterMinidriver -> 0x%x\n", st);
    return st;
}

__declspec(dllexport) const void * const g_MtkRelocAnchor = (const void *)&DriverEntry;
