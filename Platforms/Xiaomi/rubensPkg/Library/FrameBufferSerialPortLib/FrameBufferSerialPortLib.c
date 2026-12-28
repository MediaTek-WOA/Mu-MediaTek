#include <Library/ArmLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PcdLib.h>
#include <Library/SerialPortLib.h>
#include <Library/TimerLib.h>

#include "FrameBuffer.h"
#include "Font.h"

inline
STATIC
UINT8*
DrawPixel (
  IN UINT8  *Pixels,
  IN UINT32  PixelColor,
  IN UINT32  FontScale)
{
  // Repeat Action
  for (UINT8 i = 0; i < FontScale; i++) {
    // Save Pixel Color
    UINT32 Color = PixelColor;

    // Go theu each Byte
    for (UINT8 j = 0; j < FB_BPP; j++) {
      // Update Pixel Color
      *Pixels++ = (UINT8)Color;

      // Shift Pixel Color
      Color >>= 8;
    }
  }

  return Pixels;
}

inline
STATIC
UINT8*
DrawRow (
  IN UINT8  *Pixels,
  IN UINT32  RowData,
  IN UINT32  FontScale,
  IN UINTN   Stride)
{
  // Repeat Action
  for (UINT8 i = 0; i < FontScale; i++) {
    // Save Row Data
    UINT32 Data = RowData;

    // Go thru each Pixel
    for (UINT8 j = 0; j < FONT_WIDTH; j++) {
      // Set Pixel Color
      UINT32 PixelColor = (Data & 1) ? 0xFFFFFFFF : 0x00000000;
      
      // Draw Pixel Color
      Pixels = DrawPixel (Pixels, PixelColor, FontScale);

      // Shift Row
      Data >>= 1;
    }

    // Append Stride
    Pixels += Stride;
  }
  
  return Pixels;
}

VOID
DrawGlyph (
  IN UINT8  *Pixels,
  IN UINT64  Glyph,
  IN UINT32  FontScale)
{
  // Calculate Stride
  UINTN Stride = (FB_WIDTH - (FONT_WIDTH * FontScale)) * FB_BPP;

  // Split Glyph
  UINT32 TopGlyph    = (UINT32)(Glyph >> 32);
  UINT32 BottomGlyph = (UINT32)Glyph;

  // Set Inital Row Data
  UINT32 RowData = TopGlyph;

  // Go thru each Row
  for (UINT8 Row = 0; Row < 12; Row++) {
    // Switch Row Data
    if (Row == 6) {
      RowData = BottomGlyph;
    }

    // Draw Row
    Pixels = DrawRow (Pixels, RowData, FontScale, Stride);

    // Shift to next Row
    RowData >>= FONT_WIDTH;
  }
}

VOID
AdvanceNewLine (
  IN EFI_PHYSICAL_ADDRESS       FbBase,
  IN UINT64                     FbLength,
  IN EFI_FRAME_BUFFER_POSITION *CurrentPosition,
  IN EFI_FRAME_BUFFER_POSITION  MaxPosition)
{
  // Wait
  MicroSecondDelay (FB_DELAY_US);

  // Update Position
  CurrentPosition->XPos  = 0;
  CurrentPosition->YPos += 1;

  // Verify Y Position
  if (CurrentPosition->YPos >= MaxPosition.YPos) {
    // Clear Frame Buffer
    ZeroMem ((VOID *)FbBase, FB_WIDTH * FB_HEIGHT * FB_BPP);

    // Reset X & Y Position
    CurrentPosition->XPos = 0;
    CurrentPosition->YPos = 0;
  }
}

UINT8
GetFontScale ()
{
  // Get Smaller Display Dimension
  UINT32 ShorterDimension = (FB_WIDTH < FB_HEIGHT) ? FB_WIDTH : FB_HEIGHT;

  // Return Calculated Font Scale
  return (ShorterDimension < 426) ? 1 : (UINT8)(ShorterDimension / 426);
}

VOID
GetFbPositions (
  IN  EFI_PHYSICAL_ADDRESS        FbBase,
  IN  UINT64                      FbLength,
  IN  UINT8                       FontScale,
  OUT EFI_FRAME_BUFFER_POSITION **CurrentPosition,
  OUT EFI_FRAME_BUFFER_POSITION  *MaxPosition)
{
  EFI_FRAME_BUFFER_POSITION LocalMaxPosition;

  // Get Current Position
  *CurrentPosition = (EFI_FRAME_BUFFER_POSITION *)(FbBase + FbLength - sizeof (EFI_FRAME_BUFFER_POSITION));

  // Calculate Max Positions
  LocalMaxPosition.XPos = FB_WIDTH  / ((FONT_WIDTH  + 1) * FontScale);
  LocalMaxPosition.YPos = FB_HEIGHT / ((FONT_HEIGHT - 4) * FontScale);

  // Pass Max Position
  *MaxPosition = LocalMaxPosition;
}

VOID
WriteFrameBuffer (
  IN EFI_PHYSICAL_ADDRESS FbBase,
  IN UINT64               FbLength,
  IN UINT8                Character)
{
  EFI_FRAME_BUFFER_POSITION *CurrentPosition;
  EFI_FRAME_BUFFER_POSITION  MaxPosition;
  UINT8                     *Pixels;

  // Set Glyph Font
  STATIC CONST UINT64 GlyphFont[] = GLYPH_FONT;

  // Set Glyph Font Scale
  UINT8 GlyphFontScale = GetFontScale ();

  // Get Frame Buffer Positions
  GetFbPositions (FbBase, FbLength, GlyphFontScale, &CurrentPosition, &MaxPosition);

  // Skip Invalid ACSII Characters
  if (Character >= 127) {
    return;
  }

  // Handle Control Characters
  if (Character < 32) {
    if (Character == '\n') {
      AdvanceNewLine (FbBase, FbLength, CurrentPosition, MaxPosition);
    } else if (Character == '\r') {
      CurrentPosition->XPos = 0;
    }

    return;
  }

  // Skip leading Spaces
  if (CurrentPosition->XPos == 0 && Character == ' ') {
    return;
  }

  // Translate ACSII Character
  UINT64 Glyph = GlyphFont[Character - 32];

  // Calculate Glyph Dimension
  UINTN GlyphWidth  = (FONT_WIDTH  + 1) * GlyphFontScale;
  UINTN GlyphHeight = (FONT_HEIGHT - 4) * GlyphFontScale;

  // Set Glyph Pixels
  Pixels  = (VOID *)FbBase;
  Pixels += (UINTN)CurrentPosition->YPos * GlyphHeight * (FB_WIDTH * FB_BPP);
  Pixels += (UINTN)CurrentPosition->XPos * GlyphWidth  * FB_BPP;

  // Draw Glyph
  DrawGlyph (Pixels, Glyph, GlyphFontScale);

  // Increase X Position
  CurrentPosition->XPos++;

  // Check Max X Position
  if (CurrentPosition->XPos >= MaxPosition.XPos) {
    AdvanceNewLine (FbBase, FbLength, CurrentPosition, MaxPosition);
  }
}

EFI_STATUS
GetFrameBufferMemory (
  OUT EFI_PHYSICAL_ADDRESS *Base,
  OUT UINT64               *Length)
{
  EFI_MEMORY_REGION_DESCRIPTOR FbRegion;

  // Locate "Display Reserved" Memory Region
  LocateMemoryRegionByName ("Display Reserved", &FbRegion);
  LocateMemoryRegionByName ("Display_Reserved", &FbRegion);
  if (!FbRegion.Address && !FbRegion.Length) {
    return EFI_NOT_FOUND;
  }

  // Pass Frame Buffer Memory
  *Base   = FbRegion.Address;
  *Length = FbRegion.Length;

  return EFI_SUCCESS;
}

//
// Global boot log captured at the SerialPortLib layer.  DEBUG output from
// every module funnels through SerialPortWrite(), and each module links its
// own copy of this library, so the buffer lives at a fixed physical address
// instead of in static data.  MemoryMapLib reserves the range.
//
#define PEARL_LOG_ADDRESS  0x0048170000ULL
#define PEARL_LOG_SIZE     0x00010000U
#define PEARL_LOG_MAGIC    0x474F4C50U  // "PLOG"

typedef struct {
  UINT32  Magic;
  UINT32  Head;
  UINT32  Size;
  UINT32  Reserved;
} PEARL_LOG_HEADER;

STATIC
VOID
PearlLogAppend (
  IN CONST UINT8  *Buffer,
  IN UINTN         NumberOfBytes
  )
{
  volatile PEARL_LOG_HEADER  *Hdr;
  volatile UINT8             *Data;
  UINTN                      Capacity;
  UINTN                      Index;

  Hdr      = (volatile PEARL_LOG_HEADER *)(UINTN)PEARL_LOG_ADDRESS;
  Capacity = PEARL_LOG_SIZE - sizeof (PEARL_LOG_HEADER);
  Data     = (volatile UINT8 *)(UINTN)(PEARL_LOG_ADDRESS + sizeof (PEARL_LOG_HEADER));

  if ((Hdr->Magic != PEARL_LOG_MAGIC) || (Hdr->Size != Capacity)) {
    Hdr->Size  = Capacity;
    Hdr->Head  = 0;
    Hdr->Magic = PEARL_LOG_MAGIC;
  }

  for (Index = 0; Index < NumberOfBytes; Index++) {
    Data[Hdr->Head % Capacity] = Buffer[Index];
    Hdr->Head                  = Hdr->Head + 1;
  }
}

//
// Second copy of the debug stream, in the pstore ramoops console zone.  The
// ring above only lives as long as the current boot; this one is what Android
// exposes as /sys/fs/pstore/console-ramoops-0 after a warm reset, so it is
// the only way to read the log when the firmware never reaches a shell.
//
// The layout is the kernel's struct persistent_ram_buffer: the kernel keeps
// data[start .. size) when the signature matches and
// start <= size <= the data area.  The log is stored linearly; when the zone
// is full the oldest half is dropped instead of wrapping.
//
// The log does not start at offset 0.  On this device the first 0x11000 bytes
// of the console zone (DRAM 0x4811f000-0x48130000) do not retain what was
// written to them: 2-4% of the bytes come back with a bit flipped after a
// reset, and the rest of the zone still loses about 0.5%.  Start therefore
// sits at the first clean page and every value that matters is printed three
// times for a majority vote.
//
// The zone header cannot move out of that lossy area, so after some resets the
// kernel rejects the console zone and there is no console-ramoops-0 at all.
// The log is therefore also appended to the pmsg zone, which follows the
// console (0x40000) and ftrace (0x1000) zones of the same ramoops area
// (ramoops.mem_address=0x48090000, pmsg_size=0x10000 on the running system)
// and whose header has survived every reset so far.  It only holds the newest
// part of the log, but that includes everything SimpleFbDxe prints.
//
#define RAMOOPS_BUFFER_SIG     0x43474244U  // PERSISTENT_RAM_SIG ("DBGC") ^ 0
#define RAMOOPS_LOG_OFFSET     0x11000U
#define RAMOOPS_PMSG_ADDRESS   0x0048160000ULL
#define RAMOOPS_PMSG_SIZE      0x00010000U
#define RAMOOPS_PMSG_OFFSET    0x00001000U

typedef struct {
  UINT32  Sig;
  UINT32  Start;
  UINT32  Size;
} RAMOOPS_BUFFER;

STATIC
VOID
PersistentRamAppend (
  IN EFI_PHYSICAL_ADDRESS Zone,
  IN UINT32               ZoneSize,
  IN UINT32               LogOffset,
  IN CONST UINT8          *Buffer,
  IN UINTN                NumberOfBytes
  )
{
  volatile RAMOOPS_BUFFER *Ram;
  volatile UINT8          *Data;
  UINTN                    Capacity;
  UINTN                    OldSize;
  UINTN                    Keep;
  BOOLEAN                  Compacted;

  Ram      = (volatile RAMOOPS_BUFFER *)(UINTN)Zone;
  Capacity = ZoneSize - sizeof (RAMOOPS_BUFFER) - LogOffset;
  Data     = (volatile UINT8 *)(Ram + 1) + LogOffset;

  // Every DEBUG build starts with the SEC banner ("Project Silicium for ...");
  // restart the log there so a reboot straight back into the firmware does
  // not append to the old run.  The signature goes last, so it only ever
  // covers a consistent start and size.
  if ((Ram->Sig != RAMOOPS_BUFFER_SIG) || (Ram->Start != LogOffset) ||
      (Ram->Size > LogOffset + Capacity) ||
      (NumberOfBytes >= 8 && CompareMem (Buffer, "Project ", 8) == 0)) {
    Ram->Start = LogOffset;
    Ram->Size  = LogOffset;
    Ram->Sig   = RAMOOPS_BUFFER_SIG;
  }

  if (NumberOfBytes > Capacity) {
    Buffer        += NumberOfBytes - Capacity;
    NumberOfBytes  = Capacity;
  }

  OldSize   = Ram->Size - LogOffset;
  Compacted = (OldSize + NumberOfBytes > Capacity);

  if (Compacted) {
    Keep    = Capacity / 2;
    CopyMem ((VOID *)Data, (VOID *)(Data + OldSize - Keep), Keep);
    OldSize = Keep;
  }

  CopyMem ((VOID *)(Data + OldSize), Buffer, NumberOfBytes);
  Ram->Size = (UINT32)(LogOffset + OldSize + NumberOfBytes);

  // Keep DRAM current: the kernel maps this zone uncached.
  WriteBackInvalidateDataCacheRange ((VOID *)Ram, sizeof (RAMOOPS_BUFFER));
  WriteBackInvalidateDataCacheRange (
    (VOID *)(Compacted ? Data : Data + OldSize),
    Compacted ? OldSize + NumberOfBytes : NumberOfBytes
    );
}

//
// Third copy of the debug stream, using the xaga mainline "XAGR" ring format
// in the non-secure log_store region (0x7FFBF000, 64 KiB).  LK's PL_LOG_STORE
// copies log_store into the expdb partition on the next boot, so the log
// survives even cold/WDT resets when ramoops is cleared.
//
#define XAGR_LOG_ADDRESS  0x007FFCF000ULL  // log_store + 64 KiB (avoid Android's xaga-marker-writer)
#define XAGR_LOG_SIZE     0x00010000U
#define XAGR_RING_OFFSET  0x00002000U
#define XAGR_RING_SIZE    0x0000E000U
#define XAGR_MAGIC        0x52474158U  // "XAGR"

STATIC
VOID
XagrLogAppend (
  IN CONST UINT8  *Buffer,
  IN UINTN         NumberOfBytes
  )
{
  volatile UINT32 *Hdr;
  volatile UINT8  *Ring;
  UINT32           Cursor;
  UINT32           Total;
  UINTN            Index;

  Hdr  = (volatile UINT32 *)(UINTN)XAGR_LOG_ADDRESS;
  Ring = (volatile UINT8 *)(UINTN)(XAGR_LOG_ADDRESS + XAGR_RING_OFFSET);

  if ((Hdr[0] != XAGR_MAGIC) ||
      (NumberOfBytes >= 8 && CompareMem (Buffer, "Project ", 8) == 0)) {
    Hdr[1] = 0;
    Hdr[2] = 0;
    Hdr[0] = XAGR_MAGIC;
  }

  Cursor = Hdr[1];
  Total  = Hdr[2];
  for (Index = 0; Index < NumberOfBytes; Index++) {
    Ring[(Cursor + Index) % XAGR_RING_SIZE] = Buffer[Index];
  }
  Hdr[1] = Cursor + (UINT32)NumberOfBytes;
  Hdr[2] = Total + (UINT32)NumberOfBytes;

  WriteBackInvalidateDataCacheRange ((VOID *)Hdr, XAGR_LOG_SIZE);
}

STATIC
VOID
RamoopsWrite (
  IN CONST UINT8  *Buffer,
  IN UINTN         NumberOfBytes
  )
{
  PersistentRamAppend (FixedPcdGet32 (PcdRamoopsConsoleAddress),
                       FixedPcdGet32 (PcdRamoopsConsoleSize), RAMOOPS_LOG_OFFSET,
                       Buffer, NumberOfBytes);
  PersistentRamAppend (RAMOOPS_PMSG_ADDRESS, RAMOOPS_PMSG_SIZE,
                       RAMOOPS_PMSG_OFFSET, Buffer, NumberOfBytes);
}

UINTN
EFIAPI
SerialPortWrite (
  IN UINT8 *Buffer,
  IN UINTN  NumberOfBytes)
{
  EFI_STATUS                Status;
  EFI_PHYSICAL_ADDRESS      FbBase;
  UINT64                    FbLength;
  UINT64                    FlushLength;
  EFI_PHYSICAL_ADDRESS      FlushBase;
  EFI_FRAME_BUFFER_POSITION StartPosition;
  EFI_FRAME_BUFFER_POSITION MaxPosition;
  EFI_FRAME_BUFFER_POSITION *CurrentPosition;
  UINT32                    RowBytes;
  BOOLEAN                   InterruptState;

  // Get Interrupts State
  InterruptState = ArmGetInterruptState ();

  // Disable Interrupts: a DEBUG line from a timer tick must not interleave
  // with this one, neither on the panel nor in the ramoops copy.
  if (InterruptState) {
    ArmDisableInterrupts ();
  }

  // Capture the byte stream before anything can fail below.
  PearlLogAppend (Buffer, NumberOfBytes);
  RamoopsWrite (Buffer, NumberOfBytes);
  XagrLogAppend (Buffer, NumberOfBytes);

  // Get Frame Buffer Memory
  Status = GetFrameBufferMemory (&FbBase, &FbLength);
  if (EFI_ERROR (Status)) {
    if (InterruptState) {
      ArmEnableInterrupts ();
    }

    return 0;
  }

  // Remember the first text row this write touches
  RowBytes = (FONT_HEIGHT - 4) * GetFontScale () * (FB_WIDTH * FB_BPP);
  GetFbPositions (FbBase, FbLength, GetFontScale (), &CurrentPosition, &MaxPosition);
  StartPosition = *CurrentPosition;

  // Write Debug Message to Frame Buffer
  for (UINTN i = 0; i < NumberOfBytes; i++) {
    WriteFrameBuffer (FbBase, FbLength, *Buffer++);
  }

  // Enable Interrupts
  if (InterruptState) {
    ArmEnableInterrupts ();
  }

  // Flush only the text rows touched by this write.  Cleaning the whole
  // framebuffer for every call costs milliseconds per line on a 30 MiB
  // buffer; a scroll cleared everything, so flush everything then.
  if (CurrentPosition->YPos < StartPosition.YPos) {
    FlushBase   = FbBase;
    FlushLength = (UINT64)FB_WIDTH * FB_HEIGHT * FB_BPP;
  } else {
    FlushBase   = FbBase + StartPosition.YPos * RowBytes;
    FlushLength = (UINT64)(CurrentPosition->YPos - StartPosition.YPos + 1) * RowBytes;
  }

  if (FlushLength > FbLength - (FlushBase - FbBase)) {
    FlushLength = FbLength - (FlushBase - FbBase);
  }

  WriteBackInvalidateDataCacheRange ((VOID *)FlushBase, FlushLength);

  // The panel is in DSI command mode and nothing shows up until a frame is
  // triggered.  Only SimpleFbDxe does that, from its frame timer: every
  // module links its own copy of this library, so pushing from here would
  // restart the DSI from whichever module happens to print, with no shared
  // state.  Text drawn before SimpleFbDxe runs is cleared by it anyway.

  return NumberOfBytes;
}

UINTN
EFIAPI
SerialPortRead (
  OUT UINT8 *Buffer,
  IN  UINTN  NumberOfBytes)
{
  return 0;
}

BOOLEAN
EFIAPI
SerialPortPoll ()
{
  return FALSE;
}

EFI_STATUS
EFIAPI
SerialPortSetControl (IN UINT32 Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortGetControl (OUT UINT32 *Control)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortSetAttributes (
  IN OUT UINT64             *BaudRate,
  IN OUT UINT32             *ReceiveFifoDepth,
  IN OUT UINT32             *Timeout,
  IN OUT EFI_PARITY_TYPE    *Parity,
  IN OUT UINT8              *DataBits,
  IN OUT EFI_STOP_BITS_TYPE *StopBits)
{
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortInitialize ()
{
  return EFI_SUCCESS;
}
