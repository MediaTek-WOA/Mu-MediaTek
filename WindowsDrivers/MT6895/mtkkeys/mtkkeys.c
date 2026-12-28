/*
 * MediaTek MT6895 Hardware Buttons HID Miniport (mtkkeys.sys)
 * Matches ACPI\MTKK0001 (BAR 0: PMIF @ 0x1C804000, BAR 1: KPD @ 0x1C00E000).
 *
 * Reports native Windows HID Consumer Control + System Control events:
 *   - Volume Up   (KPD KP_MEM1 bit 0 == 0)         -> Consumer Usage 0xE9
 *   - Volume Down (MT6363 TOPSTATUS bit 3 == 0)    -> Consumer Usage 0xEA
 *   - Power       (MT6363 TOPSTATUS bit 1 == 0)    -> System Power Down 0x81
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include "win_wdm.h"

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
#pragma pack(pop)

#define HID_HID_DESCRIPTOR_TYPE         0x21
#define HID_REPORT_DESCRIPTOR_TYPE      0x22

#define IOCTL_HID_GET_DEVICE_DESCRIPTOR 0x000B0003u
#define IOCTL_HID_GET_REPORT_DESCRIPTOR 0x000B0007u
#define IOCTL_HID_READ_REPORT           0x000B000Bu
#define IOCTL_HID_ACTIVATE_DEVICE       0x000B001Fu
#define IOCTL_HID_DEACTIVATE_DEVICE     0x000B0023u
#define IOCTL_HID_GET_DEVICE_ATTRIBUTES 0x000B0027u

DECLSPEC_IMPORT NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION Registration);

/* PMIF SWINF2 & KPD registers (proven in MtkPmicKeysDiagDxe.c) */
#define PMIF_SWINF2_SEND    0x0880u
#define PMIF_SWINF2_RDATA   0x0894u
#define PMIF_SWINF2_RDY     0x08A4u
#define PMIF_SWINF2_STA     0x08A8u
#define PMIF_CMD_EXT_REG_LONG 3u
#define MT6363_SID          4u
#define MT6363_TOPSTATUS    0x1Eu
#define PMIC_POWER_BIT      0x02u
#define PMIC_VOLDOWN_BIT    0x08u

#define KP_MEM1             0x0004u

/* HID Report Descriptor:
 * Report ID 1 (2 bytes): Consumer Control -> bit 0 = Volume Up (0xE9), bit 1 = Volume Down (0xEA)
 * Report ID 2 (2 bytes): System Control   -> bit 0 = System Power Down (0x81)
 */
#define REPORT_ID_CONSUMER  1
#define REPORT_ID_SYSTEM    2

static const UCHAR g_KeysReportDescriptor[] = {
    /* Consumer Control (Volume Up / Down) */
    0x05, 0x0C,       /* Usage Page (Consumer) */
    0x09, 0x01,       /* Usage (Consumer Control) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, REPORT_ID_CONSUMER,
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x25, 0x01,       /*   Logical Maximum (1) */
    0x75, 0x01,       /*   Report Size (1) */
    0x95, 0x02,       /*   Report Count (2) */
    0x09, 0xE9,       /*   Usage (Volume Increment) */
    0x09, 0xEA,       /*   Usage (Volume Decrement) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */
    0x75, 0x06,       /*   Report Size (6) - padding */
    0x95, 0x01,       /*   Report Count (1) */
    0x81, 0x03,       /*   Input (Const, Var, Abs) */
    0xC0,             /* End Collection */

    /* Generic Desktop System Control (Power Button) */
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x80,       /* Usage (System Control) */
    0xA1, 0x01,       /* Collection (Application) */
    0x85, REPORT_ID_SYSTEM,
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x25, 0x01,       /*   Logical Maximum (1) */
    0x75, 0x01,       /*   Report Size (1) */
    0x95, 0x01,       /*   Report Count (1) */
    0x09, 0x81,       /*   Usage (System Power Down) */
    0x81, 0x02,       /*   Input (Data, Var, Abs) */
    0x75, 0x07,       /*   Report Size (7) - padding */
    0x95, 0x01,       /*   Report Count (1) */
    0x81, 0x03,       /*   Input (Const, Var, Abs) */
    0xC0              /* End Collection */
};

typedef struct _MTKKEYS_DEV_EXT {
    volatile void  *PmifBase;
    volatile void  *KpdBase;
    SIZE_T          PmifLen;
    SIZE_T          KpdLen;
    KSPIN_LOCK      Lock;
    PIRP            PendingReadIrp;
    KEVENT          StopEvent;
    PVOID           WorkerThread;
    BOOLEAN         Started;
    UCHAR           QueuedReport[2];
    BOOLEAN         HasQueued;
} MTKKEYS_DEV_EXT;

static void zero_mem(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    while (n--) *p++ = 0;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
}

static BOOLEAN SpmiReadTopStatus(volatile void *pmif, uint8_t *out)
{
    uint32_t st = mmio_read32(pmif, PMIF_SWINF2_STA);
    if (((st >> 1) & 0x7u) == 6u) {
        mmio_write32(pmif, PMIF_SWINF2_RDY, 1u);
        st = mmio_read32(pmif, PMIF_SWINF2_STA);
    }
    if (((st >> 1) & 0x7u) != 0u) return FALSE;

    uint32_t cmd = (PMIF_CMD_EXT_REG_LONG << 30) | (MT6363_SID << 24) | MT6363_TOPSTATUS;
    mmio_write32(pmif, PMIF_SWINF2_SEND, cmd);

    for (uint32_t t = 0; t < 2000; t++) {
        st = mmio_read32(pmif, PMIF_SWINF2_STA);
        if (((st >> 1) & 0x7u) == 6u) {
            *out = (uint8_t)(mmio_read32(pmif, PMIF_SWINF2_RDATA) & 0xFFu);
            mmio_write32(pmif, PMIF_SWINF2_RDY, 1u);
            return TRUE;
        }
        KeStallExecutionProcessor(5);
    }
    return FALSE;
}

static void KeysDeliver(MTKKEYS_DEV_EXT *ext, UCHAR reportId, UCHAR bits)
{
    KIRQL irql;
    PIRP irp = NULL;

    KeAcquireSpinLock(&ext->Lock, &irql);
    if (ext->PendingReadIrp != NULL) {
        irp = ext->PendingReadIrp;
        ext->PendingReadIrp = NULL;
    } else {
        ext->QueuedReport[0] = reportId;
        ext->QueuedReport[1] = bits;
        ext->HasQueued = TRUE;
    }
    KeReleaseSpinLock(&ext->Lock, irql);

    if (irp) {
        PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
        ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
        if (outLen >= 2 && irp->UserBuffer) {
            UCHAR *buf = (UCHAR *)irp->UserBuffer;
            buf[0] = reportId;
            buf[1] = bits;
            irp->IoStatus.Status = STATUS_SUCCESS;
            irp->IoStatus.Information = 2;
        } else {
            irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
            irp->IoStatus.Information = 0;
        }
        IoCompleteRequest(irp, IO_NO_INCREMENT);
    }
}

static VOID KeysWorkerThread(PVOID Context)
{
    MTKKEYS_DEV_EXT *ext = (MTKKEYS_DEV_EXT *)Context;
    UCHAR prevVol = 0;
    UCHAR prevPwr = 0;

    LARGE_INTEGER pollWait;
    pollWait.QuadPart = -200000LL; /* 20 ms */

    {
        uint8_t top0 = 0xFF;
        BOOLEAN ok = ext->PmifBase ? SpmiReadTopStatus(ext->PmifBase, &top0) : FALSE;
        uint16_t kpd0 = ext->KpdBase ? mmio_read16(ext->KpdBase, KP_MEM1) : 0xFFFF;
        char b[96], *p = b;
        p = mtk_append_str(p, "keys: spmi_ok="); p = mtk_append_hex(p, ok ? 1 : 0, 1);
        p = mtk_append_str(p, " top=0x"); p = mtk_append_hex(p, top0, 2);
        p = mtk_append_str(p, " kpd=0x"); p = mtk_append_hex(p, kpd0, 4);
        p = mtk_append_str(p, "\r\n");
        mtk_klog(b);
    }

    while (KeWaitForSingleObject(&ext->StopEvent, Executive, KernelMode, FALSE, &pollWait) == 0x102) {
        uint8_t top = 0xFF;
        uint16_t kpd = 0xFFFF;

        if (ext->PmifBase) SpmiReadTopStatus(ext->PmifBase, &top);
        if (ext->KpdBase)  kpd = mmio_read16(ext->KpdBase, KP_MEM1);

        UCHAR volUp   = ((kpd & 1u) == 0) ? 1u : 0u;
        UCHAR volDown = ((top & PMIC_VOLDOWN_BIT) == 0) ? 2u : 0u;
        UCHAR pwr     = ((top & PMIC_POWER_BIT) == 0) ? 1u : 0u;
        UCHAR vol     = (UCHAR)(volUp | volDown);

        if (vol != prevVol) {
            prevVol = vol;
            KeysDeliver(ext, REPORT_ID_CONSUMER, vol);
        }
        if (pwr != prevPwr) {
            prevPwr = pwr;
            KeysDeliver(ext, REPORT_ID_SYSTEM, pwr);
        }
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

static MTKKEYS_DEV_EXT *GetExt(PDEVICE_OBJECT DevObj) {
    return (MTKKEYS_DEV_EXT *)((PHID_DEVICE_EXTENSION)DevObj->DeviceExtension)->MiniDeviceExtension;
}
static PDEVICE_OBJECT GetLowerDev(PDEVICE_OBJECT DevObj) {
    return ((PHID_DEVICE_EXTENSION)DevObj->DeviceExtension)->NextDeviceObject;
}

static NTSTATUS SyncCompletion(PDEVICE_OBJECT DevObj, PIRP Irp, PVOID Ctx) {
    KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return (NTSTATUS)0xC0000016L;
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

static NTSTATUS KeysAddDevice(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT Fdo)
{
    MTKKEYS_DEV_EXT *ext = GetExt(Fdo);
    zero_mem(ext, sizeof(*ext));
    KeInitializeSpinLock(&ext->Lock);
    KeInitializeEvent(&ext->StopEvent, NotificationEvent, FALSE);
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static NTSTATUS KeysPnp(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    MTKKEYS_DEV_EXT *ext = GetExt(DevObj);

    if (sp->MinorFunction == IRP_MN_START_DEVICE) {
        NTSTATUS st = ForwardSync(DevObj, Irp);
        if (NT_SUCCESS(st)) {
            PCM_RESOURCE_LIST res = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
            int idx = 0;
            if (res && res->Count > 0) {
                PCM_PARTIAL_RESOURCE_LIST list = &res->List[0].PartialResourceList;
                for (ULONG i = 0; i < list->Count; i++) {
                    PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &list->PartialDescriptors[i];
                    if (d->Type == CmResourceTypeMemory) {
                        PVOID va = MmMapIoSpace(d->u.Memory.Start, d->u.Memory.Length, MmNonCached);
                        if (idx == 0) { ext->PmifBase = va; ext->PmifLen = d->u.Memory.Length; }
                        else if (idx == 1) { ext->KpdBase = va; ext->KpdLen = d->u.Memory.Length; }
                        idx++;
                    }
                }
            }
            PVOID th = NULL;
            st = PsCreateSystemThread(&th, 0x001F03FFu, NULL, NULL, NULL, KeysWorkerThread, ext);
            if (NT_SUCCESS(st)) {
                ObReferenceObjectByHandle(th, 0x001F03FFu, NULL, KernelMode, &ext->WorkerThread, NULL);
                ZwClose(th);
                ext->Started = TRUE;
            }
        }
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    }

    if (sp->MinorFunction == IRP_MN_REMOVE_DEVICE ||
        sp->MinorFunction == IRP_MN_SURPRISE_REMOVAL ||
        sp->MinorFunction == IRP_MN_STOP_DEVICE)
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
        if (ext->PmifBase) { MmUnmapIoSpace((PVOID)ext->PmifBase, ext->PmifLen); ext->PmifBase = NULL; }
        if (ext->KpdBase)  { MmUnmapIoSpace((PVOID)ext->KpdBase,  ext->KpdLen);  ext->KpdBase  = NULL; }
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(GetLowerDev(DevObj), Irp);
}

static NTSTATUS KeysPower(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(GetLowerDev(DevObj), Irp);
}

static NTSTATUS KeysInternalIoctl(PDEVICE_OBJECT DevObj, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    MTKKEYS_DEV_EXT *ext = GetExt(DevObj);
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
            desc->DescriptorList[0].wReportLength = (USHORT)sizeof(g_KeysReportDescriptor);
            info = sizeof(HID_DESCRIPTOR);
        }
        break;

    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        if (outLen < sizeof(g_KeysReportDescriptor)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            copy_mem(Irp->UserBuffer, g_KeysReportDescriptor, sizeof(g_KeysReportDescriptor));
            info = sizeof(g_KeysReportDescriptor);
        }
        break;

    case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
        if (outLen < sizeof(HID_DEVICE_ATTRIBUTES)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            PHID_DEVICE_ATTRIBUTES attr = (PHID_DEVICE_ATTRIBUTES)Irp->UserBuffer;
            zero_mem(attr, sizeof(*attr));
            attr->Size = sizeof(HID_DEVICE_ATTRIBUTES);
            attr->VendorID = 0x0E8D;
            attr->ProductID = 0x6895;
            attr->VersionNumber = 0x0100;
            info = sizeof(HID_DEVICE_ATTRIBUTES);
        }
        break;

    case IOCTL_HID_READ_REPORT: {
        KIRQL irql;
        BOOLEAN immediate = FALSE;
        UCHAR rep[2];

        KeAcquireSpinLock(&ext->Lock, &irql);
        if (ext->HasQueued) {
            rep[0] = ext->QueuedReport[0];
            rep[1] = ext->QueuedReport[1];
            ext->HasQueued = FALSE;
            immediate = TRUE;
        } else {
            IoMarkIrpPending(Irp);
            ext->PendingReadIrp = Irp;
        }
        KeReleaseSpinLock(&ext->Lock, irql);

        if (!immediate) return STATUS_PENDING;
        if (outLen >= 2 && Irp->UserBuffer) {
            copy_mem(Irp->UserBuffer, rep, 2);
            info = 2;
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

static NTSTATUS KeysPassThrough(PDEVICE_OBJECT DevObj, PIRP Irp) {
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(GetLowerDev(DevObj), Irp);
}

static VOID KeysUnload(PDRIVER_OBJECT DriverObject) { (void)DriverObject; }

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    HID_MINIDRIVER_REGISTRATION reg;
    zero_mem(&reg, sizeof(reg));

    DriverObject->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = KeysInternalIoctl;
    DriverObject->MajorFunction[IRP_MJ_PNP]                     = KeysPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER]                   = KeysPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL]          = KeysPassThrough;
    DriverObject->DriverExtension->AddDevice                    = KeysAddDevice;
    DriverObject->DriverUnload                                  = KeysUnload;

    reg.Revision            = HID_REVISION;
    reg.DriverObject        = DriverObject;
    reg.RegistryPath        = RegistryPath;
    reg.DeviceExtensionSize = sizeof(MTKKEYS_DEV_EXT);
    reg.DevicesArePolled    = FALSE;

    NTSTATUS st = HidRegisterMinidriver(&reg);
    DbgPrint("mtkkeys: DriverEntry -> 0x%x\n", st);
    return st;
}

__declspec(dllexport) const void * const g_MtkRelocAnchor = (const void *)&DriverEntry;
