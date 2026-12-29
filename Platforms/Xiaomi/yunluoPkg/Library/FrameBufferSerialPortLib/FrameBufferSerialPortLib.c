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
      UINT32 PixelColor = (Data & 1) ? 0xFFFFFFFF : (FB_OPAQUE ? 0xFF000000 : 0x00000000);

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
  UINTN Stride = (UINTN)(FB_STRIDE - (FONT_WIDTH * FontScale)) * FB_BPP;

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
    if (FB_OPAQUE) {
      SetMem32 ((VOID *)(UINTN)FbBase, (UINTN)FB_STRIDE * FB_HEIGHT * FB_BPP, 0xFF000000U);
    } else {
      ZeroMem ((VOID *)(UINTN)FbBase, (UINTN)FB_STRIDE * FB_HEIGHT * FB_BPP);
    }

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

  // Some existing boards reserve exactly the scanout size. Keep the shared
  // cursor slot out of text rows rather than rejecting their console buffer.
  if ((UINT64)FB_STRIDE * LocalMaxPosition.YPos * (FONT_HEIGHT - 4) * FontScale * FB_BPP >
      FbLength - sizeof (EFI_FRAME_BUFFER_POSITION))
  {
    LocalMaxPosition.YPos--;
  }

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

  // The position slot shares the LK carveout and can contain splash pixels.
  if ((CurrentPosition->XPos >= MaxPosition.XPos) || (CurrentPosition->YPos >= MaxPosition.YPos)) {
    CurrentPosition->XPos = 0;
    CurrentPosition->YPos = 0;
  }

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
  Pixels += (UINTN)CurrentPosition->YPos * GlyphHeight * ((UINTN)FB_STRIDE * FB_BPP);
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
  EFI_STATUS                   Status;
  UINT64                       BufferSize;
  UINT8                        FontScale;

  // Locate "Display Reserved" Memory Region
  Status = LocateMemoryRegionByName ("Display Reserved", &FbRegion);
  if (EFI_ERROR (Status)) {
    Status = LocateMemoryRegionByName ("Display_Reserved", &FbRegion);
  }

  if (EFI_ERROR (Status) || !FbRegion.Address) {
    return EFI_NOT_FOUND;
  }

  if ((FB_STRIDE < FB_WIDTH) || ((FB_BPP != 2) && (FB_BPP != 3) && (FB_BPP != 4)) ||
      (FB_OPAQUE && (FB_BPP != 4)))
  {
    return EFI_UNSUPPORTED;
  }

  FontScale = GetFontScale ();
  if ((FontScale == 0) || (FB_WIDTH < (FONT_WIDTH + 1) * FontScale) || (FB_HEIGHT < FONT_HEIGHT * FontScale)) {
    return EFI_UNSUPPORTED;
  }

  if ((UINT64)FB_STRIDE * FB_HEIGHT > (MAX_UINTN - sizeof (EFI_FRAME_BUFFER_POSITION)) / FB_BPP) {
    return EFI_BAD_BUFFER_SIZE;
  }

  BufferSize = (UINT64)FB_STRIDE * FB_HEIGHT * FB_BPP;
  if ((BufferSize > MAX_UINTN - sizeof (EFI_FRAME_BUFFER_POSITION)) ||
      (FbRegion.Length < BufferSize) || (FbRegion.Length < sizeof (EFI_FRAME_BUFFER_POSITION)) ||
      (FbRegion.Address > MAX_UINT64 - FbRegion.Length))
  {
    return EFI_BAD_BUFFER_SIZE;
  }

  // Pass Frame Buffer Memory
  *Base   = FbRegion.Address;
  *Length = FbRegion.Length;

  return EFI_SUCCESS;
}

//
// yunluo preloader/LK configures ramoops with the following kernel parameters
// (also present in the stock Android dmesg):
//   ramoops.mem_address=0x48090000 ramoops.mem_size=0xe0000
//   ramoops.pmsg_size=0x10000      ramoops.console_size=0x40000
// With the kernel's default 0x1000 ftrace zone and record size, the dump
// zones occupy 0x00000..0x8efff, console is 0x4811f000..0x4815efff, ftrace is
// 0x4815f000..0x4815ffff and pmsg is 0x48160000..0x4816ffff.
//
// The kernel's persistent_ram_buffer is {sig, start, size}.  start is an
// offset inside the data area and size is the total used size including that
// start offset.  The console zone's first 0x11000 bytes can lose data across
// reset, so both writes begin at a clean offset; the pmsg zone starts at
// 0x1000 for the same reason.
//
#define YUNLUO_RAMOOPS_SIGNATURE       0x43474244U  // "DBGC"
#define YUNLUO_RAMOOPS_CONSOLE_ADDRESS 0x004811F000ULL
#define YUNLUO_RAMOOPS_CONSOLE_SIZE    0x00040000U
#define YUNLUO_RAMOOPS_CONSOLE_OFFSET  0x00011000U
#define YUNLUO_RAMOOPS_PMSG_ADDRESS    0x0048160000ULL
#define YUNLUO_RAMOOPS_PMSG_SIZE       0x00010000U
#define YUNLUO_RAMOOPS_PMSG_OFFSET     0x00001000U

typedef struct {
  UINT32  Sig;
  UINT32  Start;
  UINT32  Size;
} YUNLUO_RAMOOPS_BUFFER;

STATIC
VOID
YunluoRamoopsAppend (
  IN EFI_PHYSICAL_ADDRESS Zone,
  IN UINT32               ZoneSize,
  IN UINT32               LogOffset,
  IN CONST UINT8          *Buffer,
  IN UINTN                NumberOfBytes
  )
{
  volatile YUNLUO_RAMOOPS_BUFFER *Ram;
  volatile UINT8                 *Data;
  UINTN                           Capacity;
  UINTN                           OldSize;
  UINTN                           Keep;
  BOOLEAN                         Compacted;

  Ram      = (volatile YUNLUO_RAMOOPS_BUFFER *)(UINTN)Zone;
  Capacity = ZoneSize - sizeof (YUNLUO_RAMOOPS_BUFFER) - LogOffset;
  Data     = (volatile UINT8 *)(Ram + 1) + LogOffset;

  // Restart the log at the SEC banner ("Project Silicium for ...") so a new
  // boot does not append to the previous boot's record.  Write the signature
  // last so it covers a consistent start/size pair.
  if ((Ram->Sig != YUNLUO_RAMOOPS_SIGNATURE) ||
      (Ram->Start != LogOffset) ||
      (Ram->Size > LogOffset + Capacity) ||
      ((NumberOfBytes >= 8) && (CompareMem (Buffer, "Project ", 8) == 0)))
  {
    Ram->Start = LogOffset;
    Ram->Size  = LogOffset;
    Ram->Sig   = YUNLUO_RAMOOPS_SIGNATURE;
  }

  if (NumberOfBytes > Capacity) {
    Buffer        += NumberOfBytes - Capacity;
    NumberOfBytes  = Capacity;
  }

  OldSize   = Ram->Size - LogOffset;
  Compacted = (OldSize + NumberOfBytes > Capacity);

  if (Compacted) {
    Keep = Capacity / 2;
    CopyMem ((VOID *)Data, (VOID *)(Data + OldSize - Keep), Keep);
    OldSize = Keep;
  }

  CopyMem ((VOID *)(Data + OldSize), Buffer, NumberOfBytes);
  Ram->Size = (UINT32)(LogOffset + OldSize + NumberOfBytes);

  WriteBackInvalidateDataCacheRange ((VOID *)Ram, sizeof (YUNLUO_RAMOOPS_BUFFER));
  WriteBackInvalidateDataCacheRange (
    (VOID *)(Compacted ? Data : Data + OldSize),
    Compacted ? OldSize + NumberOfBytes : NumberOfBytes
    );
}

STATIC
VOID
YunluoPstoreWrite (
  IN CONST UINT8  *Buffer,
  IN UINTN         NumberOfBytes
  )
{
  YunluoRamoopsAppend (
    YUNLUO_RAMOOPS_CONSOLE_ADDRESS,
    YUNLUO_RAMOOPS_CONSOLE_SIZE,
    YUNLUO_RAMOOPS_CONSOLE_OFFSET,
    Buffer,
    NumberOfBytes
    );
  YunluoRamoopsAppend (
    YUNLUO_RAMOOPS_PMSG_ADDRESS,
    YUNLUO_RAMOOPS_PMSG_SIZE,
    YUNLUO_RAMOOPS_PMSG_OFFSET,
    Buffer,
    NumberOfBytes
    );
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

  // Mirror the complete UEFI DEBUG/exception stream to pstore before touching
  // the framebuffer.  If an exception occurs, this is the only surviving copy
  // of the register dump shown on the panel.
  YunluoPstoreWrite (Buffer, NumberOfBytes);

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
