/**
  Processor Properties Topology Table (PPTT) for MT6896 (Dimensity 8200).

  Included by the platform Pptt.aslc after AcpiTables.h so the platform OEM
  identifiers and ACPI_HEADER macro are available.

  Describes the single SoC package, shared 4 MiB L3 cache, and 3 clusters:
    - Cluster 0: 4x Cortex-A55  (32 KiB L1I + 32 KiB L1D + 128 KiB L2, per core)
    - Cluster 1: 3x Cortex-A78  (64 KiB L1I + 64 KiB L1D + 512 KiB L2, per core)
    - Cluster 2: 1x Cortex-A78P (64 KiB L1I + 64 KiB L1D + 512 KiB L2)

  Every L1/L2 cache is a private per-core resource referenced from its own
  leaf node (Cortex-A55/A78 L2 is core-private in DynamIQ).  The 4 MiB L3 is
  attached to the package node, so it is shared by all eight cores.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#define MT6896_PPTT_CORES           8U
#define MT6896_PPTT_CACHES_PER_CORE 3U

#pragma pack (1)

typedef struct {
  EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR  Node;
  UINT32                                 Resources[1];
} MT6896_PPTT_NODE_1RES;

typedef struct {
  EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR  Node;
  UINT32                                 Resources[MT6896_PPTT_CACHES_PER_CORE];
} MT6896_PPTT_CORE_NODE;

typedef struct {
  EFI_ACPI_DESCRIPTION_HEADER            Header;
  EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE      L3Cache;
  MT6896_PPTT_NODE_1RES                  Package;
  EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR  Cluster[3];
  EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE      CoreCaches[MT6896_PPTT_CORES][MT6896_PPTT_CACHES_PER_CORE];
  MT6896_PPTT_CORE_NODE                  Cores[MT6896_PPTT_CORES];
} MT6896_PPTT_TABLE;

#pragma pack ()

#define MT6896_PPTT_CACHE_FLAGS  { 1, 1, 1, 1, 1, 1, 1, 0 }

/* Cache attributes: AllocationType, CacheType, WritePolicy(WB=0) */
#define MT6896_PPTT_CACHE(Next, Size, Sets, Assoc, Alloc, CacheType, Line) { \
    EFI_ACPI_6_3_PPTT_TYPE_CACHE,                              \
    sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE),                \
    { 0, 0 },                                                  \
    MT6896_PPTT_CACHE_FLAGS,                                   \
    (Next),                                                    \
    (Size),                                                    \
    (Sets),                                                    \
    (Assoc),                                                   \
    { (Alloc), (CacheType), 0, 0 },                            \
    (Line)                                                     \
  }

#define MT6896_PPTT_CORE(Uid, ParentOff, L1IOff, L1DOff, L2Off) { \
    {                                                             \
      EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR,                           \
      sizeof (MT6896_PPTT_CORE_NODE),                             \
      { 0, 0 },                                                   \
      { 0, 1, 0, 1, 0 }, /* AcpiIdValid | Leaf */                 \
      (ParentOff),                                                \
      (Uid),                                                      \
      MT6896_PPTT_CACHES_PER_CORE                                 \
    },                                                            \
    { (L1IOff), (L1DOff), (L2Off) }                               \
  }

#define MT6896_CORE_CACHE_OFF(Core, Slot)                                \
    ((UINT32)(OFFSET_OF (MT6896_PPTT_TABLE, CoreCaches) +                \
              ((((Core) * MT6896_PPTT_CACHES_PER_CORE) + (Slot)) *       \
               sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE))))

/* Cache slots: 0 = L1I, 1 = L1D, 2 = L2 */

#define MT6896_A55_CACHES(Core)                                                    \
    MT6896_PPTT_CACHE (MT6896_CORE_CACHE_OFF (Core, 2), 32 * 1024, 128, 4, 0, 1, 64), \
    MT6896_PPTT_CACHE (MT6896_CORE_CACHE_OFF (Core, 2), 32 * 1024, 128, 4, 2, 0, 64), \
    MT6896_PPTT_CACHE (0, 128 * 1024, 512, 4, 2, 2, 64)

#define MT6896_A78_CACHES(Core)                                                    \
    MT6896_PPTT_CACHE (MT6896_CORE_CACHE_OFF (Core, 2), 64 * 1024, 256, 4, 0, 1, 64), \
    MT6896_PPTT_CACHE (MT6896_CORE_CACHE_OFF (Core, 2), 64 * 1024, 256, 4, 2, 0, 64), \
    MT6896_PPTT_CACHE (0, 512 * 1024, 1024, 8, 2, 2, 64)

MT6896_PPTT_TABLE Pptt = {
  ACPI_HEADER (
    EFI_ACPI_6_3_PROCESSOR_PROPERTIES_TOPOLOGY_TABLE_STRUCTURE_SIGNATURE,
    MT6896_PPTT_TABLE,
    EFI_ACPI_6_3_PROCESSOR_PROPERTIES_TOPOLOGY_TABLE_REVISION
    ),

  /* Shared 4 MiB L3 Cache (16-way, 64B line, unified, WB) */
  MT6896_PPTT_CACHE (0, 4 * 1024 * 1024, 4096, 16, 2, 2, 64),

  /* SoC Package, owns the shared L3 cache */
  {
    {
      EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR,
      sizeof (MT6896_PPTT_NODE_1RES),
      { 0, 0 },
      { 1, 0, 0, 0, 0 }, /* PhysicalPackage */
      0,
      0,
      1
    },
    { OFFSET_OF (MT6896_PPTT_TABLE, L3Cache) }
  },

  /* Clusters: 4x Cortex-A55, 3x Cortex-A78, 1x Cortex-A78 Prime */
  {
    {
      EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR,
      sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR),
      { 0, 0 },
      { 0, 0, 0, 0, 1 }, /* IdenticalImplementation */
      OFFSET_OF (MT6896_PPTT_TABLE, Package),
      0,
      0
    },
    {
      EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR,
      sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR),
      { 0, 0 },
      { 0, 0, 0, 0, 1 },
      OFFSET_OF (MT6896_PPTT_TABLE, Package),
      1,
      0
    },
    {
      EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR,
      sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR),
      { 0, 0 },
      { 0, 0, 0, 0, 1 },
      OFFSET_OF (MT6896_PPTT_TABLE, Package),
      2,
      0
    }
  },

  /* Per-core private L1I, L1D and L2 cache nodes */
  {
    /* CPU0..3: Cortex-A55 */
    { MT6896_A55_CACHES (0) },
    { MT6896_A55_CACHES (1) },
    { MT6896_A55_CACHES (2) },
    { MT6896_A55_CACHES (3) },
    /* CPU4..6: Cortex-A78 */
    { MT6896_A78_CACHES (4) },
    { MT6896_A78_CACHES (5) },
    { MT6896_A78_CACHES (6) },
    /* CPU7: Cortex-A78 Prime */
    { MT6896_A78_CACHES (7) }
  },

  /* 8 CPU leaf nodes (UID matches MADT GICC AcpiProcessorUid) */
  {
    MT6896_PPTT_CORE (0, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[0]), MT6896_CORE_CACHE_OFF (0, 0), MT6896_CORE_CACHE_OFF (0, 1), MT6896_CORE_CACHE_OFF (0, 2)),
    MT6896_PPTT_CORE (1, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[0]), MT6896_CORE_CACHE_OFF (1, 0), MT6896_CORE_CACHE_OFF (1, 1), MT6896_CORE_CACHE_OFF (1, 2)),
    MT6896_PPTT_CORE (2, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[0]), MT6896_CORE_CACHE_OFF (2, 0), MT6896_CORE_CACHE_OFF (2, 1), MT6896_CORE_CACHE_OFF (2, 2)),
    MT6896_PPTT_CORE (3, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[0]), MT6896_CORE_CACHE_OFF (3, 0), MT6896_CORE_CACHE_OFF (3, 1), MT6896_CORE_CACHE_OFF (3, 2)),
    MT6896_PPTT_CORE (4, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[1]), MT6896_CORE_CACHE_OFF (4, 0), MT6896_CORE_CACHE_OFF (4, 1), MT6896_CORE_CACHE_OFF (4, 2)),
    MT6896_PPTT_CORE (5, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[1]), MT6896_CORE_CACHE_OFF (5, 0), MT6896_CORE_CACHE_OFF (5, 1), MT6896_CORE_CACHE_OFF (5, 2)),
    MT6896_PPTT_CORE (6, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[1]), MT6896_CORE_CACHE_OFF (6, 0), MT6896_CORE_CACHE_OFF (6, 1), MT6896_CORE_CACHE_OFF (6, 2)),
    MT6896_PPTT_CORE (7, OFFSET_OF (MT6896_PPTT_TABLE, Cluster[2]), MT6896_CORE_CACHE_OFF (7, 0), MT6896_CORE_CACHE_OFF (7, 1), MT6896_CORE_CACHE_OFF (7, 2))
  }
};

VOID * CONST ReferenceAcpiTable = &Pptt;
