//
// Copyright (c) 2012-2013, ARM Limited. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause-Patent
//

#include <AsmMacroLib.h>

ASM_FUNC (PlatformAssemblyInitialize)
  EL1_OR_EL2 (x0)
1:
  // At EL1 (GZ active): disable alignment checking (SCTLR_EL1.A = 0). The ARM64
  // Windows ABI (bootmgfw/winload/kernel) freely performs unaligned
  // accesses; with alignment checking enabled they trap as data aborts.
  mrs x1, sctlr_el1
  bic x1, x1, #(1 << 1)
  msr sctlr_el1, x1
  isb
  ret
2:
  // At EL2 (GZ bypassed / KVM-capable): stay in EL2 so UEFI hands off to
  // Windows in EL2 (enabling native EL2 PSCI 8-core SMP and Hyper-V).
  // Disable alignment checking in both SCTLR_EL2 and SCTLR_EL1, and keep
  // HCR_EL2.RW = 1 (AArch64 EL1) with no unexpected traps.
  mov x0, #(1 << 31)
  msr hcr_el2, x0

  mrs x1, sctlr_el2
  bic x1, x1, #(1 << 1)
  msr sctlr_el2, x1

  mrs x1, sctlr_el1
  bic x1, x1, #(1 << 1)
  msr sctlr_el1, x1
  isb
  ret
