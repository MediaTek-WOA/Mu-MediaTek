#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/MemoryMapHelperLib.h>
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
// Mirror the DEBUG stream into the qqcandy ramoops console and pmsg zones.
// ramoops.mem_address=0x48090000, mem_size=0xe0000, console_size=0x40000,
// pmsg_size=0x10000 on the live device:
//   console: 0x4811f000 - 0x4815efff
//   pmsg:    0x48160000 - 0x4816ffff
// Android exposes the console zone as /sys/fs/pstore/console-ramoops-0
// after a warm reset, which is the only way to read the firmware log when
// the panel stays black.
//
// The on-memory layout must match the Linux persistent_ram buffer
// (fs/pstore/ram_core.c): a 12-byte header { u32 sig; u32 start; u32 size; }
// followed immediately by data[].  ramoops registers the console and pmsg
// zones with zone sig 0, which persistent_ram_post_init XORs with
// PERSISTENT_RAM_SIG, so the header sig is 0x43474244 ("DBGC").
//   start = ring write pointer (0..capacity)
//   size  = valid byte count (0..capacity)
// persistent_ram_save_old() linearises the log as data[start..size) followed
// by data[0..start), so appending is a standard ring-buffer write.
//
#define RAMOOPS_BUFFER_SIG      0x43474244U  // PERSISTENT_RAM_SIG ("DBGC")
#define RAMOOPS_CONSOLE_ADDRESS 0x004811F000ULL
#define RAMOOPS_CONSOLE_SIZE    0x00040000U
#define RAMOOPS_PMSG_ADDRESS    0x0048160000ULL
#define RAMOOPS_PMSG_SIZE       0x00010000U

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
  IN CONST UINT8          *Buffer,
  IN UINTN                NumberOfBytes
  )
{
  volatile RAMOOPS_BUFFER *Ram;
  UINT8                   *Data;
  UINTN                    Capacity;
  UINTN                    Start;
  UINTN                    Size;
  UINTN                    First;

  Ram      = (volatile RAMOOPS_BUFFER *)(UINTN)Zone;
  Capacity = ZoneSize - sizeof (RAMOOPS_BUFFER);
  Data     = (UINT8 *)(Ram + 1);

  // Start a fresh log on every firmware run ("Project " banner) and reject
  // anything that does not look like our own ring buffer.
  if ((Ram->Sig != RAMOOPS_BUFFER_SIG) || (Ram->Size > Capacity) ||
      (Ram->Start > Capacity) || (Ram->Start > Ram->Size) ||
      (NumberOfBytes >= 8 && CompareMem (Buffer, "Project ", 8) == 0)) {
    Ram->Sig   = 0;
    Ram->Start = 0;
    Ram->Size  = 0;
    WriteBackInvalidateDataCacheRange ((VOID *)Ram, sizeof (RAMOOPS_BUFFER));
    Start = 0;
    Size  = 0;
  } else {
    Start = Ram->Start;
    Size  = Ram->Size;
  }

  if (NumberOfBytes > Capacity) {
    Buffer        += NumberOfBytes - Capacity;
    NumberOfBytes  = Capacity;
  }

  if (NumberOfBytes == 0) {
    return;
  }

  // Ring write at the current write pointer, wrapping back to data[0].
  First = Capacity - Start;
  if (First > NumberOfBytes) {
    First = NumberOfBytes;
  }

  CopyMem ((VOID *)(Data + Start), (VOID *)Buffer, First);
  WriteBackInvalidateDataCacheRange ((VOID *)(Data + Start), First);
  if (NumberOfBytes > First) {
    CopyMem ((VOID *)Data, (VOID *)(Buffer + First), NumberOfBytes - First);
    WriteBackInvalidateDataCacheRange ((VOID *)Data, NumberOfBytes - First);
  }

  Size += NumberOfBytes;
  if (Size > Capacity) {
    Size = Capacity;
  }

  Start = (Start + NumberOfBytes) % Capacity;

  // Publish the header last so a reader never sees a size past the data.
  Ram->Size  = (UINT32)Size;
  Ram->Start = (UINT32)Start;
  Ram->Sig   = RAMOOPS_BUFFER_SIG;
  WriteBackInvalidateDataCacheRange ((VOID *)Ram, sizeof (RAMOOPS_BUFFER));
}

STATIC
VOID
RamoopsWrite (
  IN CONST UINT8  *Buffer,
  IN UINTN         NumberOfBytes
  )
{
  PersistentRamAppend (RAMOOPS_CONSOLE_ADDRESS, RAMOOPS_CONSOLE_SIZE,
                       Buffer, NumberOfBytes);
  PersistentRamAppend (RAMOOPS_PMSG_ADDRESS, RAMOOPS_PMSG_SIZE,
                       Buffer, NumberOfBytes);
}

UINTN
EFIAPI
SerialPortWrite (
  IN UINT8 *Buffer,
  IN UINTN  NumberOfBytes)
{
  EFI_STATUS           Status;
  EFI_PHYSICAL_ADDRESS FbBase;
  UINT64               FbLength;

  // Capture the byte stream in ramoops before anything can fail below.
  RamoopsWrite (Buffer, NumberOfBytes);

  // Get Frame Buffer Memory
  Status = GetFrameBufferMemory (&FbBase, &FbLength);
  if (EFI_ERROR (Status)) {
    return 0;
  }

  // Get Interrupts State
  BOOLEAN InterruptState = ArmGetInterruptState ();

  // Disable Interrupts
  if (InterruptState) {
    ArmDisableInterrupts ();
  }

  // Write Debug Message to Frame Buffer
  for (UINTN i = 0; i < NumberOfBytes; i++) {
    WriteFrameBuffer (FbBase, FbLength, *Buffer++);
  }

  // Enable Interrupts
  if (InterruptState) {
    ArmEnableInterrupts ();
  }

  // Flush Frame Buffer
  WriteBackInvalidateDataCacheRange ((VOID *)FbBase, FbLength);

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
