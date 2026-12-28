#include <Uefi.h>
#include <PiDxe.h>
#include <Protocol/DevicePath.h>
#include <Protocol/UfsHostController.h>
#include <Protocol/UfsHostControllerPlatform.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/ArmSmcLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Protocol/GraphicsOutput.h>
#include <IndustryStandard/UfsHci.h>

#define ROTHKO_UFS_HCI_BASE       0x112B0000U
#define ROTHKO_UFS_PHY_BASE       0x112A0000U
#define ROTHKO_INFRA_BASE         0x10001000U

// RothkoSeg D (UFS26): pulse the UFS device once before the local HBA reset.
// Enable the dedicated UFS gates while retaining the LK clock source and dividers.
#define TOPCKGEN_BASE                 0x10000000U
#define ROTHKO_UFS_ENTRY_HOST_RESET   0
#define ROTHKO_UFS_DEVICE_RESET_SMC   1
#define ROTHKO_UFS_REFCLK_SMC         1

#define MTK_SIP_UFS_CONTROL       0xC2000276U
#define UFS_MTK_SIP_DEVICE_RESET  BIT1
#define UFS_MTK_SIP_CRYPTO_CTRL   BIT2
#define UFS_MTK_SIP_REFCLK        BIT3
#define UFS_SMC_OK                0U

#define UFS_UIC_DME_GET           0x01U
#define UFS_UIC_DME_SET           0x02U
#define UFS_PA_LOCALVERINFO       0x15A9U
#define UFS_PA_LOCAL_TX_LCC       0x155EU
#define UFS_PA_MAXTXSPEEDFAST     0x1521U
#define UFS_PA_ACTIVETXDATALANES  0x1560U
#define UFS_PA_TXPWRSTATUS        0x1567U
#define UFS_PA_TXGEAR             0x1568U
#define UFS_PA_PWRMODE            0x1571U
#define UFS_PA_TXTERMINATION      0x1569U
#define UFS_PA_MAXTXSPEEDSLOW     0x1522U
#define UFS_PA_HSSERIES           0x156AU
#define UFS_PA_RXTERMINATION      0x1584U
#define UFS_PA_ACTIVERXDATALANES  0x1580U
#define UFS_PA_RXPWRSTATUS        0x1582U
#define UFS_PA_RXGEAR             0x1583U
#define UFS_VS_DEBUGCLOCKENABLE   0xD0A1U
#define UFS_VS_SAVEPOWERCONTROL   0xD0A6U
#define UFS_VS_UNIPRO_POWERDOWN   0xD0A8U
#define UFS_SAVEPOWER_RX_SYMBOL_CLK_GATE  BIT0
#define UFS_SAVEPOWER_SYS_CLK_GATE        BIT2
#define UFS_SAVEPOWER_TX_CLK_GATE         BIT3
#define UFS_SAVEPOWER_DEEP_STALL          BIT6
#define UFS_DEBUGCLK_TX_SYMBOL_CLK_REQ_FORCE BIT5

#define INFRA_RST1_SET            0x130U
#define INFRA_RST2_SET            0x140U
#define INFRA_RST3_SET            0x150U
#define UFS_HCI_RST_BIT           BIT15
#define UFS_UNIPRO_RST_BIT        BIT7
#define UFS_CRYPTO_RST_BIT        BIT21

#define UFS_XOUFS_CTRL            0x140U
#define UFS_MTK_OPT_CTRL_0          0x160U
#define UFS_MTK_OPT_CTRL_0_DDR_MASK 0x7FFF00U
#define UFS_MTK_OPT_CTRL_0_DDR_VAL  0x453000U
//
// VS_DEBUGOMC is UniPro attribute 0xD09E (bit 4).  0xD0A1 below is
// VS_DEBUGCLOCKENABLE, which is a different attribute.
//
#define UFS_VS_DEBUGOMC             0xD09EU
#define UFS_VS_DEBUGOMC_MT6989      BIT4
#define UFS_REFCLK_CTRL           0x144U
#define UFS_REFCLK_REQUEST        BIT0
#define UFS_REFCLK_ACK            BIT1
#define UFS_REFCLK_TIMEOUT_US     3000U

#define MP_GLB_DIG_8C             0x008CU
#define FRC_PLL_ISO_EN            BIT8
#define PLL_ISO_EN                BIT9
#define FRC_PLL_PWR_ON            BIT10
#define PLL_PWR_ON                BIT11
#define MP_LN_DIG_RX_9C           0xA09CU
#define FSM_DIFZ_FRC              BIT18
#define MP_LN_DIG_RX_AC           0xA0ACU
#define FRC_RX_SQ_EN              BIT0
#define RX_SQ_EN                  BIT1
#define MP_LN_RX_44               0xB044U
#define FRC_CDR_PWR_ON            BIT17
#define CDR_PWR_ON                BIT18
#define FRC_CDR_ISO_EN            BIT19
#define CDR_ISO_EN                BIT20

#define UFS_HC_PRIVATE_SIGNATURE  SIGNATURE_32 ('R','U','F','S')

/* Hold each diagnostic milestone on screen long enough to photograph it. */
#define MTK_UFS_PHOTO_STALL_MS    0U

/*
 * AUTO_HIBERNATE_IDLE_TIMER: AUTO_HIBERNATE_TIMER [23:0] scaled by
 * 10^AUTO_HIBERNATE_SCALE [27:24].  Zero does not disable auto-hibernate, it
 * asks the link to hibernate the moment it goes idle, so every 4KB data
 * segment of a transfer pays a hibernate/exit handshake and throughput
 * collapses to ~0.6MB/s.  This is the value the kernel installs when the host
 * supports auto-hibernate (ufshcd_probe_hba(): timer 150, scale 3).
 */
#define ROTHKO_UFS_AHIT_DEFAULT   0U

/* UFSHCI register offsets and Interrupt Status fields used below. */
#define MTK_UFS_REG_HCS           0x30U
#define MTK_UFS_REG_IS            0x20U
#define MTK_UFS_IS_UPMCS          0x10U   /* UIC Power Mode Change Status */

/* UniPro power mode encoding: FAST_MODE is 1, PA_PWRMODE = RX << 4 | TX. */
#define MTK_UFS_PWRMODE_HS        0x11U
#define MTK_UFS_HSSERIES_B    2U

typedef struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} ROTHKO_UFS_DEVICE_PATH;

typedef struct {
  UINT32 Signature;
  EDKII_UFS_HOST_CONTROLLER_PROTOCOL Hc;
  EDKII_UFS_HC_PLATFORM_PROTOCOL Platform;
  EFI_HANDLE Handle;
  ROTHKO_UFS_DEVICE_PATH DevicePath;
} ROTHKO_UFS_PRIVATE;

#define PRIVATE_FROM_HC(a) CR (a, ROTHKO_UFS_PRIVATE, Hc, UFS_HC_PRIVATE_SIGNATURE)

#define ROTHKO_UFS_MAPPING_SIGNATURE SIGNATURE_32 ('R','U','M','P')

typedef struct {
  UINT32 Signature;
  VOID   *HostAddress;
  UINTN  Length;
  EDKII_UFS_HOST_CONTROLLER_OPERATION Operation;
} ROTHKO_UFS_MAPPING;

typedef struct {
  LIST_ENTRY Link;
  VOID *HostAddress;
  UINT64 Attributes;
} ROTHKO_UFS_ALLOCATION;

STATIC LIST_ENTRY mUfsAllocations = INITIALIZE_LIST_HEAD_VARIABLE (mUfsAllocations);

STATIC ROTHKO_UFS_PRIVATE *mPrivate;

STATIC
EFI_STATUS
EFIAPI
MtkUfsGetMmioBar (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  OUT UINTN *MmioBar
  )
{
  if (This == NULL || MmioBar == NULL) return EFI_INVALID_PARAMETER;
  *MmioBar = ROTHKO_UFS_HCI_BASE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsAllocateBuffer (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN EFI_ALLOCATE_TYPE Type,
  IN EFI_MEMORY_TYPE MemoryType,
  IN UINTN Pages,
  OUT VOID **HostAddress,
  IN UINT64 Attributes
  )
{
  EFI_PHYSICAL_ADDRESS Address;
  EFI_STATUS           Status;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR Descriptor;
  ROTHKO_UFS_ALLOCATION *Allocation;
  if (This == NULL || HostAddress == NULL || Pages == 0) return EFI_INVALID_PARAMETER;
  Address = 0xFFFFFFFFULL;
  Status = gBS->AllocatePages (AllocateMaxAddress, MemoryType, Pages, &Address);
#if defined (ROTHKO_UFS_LOG_HOLD25)
  if (EFI_ERROR (Status)) {
    Print (L"UFS25 DMA AllocatePages=%r pages=%lu\r\n", Status, Pages);
  }
#endif
  if (EFI_ERROR (Status)) {
    return EFI_OUT_OF_RESOURCES;
  }
  // The low RAM HOB deliberately carries only PRESENT/INITIALIZED/TESTED.
  // Publish Normal-NC capability for these DMA pages before requesting WC.
  // Keep the PHIT HOB unchanged: DXE's initial heap discovery depends on it.
  Status = gDS->GetMemorySpaceDescriptor (Address, &Descriptor);
  if (EFI_ERROR (Status)) {
    gBS->FreePages (Address, Pages);
    return Status;
  }
  Allocation = AllocatePool (sizeof (*Allocation));
  if (Allocation == NULL) {
    gBS->FreePages (Address, Pages);
    return EFI_OUT_OF_RESOURCES;
  }
  Allocation->HostAddress = (VOID *)(UINTN)Address;
  Allocation->Attributes = Descriptor.Attributes;
  Status = gDS->SetMemorySpaceCapabilities (
                  Address, EFI_PAGES_TO_SIZE (Pages),
                  Descriptor.Capabilities | EFI_MEMORY_WC | EFI_MEMORY_XP);
#if defined (ROTHKO_UFS_LOG_HOLD25)
  if (EFI_ERROR (Status)) {
    Print (L"UFS25 DMA capabilities=%r\r\n", Status);
  }
#endif
  if (!EFI_ERROR (Status)) {
    // WC is ARM Normal Non-Cacheable, so packed UPIUs allow unaligned access.
    // CpuDxe cleans the old WB mapping and publishes the new page attributes.
    Status = gDS->SetMemorySpaceAttributes (
                    Address, EFI_PAGES_TO_SIZE (Pages),
                    EFI_MEMORY_WC | EFI_MEMORY_XP);
  }
#if defined (ROTHKO_UFS_LOG_HOLD25)
  if (EFI_ERROR (Status)) {
    Print (L"UFS25 DMA Normal-NC attributes=%r address=%lx\r\n", Status, Address);
  }
#endif
  if (EFI_ERROR (Status)) {
    FreePool (Allocation);
    gBS->FreePages (Address, Pages);
    return Status;
  }
  InsertTailList (&mUfsAllocations, &Allocation->Link);
  DEBUG ((DEBUG_INFO, "MT6989 UFS: common buffer %lx pages=%lu Normal-NC\n", Address, Pages));
  *HostAddress = (VOID *)(UINTN)Address;
  ZeroMem (*HostAddress, EFI_PAGES_TO_SIZE (Pages));
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsFreeBuffer (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN UINTN Pages,
  IN VOID *HostAddress
  )
{
  LIST_ENTRY *Link;
  ROTHKO_UFS_ALLOCATION *Allocation;
  EFI_STATUS Status;
  if (This == NULL || HostAddress == NULL || Pages == 0) return EFI_INVALID_PARAMETER;
  for (Link = GetFirstNode (&mUfsAllocations);
       !IsNull (&mUfsAllocations, Link); Link = GetNextNode (&mUfsAllocations, Link)) {
    Allocation = BASE_CR (Link, ROTHKO_UFS_ALLOCATION, Link);
    if (Allocation->HostAddress == HostAddress) {
      Status = gDS->SetMemorySpaceAttributes (
                      (UINTN)HostAddress, EFI_PAGES_TO_SIZE (Pages), Allocation->Attributes);
      if (EFI_ERROR (Status)) return Status;
      RemoveEntryList (Link);
      FreePool (Allocation);
      return gBS->FreePages ((EFI_PHYSICAL_ADDRESS)(UINTN)HostAddress, Pages);
    }
  }
  return EFI_INVALID_PARAMETER;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsMap (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN EDKII_UFS_HOST_CONTROLLER_OPERATION Operation,
  IN VOID *HostAddress,
  IN OUT UINTN *NumberOfBytes,
  OUT EFI_PHYSICAL_ADDRESS *DeviceAddress,
  OUT VOID **Mapping
  )
{
  ROTHKO_UFS_MAPPING *MapInfo;

  if (This == NULL || HostAddress == NULL || NumberOfBytes == NULL ||
      DeviceAddress == NULL || Mapping == NULL) return EFI_INVALID_PARAMETER;

  MapInfo = AllocatePool (sizeof (*MapInfo));
  if (MapInfo == NULL) return EFI_OUT_OF_RESOURCES;
  MapInfo->Signature   = ROTHKO_UFS_MAPPING_SIGNATURE;
  MapInfo->HostAddress = HostAddress;
  MapInfo->Length      = *NumberOfBytes;
  MapInfo->Operation   = Operation;

  if (Operation == EdkiiUfsHcOperationBusMasterWrite) {
    // Preserve dirty bytes in partial boundary cache lines before DMA writes.
    WriteBackInvalidateDataCacheRange (HostAddress, *NumberOfBytes);
  } else {
    WriteBackDataCacheRange (HostAddress, *NumberOfBytes);
  }

  *DeviceAddress = (EFI_PHYSICAL_ADDRESS)(UINTN)HostAddress;
  *Mapping = MapInfo;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsUnmap (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN VOID *Mapping
  )
{
  ROTHKO_UFS_MAPPING *MapInfo;

  if (This == NULL) return EFI_INVALID_PARAMETER;
  MapInfo = (ROTHKO_UFS_MAPPING *)Mapping;
  if ((MapInfo == NULL) || (MapInfo->Signature != ROTHKO_UFS_MAPPING_SIGNATURE)) {
    return EFI_SUCCESS;
  }

  if (MapInfo->Operation == EdkiiUfsHcOperationBusMasterWrite) {
    InvalidateDataCacheRange (MapInfo->HostAddress, MapInfo->Length);
  }
  MapInfo->Signature = 0;
  FreePool (MapInfo);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsAllocateCommonBuffer (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN EFI_ALLOCATE_TYPE Type,
  IN EFI_MEMORY_TYPE MemoryType,
  IN UINTN Pages,
  OUT VOID **HostAddress,
  IN UINT64 Attributes
  )
{
  return MtkUfsAllocateBuffer (This, Type, MemoryType, Pages, HostAddress, Attributes);
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsFlush (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This
  )
{
  MemoryFence ();
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsRead (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH Width,
  IN UINT64 Offset,
  IN UINTN Count,
  IN OUT VOID *Buffer
  )
{
  UINTN Index;
  if (This == NULL || Buffer == NULL || Offset >= 0x2A00) return EFI_INVALID_PARAMETER;
  for (Index = 0; Index < Count; Index++) {
    switch (Width) {
      case EfiUfsHcWidthUint8:  ((UINT8 *)Buffer)[Index] = MmioRead8 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index); break;
      case EfiUfsHcWidthUint16: ((UINT16 *)Buffer)[Index] = MmioRead16 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 2); break;
      case EfiUfsHcWidthUint32: ((UINT32 *)Buffer)[Index] = MmioRead32 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 4); break;
      case EfiUfsHcWidthUint64: ((UINT64 *)Buffer)[Index] = MmioRead64 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 8); break;
      default: return EFI_INVALID_PARAMETER;
    }
  }
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsWrite (
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  IN EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH Width,
  IN UINT64 Offset,
  IN UINTN Count,
  IN OUT VOID *Buffer
  )
{
  UINTN Index;
  if (This == NULL || Buffer == NULL || Offset >= 0x2A00) return EFI_INVALID_PARAMETER;
  for (Index = 0; Index < Count; Index++) {
    switch (Width) {
      case EfiUfsHcWidthUint8:  MmioWrite8 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index, ((UINT8 *)Buffer)[Index]); break;
      case EfiUfsHcWidthUint16: MmioWrite16 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 2, ((UINT16 *)Buffer)[Index]); break;
      case EfiUfsHcWidthUint32: MmioWrite32 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 4, ((UINT32 *)Buffer)[Index]); break;
      case EfiUfsHcWidthUint64: MmioWrite64 (ROTHKO_UFS_HCI_BASE + (UINT32)Offset + Index * 8, ((UINT64 *)Buffer)[Index]); break;
      default: return EFI_INVALID_PARAMETER;
    }
  }
  MemoryFence ();
  return EFI_SUCCESS;
}

STATIC
UINTN
MtkUfsSmc (
  IN UINTN Command,
  IN UINTN Arg1,
  IN UINTN Arg2,
  OUT ARM_SMC_ARGS *Args OPTIONAL
  );

STATIC
VOID
MtkUfsStatusText (
  IN CONST CHAR16 *Text
  );

STATIC
VOID
MtkUfsClearHciErrors (
  VOID
  );

// MT6989 mphy-ver=1 skips the legacy PHY register sequence, not the
// independent UFSAO/UFSPDN gates. Preserve every TOPCKGEN parent/divider.
STATIC
EFI_STATUS
MtkUfsEnableInheritedClockGates (VOID)
{
  UINT32 ConfigBefore;
  UINT32 ConfigAfter;
  UINT32 AoStatus;
  UINT32 PdnStatus;

  ConfigBefore = MmioRead32 (TOPCKGEN_BASE + 0xC0);
  MmioWrite32 (0x112B8000U + 0xC, 0x30F);
  MmioWrite32 (0x112BB000U + 0xC, 0x2B);
  MemoryFence ();
  AoStatus = MmioRead32 (0x112B8004U);
  PdnStatus = MmioRead32 (0x112BB004U);
  ConfigAfter = MmioRead32 (TOPCKGEN_BASE + 0xC0);
  DEBUG ((DEBUG_ERROR, "K70U-UFS26: inherited CFG11=%08x -> %08x AO=%08x PDN=%08x; no frequency writes\n",
    ConfigBefore, ConfigAfter, AoStatus, PdnStatus));
  if (((AoStatus & 0x30F) != 0) || ((PdnStatus & 0x2B) != 0)) {
    return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC
VOID
MtkUfsResetAndEnable (VOID)
{
  MmioWrite32 (0x112BB048U, BIT2);
  MmioWrite32 (0x112BB048U, BIT1);
  MmioWrite32 (0x112BB048U, BIT0);
  MemoryFence ();
  MicroSecondDelay (100);
  MmioWrite32 (0x112BB04CU, BIT0);
  MmioWrite32 (0x112BB04CU, BIT1);
  MmioWrite32 (0x112BB04CU, BIT2);
  MemoryFence ();
}

STATIC
UINTN
MtkUfsSmc (
  IN UINTN Command,
  IN UINTN Arg1,
  IN UINTN Arg2,
  OUT ARM_SMC_ARGS *Args OPTIONAL
  );

STATIC
VOID
MtkUfsStatusText (
  IN CONST CHAR16 *Text
  );

STATIC
EFI_STATUS
MtkUfsRefClkOn (
  VOID
  )
{
  UINT32 Value;
  UINTN Elapsed;
  UINTN SmcStatus;

  // Linux: secure PRE_CHANGE notification, request / ACK, POST_CHANGE.
  // With the switch OFF retain existing MMIO request without faking SMC OK.
  if (ROTHKO_UFS_REFCLK_SMC) {
    SmcStatus = MtkUfsSmc (UFS_MTK_SIP_REFCLK, 1, 0, NULL);
    if (SmcStatus != UFS_SMC_OK) {
      DEBUG ((DEBUG_ERROR, "ROTHKO_R4_REFCLK_PRE_FAIL ret=0x%lx\n", SmcStatus));
      return EFI_DEVICE_ERROR;
    }
  } else {
    MtkUfsStatusText (L"ROTHKO_R4_REFCLK_SMC_SKIPPED\r\n");
  }

  MmioOr32 (ROTHKO_UFS_HCI_BASE + UFS_XOUFS_CTRL, BIT7);
  MmioOr32 (ROTHKO_UFS_HCI_BASE + UFS_REFCLK_CTRL, UFS_REFCLK_REQUEST);
  for (Elapsed = 0; Elapsed < UFS_REFCLK_TIMEOUT_US; Elapsed += 10) {
    Value = MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_REFCLK_CTRL);
    if (((Value & UFS_REFCLK_ACK) >> 1) ==
        (Value & UFS_REFCLK_REQUEST)) {
      /* Baseline ungating wait: 32-100 us depending on the device. */
      MicroSecondDelay (100);
      if (ROTHKO_UFS_REFCLK_SMC) {
        SmcStatus = MtkUfsSmc (UFS_MTK_SIP_REFCLK, 1, 1, NULL);
        if (SmcStatus != UFS_SMC_OK) {
          DEBUG ((DEBUG_ERROR, "ROTHKO_R4_REFCLK_POST_FAIL ret=0x%lx\n", SmcStatus));
          return EFI_DEVICE_ERROR;
        }
      }
      DEBUG ((DEBUG_ERROR, "ROTHKO_R4_REFCLK_ACK=0x%x\n", Value));
      return EFI_SUCCESS;
    }
    MicroSecondDelay (10);
  }
  if (ROTHKO_UFS_REFCLK_SMC) {
    // Mirror Linux's timeout unwind: POST_CHANGE, on=false. Do not
    // mistake a timeout for successful link clock establishment.
    MtkUfsSmc (UFS_MTK_SIP_REFCLK, 0, 1, NULL);
  }
  DEBUG ((DEBUG_ERROR, "ROTHKO_R4_REFCLK_ACK_TIMEOUT\n"));
  return EFI_TIMEOUT;
}

STATIC
EFI_STATUS
MtkUfsDeviceReset (
  VOID
  )
{
  UINTN SmcStatus;
  UINTN LowStatus;

  // UFS device RST_n is not the same as host HCI reset. In R3 this was
  // skipped but misleadingly reported as OK. Require an explicit opt-in.
  if (!ROTHKO_UFS_DEVICE_RESET_SMC) {
    MtkUfsStatusText (L"ROTHKO_R4_DEVICE_RESET_SKIPPED\r\n");
    return EFI_SUCCESS;
  }
  LowStatus = MtkUfsSmc (UFS_MTK_SIP_DEVICE_RESET, 0, 0, NULL);
  DEBUG ((DEBUG_ERROR, "ROTHKO_R4_DEVICE_RESET_LOW ret=0x%lx\n", LowStatus));
  MicroSecondDelay (10);

  // Always release RST_n, including when the assert call reports an error.
  SmcStatus = MtkUfsSmc (UFS_MTK_SIP_DEVICE_RESET, 1, 0, NULL);
  DEBUG ((DEBUG_ERROR, "ROTHKO_R4_DEVICE_RESET_HIGH ret=0x%lx\n", SmcStatus));
  if (SmcStatus != UFS_SMC_OK) {
    // The device may remain in reset; abort rather than link-starting.
    return EFI_DEVICE_ERROR;
  }
  MicroSecondDelay (100000);
  if (LowStatus != UFS_SMC_OK) {
    return EFI_DEVICE_ERROR;
  }
  MtkUfsStatusText (L"ROTHKO_R4_DEVICE_RESET_PULSE_OK\r\n");
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
MtkUfsOverrideInfo (
  IN EFI_HANDLE Controller,
  IN OUT EDKII_UFS_HC_INFO *Info
  )
{
  // MT6989 supports 64-bit DMA; do not truncate callers in high DRAM.
  DEBUG ((DEBUG_ERROR, "MT6989 UFS: HCI=%x CAP=%x DMA64 retained\n", Info->Version, Info->Capabilities));
  return EFI_SUCCESS;
}

STATIC
UINTN
MtkUfsSmc (
  IN UINTN Command,
  IN UINTN Arg1,
  IN UINTN Arg2,
  OUT ARM_SMC_ARGS *Args OPTIONAL
  )
{
  ARM_SMC_ARGS Local;

  ZeroMem (&Local, sizeof (Local));
  Local.Arg0 = MTK_SIP_UFS_CONTROL;
  Local.Arg1 = Command;
  Local.Arg2 = Arg1;
  Local.Arg3 = Arg2;
  DEBUG ((DEBUG_ERROR, "ROTHKO_R4_SIP_CALL cmd=0x%lx a2=0x%lx a3=0x%lx\n",
          Command, Arg1, Arg2));
  ArmCallSmc (&Local);
  DEBUG ((DEBUG_ERROR, "ROTHKO_R4_SIP_RETURN cmd=0x%lx a0=0x%lx\n",
          Command, Local.Arg0));
  if (Args != NULL) {
    CopyMem (Args, &Local, sizeof (Local));
  }
  return Local.Arg0;
}

/*
 * The first link bring-up prints the whole sequence.  Every later cycle comes
 * from the pass-thru driver's controller recovery, where the bring-up detail
 * only pushes the transfer diagnostics off the console.
 */
STATIC BOOLEAN  mMtkUfsQuiet         = FALSE;
STATIC BOOLEAN  mMtkUfsPowerPrepared = FALSE;

STATIC
VOID
MtkUfsStatusText (
  IN CONST CHAR16 *Text
  )
{
  if ((Text == NULL) || mMtkUfsQuiet) {
    return;
  }

  /* ConOut may not exist yet during DXE dispatch; DEBUG_ERROR reaches the
     FrameBuffer serial console directly. */
  DEBUG ((DEBUG_ERROR, "%s", Text));
}

STATIC
EFI_STATUS
MtkUfsExecUic (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface,
  IN UINT32 Opcode,
  IN UINT32 Arg1,
  IN UINT32 Arg2,
  OUT UINT32 *Result
  )
{
  EDKII_UIC_COMMAND Command;
  EFI_STATUS Status;

  if ((Interface == NULL) || (Interface->UfsExecUicCommand == NULL)) {
    return EFI_INVALID_PARAMETER;
  }
  Command.Opcode = Opcode;
  Command.Arg1 = Arg1;
  // For DME_SET, UICCMDARG2 is the RESULT field, not the data value.
  // MtkUfsExecUic() is called with DME_SET in this source revision.
  Command.Arg2 = 0;
  Command.Arg3 = Arg2;
  Status = Interface->UfsExecUicCommand (Interface, &Command);
  if (Result != NULL) {
    *Result = Command.Arg2;
  }
  return Status;
}

STATIC
EFI_STATUS
MtkUfsDmeGet (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface,
  IN UINT32 Mib,
  OUT UINT32 *Value
  )
{
  EDKII_UIC_COMMAND Command;
  EFI_STATUS Status;

  if ((Interface == NULL) || (Interface->UfsExecUicCommand == NULL) ||
      (Value == NULL)) {
    return EFI_INVALID_PARAMETER;
  }
  Command.Opcode = UFS_UIC_DME_GET;
  Command.Arg1   = Mib << 16;
  Command.Arg2   = 0;
  Command.Arg3   = 0;
  Status = Interface->UfsExecUicCommand (Interface, &Command);
  /* UFS HCI returns the DME GET value in UICCMDARG3, not ARG2. */
  *Value = Command.Arg3;
  return Status;
}

/**
  Print a UniPro attribute as a bit bar.  Hex digits in a photograph of a
  scrolling console are unreadable; the count of '#' is not.
**/
STATIC
VOID
MtkUfsDumpAttr (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface,
  IN CONST CHAR8                   *Name,
  IN UINT32                        Mib
  )
{
  UINT32  Value;
  CHAR8   Bar[9];
  UINTN   Index;

  Value = 0;
  MtkUfsDmeGet (Interface, Mib, &Value);
  for (Index = 0; Index < 8; Index++) {
    Bar[Index] = (CHAR8)(((Value >> Index) & 1) != 0 ? '#' : '.');
  }

  Bar[8] = '\0';
  DEBUG ((DEBUG_ERROR, "UFS MTK: %a=%u [%a]\n", Name, Value, Bar));
}

/**
  DME_SET of a local UniPro attribute.

  The value travels in UICCMDARG3, exactly like the result of DME_GET.  The
  generic MtkUfsExecUic() helper passes its argument through as ARG2, which
  the controller ignores, so every DME_SET routed through it has been writing
  zero.
**/
STATIC
EFI_STATUS
MtkUfsDmeSet (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface,
  IN CONST CHAR8                   *Name,
  IN UINT32                        Mib,
  IN UINT32                        Value
  )
{
  EDKII_UIC_COMMAND  Command;
  EFI_STATUS         Status;

  if ((Interface == NULL) || (Interface->UfsExecUicCommand == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  Command.Opcode = UFS_UIC_DME_SET;
  Command.Arg1   = Mib << 16;
  Command.Arg2   = 0;
  Command.Arg3   = Value;
  Status = Interface->UfsExecUicCommand (Interface, &Command);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "UFS MTK: set %a=%u rejected code=%u %r\n",
      Name,
      Value,
      Command.Arg2 & 0xFF,
      Status
      ));
  }

  return Status;
}

/**
  Negotiate two-lane HS Series B, falling back from G4 through G1.

  Nothing in the generic pass-thru driver does this, so the data path stays at
  roughly a megabyte per second and the Windows loader times out reading its
  image.  Mirrors ufshcd_change_power_mode(): the capability attributes are
  best-effort (several are read-only and rejected, which the kernel ignores
  too) and only the PA_PWRMODE change decides the outcome.
**/
STATIC
EFI_STATUS
MtkUfsChangePwrModeHs (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface
  )
{
  EFI_STATUS  Status;
  UINT32      Value;
  UINT32      Gear;
  UINTN       Wait;

  for (Gear = 4; Gear >= 1; Gear--) {
    MtkUfsDmeSet (Interface, "txgear", UFS_PA_TXGEAR, Gear);
    MtkUfsDmeSet (Interface, "rxgear", UFS_PA_RXGEAR, Gear);
    MtkUfsDmeSet (Interface, "txlanes", UFS_PA_ACTIVETXDATALANES, 2);
    MtkUfsDmeSet (Interface, "rxlanes", UFS_PA_ACTIVERXDATALANES, 2);
    MtkUfsDmeSet (Interface, "txterm", UFS_PA_TXTERMINATION, 1);
    MtkUfsDmeSet (Interface, "rxterm", UFS_PA_RXTERMINATION, 1);
    MtkUfsDmeSet (Interface, "hsseries", UFS_PA_HSSERIES, MTK_UFS_HSSERIES_B);

    /* FAST_MODE (1) in both nibbles: RX << 4 | TX. */
    MmioWrite32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_IS, MTK_UFS_IS_UPMCS);
    Status = MtkUfsDmeSet (Interface, "pwrmode", UFS_PA_PWRMODE, MTK_UFS_PWRMODE_HS);
    if (EFI_ERROR (Status)) {
      continue;
    }

    Wait = 0;
    while (Wait < 500) {
      Value = MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_IS);
      if ((Value & MTK_UFS_IS_UPMCS) != 0) {
        MmioWrite32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_IS, MTK_UFS_IS_UPMCS);
        break;
      }

      MicroSecondDelay (1000);
      Wait++;
    }

    if (Wait >= 500) {
      DEBUG ((DEBUG_ERROR, "ROTHKO-D2: HS-G%u-B pwr mode timed out\n", Gear));
      continue;
    }

    Value = (MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_HCS) >> 8) & 0x7;
    DEBUG ((DEBUG_ERROR, "ROTHKO-D2: HS-G%u-B lanes=2 upmcrs=%u\n", Gear, Value));
    if (Value == 1) {
      DEBUG ((DEBUG_ERROR, "D3 ms=%lu HS ready\n", GetTimeInNanoSecond (GetPerformanceCounter ()) / 1000000ULL));
      return EFI_SUCCESS;
    }
  }

  return EFI_DEVICE_ERROR;
}

STATIC
VOID
MtkUfsPause (
  IN UINTN Milliseconds
  )
{
  gBS->Stall ((UINTN)Milliseconds * 1000U);
}

#if 0
/**
  Baseline ufs_mtk_post_link(): enable the UniPro clock-gating features.
**/
STATIC
EFI_STATUS
MtkUfsPostLink (
  IN EDKII_UFS_HC_DRIVER_INTERFACE *Interface
  )
{
  EFI_STATUS Status;
  UINT32     Value;

  Status = MtkUfsDmeGet (Interface, UFS_VS_SAVEPOWERCONTROL, &Value);
  if (EFI_ERROR (Status)) return Status;
  Value |= UFS_SAVEPOWER_RX_SYMBOL_CLK_GATE |
           UFS_SAVEPOWER_SYS_CLK_GATE |
           UFS_SAVEPOWER_TX_CLK_GATE;
  Status = MtkUfsExecUic (Interface, UFS_UIC_DME_SET,
                          (UFS_VS_SAVEPOWERCONTROL << 16), Value, NULL);
  if (EFI_ERROR (Status)) return Status;

  Status = MtkUfsDmeGet (Interface, UFS_VS_DEBUGCLOCKENABLE, &Value);
  if (EFI_ERROR (Status)) return Status;
  Value &= ~UFS_DEBUGCLK_TX_SYMBOL_CLK_REQ_FORCE;
  return MtkUfsExecUic (Interface, UFS_UIC_DME_SET,
                        (UFS_VS_DEBUGCLOCKENABLE << 16), Value, NULL);
}
#endif

STATIC
EFI_STATUS
EFIAPI
MtkUfsCallback (
  IN EFI_HANDLE Controller,
  IN EDKII_UFS_HC_PLATFORM_CALLBACK_PHASE Phase,
  IN OUT VOID *Data
  )
{
  EDKII_UFS_HC_DRIVER_INTERFACE *Interface;
  EFI_STATUS Status;
  UINT32 Value;
  UINT32 VerifyValue;
  EFI_STATUS VerifyStatus;
  UINTN RtffOff, RtffOn;

  if (Data == NULL) return EFI_INVALID_PARAMETER;
  Interface = (EDKII_UFS_HC_DRIVER_INTERFACE *)Data;
  if (Phase == EdkiiUfsHcPostHce) {
    /* The HCE reset clears AHIT, so restore the idle timer after enabling. */
    MmioWrite32 (ROTHKO_UFS_HCI_BASE + 0x18, ROTHKO_UFS_AHIT_DEFAULT);
    if (!mMtkUfsQuiet) {
      DEBUG ((DEBUG_ERROR, "UFS MTK: PostHce AHIT=0x%x\n", MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x18)));
    }

    return EFI_SUCCESS;
  }
  if (Phase == EdkiiUfsHcPreHce) {
    DEBUG ((DEBUG_ERROR,
      "ROTHKO_R4_PREHCE_PRERESET hce=0x%x hcs=0x%x is=0x%x refclk=0x%x xoufs=0x%x\n",
      MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x34),
      MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_HCS),
      MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_IS),
      MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_REFCLK_CTRL),
      MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_XOUFS_CTRL)));
    Status = MtkUfsEnableInheritedClockGates ();
    if (EFI_ERROR (Status)) {
      return Status;
    }

    // Vendor init restores RTFF once. Link retries only reset the local HBA;
    // they must not cycle RTFF or the device on every HCE enable.
    if (!mMtkUfsPowerPrepared) {
      RtffOff = MtkUfsSmc (BIT9, 0, 0, NULL);
      RtffOn = MtkUfsSmc (BIT9, 1, 0, NULL);
      if (RtffOff != 0 || RtffOn != 0) return EFI_DEVICE_ERROR;
      Status = MtkUfsRefClkOn ();
      if (EFI_ERROR (Status)) return Status;
      DEBUG ((DEBUG_ERROR, "D3 ms=%lu reset\n", GetTimeInNanoSecond (GetPerformanceCounter ()) / 1000000ULL));
      Status = MtkUfsDeviceReset ();
      if (EFI_ERROR (Status)) {
        DEBUG ((DEBUG_ERROR, "ROTHKO_R4_DEVICE_RESET_ABORT %r\n", Status));
        return Status;
      }
      mMtkUfsPowerPrepared = TRUE;
    }
    MtkUfsResetAndEnable ();

    MmioWrite32 (ROTHKO_UFS_HCI_BASE + 0x18, ROTHKO_UFS_AHIT_DEFAULT);
    if (!mMtkUfsQuiet) {
      DEBUG ((DEBUG_ERROR, "UFS MTK: AHIT -> 0x%x\n", MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x18)));
    }

    /*
     * UEFI has no inline-crypto key setup.  Keep the MTK crypto engine off;
     * enabling it via SMC without configuring keys leaves the HCI in a host
     * error state and UTP query requests never complete.
     */
    MtkUfsStatusText (L"UFS MTK: crypto engine left off (no keys)\r\n");

    //
    // Linux ufs_mtk_hce_enable_notify(PRE_CHANGE): these vendor registers are
    // programmed BEFORE the host controller is enabled, because the HCE reset
    // clears them.  The register snapshot on this board showed 0x160 still at
    // 0x00553070 (DDR_EN field 0x55<<8) and 0x140 bit7 only being set after
    // HCE, while the MT6989 branch of the Linux driver wants the DDR_EN field
    // at 0x45<<8.
    //
    Value = MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_MTK_OPT_CTRL_0);
    DEBUG ((DEBUG_ERROR, "ROTHKO_UFS_OPT_CTRL0 before=0x%x\n", Value));
    Value &= ~UFS_MTK_OPT_CTRL_0_DDR_MASK;
    Value |= (UFS_MTK_OPT_CTRL_0_DDR_VAL & UFS_MTK_OPT_CTRL_0_DDR_MASK);
    MmioWrite32 (ROTHKO_UFS_HCI_BASE + UFS_MTK_OPT_CTRL_0, Value);
    DEBUG ((DEBUG_ERROR, "ROTHKO_UFS_OPT_CTRL0 after=0x%x\n", Value));

    MmioOr32 (ROTHKO_UFS_HCI_BASE + UFS_XOUFS_CTRL, BIT7);
    DEBUG ((DEBUG_ERROR, "ROTHKO_UFS_XOUFS_CTRL=0x%x\n",
            MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_XOUFS_CTRL)));

    Status = EFI_SUCCESS;
    MtkUfsStatusText (EFI_ERROR (Status) ? L"UFS MTK: PreHce refclk=FAIL\r\n" : L"UFS MTK: PreHce refclk=OK\r\n");
    if (!mMtkUfsQuiet) {
      MtkUfsPause (MTK_UFS_PHOTO_STALL_MS / 2);
    }

    return Status;
  }
  if (Phase == EdkiiUfsHcPreLinkStartup) {
    /*
     * Baseline ufs_mtk_pre_link() order:
     *   PA_LOCALVERINFO -> exit UniPro LPM -> disable host TX LCC ->
     *   clear VS_SAVEPOWERCONTROL deep stall.
     */
    Value = 0;
    Status = MtkUfsDmeGet (Interface, UFS_PA_LOCALVERINFO, &Value);
    if (!mMtkUfsQuiet) {
      DEBUG ((
        DEBUG_ERROR,
        "UFS MTK: PA_LOCALVERINFO status=%r value=0x%x\n",
        Status,
        Value
        ));
    }

    /* The baseline keeps its default version when the DME get fails. */

    Status = MtkUfsExecUic (Interface, UFS_UIC_DME_SET,
                            (UFS_VS_UNIPRO_POWERDOWN << 16), 0, NULL);
    MtkUfsStatusText (EFI_ERROR (Status) ? L"UFS MTK: UNIPRO_LPM=FAIL\r\n" : L"UFS MTK: UNIPRO_LPM=OK\r\n");
    if (EFI_ERROR (Status)) return Status;

    Status = MtkUfsExecUic (Interface, UFS_UIC_DME_SET,
                            (UFS_PA_LOCAL_TX_LCC << 16), 0, NULL);
    MtkUfsStatusText (EFI_ERROR (Status) ? L"UFS MTK: TX_LCC=FAIL\r\n" : L"UFS MTK: TX_LCC=OK\r\n");
    if (EFI_ERROR (Status)) return Status;

    Status = MtkUfsDmeGet (Interface, UFS_VS_SAVEPOWERCONTROL, &Value);
    MtkUfsStatusText (EFI_ERROR (Status) ? L"UFS MTK: SAVEPOWER get=FAIL\r\n" : L"UFS MTK: SAVEPOWER get=OK\r\n");
    if (EFI_ERROR (Status)) return Status;
    if (!mMtkUfsQuiet) {
      DEBUG ((DEBUG_ERROR, "UFS MTK: SAVEPOWER=0x%x\n", Value));
    }

    Value &= ~UFS_SAVEPOWER_DEEP_STALL;
    Status = MtkUfsExecUic (Interface, UFS_UIC_DME_SET,
                            (UFS_VS_SAVEPOWERCONTROL << 16), Value, NULL);
    MtkUfsStatusText (EFI_ERROR (Status) ? L"UFS MTK: SAVEPOWER set=FAIL\r\n" : L"UFS MTK: SAVEPOWER set=OK\r\n");
    if (EFI_ERROR (Status)) return Status;

    // Read-only check: failed verification is logged but does not alter the
    // original link-startup control flow.
    VerifyValue = 0;
    VerifyStatus = MtkUfsDmeGet (Interface, UFS_VS_SAVEPOWERCONTROL, &VerifyValue);
    DEBUG ((DEBUG_ERROR, "ROTHKO_SAVEPOWER_VERIFY expected=0x%x actual=0x%x status=%r\n",
      Value, VerifyValue, VerifyStatus));

    //
    // Linux ufs_mtk_pre_link(), MT6989 branch: DME_GET(VS_DEBUGOMC) -> |= 0x10
    // -> DME_SET.  This board reports IP_VER 0x01450000 at 0x2240, so the
    // MT6989 branch applies.
    //
    Status = MtkUfsDmeGet (Interface, UFS_VS_DEBUGOMC, &Value);
    if (!EFI_ERROR (Status)) {
      Value |= UFS_VS_DEBUGOMC_MT6989;
      Status = MtkUfsDmeSet (Interface, "debugomc", UFS_VS_DEBUGOMC, Value);
      DEBUG ((DEBUG_ERROR, "ROTHKO_VS_DEBUGOMC=0x%x status=%r\n", Value, Status));
    } else {
      DEBUG ((DEBUG_ERROR, "ROTHKO_VS_DEBUGOMC get failed %r\n", Status));
    }

    /* UFS_LINK_STARTUP is performed by the generic UfsDeviceDetection path. */
    return EFI_SUCCESS;
  }
  if (Phase == EdkiiUfsHcPostLinkStartup) {
    MtkUfsClearHciErrors ();

    /*
     * Throughput is flat at roughly a megabyte per second no matter the
     * request size, which is the order of magnitude of a PWM link rather
     * than an HS one.  Record what the negotiation settled on.  Bit 0 of
     * hsseries is PWM-G1; bit 4 is HS-G1.
     */
    if (!mMtkUfsQuiet) {
      MtkUfsDumpAttr (Interface, "pwrmode", UFS_PA_PWRMODE);
      MtkUfsDumpAttr (Interface, "txgear", UFS_PA_TXGEAR);
      MtkUfsDumpAttr (Interface, "rxgear", UFS_PA_RXGEAR);
      MtkUfsDumpAttr (Interface, "hsseries", UFS_PA_HSSERIES);
      MtkUfsDumpAttr (Interface, "txpwr", UFS_PA_TXPWRSTATUS);
      MtkUfsDumpAttr (Interface, "rxpwr", UFS_PA_RXPWRSTATUS);
      MtkUfsDumpAttr (Interface, "txlanes", UFS_PA_ACTIVETXDATALANES);
      MtkUfsDumpAttr (Interface, "maxtxfast", UFS_PA_MAXTXSPEEDFAST);
      MtkUfsDumpAttr (Interface, "maxtxslow", UFS_PA_MAXTXSPEEDSLOW);
      MtkUfsDumpAttr (Interface, "txterm", UFS_PA_TXTERMINATION);
      DEBUG ((DEBUG_ERROR, "UFS MTK: hcs=0x%x ahit=0x%x\n",
              MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_HCS),
              MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x18)));
    }

    Status = MtkUfsChangePwrModeHs (Interface);
    if (EFI_ERROR (Status)) return Status;
    MmioWrite32 (ROTHKO_UFS_HCI_BASE + 0x18, 0xC05);
    if (!mMtkUfsQuiet) {
      MtkUfsDumpAttr (Interface, "HS pwrmode", UFS_PA_PWRMODE);
      MtkUfsDumpAttr (Interface, "HS txgear", UFS_PA_TXGEAR);
      MtkUfsDumpAttr (Interface, "HS txpwr", UFS_PA_TXPWRSTATUS);
      MtkUfsDumpAttr (Interface, "HS txterm", UFS_PA_TXTERMINATION);
    }

    /* CG-off experiment: do not enable UniPro clock gating. */
    Status = EFI_SUCCESS;
    MtkUfsStatusText (L"UFS MTK: post-link CG off\r\n");
    if (!mMtkUfsQuiet) {
      MtkUfsPause (MTK_UFS_PHOTO_STALL_MS / 2);
      DEBUG ((DEBUG_ERROR, "UFS MTK: link up, later cycles go quiet\n"));
      mMtkUfsQuiet = TRUE;
    }

    return EFI_SUCCESS;
  }
  return EFI_SUCCESS;
}

STATIC
VOID
MtkUfsClearHciErrors (
  VOID
  )
{
  // UECPA/UECD* are read-to-clear, not write-one-to-clear registers.
  (VOID)MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x38);
  (VOID)MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x3C);
  (VOID)MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x40);
  (VOID)MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x44);
  (VOID)MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x48);
  MmioWrite32 (ROTHKO_UFS_HCI_BASE + 0x20, BIT2);
}

EFI_STATUS EFIAPI MtkUfsEntryPoint (IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_STATUS Status;
  EFI_HANDLE Handle;
  mPrivate = AllocateZeroPool (sizeof (*mPrivate));
  if (mPrivate == NULL) return EFI_OUT_OF_RESOURCES;
  mPrivate->Signature = UFS_HC_PRIVATE_SIGNATURE;
  mPrivate->Hc.GetUfsHcMmioBar = MtkUfsGetMmioBar;
  mPrivate->Hc.AllocateBuffer = MtkUfsAllocateCommonBuffer;
  mPrivate->Hc.FreeBuffer = MtkUfsFreeBuffer;
  mPrivate->Hc.Map = MtkUfsMap;
  mPrivate->Hc.Unmap = MtkUfsUnmap;
  mPrivate->Hc.Flush = MtkUfsFlush;
  mPrivate->Hc.Read = MtkUfsRead;
  mPrivate->Hc.Write = MtkUfsWrite;
  mPrivate->Platform.Version = EDKII_UFS_HC_PLATFORM_PROTOCOL_VERSION;
  mPrivate->Platform.OverrideHcInfo = MtkUfsOverrideInfo;
  mPrivate->Platform.Callback = MtkUfsCallback;
  mPrivate->Platform.RefClkFreq = EdkiiUfsCardRefClkFreqObsolete;
  mPrivate->Platform.SkipLinkStartup = FALSE;
  MtkUfsStatusText (L"K70U-UEFI-UFS26: MT6989 inherited frequency\r\n");
  DEBUG ((DEBUG_ERROR,
    "ROTHKO_R4_ENTRY_PRERESET hce=0x%x hcs=0x%x is=0x%x refclk=0x%x xoufs=0x%x ipver=0x%x\n",
    MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x34),
    MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_HCS),
    MmioRead32 (ROTHKO_UFS_HCI_BASE + MTK_UFS_REG_IS),
    MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_REFCLK_CTRL),
    MmioRead32 (ROTHKO_UFS_HCI_BASE + UFS_XOUFS_CTRL),
    MmioRead32 (ROTHKO_UFS_HCI_BASE + 0x2240)));
  // Resources are enabled after HCE has stopped in the PreHce callback.
  MtkUfsStatusText (L"UFS26: mphy-ver=1, legacy PHY MMIO skipped\r\n");
  if (ROTHKO_UFS_ENTRY_HOST_RESET) {
    MtkUfsResetAndEnable ();
    MtkUfsStatusText (L"ROTHKO_R4_ENTRY_HOST_RESET_DONE\r\n");
  } else {
    MtkUfsStatusText (L"ROTHKO_R4_ENTRY_HOST_RESET_SKIPPED\r\n");
  }
  SetMem (&mPrivate->DevicePath, sizeof (mPrivate->DevicePath), 0);
  CopyGuid (&mPrivate->DevicePath.Vendor.Guid, &gEfiCallerIdGuid);
  mPrivate->DevicePath.Vendor.Header.Type = HARDWARE_DEVICE_PATH;
  mPrivate->DevicePath.Vendor.Header.SubType = HW_VENDOR_DP;
  SetDevicePathNodeLength (&mPrivate->DevicePath.Vendor.Header, sizeof (VENDOR_DEVICE_PATH));
  mPrivate->DevicePath.End.Type = END_DEVICE_PATH_TYPE;
  mPrivate->DevicePath.End.SubType = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  SetDevicePathNodeLength (&mPrivate->DevicePath.End, sizeof (EFI_DEVICE_PATH));
  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (&Handle,
          &gEdkiiUfsHostControllerProtocolGuid, &mPrivate->Hc,
          &gEdkiiUfsHcPlatformProtocolGuid, &mPrivate->Platform,
          &gEfiDevicePathProtocolGuid, &mPrivate->DevicePath,
          NULL);
  if (EFI_ERROR (Status)) {
    MtkUfsStatusText (L"\r\nUFS HC install failed\r\n");
    FreePool (mPrivate);
    return Status;
  }

  mPrivate->Handle = Handle;
  MtkUfsStatusText (L"UFS MTK: HC protocol installed\r\n");
  return EFI_SUCCESS;
}
