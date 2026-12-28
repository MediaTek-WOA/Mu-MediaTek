[Defines]
  PLATFORM_NAME                  = rothko
  PLATFORM_GUID                  = 8F1197D8-03FB-44A6-B1F6-6494A79B2A71
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/rothkoPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = rothkoPkg/rothko.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

!include MT6989Pkg/MT6989Pkg.dsc.inc

[PcdsFixedAtBuild]
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x0000000600000000
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x40600000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi K70 Ultra"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"rothko"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"ROTHKO"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"rothko"
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1220
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2712
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32
  gRothkoTokenSpaceGuid.PcdFrameBufferStride|1248
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferDelay|0

  gPcBdsPkgTokenSpaceGuid.PcdShellFile|{ 0x83, 0xA5, 0x04, 0x7C, 0x3E, 0x9E, 0x1C, 0x4F, 0xAD, 0x65, 0xE0, 0x52, 0x68, 0xD0, 0xB4, 0xD1 }

[PcdsPatchableInModule]
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1220
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2712
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|152
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|142

[LibraryClasses]
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf
  ErrataPatchesLib|MediaTekPkg/Library/MediaTekErrataPatchesLib/MediaTekErrataPatchesLib.inf
  MemoryMapLib|rothkoPkg/Library/MemoryMapLib/MemoryMapLib.inf
  SmBiosTableLib|rothkoPkg/Library/SmBiosTableLib/SmBiosTableLib.inf
  KeypadDeviceLib|rothkoPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf
  PlatformSecLib|rothkoPkg/Library/PlatformSecLib/PlatformSecLib.inf
  # Mu boot policy without the Pearl-specific ESP diagnostics and USB device modes.
  MsBootOptionsLib|PcBdsPkg/Library/MsBootOptionsLib/MsBootOptionsLib.inf
!if $(TARGET) == DEBUG
  SerialPortLib|rothkoPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf
!endif

  ShellLib|ShellPkg/Library/UefiShellLib/UefiShellLib.inf
  ShellCommandLib|ShellPkg/Library/UefiShellCommandLib/UefiShellCommandLib.inf
  HandleParsingLib|ShellPkg/Library/UefiHandleParsingLib/UefiHandleParsingLib.inf
  OrderedCollectionLib|MdePkg/Library/BaseOrderedCollectionRedBlackTreeLib/BaseOrderedCollectionRedBlackTreeLib.inf
  BcfgCommandLib|ShellPkg/Library/UefiShellBcfgCommandLib/UefiShellBcfgCommandLib.inf

[Components]
  rothkoPkg/AcpiTables/AcpiTables.inf
  rothkoPkg/Drivers/RothkoWatchdogDxe/RothkoWatchdogDxe.inf
  rothkoPkg/Drivers/RothkoTraceDxe/RothkoTrace.inf
  rothkoPkg/Drivers/RothkoDisplayDxe/RothkoDisplayDxe.inf
  rothkoPkg/Drivers/RothkoTouchDxe/RothkoTouchDxe.inf
  rothkoPkg/Drivers/RothkoHighMemDxe/RothkoHighMemDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiBusDxe/ScsiBusDxe.inf
  rothkoPkg/Drivers/ScsiDiskDxe/ScsiDiskDxe.inf {
    <BuildOptions>
      *_*_AARCH64_CC_FLAGS = -DROTHKO_UFS_LOG_HOLD25=1 -DROTHKO_UFS_NOFREQ26=1 -DROTHKO_UFS_SCSI27=1
  }
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf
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
