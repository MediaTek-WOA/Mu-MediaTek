/*
 * MediaTek MT6895 JEDEC UFSHCI 3.1 Storport Miniport Driver (mtkufs.sys)
 * Matches ACPI\MTKU0001 (0x112B0000, GSIV 169).
 *
 * Reuses the UniPro link already initialized by UEFI (MtkUfsDxe) and drives
 * legacy 32-slot UTP Transfer Request Doorbell mode via Storport.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include "win_wdm.h"

/* ---- Storport ABI definitions (verified against WDK 26100 64-bit) ---- */

#define SP_RETURN_NOT_FOUND   0
#define SP_RETURN_FOUND       1
#define SP_RETURN_ERROR       2
#define SP_RETURN_BAD_CONFIG  3

#define STOR_MAP_NO_BUFFERS                 0
#define STOR_MAP_ALL_BUFFERS                1
#define STOR_MAP_NON_READ_WRITE_BUFFERS     2
#define STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE 3

#define SCSI_DMA64_MINIPORT_FULL64BIT_SUPPORTED 0x80

#define SRB_FUNCTION_EXECUTE_SCSI           0x00
#define SRB_FUNCTION_CLAIM_DEVICE           0x01
#define SRB_FUNCTION_IO_CONTROL             0x02
#define SRB_FUNCTION_RELEASE_DEVICE         0x05
#define SRB_FUNCTION_SHUTDOWN               0x07
#define SRB_FUNCTION_FLUSH                  0x08
#define SRB_FUNCTION_ABORT_COMMAND          0x10
#define SRB_FUNCTION_RESET_BUS              0x12
#define SRB_FUNCTION_RESET_DEVICE           0x1B
#define SRB_FUNCTION_RESET_LOGICAL_UNIT     0x20
#define SRB_FUNCTION_PNP                    0x25
#define SRB_FUNCTION_POWER                  0x26
#define SRB_FUNCTION_WMI                    0x17

#define SRB_STATUS_PENDING                  0x00
#define SRB_STATUS_SUCCESS                  0x01
#define SRB_STATUS_ABORTED                  0x02
#define SRB_STATUS_ERROR                    0x04
#define SRB_STATUS_BUSY                     0x05
#define SRB_STATUS_INVALID_REQUEST          0x06
#define SRB_STATUS_SELECTION_TIMEOUT        0x0A
#define SRB_STATUS_DATA_OVERRUN             0x12
#define SRB_STATUS_AUTOSENSE_VALID          0x80

#define SRB_FLAGS_DATA_IN                   0x00000040
#define SRB_FLAGS_DATA_OUT                  0x00000080
#define SRB_FLAGS_DISABLE_AUTOSENSE         0x00000020

#define SCSISTAT_GOOD                       0x00
#define SCSISTAT_CHECK_CONDITION            0x02

typedef enum _SCSI_NOTIFICATION_TYPE {
    RequestComplete = 0,
    NextRequest = 1,
    NextLuRequest = 2,
    ResetDetected = 3
} SCSI_NOTIFICATION_TYPE;

typedef enum _SCSI_ADAPTER_CONTROL_TYPE {
    ScsiQuerySupportedControlTypes = 0,
    ScsiStopAdapter = 1,
    ScsiRestartAdapter = 2,
    ScsiSetBootConfig = 3,
    ScsiSetRunningConfig = 4,
    ScsiAdapterControlMax = 5
} SCSI_ADAPTER_CONTROL_TYPE;

typedef enum _SCSI_ADAPTER_CONTROL_STATUS {
    ScsiAdapterControlSuccess = 0,
    ScsiAdapterControlUnsuccessful = 1
} SCSI_ADAPTER_CONTROL_STATUS;

typedef struct _SCSI_SUPPORTED_CONTROL_TYPE_LIST {
    ULONG   MaxControlType;
    BOOLEAN SupportedTypeList[1];
} SCSI_SUPPORTED_CONTROL_TYPE_LIST, *PSCSI_SUPPORTED_CONTROL_TYPE_LIST;

typedef struct _ACCESS_RANGE {
    STOR_PHYSICAL_ADDRESS RangeStart;
    ULONG                 RangeLength;
    BOOLEAN               RangeInMemory;
} ACCESS_RANGE, *PACCESS_RANGE;

typedef struct _MEMORY_REGION {
    PUCHAR                VirtualBase;
    STOR_PHYSICAL_ADDRESS PhysicalBase;
    ULONG                 Length;
} MEMORY_REGION;

typedef enum _STOR_SYNCHRONIZATION_MODEL {
    StorSynchronizeHalfDuplex = 0,
    StorSynchronizeFullDuplex = 1
} STOR_SYNCHRONIZATION_MODEL;

typedef enum _INTERRUPT_SYNCHRONIZATION_MODE {
    InterruptSupportNone = 0,
    InterruptSynchronizeAll = 1,
    InterruptSynchronizePerMessage = 2
} INTERRUPT_SYNCHRONIZATION_MODE;

typedef struct _SCSI_REQUEST_BLOCK {
    USHORT  Length;
    UCHAR   Function;
    UCHAR   SrbStatus;
    UCHAR   ScsiStatus;
    UCHAR   PathId;
    UCHAR   TargetId;
    UCHAR   Lun;
    UCHAR   QueueTag;
    UCHAR   QueueAction;
    UCHAR   CdbLength;
    UCHAR   SenseInfoBufferLength;
    ULONG   SrbFlags;
    ULONG   DataTransferLength;
    ULONG   TimeOutValue;
    PVOID   DataBuffer;
    PVOID   SenseInfoBuffer;
    struct _SCSI_REQUEST_BLOCK *NextSrb;
    PVOID   OriginalRequest;
    PVOID   SrbExtension;
    ULONG   InternalStatus;
    ULONG   Reserved;
    UCHAR   Cdb[16];
} SCSI_REQUEST_BLOCK, *PSCSI_REQUEST_BLOCK;

_Static_assert(offsetof(SCSI_REQUEST_BLOCK, Cdb) == 0x48, "SRB Cdb offset mismatch");

typedef struct _STOR_SCATTER_GATHER_ELEMENT {
    STOR_PHYSICAL_ADDRESS PhysicalAddress;
    ULONG                 Length;
    ULONG_PTR             Reserved;
} STOR_SCATTER_GATHER_ELEMENT, *PSTOR_SCATTER_GATHER_ELEMENT;

typedef struct _STOR_SCATTER_GATHER_LIST {
    ULONG                       NumberOfElements;
    ULONG_PTR                   Reserved;
    STOR_SCATTER_GATHER_ELEMENT List[1];
} STOR_SCATTER_GATHER_LIST, *PSTOR_SCATTER_GATHER_LIST;

typedef struct _PORT_CONFIGURATION_INFORMATION {
    ULONG          Length;
    ULONG          SystemIoBusNumber;
    INTERFACE_TYPE AdapterInterfaceType;
    ULONG          BusInterruptLevel;
    ULONG          BusInterruptVector;
    KINTERRUPT_MODE InterruptMode;
    ULONG          MaximumTransferLength;
    ULONG          NumberOfPhysicalBreaks;
    ULONG          DmaChannel;
    ULONG          DmaPort;
    DMA_WIDTH      DmaWidth;
    DMA_SPEED      DmaSpeed;
    ULONG          AlignmentMask;
    ULONG          NumberOfAccessRanges;
    ACCESS_RANGE  (*AccessRanges)[];
    PVOID          MiniportDumpData;
    UCHAR          NumberOfBuses;
    CCHAR          InitiatorBusId[8];
    BOOLEAN        ScatterGather;
    BOOLEAN        Master;
    BOOLEAN        CachesData;
    BOOLEAN        AdapterScansDown;
    BOOLEAN        AtdiskPrimaryClaimed;
    BOOLEAN        AtdiskSecondaryClaimed;
    BOOLEAN        Dma32BitAddresses;
    BOOLEAN        DemandMode;
    UCHAR          MapBuffers;
    BOOLEAN        NeedPhysicalAddresses;
    BOOLEAN        TaggedQueuing;
    BOOLEAN        AutoRequestSense;
    BOOLEAN        MultipleRequestPerLu;
    BOOLEAN        ReceiveEvent;
    BOOLEAN        RealModeInitialized;
    BOOLEAN        BufferAccessScsiPortControlled;
    UCHAR          MaximumNumberOfTargets;
    UCHAR          SrbType;
    UCHAR          AddressType;
    ULONG          SlotNumber;
    ULONG          BusInterruptLevel2;
    ULONG          BusInterruptVector2;
    KINTERRUPT_MODE InterruptMode2;
    ULONG          DmaChannel2;
    ULONG          DmaPort2;
    DMA_WIDTH      DmaWidth2;
    DMA_SPEED      DmaSpeed2;
    ULONG          DeviceExtensionSize;
    ULONG          SpecificLuExtensionSize;
    ULONG          SrbExtensionSize;
    UCHAR          Dma64BitAddresses;
    BOOLEAN        ResetTargetSupported;
    UCHAR          MaximumNumberOfLogicalUnits;
    BOOLEAN        WmiDataProvider;
    STOR_SYNCHRONIZATION_MODEL SynchronizationModel;
    PVOID          HwMSInterruptRoutine;
    INTERRUPT_SYNCHRONIZATION_MODE InterruptSynchronizationMode;
    MEMORY_REGION  DumpRegion;
    ULONG          RequestedDumpBufferSize;
    BOOLEAN        VirtualDevice;
    UCHAR          DumpMode;
    UCHAR          DmaAddressWidth;
    ULONG          ExtendedFlags1;
    ULONG          MaxNumberOfIO;
    ULONG          MaxIOsPerLun;
    ULONG          InitialLunQueueDepth;
    ULONG          BusResetHoldTime;
    ULONG          FeatureSupport;
} PORT_CONFIGURATION_INFORMATION, *PPORT_CONFIGURATION_INFORMATION;

typedef BOOLEAN (*PHW_INITIALIZE)(PVOID);
typedef BOOLEAN (*PHW_STARTIO)(PVOID, PSCSI_REQUEST_BLOCK);
typedef BOOLEAN (*PHW_INTERRUPT)(PVOID);
typedef ULONG   (*PHW_FIND_ADAPTER)(PVOID, PVOID, PVOID, PCHAR, PPORT_CONFIGURATION_INFORMATION, PBOOLEAN);
typedef BOOLEAN (*PHW_RESET_BUS)(PVOID, ULONG);
typedef SCSI_ADAPTER_CONTROL_STATUS (*PHW_ADAPTER_CONTROL)(PVOID, SCSI_ADAPTER_CONTROL_TYPE, PVOID);
typedef BOOLEAN (*PHW_BUILDIO)(PVOID, PSCSI_REQUEST_BLOCK);

#define STOR_FEATURE_ADAPTER_NOT_REQUIRE_IO_PORT 0x00000200u
#define STOR_FEATURE_SET_ADAPTER_INTERFACE_TYPE  0x00000800u

typedef struct _HW_INITIALIZATION_DATA {
    ULONG              HwInitializationDataSize;
    INTERFACE_TYPE     AdapterInterfaceType;
    PHW_INITIALIZE     HwInitialize;
    PHW_STARTIO        HwStartIo;
    PHW_INTERRUPT      HwInterrupt;
    PVOID              HwFindAdapter;
    PHW_RESET_BUS      HwResetBus;
    PVOID              HwDmaStarted;
    PVOID              HwAdapterState;
    ULONG              DeviceExtensionSize;
    ULONG              SpecificLuExtensionSize;
    ULONG              SrbExtensionSize;
    ULONG              NumberOfAccessRanges;
    PVOID              Reserved;
    UCHAR              MapBuffers;
    BOOLEAN            NeedPhysicalAddresses;
    BOOLEAN            TaggedQueuing;
    BOOLEAN            AutoRequestSense;
    BOOLEAN            MultipleRequestPerLu;
    BOOLEAN            ReceiveEvent;
    USHORT             VendorIdLength;
    PVOID              VendorId;
    USHORT             PortVersionFlags;
    USHORT             DeviceIdLength;
    PVOID              DeviceId;
    PHW_ADAPTER_CONTROL HwAdapterControl;
    PHW_BUILDIO        HwBuildIo;
    /* Win8+ fields */
    PVOID              HwFreeAdapterResources;
    PVOID              HwProcessServiceRequest;
    PVOID              HwCompleteServiceIrp;
    PVOID              HwInitializeTracing;
    PVOID              HwCleanupTracing;
    PVOID              HwTracingEnabled;
    ULONG              FeatureSupport;
    ULONG              SrbTypeFlags;
    ULONG              AddressTypeFlags;
    ULONG              Reserved1;
    PVOID              HwUnitControl;
} HW_INITIALIZATION_DATA, *PHW_INITIALIZATION_DATA;

/* storport.sys imports */
DECLSPEC_IMPORT ULONG StorPortInitialize(PVOID Argument1, PVOID Argument2, PHW_INITIALIZATION_DATA HwInitData, PVOID HwContext);
DECLSPEC_IMPORT PVOID StorPortGetDeviceBase(PVOID HwDeviceExtension, INTERFACE_TYPE BusType, ULONG SystemIoBusNumber, STOR_PHYSICAL_ADDRESS IoAddress, ULONG NumberOfBytes, BOOLEAN InIoSpace);
DECLSPEC_IMPORT PVOID StorPortGetUncachedExtension(PVOID HwDeviceExtension, PPORT_CONFIGURATION_INFORMATION ConfigInfo, ULONG NumberOfBytes);
DECLSPEC_IMPORT STOR_PHYSICAL_ADDRESS StorPortGetPhysicalAddress(PVOID HwDeviceExtension, PSCSI_REQUEST_BLOCK Srb, PVOID VirtualAddress, ULONG *Length);
DECLSPEC_IMPORT PSTOR_SCATTER_GATHER_LIST StorPortGetScatterGatherList(PVOID HwDeviceExtension, PSCSI_REQUEST_BLOCK Srb);
DECLSPEC_IMPORT VOID  StorPortNotification(SCSI_NOTIFICATION_TYPE NotificationType, PVOID HwDeviceExtension, ...);
DECLSPEC_IMPORT VOID  StorPortStallExecution(ULONG Delay);
DECLSPEC_IMPORT VOID  StorPortPause(PVOID HwDeviceExtension, ULONG TimeOut);
DECLSPEC_IMPORT BOOLEAN MmIsAddressValid(PVOID VirtualAddress);

/* ---- UFSHCI 3.1 Register & Descriptor Definitions ---- */

#define UFSHCI_REG_CAP       0x00
#define UFSHCI_REG_VER       0x08
#define UFSHCI_REG_IS        0x20
#define UFSHCI_REG_IE        0x24
#define UFSHCI_REG_HCS       0x30
#define UFSHCI_REG_HCE       0x34
#define UFSHCI_REG_UTRLBA    0x50
#define UFSHCI_REG_UTRLBAU   0x54
#define UFSHCI_REG_UTRLDBR   0x58
#define UFSHCI_REG_UTRLCLR   0x5C
#define UFSHCI_REG_UTRLRSR   0x60
#define UFSHCI_REG_UTMRLBA   0x70
#define UFSHCI_REG_UTMRLBAU  0x74
#define UFSHCI_REG_UTMRLDBR  0x78
#define UFSHCI_REG_UTMRLCLR  0x7C
#define UFSHCI_REG_UTMRLRSR  0x80

#define UFSHCI_IS_UTRCS      (1u << 0)
#define UFSHCI_HCS_DP        (1u << 0)
#define UFSHCI_HCS_UTRLRDY   (1u << 1)
#define UFSHCI_HCS_UTMRLRDY  (1u << 2)

#define UFS_MAX_PRDT         128
#define UFS_RESP_UPIU_OFF    32
#define UFS_RESP_UPIU_LEN    512
#define UFS_PRDT_OFF         (UFS_RESP_UPIU_OFF + UFS_RESP_UPIU_LEN) /* 544 */

typedef struct __attribute__((packed)) _UTP_TRANSFER_REQ_DESC {
    uint32_t dw0;          /* [28:31] CT, [25:26] DD, [24] I */
    uint32_t dw1;
    uint32_t ocs;          /* [0:7] Overall Command Status */
    uint32_t dw3;
    uint32_t ucd_base_lo;
    uint32_t ucd_base_hi;
    uint16_t resp_upiu_len; /* in dwords */
    uint16_t resp_upiu_off; /* in dwords */
    uint16_t prdt_len;      /* number of PRDT entries */
    uint16_t prdt_off;      /* in dwords */
} UTP_TRANSFER_REQ_DESC;

typedef struct __attribute__((packed)) _UFS_PRDT_ENTRY {
    uint32_t base_lo;
    uint32_t base_hi;
    uint32_t reserved;
    uint32_t size;          /* byte count - 1 (max 256KB per entry) */
} UFS_PRDT_ENTRY;

typedef struct __attribute__((aligned(4096))) _MTKUFS_DMA_REGION {
    UTP_TRANSFER_REQ_DESC utrl[32];     /* 1024 bytes, 1024-byte aligned */
    uint8_t               utmrl[1024];  /* 8x32 = 256 bytes, padded to 1024 */
    uint8_t               cmd_upiu[32]; /* offset 2048, 128-byte aligned */
    uint8_t               resp_upiu[512];
    UFS_PRDT_ENTRY        prdt[UFS_MAX_PRDT]; /* 128 * 16 = 2048 bytes */
} MTKUFS_DMA_REGION;

typedef struct _MTKUFS_DEV_EXT {
    volatile void         *MmioBase;
    MTKUFS_DMA_REGION     *Dma;
    STOR_PHYSICAL_ADDRESS  DmaPhys;
    PSCSI_REQUEST_BLOCK    ActiveSrb;
    uint64_t               Lun2TotalBlocks;
    uint8_t                TaskTag;
    BOOLEAN                HwReady;
} MTKUFS_DEV_EXT;

/* ARM64 cache maintenance for non-coherent (_CCA=0) DMA buffers */
static inline uintptr_t arm64_dcache_line_size(void)
{
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uint64_t shift = (ctr >> 16) & 0xFu;
    return (uintptr_t)(4u << shift);
}

static void arm64_dc_cvac_range(const void *buf, uint32_t len)
{
    if (!buf || len == 0 || len > (256u * 1024u)) return;
    uintptr_t start = (uintptr_t)buf;
    if (start < 0xFFFF000000000000ULL) return;
    uintptr_t line = arm64_dcache_line_size();
    uintptr_t p = start & ~(line - 1u);
    uintptr_t end = start + len;
    uintptr_t checked_page = 0;
    BOOLEAN page_ok = FALSE;
    dsb_sy();
    for (; p < end; p += line) {
        uintptr_t page = p & ~0xFFFu;
        if (page != checked_page) {
            checked_page = page;
            page_ok = MmIsAddressValid((PVOID)p);
        }
        if (page_ok) {
            __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
        }
    }
    dsb_sy();
}

static void arm64_dc_civac_range(const void *buf, uint32_t len)
{
    if (!buf || len == 0 || len > (256u * 1024u)) return;
    uintptr_t start = (uintptr_t)buf;
    if (start < 0xFFFF000000000000ULL) return;
    uintptr_t line = arm64_dcache_line_size();
    uintptr_t p = start & ~(line - 1u);
    uintptr_t end = start + len;
    uintptr_t checked_page = 0;
    BOOLEAN page_ok = FALSE;
    dsb_sy();
    for (; p < end; p += line) {
        uintptr_t page = p & ~0xFFFu;
        if (page != checked_page) {
            checked_page = page;
            page_ok = MmIsAddressValid((PVOID)p);
        }
        if (page_ok) {
            __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
        }
    }
    dsb_sy();
}

/* Debug counters written at DIRQL/DISPATCH_LEVEL, read by PASSIVE_LEVEL klog thread */
static volatile uint32_t g_ufs_start_cnt = 0;
static volatile uint32_t g_ufs_irq_cnt   = 0;
static volatile uint32_t g_ufs_last_op   = 0;
static volatile uint32_t g_ufs_last_ocs  = 0xFF;
static volatile uint32_t g_ufs_last_resp = 0xFF;
static volatile uint32_t g_ufs_last_scsi = 0xFF;
static volatile uint32_t g_ufs_last_is   = 0;
static volatile uint32_t g_ufs_sgl_fail  = 0;
static volatile uint32_t g_ufs_last_st   = 0xFF;
static volatile uint64_t g_ufs_blocks    = 0;
static char              g_ufs_model[25] = {0};

static VOID MtkUfsDbgLogThread(PVOID Context)
{
    LARGE_INTEGER delay;
    delay.QuadPart = -30000000LL; /* 3 seconds */
    KeDelayExecutionThread(KernelMode, FALSE, &delay);
    {
        char b[200], *p = b;
        p = mtk_append_str(p, "ufs: sc="); p = mtk_append_hex(p, g_ufs_start_cnt, 2);
        p = mtk_append_str(p, " iq="); p = mtk_append_hex(p, g_ufs_irq_cnt, 2);
        p = mtk_append_str(p, " oc="); p = mtk_append_hex(p, g_ufs_last_ocs, 2);
        p = mtk_append_str(p, " ss="); p = mtk_append_hex(p, g_ufs_last_scsi, 2);
        p = mtk_append_str(p, " blks=0x");
        p = mtk_append_hex(p, (uint32_t)(g_ufs_blocks >> 32), 2);
        p = mtk_append_hex(p, (uint32_t)(g_ufs_blocks & 0xFFFFFFFFu), 8);
        if (g_ufs_model[0]) {
            p = mtk_append_str(p, " id=");
            p = mtk_append_str(p, g_ufs_model);
        }
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static uint64_t bswap64(uint64_t v) {
    return ((v & 0x00000000000000FFULL) << 56) |
           ((v & 0x000000000000FF00ULL) << 40) |
           ((v & 0x0000000000FF0000ULL) << 24) |
           ((v & 0x00000000FF000000ULL) << 8)  |
           ((v & 0x000000FF00000000ULL) >> 8)  |
           ((v & 0x0000FF0000000000ULL) >> 24) |
           ((v & 0x00FF000000000000ULL) >> 40) |
           ((v & 0xFF00000000000000ULL) >> 56);
}

static void zero_mem(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = 0;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
}

static uint32_t bswap32(uint32_t v) {
    return ((v & 0x000000FFu) << 24) |
           ((v & 0x0000FF00u) << 8)  |
           ((v & 0x00FF0000u) >> 8)  |
           ((v & 0xFF000000u) >> 24);
}

static ULONG MtkUfsFindAdapter(
    PVOID HwDeviceExtension,
    PVOID HwContext,
    PVOID BusInformation,
    PCHAR ArgumentString,
    PPORT_CONFIGURATION_INFORMATION ConfigInfo,
    PBOOLEAN Again)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;
    STOR_PHYSICAL_ADDRESS mmioAddr;
    ULONG mmioLen = 0x3000;

    if (Again) *Again = FALSE;
    zero_mem(ext, sizeof(*ext));
    mtk_klog("ufs: FindAdapter entered\r\n");

    if (ConfigInfo->NumberOfAccessRanges > 0 && ConfigInfo->AccessRanges != NULL) {
        ACCESS_RANGE *r = &(*ConfigInfo->AccessRanges)[0];
        if (r->RangeStart.QuadPart != 0) {
            mmioAddr = r->RangeStart;
            mmioLen  = r->RangeLength ? r->RangeLength : 0x3000;
        } else {
            mmioAddr.QuadPart = 0x112B0000ULL;
            mmioLen = 0x3000;
        }
    } else {
        mmioAddr.QuadPart = 0x112B0000ULL;
        mmioLen = 0x3000;
    }

    {
        char b[128], *p = b;
        p = mtk_append_str(p, "ufs: nr="); p = mtk_append_hex(p, ConfigInfo->NumberOfAccessRanges, 2);
        p = mtk_append_str(p, " ci=0x"); p = mtk_append_hex(p, ConfigInfo->Length, 4);
        p = mtk_append_str(p, " itf="); p = mtk_append_hex(p, (uint32_t)ConfigInfo->AdapterInterfaceType, 1);
        p = mtk_append_str(p, " vec=0x"); p = mtk_append_hex(p, ConfigInfo->BusInterruptVector, 4);
        p = mtk_append_str(p, " lvl=0x"); p = mtk_append_hex(p, ConfigInfo->BusInterruptLevel, 4);
        p = mtk_append_str(p, " im="); p = mtk_append_hex(p, (uint32_t)ConfigInfo->InterruptMode, 1);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    ext->MmioBase = StorPortGetDeviceBase(
        HwDeviceExtension,
        ConfigInfo->AdapterInterfaceType,
        ConfigInfo->SystemIoBusNumber,
        mmioAddr,
        mmioLen,
        FALSE);
    if (!ext->MmioBase) {
        mtk_klog("ufs: GetDeviceBase FAILED\r\n");
        DbgPrint("mtkufs: StorPortGetDeviceBase failed\n");
        return SP_RETURN_ERROR;
    }

    {
        char b[96], *p = b;
        p = mtk_append_str(p, "ufs: ver=0x"); p = mtk_append_hex(p, mmio_read32(ext->MmioBase, UFSHCI_REG_VER), 8);
        p = mtk_append_str(p, " hce=0x"); p = mtk_append_hex(p, mmio_read32(ext->MmioBase, UFSHCI_REG_HCE), 2);
        p = mtk_append_str(p, " hcs=0x"); p = mtk_append_hex(p, mmio_read32(ext->MmioBase, UFSHCI_REG_HCS), 4);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    ConfigInfo->MaximumTransferLength       = 256 * 1024;
    ConfigInfo->NumberOfPhysicalBreaks      = UFS_MAX_PRDT - 1;
    ConfigInfo->AlignmentMask               = 3; /* 4-byte aligned */
    ConfigInfo->NumberOfBuses               = 1;
    ConfigInfo->MaximumNumberOfTargets      = 1;
    ConfigInfo->MaximumNumberOfLogicalUnits = 1; /* Expose ONLY UFS LUN 2 (hide preloader LUN 0/1) */
    ConfigInfo->ScatterGather               = TRUE;
    ConfigInfo->Master                      = TRUE;
    ConfigInfo->NeedPhysicalAddresses       = TRUE;
    ConfigInfo->Dma32BitAddresses           = TRUE;
    ConfigInfo->Dma64BitAddresses           = 0;
    ConfigInfo->AutoRequestSense            = TRUE;
    ConfigInfo->TaggedQueuing               = TRUE;
    ConfigInfo->MultipleRequestPerLu        = TRUE;
    ConfigInfo->MapBuffers                  = STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE;
    ConfigInfo->SynchronizationModel        = StorSynchronizeFullDuplex;
    ConfigInfo->MaxNumberOfIO               = 1;
    ConfigInfo->MaxIOsPerLun                = 1;
    ConfigInfo->InitialLunQueueDepth        = 1;

    ext->Dma = (MTKUFS_DMA_REGION *)StorPortGetUncachedExtension(
        HwDeviceExtension, ConfigInfo, sizeof(MTKUFS_DMA_REGION) + 4096);
    if (!ext->Dma) {
        mtk_klog("ufs: GetUncachedExt FAILED\r\n");
        DbgPrint("mtkufs: StorPortGetUncachedExtension failed\n");
        return SP_RETURN_ERROR;
    }

    /* Align DMA region to 1024-byte boundary (required by UFSHCI UTRLBA/UTMRLBA) */
    uintptr_t raw = (uintptr_t)ext->Dma;
    uintptr_t aligned = (raw + 1023u) & ~(uintptr_t)1023u;
    ext->Dma = (MTKUFS_DMA_REGION *)aligned;
    zero_mem(ext->Dma, sizeof(MTKUFS_DMA_REGION));

    ULONG physLen = sizeof(MTKUFS_DMA_REGION);
    ext->DmaPhys = StorPortGetPhysicalAddress(HwDeviceExtension, NULL, ext->Dma, &physLen);

    {
        char b[96], *p = b;
        p = mtk_append_str(p, "ufs: FindOK dma_pa=0x");
        p = mtk_append_hex(p, (uint32_t)(ext->DmaPhys.QuadPart >> 32), 8);
        p = mtk_append_hex(p, (uint32_t)(ext->DmaPhys.QuadPart & 0xFFFFFFFFu), 8);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    {
        PVOID th = NULL;
        if (NT_SUCCESS(PsCreateSystemThread(&th, 0x001F03FFu, NULL, NULL, NULL, MtkUfsDbgLogThread, NULL))) {
            ZwClose(th);
        }
    }

    DbgPrint("mtkufs: FindAdapter MMIO=%p DMA_PA=0x%llx VER=0x%x HCS=0x%x\n",
             ext->MmioBase,
             (unsigned long long)ext->DmaPhys.QuadPart,
             mmio_read32(ext->MmioBase, UFSHCI_REG_VER),
             mmio_read32(ext->MmioBase, UFSHCI_REG_HCS));

    return SP_RETURN_FOUND;
}

static BOOLEAN MtkUfsInitialize(PVOID HwDeviceExtension)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;
    volatile void *base = ext->MmioBase;

    uint32_t hce = mmio_read32(base, UFSHCI_REG_HCE);
    uint32_t hcs = mmio_read32(base, UFSHCI_REG_HCS);
    if ((hce & 1u) == 0 || (hcs & UFSHCI_HCS_DP) == 0) {
        DbgPrint("mtkufs: UFS link not active (HCE=0x%x HCS=0x%x)\n", hce, hcs);
        return FALSE;
    }

    /* Disable interrupts & stop old UEFI rings */
    mmio_write32(base, UFSHCI_REG_IE, 0);
    mmio_write32(base, UFSHCI_REG_UTRLRSR, 0);
    mmio_write32(base, UFSHCI_REG_UTMRLRSR, 0);
    StorPortStallExecution(100);

    /* Program new UTRL & UTMRL base addresses */
    uint64_t utrl_pa  = (uint64_t)ext->DmaPhys.QuadPart + offsetof(MTKUFS_DMA_REGION, utrl);
    uint64_t utmrl_pa = (uint64_t)ext->DmaPhys.QuadPart + offsetof(MTKUFS_DMA_REGION, utmrl);

    mmio_write32(base, UFSHCI_REG_UTRLBA,  (uint32_t)(utrl_pa & 0xFFFFFFFFu));
    mmio_write32(base, UFSHCI_REG_UTRLBAU, (uint32_t)(utrl_pa >> 32));
    mmio_write32(base, UFSHCI_REG_UTMRLBA,  (uint32_t)(utmrl_pa & 0xFFFFFFFFu));
    mmio_write32(base, UFSHCI_REG_UTMRLBAU, (uint32_t)(utmrl_pa >> 32));

    /* Clear pending IS and start rings */
    mmio_write32(base, UFSHCI_REG_IS, 0xFFFFFFFFu);
    mmio_write32(base, UFSHCI_REG_UTRLRSR, 1);
    mmio_write32(base, UFSHCI_REG_UTMRLRSR, 1);

    /* Enable UTP Transfer Request Completion interrupt */
    mmio_write32(base, UFSHCI_REG_IE, UFSHCI_IS_UTRCS);

    ext->HwReady = TRUE;
    DbgPrint("mtkufs: HwInitialize OK (UTRL=0x%llx HCS=0x%x)\n",
             (unsigned long long)utrl_pa, mmio_read32(base, UFSHCI_REG_HCS));
    return TRUE;
}

static void MtkUfsFinishSrb(MTKUFS_DEV_EXT *ext, PSCSI_REQUEST_BLOCK srb)
{
    UTP_TRANSFER_REQ_DESC *utrd = &ext->Dma->utrl[0];
    uint8_t *resp = ext->Dma->resp_upiu;
    uint32_t ocs = utrd->ocs & 0xFFu;

    dmb_sy();

    g_ufs_last_ocs  = ocs;
    g_ufs_last_resp = resp[6];
    g_ufs_last_scsi = resp[7];

    if (ocs != 0) {
        srb->SrbStatus = SRB_STATUS_ERROR;
        srb->DataTransferLength = 0;
    } else {
        uint8_t response_code = resp[6]; /* 0 = Target Success */
        uint8_t scsi_status   = resp[7];
        srb->ScsiStatus = scsi_status;

        if (response_code != 0) {
            srb->SrbStatus = SRB_STATUS_ERROR;
            srb->DataTransferLength = 0;
        } else if (scsi_status == SCSISTAT_GOOD) {
            uint32_t resid = bswap32(*(uint32_t *)&resp[12]);
            if ((resp[1] & 0x20u) && resid <= srb->DataTransferLength) {
                srb->DataTransferLength -= resid;
            }
            /* Invalidate CPU cache on DATA_IN DMA buffer (_CCA=0 non-coherent) */
            if ((srb->SrbFlags & SRB_FLAGS_DATA_IN) && srb->DataBuffer && srb->DataTransferLength > 0) {
                arm64_dc_civac_range(srb->DataBuffer, srb->DataTransferLength);
            }
            /* Cache LUN 2 total LBA count from READ CAPACITY(10/16) for Backup GPT guard */
            if (srb->DataBuffer && MmIsAddressValid(srb->DataBuffer)) {
                uint8_t op = srb->Cdb[0];
                if (op == 0x12u && (srb->Cdb[1] & 1u) == 0 && srb->DataTransferLength >= 32) {
                    const uint8_t *inq = (const uint8_t *)srb->DataBuffer;
                    for (int i = 0; i < 24; i++) {
                        uint8_t c = inq[8 + i];
                        g_ufs_model[i] = (c >= 0x20 && c < 0x7F) ? (char)c : ' ';
                    }
                    g_ufs_model[24] = '\0';
                } else if (op == 0x25u && srb->DataTransferLength >= 8) {
                    uint32_t last_lba = bswap32(*(uint32_t *)srb->DataBuffer);
                    if (last_lba != 0xFFFFFFFFu) {
                        ext->Lun2TotalBlocks = (uint64_t)last_lba + 1ULL;
                        g_ufs_blocks = ext->Lun2TotalBlocks;
                    }
                } else if (op == 0x9Eu && (srb->Cdb[1] & 0x1Fu) == 0x10u && srb->DataTransferLength >= 12) {
                    uint64_t last_lba = bswap64(*(uint64_t *)srb->DataBuffer);
                    ext->Lun2TotalBlocks = last_lba + 1ULL;
                    g_ufs_blocks = ext->Lun2TotalBlocks;
                }
            }
            srb->SrbStatus = SRB_STATUS_SUCCESS;
        } else {
            srb->SrbStatus = SRB_STATUS_ERROR;
            /* Copy sense data from Response UPIU data segment (starts at byte 32: 2-byte len + sense) */
            uint16_t data_seg_len = ((uint16_t)resp[10] << 8) | resp[11];
            if (data_seg_len >= 2 && srb->SenseInfoBuffer && srb->SenseInfoBufferLength > 0 &&
                !(srb->SrbFlags & SRB_FLAGS_DISABLE_AUTOSENSE))
            {
                uint16_t sense_len = ((uint16_t)resp[32] << 8) | resp[33];
                if (sense_len > data_seg_len - 2) sense_len = data_seg_len - 2;
                if (sense_len > srb->SenseInfoBufferLength) sense_len = srb->SenseInfoBufferLength;
                copy_mem(srb->SenseInfoBuffer, &resp[34], sense_len);
                srb->SenseInfoBufferLength = (UCHAR)sense_len;
                srb->SrbStatus |= SRB_STATUS_AUTOSENSE_VALID;
            }
        }
    }

    ext->ActiveSrb = NULL;
    g_ufs_last_st = srb->SrbStatus;
    StorPortNotification(RequestComplete, ext, srb);
}

static BOOLEAN MtkUfsStartIo(PVOID HwDeviceExtension, PSCSI_REQUEST_BLOCK Srb)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;

    switch (Srb->Function) {
    case SRB_FUNCTION_EXECUTE_SCSI:
        break;
    case SRB_FUNCTION_FLUSH:
    case SRB_FUNCTION_SHUTDOWN:
    case SRB_FUNCTION_PNP:
    case SRB_FUNCTION_POWER:
    case SRB_FUNCTION_RESET_LOGICAL_UNIT:
    case SRB_FUNCTION_RESET_DEVICE:
    case SRB_FUNCTION_RESET_BUS:
        Srb->SrbStatus = SRB_STATUS_SUCCESS;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    default:
        Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    }

    if (Srb->PathId != 0 || Srb->TargetId != 0 || Srb->Lun != 0) {
        Srb->SrbStatus = SRB_STATUS_SELECTION_TIMEOUT;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    }

    g_ufs_start_cnt++;
    g_ufs_last_op = Srb->Cdb[0];

    /* Handle REPORT LUNS (0xA0) locally so Windows only ever sees mapped LUN 2 as LUN 0 */
    if (Srb->Cdb[0] == 0xA0u && Srb->DataBuffer && Srb->DataTransferLength >= 16) {
        zero_mem(Srb->DataBuffer, Srb->DataTransferLength);
        ((uint8_t *)Srb->DataBuffer)[3] = 8u; /* LUN list length = 8 bytes (1 entry: LUN 0) */
        Srb->DataTransferLength = 16;
        Srb->ScsiStatus = SCSISTAT_GOOD;
        Srb->SrbStatus  = SRB_STATUS_SUCCESS;
        g_ufs_last_st   = SRB_STATUS_SUCCESS;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    }

    /* Silent GPT Write Guard: block SCSI WRITE(10/16) to Primary GPT (LBA 0..33)
     * and Backup GPT (last 34 LBAs) so Windows 24H2/25H2 partmgr.sys cannot corrupt LUN 2 GPT. */
    {
        uint8_t op = Srb->Cdb[0];
        uint64_t lba = 0;
        uint32_t cnt = 0;
        BOOLEAN is_write = FALSE;

        if (op == 0x2Au && Srb->CdbLength >= 10) { /* WRITE(10) */
            lba = (uint64_t)bswap32(*(uint32_t *)&Srb->Cdb[2]);
            cnt = ((uint32_t)Srb->Cdb[7] << 8) | Srb->Cdb[8];
            is_write = TRUE;
        } else if (op == 0x8Au && Srb->CdbLength >= 16) { /* WRITE(16) */
            lba = bswap64(*(uint64_t *)&Srb->Cdb[2]);
            cnt = bswap32(*(uint32_t *)&Srb->Cdb[10]);
            is_write = TRUE;
        }

        if (is_write && cnt > 0) {
            BOOLEAN hits_primary = (lba < 34ULL);
            BOOLEAN hits_backup  = (ext->Lun2TotalBlocks > 68ULL) &&
                                   (lba + (uint64_t)cnt > ext->Lun2TotalBlocks - 34ULL);
            if (hits_primary || hits_backup) {
                DbgPrint("mtkufs: GPT guard silently dropped WRITE lba=%llu cnt=%u\n",
                         (unsigned long long)lba, cnt);
                Srb->ScsiStatus = SCSISTAT_GOOD;
                Srb->SrbStatus  = SRB_STATUS_SUCCESS;
                StorPortNotification(RequestComplete, ext, Srb);
                return TRUE;
            }
        }
    }

    if (!ext->HwReady) {
        Srb->SrbStatus = SRB_STATUS_ERROR;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    }

    if (ext->ActiveSrb != NULL) {
        Srb->SrbStatus = SRB_STATUS_BUSY;
        StorPortNotification(RequestComplete, ext, Srb);
        return TRUE;
    }

    /* Build Command UPIU */
    uint8_t *cmd = ext->Dma->cmd_upiu;
    zero_mem(cmd, 32);
    zero_mem(ext->Dma->resp_upiu, 64);

    uint8_t upiu_flags = 0;
    uint32_t utrd_dd = 0;
    if (Srb->DataTransferLength > 0) {
        if (Srb->SrbFlags & SRB_FLAGS_DATA_IN) {
            upiu_flags = 0x40;          /* READ (target -> host) */
            utrd_dd    = (2u << 25);    /* Device to System */
        } else if (Srb->SrbFlags & SRB_FLAGS_DATA_OUT) {
            upiu_flags = 0x20;          /* WRITE (host -> target) */
            utrd_dd    = (1u << 25);    /* System to Device */
        }
    }

    ext->TaskTag++;
    if (ext->TaskTag == 0) ext->TaskTag = 1;

    cmd[0] = 0x01; /* Command UPIU */
    cmd[1] = upiu_flags;
    cmd[2] = 2u;   /* Always target physical UFS LUN 2 (hide Boot LUN 0/1) */
    cmd[3] = ext->TaskTag;
    *(uint32_t *)&cmd[12] = bswap32(Srb->DataTransferLength);

    uint32_t cdbLen = Srb->CdbLength;
    if (cdbLen > 16) cdbLen = 16;
    copy_mem(&cmd[16], Srb->Cdb, cdbLen);

    /* Build PRDT from Storport scatter-gather list */
    uint16_t prdt_count = 0;
    if (Srb->DataTransferLength > 0 && utrd_dd != 0) {
        PSTOR_SCATTER_GATHER_LIST sgl = StorPortGetScatterGatherList(ext, Srb);
        if (!sgl || sgl->NumberOfElements == 0 || sgl->NumberOfElements > UFS_MAX_PRDT) {
            g_ufs_sgl_fail++;
            Srb->SrbStatus = SRB_STATUS_INVALID_REQUEST;
            g_ufs_last_st = Srb->SrbStatus;
            StorPortNotification(RequestComplete, ext, Srb);
            return TRUE;
        }
        for (ULONG i = 0; i < sgl->NumberOfElements; i++) {
            uint64_t pa = (uint64_t)sgl->List[i].PhysicalAddress.QuadPart;
            uint32_t len = sgl->List[i].Length;
            ext->Dma->prdt[i].base_lo  = (uint32_t)(pa & 0xFFFFFFFFu);
            ext->Dma->prdt[i].base_hi  = (uint32_t)(pa >> 32);
            ext->Dma->prdt[i].reserved = 0;
            ext->Dma->prdt[i].size     = (len > 0) ? (len - 1u) : 0;
        }
        prdt_count = (uint16_t)sgl->NumberOfElements;
    }

    /* Populate UTRD slot 0 */
    uint64_t ucd_pa = (uint64_t)ext->DmaPhys.QuadPart + offsetof(MTKUFS_DMA_REGION, cmd_upiu);
    UTP_TRANSFER_REQ_DESC *utrd = &ext->Dma->utrl[0];
    zero_mem(utrd, sizeof(*utrd));
    utrd->dw0           = (1u << 28) | utrd_dd | (1u << 24); /* UFS Storage | DD | Interrupt */
    utrd->ocs           = 0x0Fu;                             /* Invalid OCS */
    utrd->ucd_base_lo   = (uint32_t)(ucd_pa & 0xFFFFFFFFu);
    utrd->ucd_base_hi   = (uint32_t)(ucd_pa >> 32);
    utrd->resp_upiu_len = (uint16_t)(UFS_RESP_UPIU_LEN / 4);
    utrd->resp_upiu_off = (uint16_t)(UFS_RESP_UPIU_OFF / 4);
    utrd->prdt_len      = prdt_count;
    utrd->prdt_off      = (uint16_t)(UFS_PRDT_OFF / 4);

    /* Maintain CPU cache coherency for non-coherent (_CCA=0) DMA buffers */
    if (Srb->DataBuffer && Srb->DataTransferLength > 0) {
        if (Srb->SrbFlags & SRB_FLAGS_DATA_IN) {
            arm64_dc_civac_range(Srb->DataBuffer, Srb->DataTransferLength);
        } else if (Srb->SrbFlags & SRB_FLAGS_DATA_OUT) {
            arm64_dc_cvac_range(Srb->DataBuffer, Srb->DataTransferLength);
        }
    }

    ext->ActiveSrb = Srb;
    dsb_sy();

    /* Ring doorbell slot 0 (real hardware IRQ on GIC GSIV 169 handles completion) */
    mmio_write32(ext->MmioBase, UFSHCI_REG_UTRLDBR, 1u);
    return TRUE;
}

static BOOLEAN MtkUfsInterrupt(PVOID HwDeviceExtension)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;
    uint32_t is = mmio_read32(ext->MmioBase, UFSHCI_REG_IS);
    if (is == 0) {
        return FALSE;
    }
    g_ufs_irq_cnt++;
    g_ufs_last_is = is;

    /* Acknowledge all asserted interrupt bits */
    mmio_write32(ext->MmioBase, UFSHCI_REG_IS, is);

    if ((is & UFSHCI_IS_UTRCS) && ext->ActiveSrb != NULL) {
        if ((mmio_read32(ext->MmioBase, UFSHCI_REG_UTRLDBR) & 1u) == 0) {
            MtkUfsFinishSrb(ext, ext->ActiveSrb);
        }
    }
    return TRUE;
}

static BOOLEAN MtkUfsResetBus(PVOID HwDeviceExtension, ULONG PathId)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;
    if (ext->ActiveSrb != NULL) {
        mmio_write32(ext->MmioBase, UFSHCI_REG_UTRLCLR, 0u); /* Clear slot 0 (0 = clear in UFSHCI) */
        PSCSI_REQUEST_BLOCK srb = ext->ActiveSrb;
        ext->ActiveSrb = NULL;
        srb->SrbStatus = SRB_STATUS_ABORTED;
        StorPortNotification(RequestComplete, ext, srb);
    }
    return TRUE;
}

static SCSI_ADAPTER_CONTROL_STATUS MtkUfsAdapterControl(
    PVOID HwDeviceExtension,
    SCSI_ADAPTER_CONTROL_TYPE ControlType,
    PVOID Parameters)
{
    MTKUFS_DEV_EXT *ext = (MTKUFS_DEV_EXT *)HwDeviceExtension;
    switch (ControlType) {
    case ScsiQuerySupportedControlTypes: {
        PSCSI_SUPPORTED_CONTROL_TYPE_LIST list = (PSCSI_SUPPORTED_CONTROL_TYPE_LIST)Parameters;
        list->MaxControlType = ScsiAdapterControlMax;
        for (ULONG i = 0; i < ScsiAdapterControlMax; i++) list->SupportedTypeList[i] = FALSE;
        list->SupportedTypeList[ScsiQuerySupportedControlTypes] = TRUE;
        list->SupportedTypeList[ScsiStopAdapter]    = TRUE;
        list->SupportedTypeList[ScsiRestartAdapter] = TRUE;
        return ScsiAdapterControlSuccess;
    }
    case ScsiStopAdapter:
        mmio_write32(ext->MmioBase, UFSHCI_REG_IE, 0);
        ext->HwReady = FALSE;
        return ScsiAdapterControlSuccess;
    case ScsiRestartAdapter:
        return MtkUfsInitialize(ext) ? ScsiAdapterControlSuccess : ScsiAdapterControlUnsuccessful;
    default:
        return ScsiAdapterControlUnsuccessful;
    }
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    HW_INITIALIZATION_DATA init;
    zero_mem(&init, sizeof(init));

    init.HwInitializationDataSize = sizeof(init);
    init.AdapterInterfaceType     = Internal; /* Storport uses Internal (0) for ACPI/SoC UFS */
    init.HwInitialize             = MtkUfsInitialize;
    init.HwStartIo                = MtkUfsStartIo;
    init.HwInterrupt              = MtkUfsInterrupt;
    init.HwFindAdapter            = (PVOID)MtkUfsFindAdapter;
    init.HwResetBus               = MtkUfsResetBus;
    init.HwAdapterControl         = MtkUfsAdapterControl;
    init.DeviceExtensionSize      = sizeof(MTKUFS_DEV_EXT);
    init.SpecificLuExtensionSize  = 0;
    init.SrbExtensionSize         = 0;
    init.NumberOfAccessRanges     = 1;
    init.MapBuffers               = STOR_MAP_ALL_BUFFERS_INCLUDING_READ_WRITE;
    init.NeedPhysicalAddresses    = TRUE;
    init.AutoRequestSense         = TRUE;
    init.TaggedQueuing            = TRUE;
    init.MultipleRequestPerLu     = TRUE;
    init.FeatureSupport           = STOR_FEATURE_ADAPTER_NOT_REQUIRE_IO_PORT |
                                    STOR_FEATURE_SET_ADAPTER_INTERFACE_TYPE;

    ULONG status = StorPortInitialize(DriverObject, RegistryPath, &init, NULL);
    {
        char b[64], *p = b;
        p = mtk_append_str(p, "ufs: StorPortInit=0x");
        p = mtk_append_hex(p, status, 8);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }
    DbgPrint("mtkufs: DriverEntry StorPortInitialize -> 0x%x\n", status);
    return (NTSTATUS)status;
}

__declspec(dllexport) const void * const g_MtkRelocAnchor = (const void *)&DriverEntry;
