/*
 * MediaTek MT6895 Battery & Smart 10W Charge / OTG Auto-Switch Miniport (mtkbat.sys)
 * Matches ACPI\MTKB6375:
 *   BAR 0: I2C7 @ 0x11D04000 -> TI BQ28Z610 Fuel Gauge @ 0x55
 *   BAR 1: I2C5 @ 0x11280000 -> MT6375 TCPC @ 0x4E & Buck Charger @ 0x34
 *
 * Features:
 *   - Real-time SOC, voltage, current, temperature, cycle count from BQ28Z610
 *   - Live Windows taskbar updates via BatteryClassStatusNotify()
 *   - Safe 10W (5V / 2A) MT6375 hardware CC/CV charging when external VBUS is present
 *     (including simultaneous charging + Host mode on PD-passthrough USB-C hubs)
 *   - Automatic OTG 5V Boost enable when an unpowered sink (Rd) is attached,
 *     and auto-disable when unplugged to save battery.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include "win_wdm.h"

/* ---- Battery Class ABI definitions (verified against WDK batclass.h) ---- */

#define BATTERY_CLASS_MAJOR_VERSION 0x0001
#define BATTERY_CLASS_MINOR_VERSION 0x0000

#define BATTERY_TAG_INVALID         0
#define BATTERY_UNKNOWN_CAPACITY    0xFFFFFFFFu
#define BATTERY_UNKNOWN_VOLTAGE     0xFFFFFFFFu
#define BATTERY_UNKNOWN_RATE        0x80000000L
#define BATTERY_UNKNOWN_TIME        0xFFFFFFFFu

#define BATTERY_SYSTEM_BATTERY      0x80000000u
#define BATTERY_POWER_ON_LINE       0x00000001u
#define BATTERY_DISCHARGING         0x00000002u
#define BATTERY_CHARGING            0x00000004u
#define BATTERY_CRITICAL            0x00000008u

typedef enum _BATTERY_QUERY_INFORMATION_LEVEL {
    BatteryInformation = 0,
    BatteryGranularityInformation = 1,
    BatteryTemperature = 2,
    BatteryEstimatedTime = 3,
    BatteryDeviceName = 4,
    BatteryManufactureDate = 5,
    BatteryManufactureName = 6,
    BatteryUniqueID = 7,
    BatterySerialNumber = 8
} BATTERY_QUERY_INFORMATION_LEVEL;

typedef enum _BATTERY_SET_INFORMATION_LEVEL {
    BatteryCriticalBias = 0,
    BatteryCharge = 1,
    BatteryDischarge = 2
} BATTERY_SET_INFORMATION_LEVEL;

typedef struct _BATTERY_INFORMATION {
    ULONG Capabilities;
    UCHAR Technology;
    UCHAR Reserved[3];
    UCHAR Chemistry[4];
    ULONG DesignedCapacity;
    ULONG FullChargedCapacity;
    ULONG DefaultAlert1;
    ULONG DefaultAlert2;
    ULONG CriticalBias;
    ULONG CycleCount;
} BATTERY_INFORMATION, *PBATTERY_INFORMATION;

typedef struct _BATTERY_STATUS {
    ULONG PowerState;
    ULONG Capacity;
    ULONG Voltage;
    LONG  Rate;
} BATTERY_STATUS, *PBATTERY_STATUS;

typedef struct _BATTERY_NOTIFY {
    ULONG PowerState;
    ULONG LowCapacity;
    ULONG HighCapacity;
} BATTERY_NOTIFY, *PBATTERY_NOTIFY;

typedef NTSTATUS (*BCLASS_QUERY_TAG)(PVOID, PULONG);
typedef NTSTATUS (*BCLASS_QUERY_INFORMATION)(PVOID, ULONG, BATTERY_QUERY_INFORMATION_LEVEL, LONG, PVOID, ULONG, PULONG);
typedef NTSTATUS (*BCLASS_SET_INFORMATION)(PVOID, ULONG, BATTERY_SET_INFORMATION_LEVEL, PVOID);
typedef NTSTATUS (*BCLASS_QUERY_STATUS)(PVOID, ULONG, PBATTERY_STATUS);
typedef NTSTATUS (*BCLASS_SET_STATUS_NOTIFY)(PVOID, ULONG, PBATTERY_NOTIFY);
typedef NTSTATUS (*BCLASS_DISABLE_STATUS_NOTIFY)(PVOID);

typedef struct _BATTERY_MINIPORT_INFO {
    USHORT                       MajorVersion;
    USHORT                       MinorVersion;
    PVOID                        Context;
    BCLASS_QUERY_TAG             QueryTag;
    BCLASS_QUERY_INFORMATION     QueryInformation;
    BCLASS_SET_INFORMATION       SetInformation;
    BCLASS_QUERY_STATUS          QueryStatus;
    BCLASS_SET_STATUS_NOTIFY     SetStatusNotify;
    BCLASS_DISABLE_STATUS_NOTIFY DisableStatusNotify;
    PDEVICE_OBJECT               Pdo;
    PUNICODE_STRING              DeviceName;
} BATTERY_MINIPORT_INFO, *PBATTERY_MINIPORT_INFO;

DECLSPEC_IMPORT NTSTATUS BatteryClassInitializeDevice(PBATTERY_MINIPORT_INFO MiniportInfo, PVOID *ClassData);
DECLSPEC_IMPORT NTSTATUS BatteryClassUnload(PVOID ClassData);
DECLSPEC_IMPORT NTSTATUS BatteryClassIoctl(PVOID ClassData, PIRP Irp);
DECLSPEC_IMPORT NTSTATUS BatteryClassStatusNotify(PVOID ClassData);

/* ---- MTK I2C Register Offsets (mt_i2c_regs_v2 + slave_addr_ver=1 for MT6895) ---- */

#define I2C_DATA_PORT           0x00
#define I2C_INTR_STAT           0x0C
#define I2C_CONTROL             0x10
#define I2C_TRANSFER_LEN        0x14
#define I2C_TRANSAC_LEN         0x18
#define I2C_DELAY_LEN           0x1C
#define I2C_START               0x24
#define I2C_FIFO_ADDR_CLR       0x38
#define I2C_TRANSFER_LEN_AUX    0x44
#define I2C_SLAVE_ADDR1         0x94

#define I2C_STAT_TRANSAC_COMP   (1u << 0)
#define I2C_STAT_ACKERR         (1u << 1)
#define I2C_STAT_HS_NACKERR     (1u << 2)
#define I2C_STAT_ARB_LOST       (1u << 3)
#define I2C_STAT_ERR_MASK       (I2C_STAT_ACKERR | I2C_STAT_HS_NACKERR | I2C_STAT_ARB_LOST)
#define I2C_CTRL_RS             (1u << 1)
#define I2C_CTRL_CLK_EXT_EN     (1u << 3)
#define I2C_CTRL_DIR_CHANGE     (1u << 4)
#define I2C_CTRL_ACKERR_DET     (1u << 5)
#define I2C_START_TRANSAC       (1u << 0)

/* TI BQ28Z610 fuel gauge @ 7-bit address 0x55 on I2C7 */
#define BQ28Z610_ADDR           0x55u
#define BQ_REG_TEMP             0x06u /* 0.1 K (u16) */
#define BQ_REG_VOLTAGE          0x08u /* mV (u16) */
#define BQ_REG_CURRENT          0x0Cu /* mA (i16) */
#define BQ_REG_REM_CAP          0x10u /* mAh (u16) */
#define BQ_REG_FULL_CAP         0x12u /* mAh (u16) */
#define BQ_REG_CYCLE_CNT        0x2Au /* cycles (u16) */
#define BQ_REG_SOC              0x2Cu /* % (u16) */
#define BQ_REG_DESIGN_CAP       0x3Cu /* mAh (u16) */

/* MT6375 TCPC (0x4E) & PMU Charger (0x34) on I2C5 */
#define MT6375_TCPC_ADDR        0x4Eu
#define MT6375_PMU_ADDR         0x34u
#define TCPC_ROLE_CONTROL       0x1Au
#define TCPC_CC_STATUS          0x1Du
#define TCPC_POWER_STATUS       0x1Eu
#define TCPC_PWR_VBUS_PRESENT   (1u << 2)

#define MT6375_REG_CHG_TOP1     0x20u
#define MT6375_REG_CHG_AICR     0x22u
#define MT6375_REG_CHG_ICHG     0x26u
#define MT6375_REG_OTG_V        0x31u
#define MT6375_REG_OTG_C        0x32u
#define MT6375_MSK_CHG_EN       0x01u
#define MT6375_MSK_BUCK_EN      0x02u
#define MT6375_MSK_OTG_EN       0x04u
#define MT6375_MSK_HZ           0x08u

#define NOMINAL_MV              3870u

typedef struct _MTKBAT_DEV_EXT {
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT LowerDev;
    PVOID          ClassData;
    volatile void *I2c7Base;
    SIZE_T         I2c7Len;
    volatile void *I2c5Base;
    SIZE_T         I2c5Len;
    ULONG          BatteryTag;
    KEVENT         StopEvent;
    PVOID          WorkerThread;
    BOOLEAN        Started;
    BOOLEAN        OtgBoostOn;
} MTKBAT_DEV_EXT;

static void zero_mem(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = 0;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
}

static BOOLEAN MtkI2cWriteByte(volatile void *base, uint8_t slave, uint8_t reg, uint8_t val)
{
    if (!base) return FALSE;
    mmio_write32(base, I2C_INTR_STAT, I2C_STAT_TRANSAC_COMP | I2C_STAT_ERR_MASK);
    mmio_write16(base, I2C_FIFO_ADDR_CLR, 0x0001);
    mmio_write16(base, I2C_SLAVE_ADDR1, (uint16_t)((uint32_t)slave << 1));
    mmio_write16(base, I2C_DELAY_LEN, 0x0002);

    mmio_write8(base, I2C_DATA_PORT, reg);
    mmio_write8(base, I2C_DATA_PORT, val);
    mmio_write16(base, I2C_TRANSFER_LEN, 2);
    mmio_write16(base, I2C_TRANSAC_LEN, 1);
    mmio_write16(base, I2C_CONTROL, I2C_CTRL_ACKERR_DET | I2C_CTRL_CLK_EXT_EN);
    mmio_write16(base, I2C_START, I2C_START_TRANSAC);

    for (uint32_t t = 0; t < 2000; t++) {
        uint32_t st = mmio_read32(base, I2C_INTR_STAT);
        if (st & I2C_STAT_TRANSAC_COMP) {
            mmio_write32(base, I2C_INTR_STAT, st);
            return ((st & I2C_STAT_ERR_MASK) == 0);
        }
        if (st & I2C_STAT_ERR_MASK) {
            mmio_write32(base, I2C_INTR_STAT, st);
            return FALSE;
        }
        KeStallExecutionProcessor(10);
    }
    return FALSE;
}

static BOOLEAN MtkI2cReadBytes(volatile void *base, uint8_t slave, uint8_t reg, uint8_t *buf, uint16_t len)
{
    if (!base || len == 0) return FALSE;
    mmio_write32(base, I2C_INTR_STAT, I2C_STAT_TRANSAC_COMP | I2C_STAT_ERR_MASK);
    mmio_write16(base, I2C_FIFO_ADDR_CLR, 0x0001);
    mmio_write16(base, I2C_SLAVE_ADDR1, (uint16_t)((uint32_t)slave << 1));
    mmio_write16(base, I2C_DELAY_LEN, 0x0002);

    mmio_write8(base, I2C_DATA_PORT, reg);
    mmio_write16(base, I2C_TRANSFER_LEN, 1);
    mmio_write16(base, I2C_TRANSFER_LEN_AUX, len);
    mmio_write16(base, I2C_TRANSAC_LEN, 2);
    mmio_write16(base, I2C_CONTROL, I2C_CTRL_DIR_CHANGE | I2C_CTRL_RS | I2C_CTRL_ACKERR_DET | I2C_CTRL_CLK_EXT_EN);
    mmio_write16(base, I2C_START, I2C_START_TRANSAC);

    for (uint32_t t = 0; t < 2000; t++) {
        uint32_t st = mmio_read32(base, I2C_INTR_STAT);
        if (st & I2C_STAT_TRANSAC_COMP) {
            mmio_write32(base, I2C_INTR_STAT, st);
            if (st & I2C_STAT_ERR_MASK) return FALSE;
            for (uint16_t i = 0; i < len; i++) {
                buf[i] = mmio_read8(base, I2C_DATA_PORT);
            }
            return TRUE;
        }
        if (st & I2C_STAT_ERR_MASK) {
            mmio_write32(base, I2C_INTR_STAT, st);
            return FALSE;
        }
        KeStallExecutionProcessor(10);
    }
    return FALSE;
}

static BOOLEAN MtkI2cReadWord(volatile void *base, uint8_t slave, uint8_t reg, uint16_t *out)
{
    uint8_t b[2];
    if (!MtkI2cReadBytes(base, slave, reg, b, 2)) return FALSE;
    *out = (uint16_t)b[0] | ((uint16_t)b[1] << 8);
    return TRUE;
}

static BOOLEAN MtkI2cRmwByte(volatile void *base, uint8_t slave, uint8_t reg, uint8_t mask, uint8_t val)
{
    uint8_t cur = 0;
    if (!MtkI2cReadBytes(base, slave, reg, &cur, 1)) return FALSE;
    cur = (uint8_t)((cur & ~mask) | (val & mask));
    return MtkI2cWriteByte(base, slave, reg, cur);
}

static ULONG MahToMwh(ULONG mah) {
    return (ULONG)(((uint64_t)mah * NOMINAL_MV) / 1000u);
}

/* ---- Smart 10W Charge / OTG Auto-Switch on MT6375 ---- */

static void Mtk6375UpdatePortRole(MTKBAT_DEV_EXT *ext)
{
    if (!ext->I2c5Base) return;

    uint8_t pwr = 0, cc = 0, top1 = 0;
    if (!MtkI2cReadBytes(ext->I2c5Base, MT6375_TCPC_ADDR, TCPC_POWER_STATUS, &pwr, 1)) return;
    if (!MtkI2cReadBytes(ext->I2c5Base, MT6375_TCPC_ADDR, TCPC_CC_STATUS, &cc, 1)) return;
    if (!MtkI2cReadBytes(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_TOP1, &top1, 1)) return;

    static BOOLEAN logged_once = FALSE;
    if (!logged_once) {
        logged_once = TRUE;
        char b[96], *p = b;
        p = mtk_append_str(p, "bat: MT6375 pwr=0x"); p = mtk_append_hex(p, pwr, 2);
        p = mtk_append_str(p, " cc=0x"); p = mtk_append_hex(p, cc, 2);
        p = mtk_append_str(p, " top1=0x"); p = mtk_append_hex(p, top1, 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    BOOLEAN otg_now = ((top1 & MT6375_MSK_OTG_EN) != 0);
    BOOLEAN vbus_present = ((pwr & TCPC_PWR_VBUS_PRESENT) != 0);
    uint8_t cc1 = cc & 0x03u;
    uint8_t cc2 = (cc >> 2) & 0x03u;
    BOOLEAN sink_attached = (cc1 == 2u) || (cc2 == 2u); /* Rd detected on CC1 or CC2 */

    static BOOLEAN role_init_done = FALSE;
    if (!vbus_present && !otg_now && !role_init_done) {
        /* Set TCPC to present Rp on both CC lines ONCE and let it settle */
        role_init_done = TRUE;
        MtkI2cWriteByte(ext->I2c5Base, MT6375_TCPC_ADDR, TCPC_ROLE_CONTROL, 0x05u);
        LARGE_INTEGER d; d.QuadPart = -500000LL; /* 50 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &d);
        MtkI2cReadBytes(ext->I2c5Base, MT6375_TCPC_ADDR, TCPC_CC_STATUS, &cc, 1);
        cc1 = cc & 0x03u;
        cc2 = (cc >> 2) & 0x03u;
        sink_attached = (cc1 == 2u) || (cc2 == 2u);
    }

    static uint32_t log_cnt = 0;
    if (log_cnt < 2) {
        log_cnt++;
        char b[96], *p = b;
        p = mtk_append_str(p, "bat: AFTER Rp pwr=0x"); p = mtk_append_hex(p, pwr, 2);
        p = mtk_append_str(p, " cc=0x"); p = mtk_append_hex(p, cc, 2);
        p = mtk_append_str(p, " top1=0x"); p = mtk_append_hex(p, top1, 2);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    if (vbus_present && !otg_now) {
        /* External charger or powered Type-C hub detected -> safe 10W (5V / 2A) Buck charging */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_AICR, 0x7Fu, 78u); /* 2000mA */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_ICHG, 0x3Fu, 40u); /* 2000mA */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_TOP1,
                      MT6375_MSK_CHG_EN | MT6375_MSK_BUCK_EN | MT6375_MSK_OTG_EN | MT6375_MSK_HZ,
                      MT6375_MSK_CHG_EN | MT6375_MSK_BUCK_EN);
        ext->OtgBoostOn = FALSE;
    } else if (!vbus_present && sink_attached && !otg_now) {
        /* Unpowered OTG device/hub attached -> enable 5V/1.8A OTG Boost */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_TOP1,
                      MT6375_MSK_CHG_EN | MT6375_MSK_BUCK_EN | MT6375_MSK_HZ, 0);
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_OTG_V, 0x3Fu, 26u); /* 5.0V */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_OTG_C, 0x07u, 4u);  /* 1.8A */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_TOP1,
                      MT6375_MSK_OTG_EN, MT6375_MSK_OTG_EN);
        ext->OtgBoostOn = TRUE;
    } else if (otg_now && !sink_attached && cc1 == 0 && cc2 == 0) {
        /* OTG device unplugged -> turn off 5V Boost to save battery */
        MtkI2cRmwByte(ext->I2c5Base, MT6375_PMU_ADDR, MT6375_REG_CHG_TOP1,
                      MT6375_MSK_OTG_EN, 0);
        ext->OtgBoostOn = FALSE;
    }
}

static VOID MtkBatWorkerThread(PVOID Context)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Context;
    uint16_t prev_soc = 0xFFFF;
    BOOLEAN prev_chg = FALSE;

    LARGE_INTEGER wait2s;
    wait2s.QuadPart = -20000000LL; /* 2 seconds */

    while (KeWaitForSingleObject(&ext->StopEvent, Executive, KernelMode, FALSE, &wait2s) == 0x102) {
        Mtk6375UpdatePortRole(ext);

        uint16_t soc = 0, raw_cur = 0;
        if (MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_SOC, &soc)) {
            MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_CURRENT, &raw_cur);
            BOOLEAN chg = ((int16_t)raw_cur > 20);
            if (soc != prev_soc || chg != prev_chg) {
                prev_soc = soc;
                prev_chg = chg;
                if (ext->ClassData) {
                    BatteryClassStatusNotify(ext->ClassData);
                }
            }
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ---- Battery Class Miniport Callbacks ---- */

static NTSTATUS MtkBatQueryTag(PVOID Context, PULONG BatteryTag)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Context;
    *BatteryTag = ext->BatteryTag;
    return STATUS_SUCCESS;
}

static NTSTATUS MtkBatQueryInformation(
    PVOID Context,
    ULONG BatteryTag,
    BATTERY_QUERY_INFORMATION_LEVEL Level,
    LONG AtRate,
    PVOID Buffer,
    ULONG BufferLength,
    PULONG ReturnedLength)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Context;
    if (BatteryTag != ext->BatteryTag) return STATUS_NO_SUCH_BATTERY;

    switch (Level) {
    case BatteryInformation: {
        if (BufferLength < sizeof(BATTERY_INFORMATION)) {
            *ReturnedLength = sizeof(BATTERY_INFORMATION);
            return STATUS_BUFFER_TOO_SMALL;
        }
        PBATTERY_INFORMATION info = (PBATTERY_INFORMATION)Buffer;
        zero_mem(info, sizeof(*info));

        uint16_t design_mah = 4500, full_mah = 4500, cycles = 0;
        MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_DESIGN_CAP, &design_mah);
        MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_FULL_CAP,   &full_mah);
        MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_CYCLE_CNT,  &cycles);
        if (design_mah < 500 || design_mah > 20000) design_mah = 4500;
        if (full_mah   < 500 || full_mah   > 20000) full_mah   = design_mah;

        ULONG design_mwh = MahToMwh(design_mah);
        ULONG full_mwh   = MahToMwh(full_mah);

        info->Capabilities        = BATTERY_SYSTEM_BATTERY;
        info->Technology          = 1;
        info->Chemistry[0]        = 'L';
        info->Chemistry[1]        = 'I';
        info->Chemistry[2]        = 'O';
        info->Chemistry[3]        = 'N';
        info->DesignedCapacity    = design_mwh;
        info->FullChargedCapacity = full_mwh;
        info->DefaultAlert1       = full_mwh / 20u;
        info->DefaultAlert2       = full_mwh / 10u;
        info->CycleCount          = cycles;
        *ReturnedLength = sizeof(BATTERY_INFORMATION);
        return STATUS_SUCCESS;
    }

    case BatteryTemperature: {
        if (BufferLength < sizeof(ULONG)) { *ReturnedLength = sizeof(ULONG); return STATUS_BUFFER_TOO_SMALL; }
        uint16_t temp_dk = 2980; /* 25 C fallback */
        MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_TEMP, &temp_dk);
        *(PULONG)Buffer = (ULONG)temp_dk;
        *ReturnedLength = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    case BatteryDeviceName: {
        static const WCHAR name[] = L"BQ28Z610-MT6895";
        ULONG bytes = sizeof(name);
        if (BufferLength < bytes) { *ReturnedLength = bytes; return STATUS_BUFFER_TOO_SMALL; }
        copy_mem(Buffer, name, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }

    case BatteryManufactureName: {
        static const WCHAR mfg[] = L"Xiaomi";
        ULONG bytes = sizeof(mfg);
        if (BufferLength < bytes) { *ReturnedLength = bytes; return STATUS_BUFFER_TOO_SMALL; }
        copy_mem(Buffer, mfg, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }

    case BatteryUniqueID: {
        static const WCHAR uid[] = L"MT6895-BQ28Z610-0";
        ULONG bytes = sizeof(uid);
        if (BufferLength < bytes) { *ReturnedLength = bytes; return STATUS_BUFFER_TOO_SMALL; }
        copy_mem(Buffer, uid, bytes);
        *ReturnedLength = bytes;
        return STATUS_SUCCESS;
    }

    case BatteryEstimatedTime: {
        if (BufferLength < sizeof(ULONG)) { *ReturnedLength = sizeof(ULONG); return STATUS_BUFFER_TOO_SMALL; }
        *(PULONG)Buffer = BATTERY_UNKNOWN_TIME;
        *ReturnedLength = sizeof(ULONG);
        return STATUS_SUCCESS;
    }

    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static NTSTATUS MtkBatSetInformation(PVOID Context, ULONG BatteryTag, BATTERY_SET_INFORMATION_LEVEL Level, PVOID Buffer)
{
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS MtkBatQueryStatus(PVOID Context, ULONG BatteryTag, PBATTERY_STATUS Status)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Context;
    if (BatteryTag != ext->BatteryTag) return STATUS_NO_SUCH_BATTERY;

    uint16_t mv = 0, rem_mah = 0, raw_cur = 0;
    BOOLEAN ok_v = MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_VOLTAGE, &mv);
    BOOLEAN ok_c = MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_REM_CAP, &rem_mah);
    BOOLEAN ok_i = MtkI2cReadWord(ext->I2c7Base, BQ28Z610_ADDR, BQ_REG_CURRENT, &raw_cur);

    if (!ok_v || mv < 2500 || mv > 5000) {
        Status->PowerState = BATTERY_POWER_ON_LINE;
        Status->Capacity   = MahToMwh(4500);
        Status->Voltage    = NOMINAL_MV;
        Status->Rate       = 0;
        return STATUS_SUCCESS;
    }

    int16_t ma = ok_i ? (int16_t)raw_cur : 0;
    LONG mw = (LONG)(((int64_t)ma * (int64_t)mv) / 1000LL);

    Status->Voltage  = mv;
    Status->Capacity = ok_c ? MahToMwh(rem_mah) : MahToMwh(4500);
    Status->Rate     = mw;

    if (ma > 20) {
        Status->PowerState = BATTERY_POWER_ON_LINE | BATTERY_CHARGING;
    } else if (ma < -20) {
        Status->PowerState = BATTERY_DISCHARGING;
    } else {
        Status->PowerState = BATTERY_POWER_ON_LINE;
    }

    return STATUS_SUCCESS;
}

static NTSTATUS MtkBatSetStatusNotify(PVOID Context, ULONG BatteryTag, PBATTERY_NOTIFY Notify) { return STATUS_SUCCESS; }
static NTSTATUS MtkBatDisableStatusNotify(PVOID Context) { return STATUS_SUCCESS; }

/* ---- WDM PnP / IOCTL Dispatch ---- */

static NTSTATUS SyncCompletion(PDEVICE_OBJECT DevObj, PIRP Irp, PVOID Ctx) {
    KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return (NTSTATUS)0xC0000016L;
}

static NTSTATUS ForwardSync(PDEVICE_OBJECT LowerDev, PIRP Irp) {
    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, SyncCompletion, &ev, TRUE, TRUE, TRUE);
    NTSTATUS st = IoCallDriver(LowerDev, Irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = Irp->IoStatus.Status;
    }
    return st;
}

static NTSTATUS MtkBatAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo = NULL;
    NTSTATUS st = IoCreateDevice(
        DriverObject, sizeof(MTKBAT_DEV_EXT), NULL,
        FILE_DEVICE_BATTERY, FILE_DEVICE_SECURE_OPEN, FALSE, &fdo);
    if (!NT_SUCCESS(st)) return st;

    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)fdo->DeviceExtension;
    zero_mem(ext, sizeof(*ext));
    ext->Pdo = Pdo;
    ext->BatteryTag = 1;
    KeInitializeEvent(&ext->StopEvent, NotificationEvent, FALSE);
    ext->LowerDev = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (!ext->LowerDev) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }

    fdo->Flags |= DO_BUFFERED_IO | DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS MtkBatPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);

    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE: {
        NTSTATUS st = ForwardSync(ext->LowerDev, Irp);
        if (NT_SUCCESS(st)) {
            PCM_RESOURCE_LIST res = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
            int memIdx = 0;
            if (res && res->Count > 0) {
                PCM_PARTIAL_RESOURCE_LIST list = &res->List[0].PartialResourceList;
                for (ULONG i = 0; i < list->Count; i++) {
                    PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &list->PartialDescriptors[i];
                    if (d->Type == CmResourceTypeMemory) {
                        PVOID va = MmMapIoSpace(d->u.Memory.Start, d->u.Memory.Length, MmNonCached);
                        if (memIdx == 0) { ext->I2c7Base = va; ext->I2c7Len = d->u.Memory.Length; }
                        else if (memIdx == 1) { ext->I2c5Base = va; ext->I2c5Len = d->u.Memory.Length; }
                        memIdx++;
                    }
                }
            }

            BATTERY_MINIPORT_INFO bmi;
            zero_mem(&bmi, sizeof(bmi));
            bmi.MajorVersion        = BATTERY_CLASS_MAJOR_VERSION;
            bmi.MinorVersion        = BATTERY_CLASS_MINOR_VERSION;
            bmi.Context             = ext;
            bmi.QueryTag            = MtkBatQueryTag;
            bmi.QueryInformation    = MtkBatQueryInformation;
            bmi.SetInformation      = MtkBatSetInformation;
            bmi.QueryStatus         = MtkBatQueryStatus;
            bmi.SetStatusNotify     = MtkBatSetStatusNotify;
            bmi.DisableStatusNotify = MtkBatDisableStatusNotify;
            bmi.Pdo                 = ext->Pdo;

            st = BatteryClassInitializeDevice(&bmi, &ext->ClassData);
            if (NT_SUCCESS(st)) {
                PVOID th = NULL;
                if (NT_SUCCESS(PsCreateSystemThread(&th, 0x001F03FFu, NULL, NULL, NULL, MtkBatWorkerThread, ext))) {
                    ObReferenceObjectByHandle(th, 0x001F03FFu, NULL, KernelMode, &ext->WorkerThread, NULL);
                    ZwClose(th);
                    ext->Started = TRUE;
                }
            }
            DbgPrint("mtkbat: StartDevice -> 0x%x (I2C7=%p I2C5=%p)\n", st, ext->I2c7Base, ext->I2c5Base);
        }
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    }

    case IRP_MN_REMOVE_DEVICE: {
        if (ext->Started) {
            KeSetEvent(&ext->StopEvent, IO_NO_INCREMENT, FALSE);
            if (ext->WorkerThread) {
                KeWaitForSingleObject(ext->WorkerThread, Executive, KernelMode, FALSE, NULL);
                ObfDereferenceObject(ext->WorkerThread);
                ext->WorkerThread = NULL;
            }
            ext->Started = FALSE;
        }
        if (ext->ClassData) {
            BatteryClassUnload(ext->ClassData);
            ext->ClassData = NULL;
        }
        if (ext->I2c7Base) { MmUnmapIoSpace((PVOID)ext->I2c7Base, ext->I2c7Len); ext->I2c7Base = NULL; }
        if (ext->I2c5Base) { MmUnmapIoSpace((PVOID)ext->I2c5Base, ext->I2c5Len); ext->I2c5Base = NULL; }
        IoSkipCurrentIrpStackLocation(Irp);
        NTSTATUS st = IoCallDriver(ext->LowerDev, Irp);
        IoDetachDevice(ext->LowerDev);
        IoDeleteDevice(Fdo);
        return st;
    }

    default:
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(ext->LowerDev, Irp);
    }
}

static NTSTATUS MtkBatIoctl(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Fdo->DeviceExtension;
    if (ext->ClassData) {
        NTSTATUS st = BatteryClassIoctl(ext->ClassData, Irp);
        if (st != STATUS_NOT_SUPPORTED) return st;
    }
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS MtkBatCreateClose(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS MtkBatPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MTKBAT_DEV_EXT *ext = (MTKBAT_DEV_EXT *)Fdo->DeviceExtension;
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(ext->LowerDev, Irp);
}

static VOID MtkBatUnload(PDRIVER_OBJECT DriverObject) { (void)DriverObject; }

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    DriverObject->MajorFunction[IRP_MJ_CREATE]         = MtkBatCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE]          = MtkBatCreateClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = MtkBatIoctl;
    DriverObject->MajorFunction[IRP_MJ_PNP]            = MtkBatPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER]          = MtkBatPower;
    DriverObject->DriverExtension->AddDevice           = MtkBatAddDevice;
    DriverObject->DriverUnload                         = MtkBatUnload;

    DbgPrint("mtkbat: DriverEntry OK\n");
    return STATUS_SUCCESS;
}

__declspec(dllexport) const void * const g_MtkRelocAnchor = (const void *)&DriverEntry;
