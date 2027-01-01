##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = pearl
  PLATFORM_GUID                  = 5B3D8F21-7A64-4C9E-B02D-8E41C6A3F5D7
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/pearlPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = pearlPkg/pearl.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6895Pkg/MT6895Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000

  #
  # CPU: all eight cores (4x Cortex-A55 + 3x Cortex-A78 + 1x Cortex-A78 prime).
  # Overrides the single-core value the shared MT6895Pkg include carries, so
  # SMBIOS Type 4 matches MADT/DSDT/PPTT.
  #
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x40C00000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Note 12T Pro"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"pearl"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Redmi_Note_12T_Pro_pearl"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Redmi Note 12T Pro"
  # Pearl is the Dimensity 8200-Ultra variant (stock ro.vendor.soc.model=MT6896);
  # it is not the Dimensity 8100 rubens (K50).  Keep the MT6895 platform naming.
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"MediaTek (TM) Dimensity 8200-Ultra @ 3.10 GHz"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorPartNumber|"MT6896"

  #
  # Simple Frame Buffer (LK scanout: 1088 px pitch, 2460 px, 32 bpp).
  # Width is the scan-buffer pitch, VisibleWidth the real 1080 px panel width.
  # The live pearl plane base is /chosen/atag,videolfb fb_base=0xfe14f000
  # inside mblock-12-framebuffer (0xfe14f000..0xfffff000, 0x1eb0000).
  #
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0xfe14f000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1088
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2460
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|1080
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|3
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferPixelFormat|0   # BGR (Windows GOP requires PixelBlueGreenRedReserved8BitPerColor)
  # Video-mode dual-pipe scanout: OVL0 @ 0x14002000 (logo) and OVL1_2L
  # @ 0x14004000 (left 540-pixel scanout).  The right half OVL1/OVL3_2L
  # (0x14402000/0x14404000) is selected by pearlPkg's SimpleFbDxe.
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0Base|0x14002000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0_2LBase|0x14004000

  #
  # Framebuffer console layout (SiliciumPkg FrameBufferSerialPortLib).
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1088
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2460
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # USB: MT6375 on i2c5 (0x11280000), SSUSB IPPC (0x11203e00), the MTK XHCI
  # controller (0x11200000) and the U2 PHY (t-phy@11e40000).
  #
  gMediaTekTokenSpaceGuid.PcdI2cBase|0x11280000
  gMediaTekTokenSpaceGuid.PcdIppcBase|0x11203e00
  gMediaTekTokenSpaceGuid.PcdXhciBase|0x11200000
  gMediaTekTokenSpaceGuid.PcdU2PhyBase|0x11e40000
  gMediaTekTokenSpaceGuid.PcdPericfgAoBase|0x11036000

  #
  # UFS host controller (mainline mt6895.dtsi ufshci@112b0000).
  #
  gMediaTekTokenSpaceGuid.PcdUfsHostControllerBase|0x112b0000

  #
  # Keypad: KPD controller (kp@1c00e000) and SPMI PMIF (spmi@1c804000).
  #
  gMediaTekTokenSpaceGuid.PcdKeypadBase|0x1c00e000
  gMediaTekTokenSpaceGuid.PcdPmifBase|0x1c804000

  #
  # Boot Manager: no countdown for bring-up
  #
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|0

  #
  # Normal boot order. The keypad driver now provides Volume Up, so the
  # Boot Manager can be entered with Volume Up.
  #
  gSiliciumPkgTokenSpaceGuid.PcdUefiShellBootFirst|FALSE

  #
  # Boot log: error-only for the interactive Boot Manager. Use 0x8000104F
  # when UFS/link-up diagnostics are needed.
  #
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x8000004F

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|pearlPkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # Used by MtkUsbDxe to expose the XHCI as a non-discoverable PCI device.
  #
  NonDiscoverableDeviceRegistrationLib|MdeModulePkg/Library/NonDiscoverableDeviceRegistrationLib/NonDiscoverableDeviceRegistrationLib.inf

  #
  # Used by the SCSI bus/disk drivers on top of the UFS pass-thru driver.
  #
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf

  #
  # Pearl keypad: volume-down on the MT6895 KPD, volume-up/power on MT6363.
  #
  KeypadDeviceLib|pearlPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  ErrataPatchesLib|MediaTekPkg/Library/MediaTekErrataPatchesLib/MediaTekErrataPatchesLib.inf

  #
  # Add the UEFI Shell to the Boot Manager for UFS/FAT diagnostics.
  #
  PlatformBootOptionsLib|pearlPkg/Library/PlatformBootOptionsLib/PlatformBootOptionsLib.inf

  #
  # UEFI Shell dependencies.
  #
  ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
  ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
  HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
  OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf

[Components]
!if $(USE_CUSTOM_DISPLAY_DRIVER) == 1
  #
  # Custom display: MT6895 LK handoff takeover (OVL fixup) for pearl's
  # 1080x2460 video-mode dual-pipe LCD.  Local copy corrects the right-half
  # OVL3_2L base to 0x14404000 without touching shared MT6895Pkg.
  #
  pearlPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf
!endif

  #
  # ACPI tables (MADT/GTDT/FADT/DSDT) for Windows and ACPI-aware OSes.
  #
  pearlPkg/AcpiTables/AcpiTables.inf

  #
  # Mask every GIC source and disarm the EL1 architected timers just before
  # ExitBootServices, so Windows inherits a CPU with nothing armed
  # (port of yunluoPkg/Drivers/HandoffQuiesceDxe).  Also applies the generic
  # MT6895 CPU DVFS boost and pearl's own USB 2.0 HS PHY tuning before EBS.
  #
  pearlPkg/Drivers/HandoffQuiesceDxe/HandoffQuiesceDxe.inf

  #
  # Mali-G610 Phase 0A: power MFG1..12 and set a fixed 610 MHz core clock,
  # then log GPU_ID/SHADER_PRESENT/SHADER_READY without starting the MCU.
  # Shared MT6895Pkg driver, hardware-verified on yuechu and the same
  # MT6895/MT6368 rails on pearl.
  #
  MT6895Pkg/Drivers/Mt6895GpuDxe/Mt6895GpuDxe.inf

  #
  # USB host: non-discoverable XHCI registration + stock XHCI driver
  #
  MdeModulePkg/Bus/Pci/NonDiscoverablePciDeviceDxe/NonDiscoverablePciDeviceDxe.inf
  MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf

  #
  # SCSI stack: the UFS pass-thru driver produces an ExtScsiPassThru
  # protocol; ScsiBus/ScsiDisk turn the LUNs into BlockIo devices.
  #
  MdeModulePkg/Bus/Scsi/ScsiBusDxe/ScsiBusDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiDiskDxe/ScsiDiskDxe.inf

  #
  # Keypad (volume down on KPD, volume up/power on MT6363) and its text input
  # front-end.
  #
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf

  #
  # UEFI Shell for UFS/FAT and Windows PE diagnostics.
  #
  ShellPkg/Application/Shell/Shell.inf
