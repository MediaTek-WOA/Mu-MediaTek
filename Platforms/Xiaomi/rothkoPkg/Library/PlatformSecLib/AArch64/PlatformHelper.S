//
// MT6989 LK enters with data caches enabled. This stackless board hook
// cleans them before generic SEC starts using its stack and memory arena.
// Preserve the LK device tree pointer for the SEC library constructor.
// SPDX-License-Identifier: BSD-2-Clause-Patent
//
#include <AsmMacroLib.h>

ASM_FUNC (PlatformAssemblyInitialize)
  // Select the stack used by exceptions before upstream SEC creates it.
  msr   SPSel, #1
  isb

  // Preserve the LK FDT pointer before the cache walker uses x0.
  mov   x13, x0
  dmb   sy
  mrs   x0, clidr_el1
  and   x3, x0, #0x7000000
  lsr   x3, x3, #23
  cbz   x3, 5f
  mrs   x1, id_aa64mmfr2_el1
  ubfx  x8, x1, #20, #4
  mov   x10, #0
1:
  add   x2, x10, x10, lsr #1
  lsr   x1, x0, x2
  and   x1, x1, #7
  cmp   x1, #2
  b.lt  4f
  msr   csselr_el1, x10
  isb
  mrs   x1, ccsidr_el1
  and   x2, x1, #7
  add   x2, x2, #4
  cbz   x8, 6f
  ubfx  x4, x1, #3, #21
  ubfx  x7, x1, #32, #24
  b     7f
6:
  ubfx  x4, x1, #3, #10
  ubfx  x7, x1, #13, #15
7:
  clz   w5, w4
2:
  mov   x9, x4
3:
  lsl   x6, x9, x5
  orr   x11, x10, x6
  lsl   x6, x7, x2
  orr   x11, x11, x6
  dc    cisw, x11
  subs  x9, x9, #1
  b.ge  3b
  subs  x7, x7, #1
  b.ge  2b
4:
  add   x10, x10, #2
  cmp   x3, x10
  b.gt  1b
5:
  mov   x10, #0
  msr   csselr_el1, x10
  dsb   sy
  isb
  // Keep data caching off before SEC clears/uses the stack. This avoids
  // dirty incoming or new stack lines when generic SEC invalidates its arena.
  mrs   x12, CurrentEL
  cmp   x12, #8
  b.eq  8f
  mrs   x12, sctlr_el1
  bic   x12, x12, #4
  msr   sctlr_el1, x12
  b     9f
8:
  mrs   x12, sctlr_el2
  bic   x12, x12, #4
  msr   sctlr_el2, x12
9:
  isb
  // The FD is RAM-backed. Save x0 after the cache clean so the slot
  // survives SecEntry invalidating the firmware range.
  adr   x1, ASM_PFX (RothkoEntryArg)
  str   x13, [x1]
  dsb   sy
  ret

  .balign 8
ASM_PFX (RothkoEntryArg):
  .quad 0

  .global ASM_PFX (RothkoGetEntryArg)
ASM_PFX (RothkoGetEntryArg):
  AARCH64_BTI(c)
  adr   x1, ASM_PFX (RothkoEntryArg)
  ldr   x0, [x1]
  ret
