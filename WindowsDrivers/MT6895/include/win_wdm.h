/*
 * Minimal Windows 11 ARM64 (AArch64) WDM / Storport / HIDClass / BattC header
 * Verified against 64-bit Windows 10/11 (26100) kernel ABI.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

typedef uint8_t   UCHAR, BOOLEAN, *PUCHAR, *PBOOLEAN;
typedef int8_t    CHAR, CCHAR, *PCHAR;
typedef uint16_t  USHORT, WCHAR, *PUSHORT, *PWCHAR, *PWSTR;
typedef int16_t   SHORT, CSHORT;
typedef uint32_t  ULONG, *PULONG;
typedef int32_t   LONG, NTSTATUS, *PLONG;
typedef uint64_t  ULONGLONG, ULONG_PTR, SIZE_T, KAFFINITY, *PULONGLONG, *PULONG_PTR, *PSIZE_T;
typedef int64_t   LONGLONG, LONG_PTR, *PLONGLONG;
typedef void      VOID, *PVOID;
typedef const void *PCVOID;
typedef const WCHAR *PCWSTR;
typedef UCHAR     KIRQL, *PKIRQL;
typedef CCHAR     KPROCESSOR_MODE;
typedef ULONG     DEVICE_TYPE;
typedef ULONG     ACCESS_MASK;
typedef ULONG     SECURITY_INFORMATION;

#ifndef TRUE
#define TRUE  1
#define FALSE 0
#endif
#ifndef NULL
#define NULL ((void *)0)
#endif

#define NTAPI
#define WINAPI
#define DECLSPEC_IMPORT __declspec(dllimport)
#define DECLSPEC_ALIGN(x) __attribute__((aligned(x)))
#define POINTER_ALIGNMENT __attribute__((aligned(8)))

#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define STATUS_SUCCESS                    ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                    ((NTSTATUS)0x00000103L)
#define STATUS_BUFFER_OVERFLOW            ((NTSTATUS)0x80000005L)
#define STATUS_NO_MORE_ENTRIES            ((NTSTATUS)0x8000001AL)
#define STATUS_UNSUCCESSFUL               ((NTSTATUS)0xC0000001L)
#define STATUS_NOT_IMPLEMENTED            ((NTSTATUS)0xC0000002L)
#define STATUS_INVALID_PARAMETER          ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE             ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST     ((NTSTATUS)0xC0000010L)
#define STATUS_BUFFER_TOO_SMALL           ((NTSTATUS)0xC0000023L)
#define STATUS_INSUFFICIENT_RESOURCES     ((NTSTATUS)0xC000009AL)
#define STATUS_NOT_SUPPORTED              ((NTSTATUS)0xC00000BBL)
#define STATUS_DEVICE_DATA_ERROR          ((NTSTATUS)0xC000009CL)
#define STATUS_CANCELLED                  ((NTSTATUS)0xC0000120L)
#define STATUS_IO_TIMEOUT                 ((NTSTATUS)0xC00000B5L)
#define STATUS_NO_SUCH_BATTERY            ((NTSTATUS)0xC000000EL)

typedef union _LARGE_INTEGER {
    struct {
        ULONG LowPart;
        LONG  HighPart;
    };
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER, PHYSICAL_ADDRESS, *PPHYSICAL_ADDRESS, STOR_PHYSICAL_ADDRESS;

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct _UNICODE_STRING {
    USHORT Length;
    USHORT MaximumLength;
    PWSTR  Buffer;
} UNICODE_STRING, *PUNICODE_STRING;
typedef const UNICODE_STRING *PCUNICODE_STRING;

typedef struct _GUID {
    ULONG  Data1;
    USHORT Data2;
    USHORT Data3;
    UCHAR  Data4[8];
} GUID, *PGUID;

typedef struct _IO_STATUS_BLOCK {
    union {
        NTSTATUS Status;
        PVOID    Pointer;
    };
    ULONG_PTR Information;
} IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

typedef struct _DISPATCHER_HEADER {
    UCHAR  Type;
    UCHAR  Signalling;
    UCHAR  Size;
    UCHAR  Reserved1;
    LONG   SignalState;
    LIST_ENTRY WaitListHead;
} DISPATCHER_HEADER;

typedef struct _KEVENT {
    DISPATCHER_HEADER Header;
} KEVENT, *PKEVENT;

typedef enum _EVENT_TYPE {
    NotificationEvent = 0,
    SynchronizationEvent = 1
} EVENT_TYPE;

typedef enum _KWAIT_REASON {
    Executive = 0
} KWAIT_REASON;

typedef enum _MODE {
    KernelMode = 0,
    UserMode = 1
} MODE;

typedef enum _MEMORY_CACHING_TYPE {
    MmNonCached = 0,
    MmCached = 1,
    MmWriteCombined = 2
} MEMORY_CACHING_TYPE;

typedef enum _POOL_TYPE {
    NonPagedPool = 0,
    PagedPool = 1,
    NonPagedPoolNx = 512
} POOL_TYPE;

typedef enum _INTERFACE_TYPE {
    InterfaceTypeUndefined = -1,
    Internal = 0,
    Isa = 1,
    Eisa = 2,
    MicroChannel = 3,
    TurboChannel = 4,
    PCIBus = 5,
    ACPIBus = 15
} INTERFACE_TYPE;

typedef enum _KINTERRUPT_MODE {
    LevelSensitive = 0,
    Latched = 1
} KINTERRUPT_MODE;

typedef enum _DMA_WIDTH {
    Width8Bits = 0,
    Width16Bits = 1,
    Width32Bits = 2,
    Width64Bits = 3
} DMA_WIDTH;

typedef enum _DMA_SPEED {
    Compatible = 0,
    TypeA = 1,
    TypeB = 2,
    TypeC = 3,
    TypeF = 4
} DMA_SPEED;

typedef struct _KDEVICE_QUEUE {
    CSHORT Type;
    CSHORT Size;
    LIST_ENTRY DeviceListHead;
    ULONG_PTR Lock;
    BOOLEAN Busy;
    UCHAR Reserved[7];
} KDEVICE_QUEUE;

typedef struct _KDEVICE_QUEUE_ENTRY {
    LIST_ENTRY DeviceListEntry;
    ULONG SortKey;
    BOOLEAN Inserted;
} KDEVICE_QUEUE_ENTRY;

typedef struct _KDPC {
    ULONG TargetInfoAsUlong;
    UCHAR Type;
    UCHAR Importance;
    volatile USHORT Number;
    LIST_ENTRY DpcListEntry;
    PVOID ProcessorHistory;
    PVOID DeferredRoutine;
    PVOID DeferredContext;
    PVOID SystemArgument1;
    PVOID SystemArgument2;
    PVOID DpcData;
} KDPC, *PKDPC;

typedef struct _WAIT_CONTEXT_BLOCK {
    union {
        KDEVICE_QUEUE_ENTRY WaitQueueEntry;
        struct {
            LIST_ENTRY DmaWaitEntry;
            ULONG NumberOfChannels;
            ULONG SyncCallback;
        };
    };
    PVOID DeviceRoutine;
    PVOID DeviceContext;
    ULONG NumberOfMapRegisters;
    PVOID DeviceObject;
    PVOID CurrentIrp;
    PKDPC BufferChainingDpc;
} WAIT_CONTEXT_BLOCK;

typedef struct _KAPC {
    UCHAR Type;
    UCHAR SpareByte0;
    UCHAR Size;
    UCHAR SpareByte1;
    ULONG SpareLong0;
    PVOID Thread;
    LIST_ENTRY ApcListEntry;
    PVOID KernelRoutine;
    PVOID RundownRoutine;
    PVOID NormalRoutine;
    PVOID NormalContext;
    PVOID SystemArgument1;
    PVOID SystemArgument2;
    CCHAR ApcStateIndex;
    KPROCESSOR_MODE ApcMode;
    BOOLEAN Inserted;
} KAPC;

struct _DRIVER_OBJECT;
struct _DEVICE_OBJECT;
struct _IRP;
struct _IO_STACK_LOCATION;
struct _MDL;

typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef VOID     (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef VOID     (*PDRIVER_CANCEL)(struct _DEVICE_OBJECT *, struct _IRP *);

#define IRP_MJ_CREATE                   0x00
#define IRP_MJ_CLOSE                    0x02
#define IRP_MJ_READ                     0x03
#define IRP_MJ_WRITE                    0x04
#define IRP_MJ_DEVICE_CONTROL           0x0E
#define IRP_MJ_INTERNAL_DEVICE_CONTROL  0x0F
#define IRP_MJ_POWER                    0x16
#define IRP_MJ_SYSTEM_CONTROL           0x17
#define IRP_MJ_PNP                      0x1B
#define IRP_MJ_MAXIMUM_FUNCTION         0x1B

#define IRP_MN_START_DEVICE             0x00
#define IRP_MN_QUERY_REMOVE_DEVICE      0x01
#define IRP_MN_REMOVE_DEVICE            0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE     0x03
#define IRP_MN_STOP_DEVICE              0x04
#define IRP_MN_QUERY_STOP_DEVICE        0x05
#define IRP_MN_CANCEL_STOP_DEVICE       0x06
#define IRP_MN_QUERY_CAPABILITIES       0x09
#define IRP_MN_QUERY_PNP_DEVICE_STATE   0x14
#define IRP_MN_SURPRISE_REMOVAL         0x17

#define DO_BUFFERED_IO                  0x00000004
#define DO_DIRECT_IO                    0x00000010
#define DO_DEVICE_INITIALIZING          0x00000080
#define DO_POWER_PAGABLE                0x00002000

#define FILE_DEVICE_BATTERY             0x00000029
#define FILE_DEVICE_UNKNOWN             0x00000022
#define FILE_DEVICE_KEYBOARD            0x0000000B
#define FILE_AUTOGENERATED_DEVICE_NAME  0x00000080
#define FILE_DEVICE_SECURE_OPEN         0x00000100

#define IO_NO_INCREMENT                 0

typedef struct _DRIVER_EXTENSION {
    struct _DRIVER_OBJECT *DriverObject;
    PDRIVER_ADD_DEVICE     AddDevice;
    ULONG                  Count;
    UNICODE_STRING         ServiceKeyName;
} DRIVER_EXTENSION, *PDRIVER_EXTENSION;

typedef struct _DRIVER_OBJECT {
    CSHORT            Type;
    CSHORT            Size;
    struct _DEVICE_OBJECT *DeviceObject;
    ULONG             Flags;
    PVOID             DriverStart;
    ULONG             DriverSize;
    PVOID             DriverSection;
    PDRIVER_EXTENSION DriverExtension;
    UNICODE_STRING    DriverName;
    PUNICODE_STRING   HardwareDatabase;
    PVOID             FastIoDispatch;
    PVOID             DriverInit;
    PVOID             DriverStartIo;
    PDRIVER_UNLOAD    DriverUnload;
    PDRIVER_DISPATCH  MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct DECLSPEC_ALIGN(16) _DEVICE_OBJECT {
    CSHORT         Type;
    USHORT         Size;
    LONG           ReferenceCount;
    PDRIVER_OBJECT DriverObject;
    struct _DEVICE_OBJECT *NextDevice;
    struct _DEVICE_OBJECT *AttachedDevice;
    struct _IRP   *CurrentIrp;
    PVOID          Timer;
    ULONG          Flags;
    ULONG          Characteristics;
    volatile PVOID Vpb;
    PVOID          DeviceExtension;
    DEVICE_TYPE    DeviceType;
    CCHAR          StackSize;
    union {
        LIST_ENTRY         ListEntry;
        WAIT_CONTEXT_BLOCK Wcb;
    } Queue;
    ULONG          AlignmentRequirement;
    KDEVICE_QUEUE  DeviceQueue;
    KDPC           Dpc;
    ULONG          ActiveThreadCount;
    PVOID          SecurityDescriptor;
    KEVENT         DeviceLock;
    USHORT         SectorSize;
    USHORT         Spare1;
    PVOID          DeviceObjectExtension;
    PVOID          Reserved;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

#pragma pack(push, 4)
#define CmResourceTypeNull      0
#define CmResourceTypePort      1
#define CmResourceTypeInterrupt 2
#define CmResourceTypeMemory    3

typedef struct _CM_PARTIAL_RESOURCE_DESCRIPTOR {
    UCHAR  Type;
    UCHAR  ShareDisposition;
    USHORT Flags;
    union {
        struct {
            PHYSICAL_ADDRESS Start;
            ULONG            Length;
        } Memory;
        struct {
            USHORT    Level;
            USHORT    Group;
            ULONG     Vector;
            KAFFINITY Affinity;
        } Interrupt;
        struct {
            ULONG Data[4];
        } Raw;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;

typedef struct _CM_PARTIAL_RESOURCE_LIST {
    USHORT Version;
    USHORT Revision;
    ULONG  Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR PartialDescriptors[1];
} CM_PARTIAL_RESOURCE_LIST, *PCM_PARTIAL_RESOURCE_LIST;

typedef struct _CM_FULL_RESOURCE_DESCRIPTOR {
    INTERFACE_TYPE InterfaceType;
    ULONG BusNumber;
    CM_PARTIAL_RESOURCE_LIST PartialResourceList;
} CM_FULL_RESOURCE_DESCRIPTOR, *PCM_FULL_RESOURCE_DESCRIPTOR;

typedef struct _CM_RESOURCE_LIST {
    ULONG Count;
    CM_FULL_RESOURCE_DESCRIPTOR List[1];
} CM_RESOURCE_LIST, *PCM_RESOURCE_LIST;
#pragma pack(pop)

typedef struct _IO_STACK_LOCATION {
    UCHAR MajorFunction;
    UCHAR MinorFunction;
    UCHAR Flags;
    UCHAR Control;
    union {
        struct {
            ULONG OutputBufferLength;
            ULONG POINTER_ALIGNMENT InputBufferLength;
            ULONG POINTER_ALIGNMENT IoControlCode;
            PVOID Type3InputBuffer;
        } DeviceIoControl;
        struct {
            PCM_RESOURCE_LIST AllocatedResources;
            PCM_RESOURCE_LIST AllocatedResourcesTranslated;
        } StartDevice;
        struct {
            PVOID Argument1;
            PVOID Argument2;
            PVOID Argument3;
            PVOID Argument4;
        } Others;
    } Parameters;
    PDEVICE_OBJECT         DeviceObject;
    PVOID                  FileObject;
    PIO_COMPLETION_ROUTINE CompletionRoutine;
    PVOID                  Context;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct DECLSPEC_ALIGN(16) _IRP {
    CSHORT        Type;
    USHORT        Size;
    struct _MDL  *MdlAddress;
    ULONG         Flags;
    union {
        struct _IRP  *MasterIrp;
        volatile LONG IrpCount;
        PVOID         SystemBuffer;
    } AssociatedIrp;
    LIST_ENTRY      ThreadListEntry;
    IO_STATUS_BLOCK IoStatus;
    KPROCESSOR_MODE RequestorMode;
    BOOLEAN         PendingReturned;
    CHAR            StackCount;
    CHAR            CurrentLocation;
    BOOLEAN         Cancel;
    KIRQL           CancelIrql;
    CCHAR           ApcEnvironment;
    UCHAR           AllocationFlags;
    PIO_STATUS_BLOCK UserIosb;
    PKEVENT         UserEvent;
    union {
        struct {
            PVOID UserApcRoutine;
            PVOID UserApcContext;
        } AsynchronousParameters;
        LARGE_INTEGER AllocationSize;
    } Overlay;
    volatile PDRIVER_CANCEL CancelRoutine;
    PVOID           UserBuffer;
    union {
        struct {
            union {
                KDEVICE_QUEUE_ENTRY DeviceQueueEntry;
                struct {
                    PVOID DriverContext[4];
                };
            };
            PVOID Thread;
            PCHAR AuxiliaryBuffer;
            struct {
                LIST_ENTRY ListEntry;
                union {
                    PIO_STACK_LOCATION CurrentStackLocation;
                    ULONG              PacketType;
                };
            };
            PVOID OriginalFileObject;
        } Overlay;
        KAPC  Apc;
        PVOID CompletionKey;
    } Tail;
} IRP, *PIRP;

_Static_assert(offsetof(DRIVER_OBJECT, MajorFunction) == 0x70, "DRIVER_OBJECT.MajorFunction offset mismatch");
_Static_assert(offsetof(DEVICE_OBJECT, DeviceExtension) == 0x40, "DEVICE_OBJECT.DeviceExtension offset mismatch");
_Static_assert(offsetof(IRP, Tail.Overlay.CurrentStackLocation) == 0xB8, "IRP.CurrentStackLocation offset mismatch");

#define SL_INVOKE_ON_CANCEL  0x20
#define SL_INVOKE_ON_SUCCESS 0x40
#define SL_INVOKE_ON_ERROR   0x80
#define SL_PENDING_RETURNED  0x01

static inline PIO_STACK_LOCATION IoGetCurrentIrpStackLocation(PIRP Irp) {
    return Irp->Tail.Overlay.CurrentStackLocation;
}
static inline PIO_STACK_LOCATION IoGetNextIrpStackLocation(PIRP Irp) {
    return Irp->Tail.Overlay.CurrentStackLocation - 1;
}
static inline VOID IoSkipCurrentIrpStackLocation(PIRP Irp) {
    Irp->CurrentLocation++;
    Irp->Tail.Overlay.CurrentStackLocation++;
}
static inline VOID IoCopyCurrentIrpStackLocationToNext(PIRP Irp) {
    PIO_STACK_LOCATION cur = IoGetCurrentIrpStackLocation(Irp);
    PIO_STACK_LOCATION nxt = IoGetNextIrpStackLocation(Irp);
    nxt->MajorFunction = cur->MajorFunction;
    nxt->MinorFunction = cur->MinorFunction;
    nxt->Flags         = cur->Flags;
    nxt->Parameters    = cur->Parameters;
    nxt->FileObject    = cur->FileObject;
}
static inline VOID IoSetCompletionRoutine(
    PIRP Irp, PIO_COMPLETION_ROUTINE Routine, PVOID Context,
    BOOLEAN InvokeOnSuccess, BOOLEAN InvokeOnError, BOOLEAN InvokeOnCancel)
{
    PIO_STACK_LOCATION nxt = IoGetNextIrpStackLocation(Irp);
    nxt->CompletionRoutine = Routine;
    nxt->Context = Context;
    nxt->Control = 0;
    if (InvokeOnSuccess) nxt->Control |= SL_INVOKE_ON_SUCCESS;
    if (InvokeOnError)   nxt->Control |= SL_INVOKE_ON_ERROR;
    if (InvokeOnCancel)  nxt->Control |= SL_INVOKE_ON_CANCEL;
}
static inline VOID IoMarkIrpPending(PIRP Irp) {
    IoGetCurrentIrpStackLocation(Irp)->Control |= SL_PENDING_RETURNED;
}

typedef ULONG_PTR KSPIN_LOCK, *PKSPIN_LOCK;
typedef VOID (*PKSTART_ROUTINE)(PVOID StartContext);

typedef struct _OBJECT_ATTRIBUTES {
    ULONG           Length;
    PVOID           RootDirectory;
    PUNICODE_STRING ObjectName;
    ULONG           Attributes;
    PVOID           SecurityDescriptor;
    PVOID           SecurityQualityOfService;
} OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;

/* ntoskrnl.exe imports */
DECLSPEC_IMPORT ULONG    DbgPrint(const char *Format, ...);
DECLSPEC_IMPORT PVOID    MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType);
DECLSPEC_IMPORT VOID     MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes);
DECLSPEC_IMPORT PVOID    ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag);
DECLSPEC_IMPORT VOID     ExFreePoolWithTag(PVOID P, ULONG Tag);
DECLSPEC_IMPORT VOID     KeInitializeEvent(PKEVENT Event, EVENT_TYPE Type, BOOLEAN State);
DECLSPEC_IMPORT LONG     KeSetEvent(PKEVENT Event, LONG Increment, BOOLEAN Wait);
DECLSPEC_IMPORT NTSTATUS KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout);
DECLSPEC_IMPORT NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Interval);
DECLSPEC_IMPORT VOID     KeStallExecutionProcessor(ULONG MicroSeconds);
DECLSPEC_IMPORT VOID     KeInitializeSpinLock(PKSPIN_LOCK SpinLock);
DECLSPEC_IMPORT KIRQL    KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock);
DECLSPEC_IMPORT VOID     KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql);
DECLSPEC_IMPORT NTSTATUS IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject);
DECLSPEC_IMPORT VOID     IoDeleteDevice(PDEVICE_OBJECT DeviceObject);
DECLSPEC_IMPORT PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice);
DECLSPEC_IMPORT VOID     IoDetachDevice(PDEVICE_OBJECT TargetDevice);
DECLSPEC_IMPORT NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp);
DECLSPEC_IMPORT VOID     IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost);
DECLSPEC_IMPORT VOID     PoStartNextPowerIrp(PIRP Irp);
DECLSPEC_IMPORT NTSTATUS PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp);
DECLSPEC_IMPORT NTSTATUS PsCreateSystemThread(PVOID *ThreadHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes, PVOID ProcessHandle, PVOID ClientId, PKSTART_ROUTINE StartRoutine, PVOID StartContext);
DECLSPEC_IMPORT NTSTATUS PsTerminateSystemThread(NTSTATUS ExitStatus);
DECLSPEC_IMPORT NTSTATUS ZwCreateFile(
    PVOID *FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
    PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
    ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions, PVOID EaBuffer, ULONG EaLength);
DECLSPEC_IMPORT NTSTATUS ZwWriteFile(
    PVOID FileHandle, PVOID Event, PVOID ApcRoutine, PVOID ApcContext,
    PIO_STATUS_BLOCK IoStatusBlock, PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset, PULONG Key);
DECLSPEC_IMPORT NTSTATUS ZwClose(PVOID Handle);
DECLSPEC_IMPORT NTSTATUS ObReferenceObjectByHandle(PVOID Handle, ACCESS_MASK DesiredAccess, PVOID ObjectType, KPROCESSOR_MODE AccessMode, PVOID *Object, PVOID HandleInformation);
DECLSPEC_IMPORT VOID     ObfDereferenceObject(PVOID Object);
DECLSPEC_IMPORT VOID     RtlInitUnicodeString(PUNICODE_STRING DestinationString, PCWSTR SourceString);

/* PASSIVE_LEVEL kernel log helper: appends ASCII string to \??\X:\MT6895-Drivers\klog.txt */
static inline void mtk_klog(const char *msg) {
    static const WCHAR log_path[] = L"\\??\\X:\\MT6895-Drivers\\klog.txt";
    UNICODE_STRING us;
    us.Buffer = (PWSTR)log_path;
    us.Length = (USHORT)(sizeof(log_path) - sizeof(WCHAR));
    us.MaximumLength = (USHORT)sizeof(log_path);

    OBJECT_ATTRIBUTES oa;
    oa.Length = sizeof(oa);
    oa.RootDirectory = NULL;
    oa.ObjectName = &us;
    oa.Attributes = 0x00000240u; /* OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE */
    oa.SecurityDescriptor = NULL;
    oa.SecurityQualityOfService = NULL;

    PVOID h = NULL;
    IO_STATUS_BLOCK iosb;
    iosb.Status = 0;
    iosb.Information = 0;
    /* FILE_APPEND_DATA (4) | SYNCHRONIZE (0x00100000), FILE_OPEN_IF (3), FILE_SYNCHRONOUS_IO_NONALERT (0x20) */
    NTSTATUS st = ZwCreateFile(&h, 0x00100004u, &oa, &iosb, NULL, 0x80u, 0x3u, 3u, 0x20u, NULL, 0);
    if (!NT_SUCCESS(st) || !h) return;

    ULONG len = 0;
    while (msg[len]) len++;
    LARGE_INTEGER off;
    off.QuadPart = -1; /* append */
    ZwWriteFile(h, NULL, NULL, NULL, &iosb, (PVOID)msg, len, &off, NULL);
    ZwClose(h);
}

static inline char *mtk_append_str(char *p, const char *s) {
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static inline char *mtk_append_hex(char *p, uint32_t v, int digits) {
    static const char hx[] = "0123456789ABCDEF";
    for (int i = digits - 1; i >= 0; i--) {
        *p++ = hx[(v >> (i * 4)) & 0xFu];
    }
    *p = 0;
    return p;
}

#define IoCallDriver(dev, irp)       IofCallDriver((dev), (irp))
#define IoCompleteRequest(irp, pri)  IofCompleteRequest((irp), (pri))
#define KeAcquireSpinLock(l, irql)   (*(irql) = KeAcquireSpinLockRaiseToDpc(l))

/* ARM64 MMIO & barrier helpers */
static inline void dmb_sy(void) { __asm__ volatile("dmb sy" ::: "memory"); }
static inline void dsb_sy(void) { __asm__ volatile("dsb sy" ::: "memory"); }

static inline uint8_t mmio_read8(volatile void *base, uint32_t off) {
    uint8_t v = *(volatile uint8_t *)((uintptr_t)base + off);
    dmb_sy();
    return v;
}
static inline void mmio_write8(volatile void *base, uint32_t off, uint8_t val) {
    dmb_sy();
    *(volatile uint8_t *)((uintptr_t)base + off) = val;
    dmb_sy();
}
static inline uint16_t mmio_read16(volatile void *base, uint32_t off) {
    uint16_t v = *(volatile uint16_t *)((uintptr_t)base + off);
    dmb_sy();
    return v;
}
static inline void mmio_write16(volatile void *base, uint32_t off, uint16_t val) {
    dmb_sy();
    *(volatile uint16_t *)((uintptr_t)base + off) = val;
    dmb_sy();
}
static inline uint32_t mmio_read32(volatile void *base, uint32_t off) {
    uint32_t v = *(volatile uint32_t *)((uintptr_t)base + off);
    dmb_sy();
    return v;
}
static inline void mmio_write32(volatile void *base, uint32_t off, uint32_t val) {
    dmb_sy();
    *(volatile uint32_t *)((uintptr_t)base + off) = val;
    dmb_sy();
}
