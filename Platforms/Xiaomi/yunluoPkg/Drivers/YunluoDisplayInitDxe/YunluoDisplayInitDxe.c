/** @file
  Reuse the Redmi Pad display pipeline initialized by LK.
  Only enabled layers sourcing pixels inside the board framebuffer carveout
  are updated. Panel/DSI initialization and other layers remain owned by LK.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PcdLib.h>

#include "OvlScanout.h"

#define YUNLUO_OVL0_BASE  0x14005000U
#define YUNLUO_OVL1_BASE  0x14006000U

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

  Enabled = MmioRead32 (OvlBase + 0x2C);
  for (Index = 0; Index < 4; Index++) {
    if ((Enabled & (1U << Index)) == 0) {
      continue;
    }

    Address = MmioRead32 (OvlBase + 0xF40 + Index * 0x20);
    if ((Address < FrameBufferBase) || ((UINT64)Address >= FrameBufferEnd)) {
      continue;
    }

    // Preserve layer alpha. Rotate at scanout so all GOP users draw upright.
    MmioWrite32 (OvlBase + 0x30 + Index * 0x20,
                 (MmioRead32 (OvlBase + 0x30 + Index * 0x20) & 0x9FF) | 0x01002000 | Layout->Flip);
    MmioWrite32 (OvlBase + 0x44 + Index * 0x20, Pitch);
    MmioWrite32 (OvlBase + 0x38 + Index * 0x20,
                 (FixedPcdGet32 (PcdFrameBufferHeight) << 16) | FixedPcdGet32 (PcdFrameBufferWidth));
    MmioWrite32 (OvlBase + 0x3C + Index * 0x20, 0);
    MmioWrite32 (OvlBase + 0xF40 + Index * 0x20, Layout->Address);
  }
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
  return EFI_SUCCESS;
}
