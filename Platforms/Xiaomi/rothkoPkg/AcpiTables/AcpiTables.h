/** @file
  Common ACPI definitions for Xiaomi rothko (MT6989).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef ROTHKO_ACPI_TABLES_H_
#define ROTHKO_ACPI_TABLES_H_

#include <IndustryStandard/Acpi.h>

#define ROTHKO_ACPI_HEADER(Signature, Type, Revision) { \
    Signature, sizeof (Type), Revision, 0,              \
    { 'R', 'O', 'T', 'H', 'K', 'O' },                   \
    SIGNATURE_64 ('R','O','T','H','K','O','M','T'), 1, \
    SIGNATURE_32 ('E','D','K','2'), 0x00010000         \
  }

// /cpus/cpu-map and performance-domains in the rothko merged DT.
// Each entry is (ACPI processor UID, cluster / efficiency class).
#define ROTHKO_CPU_COUNT  8
#define ROTHKO_CPUS(Entry) \
  Entry (0, 0), Entry (1, 0), Entry (2, 0), Entry (3, 0), \
  Entry (4, 1), Entry (5, 1), Entry (6, 1), Entry (7, 2)

#endif
