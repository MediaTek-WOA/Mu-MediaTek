/** @file
  Report installed DRAM independently of LK carveouts and DXE dispatch order.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/PcdLib.h>
#include <Library/SmBiosTableLib.h>

VOID
PlatformUpdateSmBiosTables (IN OUT EFI_SMBIOS_TABLES *SmBiosTables)
{
  CONST UINT64 Base = FixedPcdGet64 (PcdSystemMemoryBase);
  CONST UINT64 Size = FixedPcdGet64 (PcdSystemMemorySize);

  // The 24 GiB configuration fits the standard Type 16/17/19 fields.
  SmBiosTables->Type16->Table.MaximumCapacity = (UINT32)(Size / SIZE_1KB);
  SmBiosTables->Type17->Table.Size            = (UINT16)(Size / SIZE_1MB);
  SmBiosTables->Type17->Table.VolatileSize    = Size;
  SmBiosTables->Type19->Table.StartingAddress = (UINT32)(Base / SIZE_1KB);
  SmBiosTables->Type19->Table.EndingAddress   = (UINT32)((Base + Size - 1) / SIZE_1KB);
}

VOID
PlatformSmBiosCleanUp (IN OUT EFI_SMBIOS_TABLES *SmBiosTables)
{
  (VOID)SmBiosTables;
}
