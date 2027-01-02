/** @file
  ACPI platform table defines for the Xiaomi Civi 3
  (yuechu, MediaTek MT6896 / Dimensity 8200).

  CPU/GIC topology definitions live in MT6896Pkg/Include/Acpi/.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef __YUECHU_ACPITABLES_H__
#define __YUECHU_ACPITABLES_H__

#include <IndustryStandard/Acpi.h>

#define EFI_ACPI_OEM_ID                       {'Y','U','E','C','H','U'}
#define EFI_ACPI_OEM_TABLE_ID                 SIGNATURE_64 ('Y','U','E','C','H','U','M','T')
#define EFI_ACPI_OEM_REVISION                 0x00000001
#define EFI_ACPI_CREATOR_ID                   SIGNATURE_32 ('E','D','K','2')
#define EFI_ACPI_CREATOR_REVISION             0x00010000

//
// A macro to initialise the common header part of EFI ACPI tables.
//
#define ACPI_HEADER(Signature, Type, Revision) {                  \
    Signature,                      /* UINT32  Signature       */  \
    sizeof (Type),                  /* UINT32  Length          */  \
    Revision,                       /* UINT8   Revision        */  \
    0,                              /* UINT8   Checksum        */  \
    EFI_ACPI_OEM_ID,                /* UINT8   OemId[6]        */  \
    EFI_ACPI_OEM_TABLE_ID,          /* UINT64  OemTableId      */  \
    EFI_ACPI_OEM_REVISION,          /* UINT32  OemRevision     */  \
    EFI_ACPI_CREATOR_ID,            /* UINT32  CreatorId       */  \
    EFI_ACPI_CREATOR_REVISION       /* UINT32  CreatorRevision */  \
  }

//
// NULL_GAS: a generic address structure meaning "register not present".
// (The vendor tree gets this from EmbeddedPkg's AcpiLib.h; define it
// locally so the tables build in any tree.)
//
#define NULL_GAS  { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, EFI_ACPI_6_3_UNDEFINED, 0L }

#endif // __YUECHU_ACPITABLES_H__
