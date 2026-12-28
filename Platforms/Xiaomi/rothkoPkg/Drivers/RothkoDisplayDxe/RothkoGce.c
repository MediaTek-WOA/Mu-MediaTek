/** @file
  Run the panel from GCE-D even after the EFI timer goes away.  Register
  layout and packet encoding: MT6989 mtk-cmdq-{mailbox,helper}-ext.c.
  The live display-subsystem mboxes identify CLIENT_TRIG_LOOP0 as thread 3,
  priority 2.  Only this thread and the two DSI0 events belong to this loop.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "RothkoGce.h"

#define MMINFRA_AO          0x1E8FF000U
#define GCE_BASE            0x1E980000U
#define GCE_THREAD          (GCE_BASE + 0x100U + 3 * 0x80U)
#define GCE_SLOT_CYCLES     (GCE_BASE + 0x30U)
#define GCE_BUS_GCTL        (GCE_BASE + 0x40U)
#define THR_RESET           (GCE_THREAD + 0x00U)
#define THR_ENABLE          (GCE_THREAD + 0x04U)
#define THR_IRQ_STATUS      (GCE_THREAD + 0x10U)
#define THR_IRQ_ENABLE      (GCE_THREAD + 0x14U)
#define THR_PC              (GCE_THREAD + 0x20U)
#define THR_END             (GCE_THREAD + 0x24U)
#define THR_COUNT           (GCE_THREAD + 0x28U)
#define THR_WAIT            (GCE_THREAD + 0x30U)
#define THR_PRIORITY        (GCE_THREAD + 0x40U)
#define THR_INST_CYCLES     (GCE_THREAD + 0x50U)
#define THR_ERRORS          (BIT1 | BIT4)
#define MM_SMMU             0x1EE00000U
#define SMMU_CR0            (MM_SMMU + 0x20U)
#define SMMU_CR0ACK         (MM_SMMU + 0x24U)
#define SMMU_GBPA           (MM_SMMU + 0x44U)

// mt6989-gce.h: DISP1_DISP_DSI0_TE_ENG_EVENT and DSI0_FRAME_DONE.
#define EVENT_TE            479U
#define EVENT_EOF           401U
#define WFE_CLEAR           BIT31
#define WFE_WAIT_CLEAR      (BIT31 | BIT15 | BIT0)
#define CMD_MASK            0x02U
#define CMD_JUMP            0x10U
#define CMD_WFE             0x20U
#define CMD_EOC             0x40U
#define CMD_WRITE           0x90U
#define CMD_WRITE_MASKED    0x91U
#define CMD_LOGIC           0xA0U

// gce_plat_v5: the MMINFRA bias applies to instruction addresses, NOT MMIO.
STATIC UINT32
GcePc (IN CONST UINT64 *Instruction)
{
  return (UINT32)(((UINT64)(UINTN)Instruction + BIT30) >> 3);
}

STATIC UINT64
Command (IN UINT8 Op, IN UINT16 ArgA, IN UINT32 Value)
{
  return ((UINT64)Op << 56) | ((UINT64)ArgA << 32) | Value;
}

STATIC UINT64 *
WriteReg (IN UINT64 *Next, IN UINT32 Address, IN UINT32 Value, IN UINT32 Mask)
{
  // Assign high address to thread-local SPR0 (ArgA is a register). The
  // low address selects indirect access with bit 1; the mask preserves 1s.
  *Next++ = Command (CMD_LOGIC, 0, Address >> 16) | BIT55;
  if (Mask != MAX_UINT32) {
    *Next++ = Command (CMD_MASK, 0, ~Mask);
  }
  *Next++ = Command (Mask == MAX_UINT32 ? CMD_WRITE : CMD_WRITE_MASKED,
                     (UINT16)(Address | BIT1), Value);
  return Next;
}

STATIC UINT64 *
BuildLoop (IN UINT64 *Packet, IN CONST UINT32 *MutexEn, IN UINTN Count, IN BOOLEAN WaitTe)
{
  UINT64 *Next = Packet;
  UINTN  Index;

  // Preserve LK's DSC, PHY and HS timing. There is no ULPS transition here.
  // Never replay a stale TE/EOF from the previous boot stage.
  if (WaitTe) {
    *Next++ = Command (CMD_WFE, EVENT_TE, WFE_CLEAR);
    *Next++ = Command (CMD_WFE, EVENT_TE, WFE_WAIT_CLEAR);
  }
  *Next++ = Command (CMD_WFE, EVENT_EOF, WFE_CLEAR);
  for (Index = 0; Index < Count; Index++) {
    Next = WriteReg (Next, MutexEn[Index], 1, MAX_UINT32);
  }
  Next = WriteReg (Next, DSI0_BASE + DSI_CMD0, DSI_WRITE_MEM_START_CMD, MAX_UINT32);
  Next = WriteReg (Next, DSI0_BASE + DSI_CMDQ_SIZE, 1 | DSI_CMDQ_SIZE_SEL,
                   DSI_CMDQ_SIZE_MAX | DSI_CMDQ_SIZE_SEL);
  Next = WriteReg (Next, DSI0_BASE + DSI_START, 0, MAX_UINT32);
  Next = WriteReg (Next, DSI0_BASE + DSI_START, 1, MAX_UINT32);
  Next = WriteReg (Next, DSI0_BASE + DSI_START, 0, MAX_UINT32);
  *Next++ = Command (CMD_WFE, EVENT_EOF, WFE_WAIT_CLEAR);
  *Next++ = Command (CMD_EOC, 0, 0); // Increment THR_CNT without interrupting the OS.
  *Next++ = Command (CMD_JUMP, 1, GcePc (Packet));
  return Next;
}

UINT32
RothkoGceFrames (VOID)
{
  return MmioRead32 (THR_COUNT) & 0xFFFFU;
}

BOOLEAN
RothkoGceStop (VOID)
{
  UINTN Index;

  MmioWrite32 (THR_ENABLE, 0);
  MmioWrite32 (THR_RESET, BIT0);
  for (Index = 0; Index < 100; Index++) {
    if (((MmioRead32 (THR_RESET) | MmioRead32 (THR_ENABLE)) & BIT0) == 0) {
      return TRUE;
    }
    MicroSecondDelay (10);
  }
  DEBUG ((DEBUG_ERROR, "ROTHKO-GCE: thread reset timeout\n"));
  return FALSE;
}

BOOLEAN
RothkoGceStart (IN CONST UINT32 *MutexEn, IN UINTN Count)
{
  EFI_PHYSICAL_ADDRESS Address = 0xFDFFFFFFULL;
  UINT64               *Packet;
  UINT64               *End;
  UINT32               Start;
  UINT32               Irq;
  UINT32               Wait;
  UINT32               Cg0;
  UINT32               Cg1;
  UINTN                Attempt;
  UINTN                Tick;

  // Four banks, at most 25 instructions in one reserved page. Never let
  // Windows reuse the command buffer while the display is fetching it.
  if ((Count == 0) || (Count > 4)) {
    return FALSE;
  }

  // The active LK display owns MMINFRA. Do not change its power domains,
  // stream tables or translations. Only use PA fetch in global bypass mode.
  if ((((MmioRead32 (SMMU_CR0) | MmioRead32 (SMMU_CR0ACK)) & BIT0) != 0) ||
      ((MmioRead32 (SMMU_GBPA) & (BIT31 | BIT20)) != 0)) {
    DEBUG ((DEBUG_WARN, "ROTHKO-GCE: no inherited MM SMMU bypass; not submitting PA\n"));
    return FALSE;
  }

  // clk-mt6989-mmsys.c: GCE-D and GCE-26M are on the AO bank, not the
  // MT6895 mminfra_config block. Do not touch GCE-M or reset other clients.
  Cg0 = MmioRead32 (MMINFRA_AO + 0x100) & BIT0;
  Cg1 = MmioRead32 (MMINFRA_AO + 0x110) & BIT17;
  MmioWrite32 (MMINFRA_AO + 0x108, Cg0);
  MmioWrite32 (MMINFRA_AO + 0x118, Cg1);
  MicroSecondDelay (10);
  if (((MmioRead32 (MMINFRA_AO + 0x100) & BIT0) != 0) ||
      ((MmioRead32 (MMINFRA_AO + 0x110) & BIT17) != 0)) {
    DEBUG ((DEBUG_WARN, "ROTHKO-GCE: clock gated\n"));
    goto RestoreClocks;
  }
  if ((MmioRead32 (THR_ENABLE) & BIT0) != 0) {
    DEBUG ((DEBUG_WARN, "ROTHKO-GCE: trigger thread occupied\n"));
    return FALSE;
  }
  if (EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiReservedMemoryType, 1, &Address))) {
    DEBUG ((DEBUG_WARN, "ROTHKO-GCE: no low command page\n"));
    goto RestoreClocks;
  }
  Packet = (UINT64 *)(UINTN)Address;
  if (!RothkoGceStop ()) {
    goto Release;
  }
  MmioOr32 (GCE_BUS_GCTL, BIT0);
  MmioWrite32 (GCE_SLOT_CYCLES, 0x3200);
  for (Attempt = 0; Attempt < 2; Attempt++) {
    End = BuildLoop (Packet, MutexEn, Count, Attempt == 0);
    WriteBackDataCacheRange (Packet, (UINTN)End - (UINTN)Packet);
    MemoryFence ();
    MmioWrite32 (THR_INST_CYCLES, 0);
    MmioWrite32 (THR_PRIORITY, 2);
    MmioWrite32 (THR_IRQ_ENABLE, 0);
    MmioWrite32 (THR_IRQ_STATUS, 0);
    MmioWrite32 (THR_END, GcePc (End));
    MmioWrite32 (THR_PC, GcePc (Packet));
    Start = RothkoGceFrames ();
    MmioWrite32 (THR_ENABLE, 1);
    for (Tick = 0; Tick < 150; Tick++) {
      MicroSecondDelay (1000);
      Irq = MmioRead32 (THR_IRQ_STATUS);
      if ((Irq & THR_ERRORS) != 0) {
        break;
      }
      if (((RothkoGceFrames () - Start) & 0xFFFFU) >= 3) {
        DEBUG ((DEBUG_WARN, "ROTHKO-GCE: running te=%u eof=401 pa=%lx frames=%u\n",
                Attempt == 0, Address, RothkoGceFrames ()));
        return TRUE;
      }
    }
    Wait = MmioRead32 (THR_WAIT);
    DEBUG ((DEBUG_WARN, "ROTHKO-GCE: timeout te=%u pc=%x wait=%x irq=%x count=%u dsi=%x\n",
            Attempt == 0, MmioRead32 (THR_PC), Wait, Irq, RothkoGceFrames (),
            MmioRead32 (DSI0_BASE + DSI_INTSTA)));
    if (!RothkoGceStop ()) {
      // DMA may still be outstanding: keep the page reserved.
      return FALSE;
    }
    // Only remove the TE dependency if that specific wire is silent. EOF
    // remains mandatory, so a missing frame completion never causes a spin.
    if (((Irq & THR_ERRORS) != 0) || ((Wait & 0x3FFU) != EVENT_TE)) {
      break;
    }
  }
Release:
  gBS->FreePages (Address, 1);
RestoreClocks:
  MmioWrite32 (MMINFRA_AO + 0x114, Cg1);
  MmioWrite32 (MMINFRA_AO + 0x104, Cg0);
  return FALSE;
}
