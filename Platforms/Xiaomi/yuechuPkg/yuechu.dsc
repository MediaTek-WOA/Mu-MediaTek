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
  PLATFORM_NAME                  = yuechu
  PLATFORM_GUID                  = C1BEE47A-496C-4F75-AA93-CBA9B0CCF324
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/yuechuPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = yuechuPkg/yuechu.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6896Pkg/MT6896Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000

  #
  # CPU: all eight cores (4x Cortex-A55 + 3x Cortex-A78 + 1x Cortex-A78 prime).
  # Overrides the single-core value the shared MT6895Pkg include carries.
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
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Xiaomi Civi 3"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"yuechu"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Xiaomi_Civi_3_yuechu"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Xiaomi Civi 3"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"MediaTek (TM) Dimensity 8200-Ultra @ 3.10 GHz"

  #
  # Simple Frame Buffer (LK scanout: 1088 px pitch, 2400 px, 32 bpp).
  # LK's framebuffer region is 0xfe20f000 + 0x1df0000 on yuechu
  # (/chosen/atag,videolfb on the running device); the panel is an OLED
  # in MIPI DSI command mode (m9_42_02_0a_dsc_cmd). Width is the scan-buffer
  # pitch, VisibleWidth the real 1080 px panel width.
  #
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0xfe20f000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1088
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2400
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|1080
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|3
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferPixelFormat|0   # BGR (Windows GOP requires PixelBlueGreenRedReserved8BitPerColor)
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0Base|0x14002000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0_2LBase|0x14003000

  #
  # Framebuffer console layout (SiliciumPkg FrameBufferSerialPortLib, DEBUG
  # builds only).  Frames are pushed to the panel explicitly on yuechu, so
  # the 10 ms per-line settle delay pearl needs is not required.
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1088
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2400
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferDelay|1000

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
  # Boot Manager: wait 30 s so the firmware console can be read before the
  # first boot option (the Windows PE on the ESP) starts.
  #
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|3

  #
  # Normal boot order. The keypad driver provides Volume Up, so the
  # Boot Manager can be entered with Volume Up.
  #
  gSiliciumPkgTokenSpaceGuid.PcdUefiShellBootFirst|FALSE

  #
  # Boot log: errors and warnings only. The DEBUG build mirrors the log into
  # the ramoops console zone, which holds about 180 KiB, so the module load
  # and protocol chatter (0x8000004F) stays off.
  #
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000006

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|yuechuPkg/Library/MemoryMapLib/MemoryMapLib.inf

!if $(TARGET) == DEBUG
  #
  # DEBUG console on the LK framebuffer.  The yuechu copy additionally pushes
  # every line to the command-mode panel and mirrors the log into the
  # ramoops console zone.
  #
  SerialPortLib|yuechuPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf
!endif

  #
  # Used by MtkUsbDxe to expose the XHCI as a non-discoverable PCI device.
  #
  NonDiscoverableDeviceRegistrationLib|MdeModulePkg/Library/NonDiscoverableDeviceRegistrationLib/NonDiscoverableDeviceRegistrationLib.inf

  #
  # Used by the SCSI bus/disk drivers on top of the UFS pass-thru driver.
  #
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf

  #
  # yuechu keypad: volume-up on the MT6895 KPD, volume-down/power on MT6363.
  #
  KeypadDeviceLib|yuechuPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  ErrataPatchesLib|MediaTekPkg/Library/MediaTekErrataPatchesLib/MediaTekErrataPatchesLib.inf

  #
  # Add the UEFI Shell to the Boot Manager for UFS/FAT diagnostics.
  #
  PlatformBootOptionsLib|yuechuPkg/Library/PlatformBootOptionsLib/PlatformBootOptionsLib.inf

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
  # Custom display: MT6895 LK handoff takeover (OVL fixup) plus the DSI
  # frame trigger the command-mode OLED needs.
  #
  yuechuPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf
!endif

  #
  # ACPI tables (MADT/GTDT/FADT/DSDT) for Windows and ACPI-aware OSes.
  #
  yuechuPkg/AcpiTables/AcpiTables.inf

  #
  # Mask every GIC source and disarm the EL1 architected timers just before
  # ExitBootServices, so Windows inherits a CPU with nothing armed
  # (port of yunluoPkg/Drivers/HandoffQuiesceDxe).
  #
  yuechuPkg/Drivers/HandoffQuiesceDxe/HandoffQuiesceDxe.inf

  #
  # Mali-G610 Phase 0A: power MFG1..12 and set a fixed 610 MHz core clock,
  # then log GPU_ID/SHADER_PRESENT/SHADER_READY without starting the MCU.
  # Shared MT6895Pkg driver, opt-in on yuechu only for now.
  #
  yuechuPkg/Drivers/Mt6895GpuDxe/Mt6895GpuDxe.inf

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
  # Keypad (volume up on KPD, volume down/power on MT6363) and its text input
  # front-end.
  #
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf

  #
  # UEFI Shell for UFS/FAT and Windows PE diagnostics.
  #
  ShellPkg/Application/Shell/Shell.inf
