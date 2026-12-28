##
# MediaTek MT6989 (Dimensity 9300+)
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

[Defines]
  USE_PHYSICAL_TIMER = 1

!include SiliciumPkg/SiliciumPkg.dsc.inc

[BuildOptions]
  *_*_AARCH64_CC_FLAGS = -march=armv8.2-a+crypto+rcpc -mstrict-align

[PcdsFixedAtBuild]
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  gArmPlatformTokenSpaceGuid.PcdClusterCount|3
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x0C400000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x0C440000
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"MediaTek Dimensity 9300+"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorPartNumber|"MT6989"

[LibraryClasses]
  GpioImplLib|MT6989Pkg/Library/GpioImplLib/GpioImplLib.inf

[Components]
  MediaTekPkg/Drivers/GpioDxe/GpioDxe.inf
  MediaTekPkg/Drivers/MtkParkingProtocolDxe/MtkParkingProtocolDxe.inf
  MT6989Pkg/Drivers/MtkUfsDxe/MtkUfsDxe.inf {
    <BuildOptions>
      *_*_AARCH64_CC_FLAGS = -DROTHKO_UFS_LOG_HOLD25=1 -DROTHKO_UFS_NOFREQ26=1 -DROTHKO_UFS_SCSI27=1
  }
  MT6989Pkg/Drivers/MtkUfsPassThruDxe/UfsPassThruDxe.inf {
    <BuildOptions>
      *_*_AARCH64_CC_FLAGS = -DROTHKO_UFS_LOG_HOLD25=1 -DROTHKO_UFS_NOFREQ26=1 -DROTHKO_UFS_SCSI27=1
  }
