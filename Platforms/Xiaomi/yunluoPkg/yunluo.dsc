##
# Redmi Pad (yunluo), MediaTek MT6789 / Helio G99.
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  PLATFORM_NAME                  = yunluo
  PLATFORM_GUID                  = 7C4E1B92-3F5A-4D8E-9A21-6B0F2C7D4E31
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/yunluoPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = yunluoPkg/yunluo.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6789Pkg/MT6789Pkg.dsc.inc

[PcdsFixedAtBuild]
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x0000000180000000
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x42200000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Pad"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"yunluo"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Redmi_Pad_yunluo"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Redmi Pad"
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1200
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2000
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32
  gYunluoTokenSpaceGuid.PcdFrameBufferStride|1200
  gYunluoTokenSpaceGuid.PcdFrameBufferRotation|180
  gYunluoTokenSpaceGuid.PcdFrameBufferPixelFormat|1
  gYunluoTokenSpaceGuid.PcdFrameBufferOpaqueAlpha|TRUE
  gYunluoTokenSpaceGuid.PcdFrameBufferWriteBack|TRUE

  gPcBdsPkgTokenSpaceGuid.PcdShellFile|{ 0x83, 0xA5, 0x04, 0x7C, 0x3E, 0x9E, 0x1C, 0x4F, 0xAD, 0x65, 0xE0, 0x52, 0x68, 0xD0, 0xB4, 0xD1 }

[PcdsPatchableInModule]
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1200
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2000
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|150
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|105

[LibraryClasses]
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf
  ErrataPatchesLib|MediaTekPkg/Library/MediaTekErrataPatchesLib/MediaTekErrataPatchesLib.inf
  MemoryMapLib|yunluoPkg/Library/MemoryMapLib/MemoryMapLib.inf
  KeypadDeviceLib|yunluoPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  PlatformSecLib|yunluoPkg/Library/PlatformSecLib/PlatformSecLib.inf
  DeviceBootManagerLib|yunluoPkg/Library/DeviceBootManagerLib/DeviceBootManagerLib.inf
  # Mu boot policy without the Pearl-specific ESP diagnostics and USB device modes.
  MsBootOptionsLib|PcBdsPkg/Library/MsBootOptionsLib/MsBootOptionsLib.inf
!if $(TARGET) == DEBUG
  SerialPortLib|yunluoPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf
!endif

  ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
  ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
  HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
  OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf
  BcfgCommandLib|ShellPkg/Library/UefiShellBcfgCommandLib/UefiShellBcfgCommandLib.inf

!if $(TARGET) == DEBUG
[LibraryClasses.common.DXE_RUNTIME_DRIVER]
  # Runtime services must stop drawing to the physical framebuffer at EBS.
  DebugLib|MdePkg/Library/DxeRuntimeDebugLibSerialPort/DxeRuntimeDebugLibSerialPort.inf
!endif

[Components]
  yunluoPkg/Drivers/YunluoDisplayInitDxe/YunluoDisplayInitDxe.inf
  yunluoPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf
  yunluoPkg/Drivers/MtkUfsDxe/MtkUfsDxe.inf
  yunluoPkg/Drivers/MtkUfsPassThruDxe/UfsPassThruDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiBusDxe/ScsiBusDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiDiskDxe/ScsiDiskDxe.inf
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
  yunluoPkg/Application/YunluoUsbMsd/YunluoUsbMsd.inf
  ShellPkg/Application/Shell/Shell.inf {
    <PcdsFixedAtBuild>
      gEfiShellPkgTokenSpaceGuid.PcdShellLibAutoInitialize|FALSE
    <LibraryClasses>
      NULL|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
      NULL|ShellPkg/Library/UefiShellLevel1CommandsLib/UefiShellLevel1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel2CommandsLib/UefiShellLevel2CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellLevel3CommandsLib/UefiShellLevel3CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDriver1CommandsLib/UefiShellDriver1CommandsLib.inf
      NULL|ShellPkg/Library/UefiShellDebug1CommandsLib/UefiShellDebug1CommandsLib.inf
  }

  MdeModulePkg/Universal/Acpi/AcpiTableDxe/AcpiTableDxe.inf
  MdeModulePkg/Universal/Acpi/AcpiPlatformDxe/AcpiPlatformDxe.inf
  yunluoPkg/AcpiTables/AcpiTables.inf
