/** @file
  Reuse the Redmi Pad display pipeline initialized by LK.
  Only enabled layers sourcing pixels inside the board framebuffer carveout
  are updated. Panel/DSI initialization and other layers remain owned by LK.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PcdLib.h>

#include "OvlScanout.h"

#define YUNLUO_OVL0_BASE  0x14005000U
#define YUNLUO_OVL1_BASE  0x14006000U
#define OVL_ROI_SIZE      0x20U
#define OVL_ROI_BGCLR     0x28U
#define OVL_SRC_CON       0x2CU
#define OVL_LAYER_CON     0x30U
#define OVL_SRC_SIZE      0x38U
#define OVL_OFFSET        0x3CU
#define OVL_PITCH_MSB     0x40U
#define OVL_PITCH         0x44U
#define OVL_ADDR          0xF40U
#define OVL_LAYER_STRIDE  0x20U
#define OVL_FORMAT_MASK   0x010FF000U
#define OVL_RGBA8888      (2U << 12)
#define OVL_BYTE_SWAP     BIT24
#define OVL_ALPHA_ENABLE  BIT8

STATIC
VOID
UpdateOverlay (
  IN UINTN  OvlBase,
  IN UINT32 FrameBufferBase,
  IN UINT64 FrameBufferEnd,
  IN UINT32 Pitch,
  IN CONST OVL_SCANOUT_LAYOUT *Layout)
{
  UINT32  Enabled;
  UINT32  Index;
  UINT32  Address;
  UINT32  SourceSize;
  UINT32  Area;
  UINT32  BestArea;
  UINT32  MatchingLayers;
  UINT32  PrimaryLayer;
  UINT32  Control;
  UINT32  PanelSize;
  UINTN   LayerBase;

  // LK can leave multiple splash layers in the same framebuffer carveout.
  // Use the largest one for GOP and preserve unrelated sources.
  Enabled        = MmioRead32 (OvlBase + OVL_SRC_CON);
  MatchingLayers = 0;
  PrimaryLayer   = 0;
  BestArea       = 0;
  for (Index = 0; Index < 4; Index++) {
    if ((Enabled & (1U << Index)) == 0) {
      continue;
    }

    LayerBase = OvlBase + Index * OVL_LAYER_STRIDE;
    Address   = MmioRead32 (LayerBase + OVL_ADDR);
    if ((Address < FrameBufferBase) || ((UINT64)Address >= FrameBufferEnd)) {
      continue;
    }

    SourceSize = MmioRead32 (LayerBase + OVL_SRC_SIZE);
    Area       = (SourceSize & 0xFFFFU) * (SourceSize >> 16);
    if ((MatchingLayers == 0) || (Area > BestArea)) {
      PrimaryLayer = Index;
      BestArea     = Area;
    }

    MatchingLayers |= 1U << Index;
  }

  if (MatchingLayers == 0) {
    return;
  }

  PanelSize = (FixedPcdGet32 (PcdFrameBufferHeight) << 16) | FixedPcdGet32 (PcdFrameBufferWidth);
  LayerBase = OvlBase + PrimaryLayer * OVL_LAYER_STRIDE;
  Control   = MmioRead32 (LayerBase + OVL_LAYER_CON);
  // Windows writes BGRX directly to GOP memory. X may be zero, so per-pixel
  // alpha must be disabled in hardware even when firmware blits are opaque.
  Control &= ~(OVL_FORMAT_MASK | BIT9 | BIT10 | OVL_ALPHA_ENABLE);
  Control |= OVL_RGBA8888 | Layout->Flip | 0xFFU;
  if (FixedPcdGet8 (PcdFrameBufferPixelFormat) == PixelRedGreenBlueReserved8BitPerColor) {
    Control |= OVL_BYTE_SWAP;
  }

  MmioWrite32 (OvlBase + OVL_ROI_SIZE, PanelSize);
  MmioWrite32 (OvlBase + OVL_ROI_BGCLR, 0xFF000000U);
  MmioWrite32 (LayerBase + OVL_LAYER_CON, Control);
  MmioWrite32 (LayerBase + OVL_PITCH_MSB, 0);
  MmioWrite32 (LayerBase + OVL_PITCH, Pitch);
  MmioWrite32 (LayerBase + OVL_SRC_SIZE, PanelSize);
  MmioWrite32 (LayerBase + OVL_OFFSET, 0);
  MmioWrite32 (LayerBase + OVL_ADDR, Layout->Address);
  MmioWrite32 (OvlBase + OVL_SRC_CON, (Enabled & ~MatchingLayers) | (1U << PrimaryLayer));
}

EFI_STATUS
EFIAPI
YunluoDisplayInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_MEMORY_REGION_DESCRIPTOR FrameBuffer;
  EFI_STATUS                   Status;
  UINT32                       Stride;
  OVL_SCANOUT_LAYOUT           Layout;

  Status = LocateMemoryRegionByName ("Display Reserved", &FrameBuffer);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Stride = FixedPcdGet32 (PcdFrameBufferStride);
  if ((FixedPcdGet8 (PcdFrameBufferColorDepth) != 32) || (Stride > MAX_UINT32 / 4) ||
      (FrameBuffer.Address > MAX_UINT32) || (FrameBuffer.Length > SIZE_4GB - FrameBuffer.Address) ||
      ((UINT64)Stride * 4 * FixedPcdGet32 (PcdFrameBufferHeight) > FrameBuffer.Length) ||
      !ComputeOvlScanout (FrameBuffer.Address, FixedPcdGet32 (PcdFrameBufferWidth),
                          FixedPcdGet32 (PcdFrameBufferHeight), Stride * 4,
                          FixedPcdGet32 (PcdFrameBufferRotation), &Layout))
  {
    return EFI_UNSUPPORTED;
  }

  UpdateOverlay (YUNLUO_OVL0_BASE, (UINT32)FrameBuffer.Address, FrameBuffer.Address + FrameBuffer.Length, Stride * 4, &Layout);
  UpdateOverlay (YUNLUO_OVL1_BASE, (UINT32)FrameBuffer.Address, FrameBuffer.Address + FrameBuffer.Length, Stride * 4, &Layout);
  DEBUG ((DEBUG_INFO, "YUNLUO: OVL address 0x%x pitch %u flip 0x%x\n", Layout.Address, Stride * 4, Layout.Flip));
  DEBUG ((DEBUG_INFO, "YUNLUO: Booting Windows on Arm on virtual display - rain.buyaowole-woaphone-4k\n"));
  return EFI_SUCCESS;
}
