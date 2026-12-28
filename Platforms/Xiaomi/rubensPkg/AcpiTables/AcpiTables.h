/** @file
  ACPI table defines for the Redmi K50 (rubens, MT6895).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef __RUBENS_ACPITABLES_H__
#define __RUBENS_ACPITABLES_H__

#include <IndustryStandard/Acpi.h>

#define EFI_ACPI_OEM_ID                       {'R','U','B','E','N','S'}
#define EFI_ACPI_OEM_TABLE_ID                 SIGNATURE_64 ('R','U','B','E','N','S','M','T')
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

//
// Platform hardware (mainline mt6895.dtsi / mt6895-xiaomi-rubens.dts).
//
#define RUBENS_GIC_DISTRIBUTOR_BASE     0x0C000000
#define RUBENS_GIC_REDISTRIBUTOR_BASE   0x0C040000
#define RUBENS_GIC_REDISTRIBUTOR_SIZE   0x00100000
#define RUBENS_GIC_REDISTRIBUTOR_STRIDE 0x00020000
#define RUBENS_CPU_COUNT                8

//
// CPU MPIDRs.  The MT6895 DTS lists cpu0..cpu7 with reg = 0x0000, 0x0100,
// ... 0x0700 (confirmed from /sys/firmware/devicetree/base/cpus/*/reg on
// the device): the core number sits in Aff1, regardless of the cluster the
// core belongs to (4x Cortex-A55, 3x Cortex-A78, 1x Cortex-A78 prime).
// Windows matches each GICC entry against MPIDR, so a wrong layout here
// makes it fault before the first thread exists.
//
#define RUBENS_MPIDR(i)  ((i) * 0x100)

#endif // __RUBENS_ACPITABLES_H__
