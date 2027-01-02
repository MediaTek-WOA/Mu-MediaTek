/**
  Multiple APIC Description Table (MADT) for MT6896 (Dimensity 8200).

  Included by the platform Madt.aslc after AcpiTables.h so the platform OEM
  identifiers and ACPI_HEADER macro are available.

  Describes the GICv3 distributor, the redistributor discovery range and the
  8 CPU cores (4x Cortex-A55 + 3x Cortex-A78 + 1x Cortex-A78 Prime = 4+3+1).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#pragma pack (1)

#define MT6896_CPU_COUNT                8
#define MT6896_GIC_DISTRIBUTOR_BASE     0x0C000000
#define MT6896_GIC_REDISTRIBUTOR_BASE   0x0C040000
#define MT6896_GIC_REDISTRIBUTOR_SIZE   0x00100000
#define MT6896_GIC_REDISTRIBUTOR_STRIDE 0x00020000

//
// MT6896 DTS lists cpu0..cpu7 with reg = 0x0000, 0x0100, ... 0x0700:
// the core number sits in Aff1 regardless of cluster.  Windows matches each
// GICC entry against MPIDR.
//
#define MT6896_MPIDR(i)  ((i) * 0x100)

typedef struct {
  EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE_HEADER  Header;
  EFI_ACPI_6_3_GIC_STRUCTURE                           GicInterfaces[MT6896_CPU_COUNT];
  EFI_ACPI_6_3_GIC_DISTRIBUTOR_STRUCTURE               GicDistributor;
  EFI_ACPI_6_3_GICR_STRUCTURE                          GicRedistributor;
} MT6896_MULTIPLE_APIC_DESCRIPTION_TABLE;

#pragma pack ()

#define MT6896_GICC(i, eff) {                                     \
    EFI_ACPI_6_3_GIC,                                             \
    sizeof (EFI_ACPI_6_3_GIC_STRUCTURE),                          \
    EFI_ACPI_RESERVED_WORD,                                       \
    (i),                                                          \
    (i),                                                          \
    EFI_ACPI_6_3_GIC_ENABLED,                                     \
    0,                                                            \
    23,                                                           \
    0,                                                            \
    0,                                                            \
    0,                                                            \
    0,                                                            \
    25,                                                           \
    0,                                                            \
    MT6896_MPIDR (i),                                             \
    (eff),                                                        \
    0,                                                            \
    0                                                             \
  }

MT6896_MULTIPLE_APIC_DESCRIPTION_TABLE Madt = {
  {
    ACPI_HEADER (
      EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE,
      MT6896_MULTIPLE_APIC_DESCRIPTION_TABLE,
      EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE_REVISION
      ),
    0,                                        // UINT32 LocalApicAddress
    0                                         // UINT32 Flags
  },
  {
    MT6896_GICC (0, 0),
    MT6896_GICC (1, 0),
    MT6896_GICC (2, 0),
    MT6896_GICC (3, 0),
    MT6896_GICC (4, 1),
    MT6896_GICC (5, 1),
    MT6896_GICC (6, 1),
    MT6896_GICC (7, 2)
  },
  {
    EFI_ACPI_6_3_GICD,                        // UINT8  Type
    sizeof (EFI_ACPI_6_3_GIC_DISTRIBUTOR_STRUCTURE),  // UINT8 Length
    EFI_ACPI_RESERVED_WORD,                   // UINT16 Reserved1
    0,                                        // UINT32 GicId
    MT6896_GIC_DISTRIBUTOR_BASE,              // UINT64 PhysicalBaseAddress
    0,                                        // UINT32 SystemVectorBase
    EFI_ACPI_6_3_GIC_V3,                      // UINT8  GicVersion
    { EFI_ACPI_RESERVED_BYTE, EFI_ACPI_RESERVED_BYTE, EFI_ACPI_RESERVED_BYTE }
  },
  {
    EFI_ACPI_6_3_GICR,                        // UINT8  Type
    sizeof (EFI_ACPI_6_3_GICR_STRUCTURE),     // UINT8  Length
    EFI_ACPI_RESERVED_WORD,                   // UINT16 Reserved
    MT6896_GIC_REDISTRIBUTOR_BASE,            // UINT64 DiscoveryRangeBaseAddress
    MT6896_GIC_REDISTRIBUTOR_SIZE             // UINT32 DiscoveryRangeLength
  }
};

//
// Reference the table being generated to prevent the optimizer from removing
// the data structure from the executable.
//
VOID * CONST ReferenceAcpiTable = &Madt;
