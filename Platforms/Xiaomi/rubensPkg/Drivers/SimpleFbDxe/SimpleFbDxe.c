/* SimpleFbDxe: Simple Frame Buffer */
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/FrameBufferBltLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <PiDxe.h>
#include <Protocol/GraphicsOutput.h>
#include <Uefi.h>
#include <RubensDsiFrame.h>
#include <RubensGceFrame.h>

/// Defines
/*
 * Convert enum video_log2_bpp to bytes and bits. Note we omit the outer
 * brackets to allow multiplication by fractional pixels.
 */
#define VNBYTES(bpix) (1 << (bpix)) / 8
#define VNBITS(bpix) (1 << (bpix))

#define FB_BITS_PER_PIXEL (32)
#define FB_BYTES_PER_PIXEL (FB_BITS_PER_PIXEL / 8)

/*
 * Bits per pixel selector. Each value n is such that the bits-per-pixel is
 * 2 ^ n
 */
enum video_log2_bpp {
  VIDEO_BPP1 = 0,
  VIDEO_BPP2,
  VIDEO_BPP4,
  VIDEO_BPP8,
  VIDEO_BPP16,
  VIDEO_BPP32,
};

typedef struct {
  VENDOR_DEVICE_PATH DisplayDevicePath;
  EFI_DEVICE_PATH    EndDevicePath;
} DISPLAY_DEVICE_PATH;

DISPLAY_DEVICE_PATH mDisplayDevicePath = {
    {{HARDWARE_DEVICE_PATH,
      HW_VENDOR_DP,
      {
          (UINT8)(sizeof(VENDOR_DEVICE_PATH)),
          (UINT8)((sizeof(VENDOR_DEVICE_PATH)) >> 8),
      }},
     EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID},
    {END_DEVICE_PATH_TYPE,
     END_ENTIRE_DEVICE_PATH_SUBTYPE,
     {sizeof(EFI_DEVICE_PATH_PROTOCOL), 0}}};

/// Declares

STATIC FRAME_BUFFER_CONFIGURE *mFrameBufferBltLibConfigure;
STATIC UINTN                   mFrameBufferBltLibConfigureSize;

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode(
    IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This, IN UINT32 ModeNumber,
    OUT UINTN *SizeOfInfo, OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info);

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode(IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This, IN UINT32 ModeNumber);

STATIC
EFI_STATUS
EFIAPI
DisplayBlt(
    IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
    IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL *            BltBuffer,
    OPTIONAL IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation,
    IN UINTN SourceX, IN UINTN SourceY, IN UINTN DestinationX,
    IN UINTN DestinationY, IN UINTN Width, IN UINTN Height,
    IN UINTN Delta OPTIONAL);

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL mDisplay = {
    DisplayQueryMode, DisplaySetMode, DisplayBlt, NULL};

/* MTK display OVL register layout (drivers/gpu/drm/mediatek/mtk_disp_ovl.c).
 * Note: (2 << 12) is OVL_CON_CLRFMT_ARGB8888 (little-endian [B,G,R,A], matching
 * Windows GOP PixelBlueGreenRedReserved8BitPerColor); adding BYTE_SWAP yields
 * ABGR8888 (little-endian [R,G,B,A]).  Clear CLRFMT_MAN (BIT23) as well. */
#define MTK_OVL_LAYER_COUNT 4U
#define MTK_OVL_SRC_CON      0x2CU   // one enable bit per layer
#define MTK_OVL_CON(n)       (0x30U + (0x20U * (n)))
#define MTK_OVL_PITCH(n)     (0x44U + (0x20U * (n)))
#define MTK_OVL_ADDR(n)      (0xF40U + (0x20U * (n)))
#define MTK_OVL_FORMAT_MASK  0x0380F000U
#define MTK_OVL_ARGB8888     (2U << 12)
#define MTK_OVL_RGBA8888     (3U << 12)
#define MTK_OVL_CLRFMT_MAN   (1U << 23)
#define MTK_OVL_BYTE_SWAP    (1U << 24)
#define MTK_OVL_RGB_SWAP     (1U << 25)
#define MTK_OVL_AEN          (1U << 8)   /* per-pixel alpha enable */

/*
 * The panel is driven in MIPI DSI command mode and encoded in two DSC
 * slices: LK and the kernel scan it out through the dual display pipe
 * (OVL0/RDMA0 for the left 720 pixels, OVL1/RDMA2 for the right 720).  LK
 * switches the DSI engine and both mutexes off after drawing its logo, so the
 * pipeline has to be restarted and the GOP output pushed frame by frame
 * (RubensDsiFrame.h): by a GCE thread from ExitBootServices on, and before
 * that from this timer if GCE is unavailable.
 */
STATIC EFI_EVENT mFrameTimerEvent;
STATIC UINT32    mFrameTimerTicks;
STATIC UINT32    mFrameTimerSkipped;
STATIC UINT32    mFrameTimerTeMiss;
STATIC UINT32    mFrameTimerTeHits;

// Without a TE, push every second tick (30 Hz at the 60 Hz tick).
#define FRAME_TIMER_TE_MISS_MAX 2U

// The rate line is printed after about a second of timer ticks (60 Hz).
#define FRAME_TIMER_REPORT_TICKS 60U

// MT6895: with the DSI buffer enabled RDMA0 follows the DSI ultra signal
// (mtk_rdma_start).
#define RDMA_MEM_GMC_S4   0x0ECU
#define DSI_BUF_CON0      0x400U
#define DSI_BUF_BUF_EN    (1U << 0)

// The right half of the dual pipe reads the framebuffer one slice over.
#define DUAL_SLICE_OFFSET (720U * FB_BYTES_PER_PIXEL)

STATIC
VOID
EFIAPI
FrameTimerNotify (
    IN EFI_EVENT Event,
    IN VOID      *Context)
{
    (VOID)Event;
    (VOID)Context;

    UINT32 DsiBase = FixedPcdGet32 (PcdDsiBase);
    UINT32 IntSta;

    /*
     * Never touch the mutexes while the previous frame is still being
     * scanned out: resetting MUTEX_EN mid-frame restarts the pipe and shows
     * up as a flash on the command-mode panel.
     */
    if (!RubensDsiWaitIdle (0)) {
      mFrameTimerSkipped++;
    } else {
      /*
       * Push on a latched TE so the transfer starts in the panel's blanking
       * window.  If the panel does not report TE in UEFI, push anyway after
       * FRAME_TIMER_TE_MISS_MAX ticks so the screen keeps updating.
       */
      IntSta = MmioRead32 (DsiBase + RUBENS_DSI_INTSTA);
      if (((IntSta & RUBENS_DSI_TE_RDY) != 0) ||
          (++mFrameTimerTeMiss >= FRAME_TIMER_TE_MISS_MAX)) {
        if ((IntSta & RUBENS_DSI_TE_RDY) != 0) {
          MmioWrite32 (DsiBase + RUBENS_DSI_INTSTA, IntSta & ~RUBENS_DSI_TE_RDY);
          mFrameTimerTeHits++;
        }
        mFrameTimerTeMiss = 0;
        RubensDispPathEnable ();
        RubensDsiSendFrame ();
      } else {
        mFrameTimerSkipped++;
      }
    }

    // One rate line: how many ticks really pushed a frame.
    if (++mFrameTimerTicks == FRAME_TIMER_REPORT_TICKS) {
      DEBUG ((EFI_D_ERROR, "SimpleFbDxe: frame timer: %u of %u ticks pushed a frame, %u on TE\n",
              mFrameTimerTicks - mFrameTimerSkipped, mFrameTimerTicks, mFrameTimerTeHits));
    }
}

/*
 * Repoint the enabled layers of one overlay to the framebuffer, or to the
 * second slice of it for the right half of the dual pipe.  LK leaves the
 * overlay layer pointing at its own logo buffer; with the framebuffer
 * cleared or redrawn the layer has to follow.
 */
STATIC
VOID
MtkAdoptOverlay(
    IN UINT32                  OverlayBase,
    IN EFI_PHYSICAL_ADDRESS    FrameBufferAddress,
    IN UINT32                  FrameBufferSize,
    IN UINT32                  FrameBufferStride,
    IN UINT32                  AddressOffset,
    IN BOOLEAN                 Force)
{
  UINT32 Enabled;
  UINT32 Layer;
  UINT32 Address;
  UINT32 Con;

  Enabled = MmioRead32 (OverlayBase + MTK_OVL_SRC_CON);
  for (Layer = 0; Layer < MTK_OVL_LAYER_COUNT; Layer++) {
    if ((Enabled & (1U << Layer)) == 0) {
      continue;
    }

    Address = MmioRead32 (OverlayBase + MTK_OVL_ADDR (Layer));
    if (!Force &&
        (Address < FrameBufferAddress ||
         Address >= FrameBufferAddress + (3ULL * FrameBufferSize))) {
      continue;
    }

    UINT32 OldCon = MmioRead32 (OverlayBase + MTK_OVL_CON (Layer));
    Con = (OldCon & ~MTK_OVL_FORMAT_MASK) |
          ((FixedPcdGet32 (PcdMipiFrameBufferPixelFormat) == 1)
             ? (MTK_OVL_ARGB8888 | MTK_OVL_BYTE_SWAP)
             : MTK_OVL_ARGB8888);
    // Windows bootmgr leaves the reserved alpha byte at zero for many
    // pixels.  With OVL per-pixel alpha enabled those pixels disappear.
    Con = (Con & ~0xFFU) | 0xFFU;
    Con &= ~MTK_OVL_AEN;
    MmioWrite32 (OverlayBase + MTK_OVL_CON (Layer), Con);
    MmioWrite32 (OverlayBase + MTK_OVL_PITCH (Layer), FrameBufferStride);
    MmioWrite32 (OverlayBase + MTK_OVL_ADDR (Layer),
                 (UINT32)FrameBufferAddress + AddressOffset);
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: OVL 0x%x L%u con 0x%08x->0x%08x addr 0x%08x->0x%08x\n",
            OverlayBase, Layer, OldCon, Con, Address, (UINT32)FrameBufferAddress + AddressOffset));
  }
}

STATIC
EFI_STATUS
EFIAPI
DisplayQueryMode(
    IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This, IN UINT32 ModeNumber,
    OUT UINTN *SizeOfInfo, OUT EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info)
{
  EFI_STATUS Status;
  Status = gBS->AllocatePool(
      EfiBootServicesData, sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION),
      (VOID **)Info);

  ASSERT_EFI_ERROR(Status);

  *SizeOfInfo                   = sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  (*Info)->Version              = This->Mode->Info->Version;
  (*Info)->HorizontalResolution = This->Mode->Info->HorizontalResolution;
  (*Info)->VerticalResolution   = This->Mode->Info->VerticalResolution;
  (*Info)->PixelFormat          = This->Mode->Info->PixelFormat;
  (*Info)->PixelsPerScanLine    = This->Mode->Info->PixelsPerScanLine;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DisplaySetMode(IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This, IN UINT32 ModeNumber)
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
DisplayBlt(
    IN EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
    IN EFI_GRAPHICS_OUTPUT_BLT_PIXEL *            BltBuffer,
    OPTIONAL IN EFI_GRAPHICS_OUTPUT_BLT_OPERATION BltOperation,
    IN UINTN SourceX, IN UINTN SourceY, IN UINTN DestinationX,
    IN UINTN DestinationY, IN UINTN Width, IN UINTN Height,
    IN UINTN Delta OPTIONAL)
{
  RETURN_STATUS Status;
  EFI_TPL       Tpl;
  UINT32        *FrameBuffer;
  UINT32         PixelsPerScanLine;
  UINTN          Row;
  UINTN          Column;

  __builtin_prefetch((const void *)(UINTN)mDisplay.Mode->FrameBufferBase, 1, 3);

  //
  // We have to raise to TPL_NOTIFY, so we make an atomic write to the frame
  // buffer. We would not want a timer based event (Cursor, ...) to come in
  // while we are doing this operation.
  //
  Tpl = gBS->RaiseTPL(TPL_NOTIFY);

  Status = FrameBufferBlt(
      mFrameBufferBltLibConfigure, BltBuffer, BltOperation, SourceX, SourceY,
      DestinationX, DestinationY, Width, Height, Delta);

  gBS->RestoreTPL(Tpl);

  // a8b8g8r8 has the reserved/alpha byte at bits 31:24.  The generic
  // FrameBufferBltLib conversion writes the RGB channels but leaves this byte
  // zero; MTK OVL then treats the text as transparent.  Only repair the
  // region actually written to video.  Never use DestinationX/Y for
  // VideoToBuffer, where they refer to the caller's BltBuffer.
  if (!RETURN_ERROR(Status) &&
      BltOperation == EfiBltBufferToVideo &&
      (mDisplay.Mode->Info->PixelFormat == PixelRedGreenBlueReserved8BitPerColor ||
       mDisplay.Mode->Info->PixelFormat == PixelBlueGreenRedReserved8BitPerColor)) {
    FrameBuffer = (UINT32 *)(UINTN)mDisplay.Mode->FrameBufferBase;
    PixelsPerScanLine = mDisplay.Mode->Info->PixelsPerScanLine;
    for (Row = 0; Row < Height; Row++) {
      for (Column = 0; Column < Width; Column++) {
        FrameBuffer[(DestinationY + Row) * PixelsPerScanLine + DestinationX + Column] |= 0xFF000000;
      }
    }
  }

  return RETURN_ERROR(Status) ? EFI_INVALID_PARAMETER : EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
SimpleFbDxeInitialize(
    IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{

  EFI_STATUS Status             = EFI_SUCCESS;
  EFI_HANDLE hUEFIDisplayHandle = NULL;

  /* Retrieve simple frame buffer from pre-SEC bootloader */
  DEBUG(
      (EFI_D_ERROR,
       "SimpleFbDxe: Retrieve MIPI FrameBuffer parameters from PCD\n"));
  UINT32 MipiFrameBufferAddr   = FixedPcdGet32(PcdMipiFrameBufferAddress);
  UINT32 MipiFrameBufferWidth  = FixedPcdGet32(PcdMipiFrameBufferWidth);
  UINT32 MipiFrameBufferHeight = FixedPcdGet32(PcdMipiFrameBufferHeight);
  UINT32 MipiFrameBufferVisibleWidth = FixedPcdGet32(PcdMipiFrameBufferVisibleWidth);
  UINT32 MipiFrameBufferPixelFormat = FixedPcdGet32(PcdMipiFrameBufferPixelFormat);
  UINT32 MipiFrameBufferLayers = FixedPcdGet32(PcdMipiFrameBufferLayers);

  if (MipiFrameBufferVisibleWidth == 0 || MipiFrameBufferVisibleWidth > MipiFrameBufferWidth) {
    MipiFrameBufferVisibleWidth = MipiFrameBufferWidth;
  }

  /* Sanity check */
  if (MipiFrameBufferAddr == 0 || MipiFrameBufferWidth == 0 ||
      MipiFrameBufferHeight == 0) {
    DEBUG((EFI_D_ERROR, "SimpleFbDxe: Invalid FrameBuffer parameters\n"));
    return EFI_DEVICE_ERROR;
  }

  /* Prepare struct */
  if (mDisplay.Mode == NULL) {
    Status = gBS->AllocatePool(
        EfiBootServicesData, sizeof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE),
        (VOID **)&mDisplay.Mode);

    ASSERT_EFI_ERROR(Status);
    if (EFI_ERROR(Status))
      return Status;

    ZeroMem(mDisplay.Mode, sizeof(EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE));
  }

  if (mDisplay.Mode->Info == NULL) {
    Status = gBS->AllocatePool(
        EfiBootServicesData, sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION),
        (VOID **)&mDisplay.Mode->Info);

    ASSERT_EFI_ERROR(Status);
    if (EFI_ERROR(Status))
      return Status;

    ZeroMem(mDisplay.Mode->Info, sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION));
  }

  /* Set information */
  mDisplay.Mode->MaxMode       = 1;
  mDisplay.Mode->Mode          = 0;
  mDisplay.Mode->Info->Version = 0;

  mDisplay.Mode->Info->HorizontalResolution = MipiFrameBufferVisibleWidth;
  mDisplay.Mode->Info->VerticalResolution   = MipiFrameBufferHeight;

  /* SimpleFB runs on a8r8g8b8 (VIDEO_BPP32) for DB410c */
  UINT32               LineLength = MipiFrameBufferWidth * VNBYTES(VIDEO_BPP32);
  UINT32               FrameBufferSize    = LineLength * MipiFrameBufferHeight;
  EFI_PHYSICAL_ADDRESS FrameBufferAddress = MipiFrameBufferAddr;

  /* MipiFrameBufferWidth is the scan-buffer pitch (pixels per scanline). */
  mDisplay.Mode->Info->PixelsPerScanLine = MipiFrameBufferWidth;
  mDisplay.Mode->Info->PixelFormat =
      (MipiFrameBufferPixelFormat == 1) ? PixelRedGreenBlueReserved8BitPerColor
                                        : PixelBlueGreenRedReserved8BitPerColor;
  mDisplay.Mode->SizeOfInfo      = sizeof(EFI_GRAPHICS_OUTPUT_MODE_INFORMATION);
  mDisplay.Mode->FrameBufferBase = FrameBufferAddress;
  mDisplay.Mode->FrameBufferSize = FrameBufferSize;

  //
  // Create the FrameBufferBltLib configuration.
  //
  Status = FrameBufferBltConfigure(
      (VOID *)(UINTN)mDisplay.Mode->FrameBufferBase, mDisplay.Mode->Info,
      mFrameBufferBltLibConfigure, &mFrameBufferBltLibConfigureSize);
  if (Status == RETURN_BUFFER_TOO_SMALL) {
    mFrameBufferBltLibConfigure = AllocatePool(mFrameBufferBltLibConfigureSize);
    if (mFrameBufferBltLibConfigure != NULL) {
      Status = FrameBufferBltConfigure(
          (VOID *)(UINTN)mDisplay.Mode->FrameBufferBase, mDisplay.Mode->Info,
          mFrameBufferBltLibConfigure, &mFrameBufferBltLibConfigureSize);
    }
  }
  ASSERT_EFI_ERROR(Status);

  UINT32 DsiBase   = FixedPcdGet32 (PcdDsiBase);
  UINT32 Rdma0Base = FixedPcdGet32 (PcdRdma0Base);

  /*
   * The dual pipe scans the panel in two 720-pixel slices: the left-half
   * overlays (OVL0, OVL1_2L) read column 0 of the framebuffer and the
   * right-half overlays (OVL1, OVL3_2L on dispsys1) read column 720.
   * Repoint every enabled layer of both halves; LK's logo layers were
   * elsewhere.
   */
  MtkAdoptOverlay (RUBENS_OVL0_BASE, FrameBufferAddress, FrameBufferSize,
                   LineLength, 0, TRUE);
  MtkAdoptOverlay (0x14003000U, FrameBufferAddress, FrameBufferSize,
                   LineLength, 0, TRUE);
  MtkAdoptOverlay (RUBENS_OVL1_2L_BASE, FrameBufferAddress, FrameBufferSize,
                   LineLength, 0, TRUE);
  MtkAdoptOverlay (RUBENS_OVL1_BASE, FrameBufferAddress, FrameBufferSize,
                   LineLength, DUAL_SLICE_OFFSET, TRUE);
  MtkAdoptOverlay (0x14403000U, FrameBufferAddress, FrameBufferSize,
                   LineLength, DUAL_SLICE_OFFSET, TRUE);
  MtkAdoptOverlay (RUBENS_OVL3_2L_BASE, FrameBufferAddress, FrameBufferSize,
                   LineLength, DUAL_SLICE_OFFSET, TRUE);

  // zhuowei: clear the screen to black
  // UEFI standard requires this, since text is white - see
  // OvmfPkg/QemuVideoDxe/Gop.c
  for (UINT32 i = 0; i < MipiFrameBufferLayers; i++) {
    ZeroMem((void *)(FrameBufferAddress + (FrameBufferSize * i)), FrameBufferSize);
  }

  /*
   * Command-mode handoff: restart the DSI engine and release both multex
   * halves, push the first frame and keep pushing from a timer.
   */
  if (Rdma0Base != 0) {
    UINT32 GlobalCon = MmioRead32 (Rdma0Base + 0x010);

    // mtk_rdma_start(): engine on; on MT6895 RDMA0 follows the DSI ultra
    // signal when the DSI buffer is enabled.
    if ((GlobalCon & 1U) == 0) {
      MmioWrite32 (Rdma0Base + 0x010, GlobalCon | 1U);
    }

    if (((MmioRead32 (DsiBase + DSI_BUF_CON0) & DSI_BUF_BUF_EN) != 0) &&
        (MmioRead32 (Rdma0Base + RDMA_MEM_GMC_S4) != 1U)) {
      MmioWrite32 (Rdma0Base + RDMA_MEM_GMC_S4, 1U);
    }
  }

  RubensDsiEnable ();
  RubensDispPathEnable ();
  RubensDsiWaitIdle (50000);
  RubensDsiSendFrame ();

  // Period is in 100 ns units.
  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK,
                             FrameTimerNotify, NULL, &mFrameTimerEvent);

  ASSERT_EFI_ERROR (Status);

  /*
   * A UEFI timer only pushes frames until ExitBootServices.  A GCE thread
   * runs the same loop in hardware and keeps the panel refreshing under the
   * OS; the timer is only armed as the fallback for units where GCE does
   * not take the loop.  Nothing pushes frames while the thread is probed.
   */
  if (RubensGceFrameLoopStart ()) {
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: display handoff complete, GCE frame loop\n"));
  } else {
    RubensDispPathEnable ();
    RubensDsiWaitIdle (50000);
    RubensDsiSendFrame ();

    if (!EFI_ERROR (Status)) {
      gBS->SetTimer (mFrameTimerEvent, TimerPeriodic,
                     (UINT64)FixedPcdGet32 (PcdDsiFrameIntervalUs) * 10);
    }

    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: display handoff complete, frame timer started\n"));
  }

  /* Register handle */
  Status = gBS->InstallMultipleProtocolInterfaces(
      &hUEFIDisplayHandle, &gEfiDevicePathProtocolGuid, &mDisplayDevicePath,
      &gEfiGraphicsOutputProtocolGuid, &mDisplay, NULL);

  ASSERT_EFI_ERROR(Status);

  return Status;
}
