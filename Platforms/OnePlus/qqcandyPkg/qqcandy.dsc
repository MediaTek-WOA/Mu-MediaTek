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
  PLATFORM_NAME                  = qqcandy
  PLATFORM_GUID                  = 20BD03A3-750A-4BC4-B4B6-2A82078348AA
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/qqcandyPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = qqcandyPkg/qqcandy.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6895Pkg/MT6895Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory.  QQCANDY_RAM_8G is supplied by DeviceBuild.py from the
  # build_uefi.py model argument: -m 0 = 12 GiB, -m 1 = 8 GiB.
  # The matching MemoryMapLib is selected in [LibraryClasses] below.
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
!if $(QQCANDY_RAM_8G) == TRUE
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x200000000
!else
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000
!endif

  #
  # CPU: all eight cores (4x Cortex-A55 + 3x Cortex-A78 + 1x Cortex-A78 big).
  # Overrides the shared MT6895Pkg include value so SMBIOS Type 4 matches
  # MADT/DSDT/PPTT.
  #
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x40C00000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS: OnePlus SKU naming for the Ace Racing Edition (PGZ110 / OP5911).
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"OnePlus"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"OnePlus Ace Racing Edition"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"qqcandy"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"OnePlus_Ace_Racing_Edition_qqcandy"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"OnePlus Ace Racing Edition"
  #
  # CPU identity: MT6895Z (Dimensity 8100-Max) shares the MT6895Pkg topology
  # and SMBIOS processor strings ("MediaTek (TM) Dimensity 8100 @ 2.85 GHz" /
  # "MT6895"), so no override is made here.
  #

  #
  # Simple Frame Buffer (LK scanout: 1088 px pitch, 2412 px, 32 bpp).
  # Width is the scan-buffer pitch (DRM plane pitch = 4352 bytes), VisibleWidth
  # the real 1080 px panel width.  The live qqcandy plane base is
  # /chosen/atag,videolfb fb_base=0xfe1af000 inside mblock-14-framebuffer
  # (0xfe1af000..0xffffefff, 0x1e50000 bytes, 3 layers).
  #
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferAddress|0xfe1af000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferWidth|1088
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferHeight|2412
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|1080
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferLayers|3
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferPixelFormat|0   # BGR (Windows GOP requires PixelBlueGreenRedReserved8BitPerColor)
  # Video-mode dual-pipe scanout: OVL0 @ 0x14002000 (logo) and OVL1_2L
  # @ 0x14004000 (left 540-pixel scanout).  The right half OVL1/OVL3_2L
  # (0x14402000/0x14404000) is selected by qqcandyPkg's SimpleFbDxe.
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0Base|0x14002000
  gMediaTekTokenSpaceGuid.PcdMipiFrameBufferOvl0_2LBase|0x14004000

  #
  # Framebuffer console layout (SiliciumPkg FrameBufferSerialPortLib).
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1088
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2412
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
  # UFS host controller (ufshci@112b0000, Samsung KLUEG4RHGB-B0E1).
  #
  gMediaTekTokenSpaceGuid.PcdUfsHostControllerBase|0x112b0000

  #
  # Keypad: PIO (pio@10005000, GPIO127 volume-down) and SPMI PMIF
  # (spmi@1c804000, MT6363 volume-up/power); KPD bases kept for reference.
  #
  gMediaTekTokenSpaceGuid.PcdKeypadBase|0x1c00e000
  gMediaTekTokenSpaceGuid.PcdPmifBase|0x1c804000

  #
  # Boot Manager: 3 s countdown for first bring-up so the firmware console
  # can be read before the UEFI Shell boot option starts.
  #
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|3

  #
  # Normal boot order. Volume Up enters the Boot Manager.
  #
  gSiliciumPkgTokenSpaceGuid.PcdUefiShellBootFirst|FALSE

  #
  # Boot log: errors and warnings only in RELEASE.  DEBUG builds log
  # everything and mirror it into the ramoops console/pmsg zones so a
  # boot failure with a black panel can still be read from
  # /sys/fs/pstore/console-ramoops-0 after returning to Android.
  #
!if $(TARGET) == DEBUG
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x8000004F
!else
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000006
!endif

[LibraryClasses]
  #
  # DEBUG console on the LK framebuffer plus the ramoops mirror.
  #
!if $(TARGET) == DEBUG
  SerialPortLib|qqcandyPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf
!endif
  #
  # Memory Libraries: separate maps for the 12 GiB (-m 0) and 8 GiB (-m 1)
  # RAM variants.
  #
!if $(QQCANDY_RAM_8G) == TRUE
  MemoryMapLib|qqcandyPkg/Library/MemoryMapLib8G/MemoryMapLib.inf
!else
  MemoryMapLib|qqcandyPkg/Library/MemoryMapLib/MemoryMapLib.inf
!endif

  #
  # qqcandy-local override of the shared MediaTekPkg RamManagerLib: report
  # PcdSystemMemorySize instead of decoding the EMI registers.  The shared
  # 2-channel/2-rank EMI decode over-counts on the MT6895Z 4-channel layout
  # and made RamManagerDxe publish conventional memory beyond the end of
  # DRAM (Windows Phase 0 bugcheck 0x2B PANIC_STACK_SWITCH).
  #
  RamManagerLib|qqcandyPkg/Library/RamManagerLib/RamManagerLib.inf

  #
  # Used by MtkUsbDxe to expose the XHCI as a non-discoverable PCI device.
  #
  NonDiscoverableDeviceRegistrationLib|MdeModulePkg/Library/NonDiscoverableDeviceRegistrationLib/NonDiscoverableDeviceRegistrationLib.inf

  #
  # Used by the SCSI bus/disk drivers on top of the UFS pass-thru driver.
  #
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf

  #
  # qqcandy keypad: volume-down on PIO GPIO127 (active low), volume-up/power
  # on the MT6363 PMIC over SPMI.
  #
  KeypadDeviceLib|qqcandyPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  #
  # Shared MediaTek ErrataPatchesLib (clean HalpPowerPsciCpuOn GZ/EL1 patch,
  # without the bring-up diagnostic shellcode probe).
  #
  ErrataPatchesLib|MediaTekPkg/Library/MediaTekErrataPatchesLib/MediaTekErrataPatchesLib.inf

  #
  # Add the UEFI Shell to the Boot Manager for UFS/FAT diagnostics.
  #
  PlatformBootOptionsLib|qqcandyPkg/Library/PlatformBootOptionsLib/PlatformBootOptionsLib.inf

  #
  # qqcandy-local override of the shared SiliciumPkg MsBootOptionsLib: the
  # shared copy dumps a Xiaomi pearl boot log from the hard-coded address
  # 0x7F241000 during BDS, which is GZ/TEE reserved memory on qqcandy and is
  # not mapped (Data Abort, ESR 0x96000000, FAR 0x7F241000 on first boot).
  #
  MsBootOptionsLib|qqcandyPkg/Library/MsBootOptionsLib/MsBootOptionsLib.inf

  #
  # UEFI Shell dependencies.
  #
  ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
  ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
  HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
  BcfgCommandLib|ShellPkg/Library/UefiShellBcfgCommandLib/UefiShellBcfgCommandLib.inf
  OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf

[Components]
!if $(USE_CUSTOM_DISPLAY_DRIVER) == 1
  #
  # Custom display: MT6895Z LK handoff takeover (OVL fixup) for qqcandy's
  # 1080x2412 video-mode dual-pipe LCD.
  #
  qqcandyPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf
!endif

  #
  # ACPI tables (MADT/GTDT/FADT/DSDT/PPTT) for Windows and ACPI-aware OSes.
  #
  qqcandyPkg/AcpiTables/AcpiTables.inf

  #
  # Mask every GIC source and disarm the EL1 architected timers just before
  # ExitBootServices, so Windows inherits a CPU with nothing armed.  Also
  # applies the generic MT6895 CPU DVFS boost and qqcandy's own USB 2.0 HS
  # PHY tuning before EBS.
  #
  qqcandyPkg/Drivers/HandoffQuiesceDxe/HandoffQuiesceDxe.inf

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
  # Keypad (volume down on PIO GPIO127, volume up/power on MT6363) and its
  # text input
  # front-end.
  #
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf

  #
  # UEFI Shell for UFS/FAT and Windows PE diagnostics.
  #
  # ShellLibConstructor must not auto-initialize: the standalone Shell
  # application has no Shell protocol yet when its constructors run, so
  # PcdShellLibAutoInitialize=TRUE makes ShellLibConstructor return
  # EFI_NOT_FOUND and ASSERT in AutoGen.c.  The command libraries are
  # linked in as NULL classes (same layout as rothko) so inner commands
  # (ls, map, devtree, ...) are present.
  #
  ShellPkg/Application/Shell/Shell.inf {
    <PcdsFixedAtBuild>
      gEfiShellPkgTokenSpaceGuid.PcdShellLibAutoInitialize|FALSE
    <LibraryClasses>
      NULL|ShellPkg/Library/UefiShellLevel1CommandsLib/UefiShellLevel1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel2CommandsLib/UefiShellLevel2CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel3CommandsLib/UefiShellLevel3CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDriver1CommandsLib/UefiShellDriver1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDebug1CommandsLib/UefiShellDebug1CommandsLib.inf
  }
