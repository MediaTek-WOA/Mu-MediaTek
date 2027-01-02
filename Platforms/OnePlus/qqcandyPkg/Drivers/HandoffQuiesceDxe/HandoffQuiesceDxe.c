/** @file
  Mask every GIC interrupt source and disarm both EL1 architected timers just
  before ExitBootServices, so the OS inherits a CPU with nothing armed.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/Mt6895CpuLib.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DevicePath.h>

#define GICD_TYPER      0x004
#define GICD_ICENABLER  0x180
#define GICD_ICPENDR    0x280
#define GICD_ICACTIVER  0x380
// The SGI/PPI bank sits in the 64 KiB SGI_base frame after RD_base; without
// this offset the three writes below land on reserved addresses and mask
// nothing at all.
#define GICR_SGI_FRAME  0x10000
#define GICR_ICENABLER  (GICR_SGI_FRAME + 0x180)
#define GICR_ICPENDR    (GICR_SGI_FRAME + 0x280)
#define GICR_ICACTIVER  (GICR_SGI_FRAME + 0x380)

#define GIC_MAX_BANKS   32

// qqcandy USB 2.0 High-Speed PHY tuning from the live device tree
// (usb2-phy0@11e40000):
//   mediatek,eye-vrt-host  = 5
//   mediatek,eye-term-host = 7
//   mediatek,rev6-host     = 1
//   mediatek,discth        = 0xF
//   mediatek,efuse-intr    = 0x26 (EFUSE internal reference, left at LK value)
// The UEFI USB stack runs the port in host mode, so the host eye/rev6 values
// apply.  These differ from both pearl (eye-vrt=3, eye-term=3, rev6=3,
// discth=0xB) and yuechu (eye-vrt=7, eye-term=3, rev6=2, discth=0xB).
#define PERAOP1_USB_FRMC   (1U << 8)
#define PERAOP1_USB_SYS    (1U << 10)
#define PERAOP1_USB_XHCI   (1U << 11)
#define PERAOP1_USB_GATES  (PERAOP1_USB_FRMC | PERAOP1_USB_SYS | PERAOP1_USB_XHCI)

#define IPPC_PW_CTRL0      0x000U
#define IPPC_PW_CTRL1      0x004U
#define IPPC_PW_CTRL2      0x008U
#define IPPC_PW_STS1       0x010U
#define IPPC_U2_CTRL0      0x050U

#define QQCANDY_EYE_VRT      5U
#define QQCANDY_EYE_TERM     7U
#define QQCANDY_DISCTH       0xFU
#define QQCANDY_REV6_HOST    1U

STATIC
VOID
QqcandyUsbHostFixup (
  VOID
  )
{
  UINTN   Perao;
  UINTN   Ippc;
  UINTN   Xhci;
  UINTN   U2Com;
  UINTN   FmBase;
  UINT32  Val;
  UINT32  T;

  Perao  = (UINTN)FixedPcdGet32 (PcdPericfgAoBase) + 0x040U;
  Ippc   = (UINTN)FixedPcdGet32 (PcdIppcBase);
  Xhci   = (UINTN)FixedPcdGet32 (PcdXhciBase);
  U2Com  = (UINTN)FixedPcdGet32 (PcdU2PhyBase) + 0x300U;
  FmBase = (UINTN)FixedPcdGet32 (PcdU2PhyBase) + 0x100U;

  // Ensure PERICFG_AO USB gates are unmasked (0 = enabled).
  Val  = MmioRead32 (Perao);
  Val &= ~PERAOP1_USB_GATES;
  MmioWrite32 (Perao, Val);
  gBS->Stall (100);

  // If XHCI is still held in reset (direct reboot from Android without
  // fastboot), pulse IPPC SW_RST and bring U2 port 0 up in Host mode.
  if (((MmioRead32 (Ippc + IPPC_PW_CTRL0) & 1U) != 0) ||
      (MmioRead32 (Xhci) == 0))
  {
    Val  = MmioRead32 (Ippc + IPPC_PW_CTRL0);
    MmioWrite32 (Ippc + IPPC_PW_CTRL0, Val | 1U);
    gBS->Stall (50);
    MmioWrite32 (Ippc + IPPC_PW_CTRL0, Val & ~1U);
    gBS->Stall (50);

    // Power down device IP, power on host IP.
    MmioWrite32 (Ippc + IPPC_PW_CTRL2,
                 MmioRead32 (Ippc + IPPC_PW_CTRL2) | 1U);
    MmioWrite32 (Ippc + IPPC_PW_CTRL1,
                 MmioRead32 (Ippc + IPPC_PW_CTRL1) & ~1U);

    // Enable U2 port 0 in Host mode.
    Val  = MmioRead32 (Ippc + IPPC_U2_CTRL0);
    Val &= ~((1U << 1) | (1U << 0)); // !PDN, !DIS
    Val |= (1U << 2);                // HOST_SEL
    MmioWrite32 (Ippc + IPPC_U2_CTRL0, Val);

    for (T = 0; T < 200; T++) {
      if ((MmioRead32 (Ippc + IPPC_PW_STS1) &
           ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11))) ==
          ((1U << 0) | (1U << 8) | (1U << 10) | (1U << 11)))
      {
        break;
      }
      gBS->Stall (100);
    }
  }

  // USBPHYACR0 (+0x00): RG_USB20_INTR_EN (bit 5).
  Val  = MmioRead32 (U2Com + 0x00U);
  Val |= (1U << 5);
  MmioWrite32 (U2Com + 0x00U, Val);

  // USBPHYACR1 (+0x04): host eye-vrt=5 (bits[14:12]), eye-term=7 (bits[10:8]).
  Val  = MmioRead32 (U2Com + 0x04U);
  Val &= ~((0x7U << 12) | (0x7U << 8));
  Val |= (QQCANDY_EYE_VRT << 12) | (QQCANDY_EYE_TERM << 8);
  MmioWrite32 (U2Com + 0x04U, Val);

  // U2PHYDTM0 (+0x68): release forced UART/data/PD/XCVRSEL/suspend/term bits.
  Val  = MmioRead32 (U2Com + 0x68U);
  Val &= ~((1U << 26) | (1U << 23) | (1U << 21) | (1U << 20) | (1U << 19) |
           (1U << 18) | (1U << 17) | (0xFU << 10) | (1U << 7) | (1U << 6) |
           (3U << 4) | (1U << 2));
  MmioWrite32 (U2Com + 0x68U, Val);

  // USBPHYACR6 (+0x18): rev6-host=1 (bits[31:30]), OTG_VBUSCMP_EN (bit 20),
  // !BC11_SW_EN (bit 23), discth=0xF (bits[7:4]), SQTH=2 (bits[3:0]).
  Val  = MmioRead32 (U2Com + 0x18U);
  Val &= ~((0x3U << 30) | (1U << 23) | 0xFFU);
  Val |= (QQCANDY_REV6_HOST << 30) | (1U << 20) | (QQCANDY_DISCTH << 4) | 2U;
  MmioWrite32 (U2Com + 0x18U, Val);

  // U2PHYDTM1 (+0x6c): host IDDIG/VBUSVALID/AVALID, clear UART/SESSEND/RG_IDDIG.
  Val  = MmioRead32 (U2Com + 0x6CU);
  Val |= (1U << 9) | (1U << 5) | (1U << 2);
  Val &= ~((1U << 1) | (1U << 4) | (1U << 16));
  MmioWrite32 (U2Com + 0x6CU, Val);

  // Run xsphy High-Speed TX slew-rate calibration (u2_phy_slew_rate_calibrate).
  {
    UINT32  FmVal = 0;
    UINT32  SrVal = 3U;

    MmioWrite32 (U2Com + 0x14U, MmioRead32 (U2Com + 0x14U) | (1U << 15));
    gBS->Stall (1000);
    MmioWrite32 (FmBase + 0x10U, MmioRead32 (FmBase + 0x10U) | (1U << 8));
    MmioWrite32 (FmBase + 0x00U, (MmioRead32 (FmBase + 0x00U) & 0xFF000000U) | 0x400U);
    MmioWrite32 (FmBase + 0x00U, MmioRead32 (FmBase + 0x00U) | (1U << 24));

    for (T = 0; T < 200; T++) {
      if ((MmioRead32 (FmBase + 0x10U) & 1U) != 0) {
        break;
      }
      gBS->Stall (10);
    }

    FmVal = MmioRead32 (FmBase + 0x0CU);
    MmioWrite32 (FmBase + 0x00U, MmioRead32 (FmBase + 0x00U) & ~(1U << 24));
    MmioWrite32 (FmBase + 0x10U, MmioRead32 (FmBase + 0x10U) & ~(1U << 8));

    if (FmVal != 0) {
      SrVal = (((26U * 28U * 1024U) / FmVal) + 500U) / 1000U;
      SrVal &= 0x7U;
    }

    Val  = MmioRead32 (U2Com + 0x14U);
    Val &= ~((0x7U << 12) | (1U << 15));
    Val |= (SrVal << 12);
    MmioWrite32 (U2Com + 0x14U, Val);
    DEBUG ((
      DEBUG_ERROR,
      "QQCANDY-U2HS: fm=%u sr=%u acr1=0x%08x acr5=0x%08x acr6=0x%08x\n",
      FmVal,
      SrVal,
      MmioRead32 (U2Com + 0x04U),
      MmioRead32 (U2Com + 0x14U),
      MmioRead32 (U2Com + 0x18U)
      ));
  }
}

// Note: qqcandy's Novatek NT36672C / ILI7807S touch on SPI2 is left powered by
// LK; like pearl it does not require yuechu's MT6368 VTP 3.0V / VRF18_AIF SPMI
// power sequence for the Synaptics S3907, so no SWINF2 touch-power write is
// performed here.

STATIC
UINTN
GicBase (
  IN CHAR8  *Name
  )
{
  EFI_MEMORY_REGION_DESCRIPTOR  Region;

  if (EFI_ERROR (LocateMemoryRegionByName (Name, &Region))) {
    return 0;
  }

  return (UINTN)Region.Address;
}

STATIC
VOID
QuiesceGic (
  VOID
  )
{
  UINTN   Gicd;
  UINTN   Gicr;
  UINT32  Banks;
  UINT32  Index;

  Gicd  = GicBase ("GIC Distributor");
  Banks = ((MmioRead32 (Gicd + GICD_TYPER) & 0x1F) + 1);
  if (Banks > GIC_MAX_BANKS) {
    Banks = GIC_MAX_BANKS;
  }

  for (Index = 0; Index < Banks; Index++) {
    MmioWrite32 (Gicd + GICD_ICENABLER + (Index * 4), 0xFFFFFFFF);
    MmioWrite32 (Gicd + GICD_ICPENDR + (Index * 4), 0xFFFFFFFF);
    MmioWrite32 (Gicd + GICD_ICACTIVER + (Index * 4), 0xFFFFFFFF);
  }

  // Frame 0 carries the SGI/PPI bank, which is where the four architected
  // timer interrupts named by GTDT live.
  Gicr = GicBase ("GIC Redistributors");
  MmioWrite32 (Gicr + GICR_ICENABLER, 0xFFFFFFFF);
  MmioWrite32 (Gicr + GICR_ICPENDR, 0xFFFFFFFF);
  MmioWrite32 (Gicr + GICR_ICACTIVER, 0xFFFFFFFF);
}
STATIC
VOID
EFIAPI
QuiesceOnBeforeExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  DEBUG ((
    DEBUG_ERROR,
    "QUIESCE: EBS event fired, MPIDR=0x%lx CNTFRQ=%lu CNTPCT=%lu; masking GIC and timers\n",
    ArmReadMpidr (),
    (UINT64)ArmReadCntFrq (),
    ArmReadCntPct ()
    ));
  if (ArmReadCntFrq () == 0) {
    ArmWriteCntFrq (13000000);
    DEBUG ((DEBUG_ERROR, "QUIESCE: CNTFRQ was zero; set to 13000000 Hz\n"));
  }

  ArmWriteCntpCtl (ARM_ARCH_TIMER_IMASK);
  ArmWriteCntpCval (0x7FFFFFFFFFFFFFFFULL);
  ArmWriteCntvCtl (ARM_ARCH_TIMER_IMASK);
  ArmWriteCntvCval (0x7FFFFFFFFFFFFFFFULL);
  QuiesceGic ();
}

// ---------------------------------------------------------------------------
// Bring-up diagnostic: at ReadyToBoot write the EMI registers, the RAM size
// the shared RamManagerLib would decode from them, and the full UEFI memory
// map into \qq_memmap.txt on the ESP, so the handoff state can be inspected
// offline after the OS crashes.
// ---------------------------------------------------------------------------
#define EMI_BASE_ADDR  0x10219000U
#define EMI_CONA       0x00U
#define EMI_CONH       0x38U

typedef struct {
  UINT8  Channel;
  UINT8  Rank;
  UINT8  ColShift;
  UINT8  RowShift;
  UINT8  RowExtShift;
  UINT8  SizeShift;
  UINT8  SizeMask;
  UINT8  EnableBit;
} QQCANDY_EMI_RANK;

STATIC CONST QQCANDY_EMI_RANK  mEmiRanks[] = {
  { 0, 0,  4, 12, 24, 16, 0xF,  0 },
  { 0, 1,  6, 14, 25, 20, 0xF, 17 },
  { 1, 0, 20, 28,  4, 24, 0xF,  0 },
  { 1, 1, 22, 30,  5, 28, 0xF, 16 },
};

STATIC
VOID
QqcandyDumpLine (
  IN EFI_FILE_PROTOCOL  *File,
  IN CONST CHAR8        *Line
  )
{
  UINTN  Size;

  Size = AsciiStrLen (Line);
  File->Write (File, &Size, (VOID *)Line);
}

STATIC
VOID
QqcandyDumpMemMap (
  IN EFI_FILE_PROTOCOL  *File
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Map;
  EFI_MEMORY_DESCRIPTOR  *Entry;
  UINTN                  MapSize;
  UINTN                  MapKey;
  UINTN                  DescSize;
  UINTN                  Count;
  UINT32                 ConA;
  UINT32                 ConH;
  UINT32                 Channels;
  BOOLEAN                DataWidth32;
  UINT64                 Total;
  CHAR8                  Line[160];

  ConA        = MmioRead32 (EMI_BASE_ADDR + EMI_CONA);
  ConH        = MmioRead32 (EMI_BASE_ADDR + EMI_CONH);
  Channels    = 1U << ((ConA >> 8) & 0x3U);
  DataWidth32 = (ConA & 2U) != 0;
  Total       = 0;
  for (UINTN Index = 0; Index < ARRAY_SIZE (mEmiRanks); Index++) {
    CONST QQCANDY_EMI_RANK  *Info = &mEmiRanks[Index];
    UINT64                  RankSize;
    UINT32                  Nibble;
    UINT32                  ColBit;
    UINT32                  RowBit;

    if (Info->Channel >= Channels) {
      continue;
    }

    if ((Info->EnableBit != 0) && ((ConA & (1U << Info->EnableBit)) == 0)) {
      continue;
    }

    Nibble = (ConH >> Info->SizeShift) & Info->SizeMask;
    if (Nibble != 0) {
      RankSize = (UINT64)Nibble * 0x10000000ULL; // 256 MiB
    } else {
      ColBit  = ((ConA >> Info->ColShift) & 0x3U) + 9U;
      RowBit  = ((UINT32)(((ConA >> Info->RowExtShift) & 0x1U) << 2) +
                 ((ConA >> Info->RowShift) & 0x3U)) + 13U;
      RankSize = (1ULL << (RowBit + ColBit)) * (DataWidth32 ? 32ULL : 16ULL);
    }

    if (Channels >= 4) {
      RankSize *= 2;
    }

    Total += RankSize;
  }

  AsciiSPrint (
    Line,
    sizeof (Line),
    "EMI_CONA=0x%08x EMI_CONH=0x%08x channels=%u rammanager_total=0x%lx\r\n",
    ConA,
    ConH,
    Channels,
    (UINTN)Total
    );
  QqcandyDumpLine (File, Line);
  DEBUG ((
    DEBUG_ERROR,
    "QQDUMP: EMI_CONA=0x%08x EMI_CONH=0x%08x ch=%u rammanager_total=0x%lx\n",
    ConA,
    ConH,
    Channels,
    (UINTN)Total
    ));

  MapSize = 0;
  DescSize = 0;
  Status = gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescSize, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    return;
  }

  MapSize += 0x1000;
  Map = AllocatePool (MapSize);
  if (Map == NULL) {
    return;
  }

  Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescSize, NULL);
  if (EFI_ERROR (Status)) {
    FreePool (Map);
    return;
  }

  Count = MapSize / DescSize;
  AsciiSPrint (Line, sizeof (Line), "MEMMAP count=%lu descsz=%lu\r\n", (UINTN)Count, (UINTN)DescSize);
  QqcandyDumpLine (File, Line);

  {
    UINTN  Above12G = 0;
    UINTN  MaxEnd   = 0;

    for (Entry = Map; Entry < (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + MapSize);
         Entry = NEXT_MEMORY_DESCRIPTOR (Entry, DescSize))
    {
      UINTN  End = (UINTN)(Entry->PhysicalStart + LShiftU64 (Entry->NumberOfPages, EFI_PAGE_SHIFT));

      if (Entry->PhysicalStart >= 0x340000000UL) {
        Above12G++;
      }
      if (End > MaxEnd) {
        MaxEnd = End;
      }

      AsciiSPrint (
        Line,
        sizeof (Line),
        "mem %016lx-%016lx type=%02lx attr=%016lx\r\n",
        (UINTN)Entry->PhysicalStart,
        End,
        (UINTN)Entry->Type,
        (UINTN)Entry->Attribute
        );
      QqcandyDumpLine (File, Line);
    }

    DEBUG ((
      DEBUG_ERROR,
      "QQDUMP: entries=%lu max_end=0x%lx above_12G=%lu\n",
      (UINTN)Count,
      MaxEnd,
      Above12G
      ));
  }

  FreePool (Map);
}

STATIC
VOID
EFIAPI
QqcandyDumpOnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS              Status;
  EFI_HANDLE              *Handles;
  UINTN                   HandleCount;
  UINTN                   Index;
  EFI_FILE_PROTOCOL       *Root;
  EFI_FILE_PROTOCOL       *File;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;

  if (Context != NULL) {
    // Only dump once.
    if (*(BOOLEAN *)Context) {
      return;
    }
    *(BOOLEAN *)Context = TRUE;
  }

  Handles     = NULL;
  HandleCount = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    return;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    Fs = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) {
      continue;
    }

    Root = NULL;
    if (EFI_ERROR (Fs->OpenVolume (Fs, &Root))) {
      continue;
    }

    File = NULL;
    Status = Root->Open (
                     Root,
                     &File,
                     L"\\qq_memmap.txt",
                     EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE,
                     0
                     );
    if (EFI_ERROR (Status)) {
      Root->Close (Root);
      continue;
    }

    QqcandyDumpLine (File, "QQCANDY handoff dump (ReadyToBoot)\r\n");
    QqcandyDumpMemMap (File);
    QqcandyDumpLine (File, "END\r\n");

    File->Close (File);
    Root->Close (Root);
    break;
  }

  FreePool (Handles);
}

STATIC BOOLEAN mDumpDone = FALSE;

EFI_STATUS
EFIAPI
HandoffQuiesceEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT  Event;
  EFI_STATUS Status;

  DEBUG ((DEBUG_ERROR, "QUIESCE: running on mpidr=0x%lx\n", ArmReadMpidr ()));
  Mt6895CpuBoostFreq ();
  QqcandyUsbHostFixup ();

  Event  = NULL;
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_NOTIFY,
                  QuiesceOnBeforeExitBootServices,
                  NULL,
                  &gEfiEventBeforeExitBootServicesGuid,
                  &Event
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "QUIESCE: event registration %r\n", Status));
  }

  Event  = NULL;
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  QqcandyDumpOnReadyToBoot,
                  &mDumpDone,
                  &gEfiEventReadyToBootGuid,
                  &Event
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "QUIESCE: dump event registration %r\n", Status));
  }

  return Status;
}
