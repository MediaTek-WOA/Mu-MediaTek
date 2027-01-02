##
# MediaTek MT6896 (Dimensity 8200) platform defaults for pearl and yuechu.
#
# The SoC shares the MT6895 platform drivers and PCD layout, so include the
# MT6895Pkg definitions first and override the MT6896-specific CPU/SMBIOS
# identity here.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

!include MT6895Pkg/MT6895Pkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # CPU / SMBIOS identity: MT6896 is the Dimensity 8200 (4+3+1 cores,
  # 3.10 GHz prime).  Keep the frequency in the model string.
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"MediaTek (TM) Dimensity 8200 @ 3.10 GHz"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosProcessorPartNumber|"MT6896"
