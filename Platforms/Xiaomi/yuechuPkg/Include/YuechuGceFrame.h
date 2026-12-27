/**
  yuechu (Xiaomi Civi 3) GCE frame loop for the MIPI DSI command-mode OLED.

  A command-mode panel only picks up new framebuffer content when the DSI
  engine is triggered, and ExitBootServices tears down the UEFI timer that
  does that.  The kernel keeps the panel alive with a self-looping CMDQ
  packet on a GCE thread (mtk_crtc_start_trig_loop()): wait for the panel's
  TE, release the display mutexes, trigger the frame, wait for the DSI
  frame-done event and acknowledge the engine, then jump back to the first
  instruction.  GCE executes the loop without the CPU, so it keeps refreshing
  the panel after the handoff to the OS for as long as its clock is on.

  Register layout, instruction encoding and the thread start sequence follow
  the mt6895 kernel sources: drivers/misc/mediatek/cmdq/mailbox/
  mtk-cmdq-mailbox-ext.c and mtk-cmdq-helper-ext.c, and
  drivers/clk/mediatek/clk-mt6895-mminfra.c.  The command fetch master of the
  GCE sits on SMI larb 4 (iommus = <&mdp_iommu 0x401>), which lives in the
  VDE1 power domain (drivers/soc/mediatek/mtk-scpsys-mt6895.c); LK leaves that
  domain off, so the first instruction faults until it is powered on here.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef YUECHU_GCE_FRAME_H_
#define YUECHU_GCE_FRAME_H_

#include <Library/ArmSmcLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Uefi/UefiSpec.h>
#include <YuechuDsiFrame.h>

// GCE-D, gce@1e980000 (gce_plat_v5: 32 threads, 3-bit address shift).
#define YUECHU_GCE_THR_SLOT_CYCLES        0x030U
#define YUECHU_GCE_THR_ACTIVE_SLOT_CYCLES 0x3200U
#define YUECHU_GCE_CURR_LOADED_THR        0x018U
#define YUECHU_GCE_BUS_GCTL               0x040U
#define YUECHU_GCE_ULTRA_EN               (1U << 0)
#define YUECHU_GCE_OUTPIN_EVENT           0x04CU
// MT6895's GCE only sees the DSI TE event with the output-pin event on.
#define YUECHU_GCE_OUTPIN_EVENT_EN        0x3U
#define YUECHU_GCE_SYNC_TOKEN_UPD         0x068U
#define YUECHU_GCE_EVENT_MAX              0x3FFU
#define YUECHU_GCE_TPR_MASK               0x0D0U
#define YUECHU_GCE_TPR_EN                 (1U << 31)
// Global GPR registers (cmdq_thread_set_spr(), id >= CMDQ_GPR_CNT_ID).
#define YUECHU_GCE_GPR_R0                 0x080U

#define YUECHU_GCE_THREAD_COUNT           32U
#define YUECHU_GCE_THR_BASE               0x100U
#define YUECHU_GCE_THR_SIZE               0x080U
#define YUECHU_GCE_THR_WARM_RESET         0x000U
#define YUECHU_GCE_THR_ENABLE_TASK        0x004U
#define YUECHU_GCE_THR_CURR_STATUS        0x00CU
#define YUECHU_GCE_THR_IRQ_STATUS         0x010U
#define YUECHU_GCE_THR_IRQ_ENABLE         0x014U
#define YUECHU_GCE_THR_CURR_ADDR          0x020U
#define YUECHU_GCE_THR_END_ADDR           0x024U
#define YUECHU_GCE_THR_CNT                0x028U
#define YUECHU_GCE_THR_WAIT_TOKEN         0x030U
#define YUECHU_GCE_THR_CFG                0x040U
#define YUECHU_GCE_THR_INST_CYCLES        0x050U
#define YUECHU_GCE_THR_DO_WARM_RESET      (1U << 0)
#define YUECHU_GCE_THR_ENABLED            1U

// The kernel runs the display trigger loop on thread 3 (CLIENT_TRIG_LOOP0:
// mboxes = <&gce 3 CMDQ_NO_TIMEOUT 2>).
#define YUECHU_GCE_LOOP_THREAD            3U
#define YUECHU_GCE_LOOP_PRIORITY          2U

// One frame per TE, like the kernel loop and LK's primary_display_trigger()
// (DSI0_Wait_TE() before every trigger): the framebuffer is static most of
// the time, so the re-scan costs nothing and the UI stays in step with TE.
#define YUECHU_GCE_TE_PER_FRAME           1U

// mt6895.dtsi gce-events: disp_wait_dsi0_te and disp_dsi0_eof.
#define YUECHU_GCE_EVENT_TE               0x166U
#define YUECHU_GCE_EVENT_DSI_EOF          0x139U

// cmdq_platform-mt6895.c: DRAM is addressed through the mminfra window
// (gce_mminfra = BIT(30)) and the result is shifted into a 32-bit register.
#define YUECHU_GCE_ADDR(Address) \
  ((UINT32)((((UINT64)(Address)) + 0x40000000ULL) >> 3))

// mminfra_config clock gates, setclr style: a set status bit means gated.
#define YUECHU_MMINFRA_CG0_STA            0x100U
#define YUECHU_MMINFRA_CG0_CLR            0x108U
#define YUECHU_MMINFRA_CG1_STA            0x110U
#define YUECHU_MMINFRA_CG1_CLR            0x118U
#define YUECHU_MMINFRA_CK_GCE_D           (1U << 0)
#define YUECHU_MMINFRA_CK_SMI             (1U << 2)
#define YUECHU_MMINFRA_CK_GCE_26M         (1U << 17)

// VDE1, power-domains = <&spm 22>: the domain of SMI larb 4
// (smi_larb4@1602e000).  scpsys_power_on() in mtk-scpsys-mt6895.c.
#define YUECHU_SPM_BASE                   0x1C001000U
#define YUECHU_SPM_VDE1_PWR_CON           0x0E38U
#define YUECHU_SPM_PWR_RST_B              (1U << 0)
#define YUECHU_SPM_PWR_ISO                (1U << 1)
#define YUECHU_SPM_PWR_ON                 (1U << 2)
#define YUECHU_SPM_PWR_ON_2ND             (1U << 3)
#define YUECHU_SPM_PWR_CLK_DIS            (1U << 4)
#define YUECHU_SPM_SRAM_PDN               (1U << 8)
#define YUECHU_SPM_SRAM_PDN_ACK           (1U << 12)
#define YUECHU_SPM_PWR_ON_STATUS          (3U << 30)

// CLK_TOP_VDEC_SEL in topckgen@10000000: the "vde" clock of the domain.
#define YUECHU_TOPCKGEN_BASE              0x10000000U
#define YUECHU_CLK_CFG_16                 0x0110U
#define YUECHU_CLK_CFG_16_CLR             0x0118U
#define YUECHU_CLK_VDEC_PDN               (1U << 7)

// infracfg_ao@10001000: TOP_AXI_PROT_EN_MMSYS0/1_VDE1(_2ND).
#define YUECHU_INFRACFG_BASE              0x10001000U
#define YUECHU_INFRACFG_AXI_PROT_CLR      0x0C18U
#define YUECHU_INFRACFG_AXI_PROT2_CLR     0x0C28U
#define YUECHU_AXI_PROT_MMSYS0_VDE1       ((1U << 20) | (1U << 21))
#define YUECHU_AXI_PROT_MMSYS1_VDE1       ((1U << 24) | (1U << 25))

// CLK_VDE2_LARB1_CKEN, the apb/smi clock of larb 4 in vdec_gcon@1602f000.
// Inverted gate: writing the bit enables the clock.
#define YUECHU_VDEC_GCON_BASE             0x1602F000U
#define YUECHU_VDE2_LARB1_CKEN            (1U << 0)
#define YUECHU_VDE2_CKEN_SET              0x008U

// smi_larb4@1602e000 port 1 is the GCE master; F_MMU_EN off means physical
// addresses pass through untranslated.
#define YUECHU_SMI_LARB4_BASE             0x1602E000U
#define YUECHU_SMI_LARB_NONSEC_CON(id)    (0x380U + (4U * (id)))
#define YUECHU_SMI_LARB4_GCE_PORT         1U
#define YUECHU_SMI_F_MMU_EN               (1U << 0)

// mdp_iommu@1e810000 (REG_MMU_PT_BASE_ADDR, REG_MMU_CTRL_REG, REG_MMU_FAULT_ST1).
#define YUECHU_MDP_IOMMU_BASE             0x1E810000U

// struct cmdq_instruction: arg_c = value[15:0], arg_b = value[31:16],
// arg_a = offset / event / register index, then s_op, the three argument
// types and the opcode; each instruction is 64 bit.
#define YUECHU_CMDQ_OP_MASK               0x02U
#define YUECHU_CMDQ_OP_WRITE_S            0x90U
#define YUECHU_CMDQ_OP_WRITE_S_W_MASK     0x91U
#define YUECHU_CMDQ_OP_JUMP               0x10U
#define YUECHU_CMDQ_OP_WFE                0x20U
#define YUECHU_CMDQ_OP_EOC                0x40U
#define YUECHU_CMDQ_OP_READ_S             0x80U
#define YUECHU_CMDQ_OP_LOGIC              0xA0U
#define YUECHU_CMDQ_OP_JUMP_C_ABSOLUTE    0xB0U

#define YUECHU_CMDQ_LOGIC_ASSIGN          0U
#define YUECHU_CMDQ_LOGIC_ADD             1U
#define YUECHU_CMDQ_LOGIC_AND             11U

#define YUECHU_CMDQ_EQUAL                 0U
#define YUECHU_CMDQ_GREATER_EQUAL         2U

#define YUECHU_CMDQ_IMMEDIATE             0U
#define YUECHU_CMDQ_REGISTER              1U

// cmdq_pkt_wfe(): bit 31 updates the event, bit 15 waits for it.
#define YUECHU_CMDQ_WFE_CLEAR             (1U << 31)
#define YUECHU_CMDQ_WFE_WAIT_CLEAR        ((1U << 31) | (1U << 15) | 1U)

// Thread registers (SPR), cmdq_pkt_poll_timeout() names.
#define YUECHU_CMDQ_SPR_TEMP              0U
#define YUECHU_CMDQ_SPR_POLL              2U
#define YUECHU_CMDQ_SPR_COUNTER           3U

// The acknowledge below gives up after this many tries, like the kernel's
// bounded poll; a frame that never completes must not stall the loop.
#define YUECHU_GCE_RACK_TRIES             0x2000U

typedef struct {
  UINT64 *Inst;
  UINTN   Count;
  UINTN   Capacity;
} YUECHU_CMDQ_PKT;

typedef struct {
  UINT32 Count;    // THR_CNT: completed loop iterations
  UINT32 Pc;       // THR_CURR_ADDR, in GCE units
  UINT32 Wait;     // THR_WAIT_TOKEN
  UINT32 Irq;      // THR_IRQ_STATUS
  UINT32 Status;   // THR_CURR_STATUS
} YUECHU_GCE_THREAD_STATE;

STATIC
inline
UINTN
YuechuCmdqAppend (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT64           Instruction
  )
{
  UINTN Index = Pkt->Count;

  if (Index < Pkt->Capacity) {
    Pkt->Inst[Index] = Instruction;
    Pkt->Count       = Index + 1;
  }

  return Index;
}

STATIC
inline
UINT64
YuechuCmdqEncode (
  IN UINT8  Op,
  IN UINT16 ArgA,
  IN UINT16 ArgB,
  IN UINT16 ArgC,
  IN UINT8  SOp,
  IN UINT8  ArgAType,
  IN UINT8  ArgBType,
  IN UINT8  ArgCType
  )
{
  return ((UINT64)Op << 56) | ((UINT64)ArgAType << 55) |
         ((UINT64)ArgBType << 54) | ((UINT64)ArgCType << 53) |
         ((UINT64)SOp << 48) | ((UINT64)ArgA << 32) |
         ((UINT64)ArgB << 16) | (UINT64)ArgC;
}

// cmdq_pkt_assign_command(): SPR Reg = Value.
STATIC
inline
UINTN
YuechuCmdqAssign (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT8            Reg,
  IN     UINT32           Value
  )
{
  return YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_LOGIC, Reg, (UINT16)(Value >> 16),
                      (UINT16)Value, YUECHU_CMDQ_LOGIC_ASSIGN,
                      YUECHU_CMDQ_REGISTER, YUECHU_CMDQ_IMMEDIATE,
                      YUECHU_CMDQ_IMMEDIATE)
    );
}

// cmdq_pkt_write_value_addr(): the upper address bits go through SPR0, the
// low half with bit 1 set selects it as the source of the high half.
STATIC
inline
VOID
YuechuCmdqWrite (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT32           Address,
  IN     UINT32           Value,
  IN     UINT32           Mask
  )
{
  UINT8 Op = YUECHU_CMDQ_OP_WRITE_S;

  YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_TEMP, Address >> 16);

  if (Mask != ~0U) {
    // Bits set in the mask register are left untouched by the next write.
    YuechuCmdqAppend (
      Pkt,
      YuechuCmdqEncode (YUECHU_CMDQ_OP_MASK, 0, (UINT16)(~Mask >> 16),
                        (UINT16)~Mask, 0, YUECHU_CMDQ_IMMEDIATE,
                        YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
      );
    Op = YUECHU_CMDQ_OP_WRITE_S_W_MASK;
  }

  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (Op, (UINT16)((Address & 0xFFFFU) | 2U),
                      (UINT16)(Value >> 16), (UINT16)Value,
                      YUECHU_CMDQ_SPR_TEMP, YUECHU_CMDQ_IMMEDIATE,
                      YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
    );
}

// cmdq_pkt_read_addr(): read Address into SPR Reg.
STATIC
inline
VOID
YuechuCmdqRead (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT32           Address,
  IN     UINT8            Reg
  )
{
  YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_TEMP, Address >> 16);
  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_READ_S, Reg,
                      (UINT16)((Address & 0xFFFFU) | 2U), 0,
                      YUECHU_CMDQ_SPR_TEMP, YUECHU_CMDQ_REGISTER,
                      YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
    );
}

STATIC
inline
VOID
YuechuCmdqWfe (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT16           Event,
  IN     UINT32           Option
  )
{
  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_WFE, Event, (UINT16)(Option >> 16),
                      (UINT16)Option, 0, YUECHU_CMDQ_IMMEDIATE,
                      YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
    );
}

// cmdq_pkt_logic_command(): Dst = Left & Right (or Left + Right).
STATIC
inline
VOID
YuechuCmdqLogic (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT8            SOp,
  IN     UINT8            Dst,
  IN     UINT8            LeftReg,
  IN     UINT32           RightValue,
  IN     BOOLEAN          RightIsReg
  )
{
  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_LOGIC, Dst, LeftReg, (UINT16)RightValue,
                      SOp, YUECHU_CMDQ_REGISTER, YUECHU_CMDQ_REGISTER,
                      RightIsReg ? YUECHU_CMDQ_REGISTER : YUECHU_CMDQ_IMMEDIATE)
    );
}

// cmdq_pkt_cond_jump_abs(): jump to the address held in Dst when
// "LeftReg == RightValue" (or "LeftReg >= RightValue") holds.
STATIC
inline
VOID
YuechuCmdqCondJump (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     UINT8            Dst,
  IN     UINT8            LeftReg,
  IN     UINT32           RightValue,
  IN     UINT8            Condition
  )
{
  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_JUMP_C_ABSOLUTE, Dst, LeftReg,
                      (UINT16)RightValue, Condition, YUECHU_CMDQ_REGISTER,
                      YUECHU_CMDQ_REGISTER, YUECHU_CMDQ_IMMEDIATE)
    );
}

// cmdq_pkt_jump_addr(): jump to an absolute command buffer address.
STATIC
inline
VOID
YuechuCmdqJump (
  IN OUT YUECHU_CMDQ_PKT *Pkt,
  IN     EFI_PHYSICAL_ADDRESS Target
  )
{
  UINT32 Address = YUECHU_GCE_ADDR (Target);

  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_JUMP, 1, (UINT16)(Address >> 16),
                      (UINT16)Address, 0, YUECHU_CMDQ_IMMEDIATE,
                      YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
    );
}

STATIC
inline
UINT32
YuechuGceThreadBase (
  IN UINTN Thread
  )
{
  return FixedPcdGet32 (PcdGceBase) + YUECHU_GCE_THR_BASE +
         (YUECHU_GCE_THR_SIZE * (UINT32)Thread);
}

STATIC
inline
BOOLEAN
YuechuPollMask (
  IN UINT32 Address,
  IN UINT32 Mask,
  IN UINT32 Value,
  IN UINTN  TimeoutUs
  )
{
  while ((MmioRead32 (Address) & Mask) != Value) {
    if (TimeoutUs == 0) {
      return FALSE;
    }
    if (TimeoutUs >= 10) {
      TimeoutUs -= 10;
      MicroSecondDelay (10);
    } else {
      MicroSecondDelay (TimeoutUs);
      TimeoutUs = 0;
    }
  }

  return TRUE;
}

/**
  Power on VDE1 the way scpsys_power_on() does, so that larb 4 and with it
  the command fetch of the GCE work: enable the domain clock, raise the
  power-on bits of SPM_VDE1_PWR_CON, wait for the status bits, release
  isolation and reset, enable the larb clock, power the SRAM up and lift the
  bus protection.

  @param  State  OPTIONAL, four words for the log: VDE1_PWR_CON,
                 CLK_CFG_16 and the larb clock gate, each before and after.
**/
STATIC
inline
BOOLEAN
YuechuVde1PowerOn (
  OUT UINT32 *State OPTIONAL
  )
{
  UINT32 Spm   = YUECHU_SPM_BASE + YUECHU_SPM_VDE1_PWR_CON;
  UINT32 Top   = YUECHU_TOPCKGEN_BASE;
  UINT32 Vdec  = YUECHU_VDEC_GCON_BASE;
  UINT32 Infra = YUECHU_INFRACFG_BASE;
  UINT32 Val;
  UINT32 Cfg;
  BOOLEAN On;

  Val = MmioRead32 (Spm);
  Cfg = MmioRead32 (Top + YUECHU_CLK_CFG_16);
  if (State != NULL) {
    State[0] = Val;
    State[1] = Cfg;
    State[2] = MmioRead32 (Vdec + YUECHU_VDE2_CKEN_SET);
  }

  // CLK_TOP_VDEC_SEL: a setclr gate whose set bit means powered down.
  if ((Cfg & YUECHU_CLK_VDEC_PDN) != 0) {
    MmioWrite32 (Top + YUECHU_CLK_CFG_16_CLR, YUECHU_CLK_VDEC_PDN);
  }

  On = (Val & YUECHU_SPM_PWR_ON_STATUS) == YUECHU_SPM_PWR_ON_STATUS;
  if (!On) {
    Val |= YUECHU_SPM_PWR_ON;
    MmioWrite32 (Spm, Val);
    Val |= YUECHU_SPM_PWR_ON_2ND;
    MmioWrite32 (Spm, Val);
    if (!YuechuPollMask (Spm, YUECHU_SPM_PWR_ON_STATUS, YUECHU_SPM_PWR_ON_STATUS, 1000)) {
      return FALSE;
    }

    MicroSecondDelay (100);
    Val &= ~YUECHU_SPM_PWR_CLK_DIS;
    MmioWrite32 (Spm, Val);
    Val &= ~YUECHU_SPM_PWR_ISO;
    MmioWrite32 (Spm, Val);
    Val |= YUECHU_SPM_PWR_RST_B;
    MmioWrite32 (Spm, Val);
  }

  // The larb clock is an inverted gate: set means enabled.
  MmioWrite32 (Vdec + YUECHU_VDE2_CKEN_SET, YUECHU_VDE2_LARB1_CKEN);

  Val = MmioRead32 (Spm) & ~YUECHU_SPM_SRAM_PDN;
  MmioWrite32 (Spm, Val);
  if (!YuechuPollMask (Spm, YUECHU_SPM_SRAM_PDN_ACK, 0, 1000)) {
    return FALSE;
  }

  // Bus protection, released in reverse table order like the kernel.
  MmioWrite32 (Infra + YUECHU_INFRACFG_AXI_PROT2_CLR, YUECHU_AXI_PROT_MMSYS1_VDE1);
  MmioWrite32 (Infra + YUECHU_INFRACFG_AXI_PROT_CLR, YUECHU_AXI_PROT_MMSYS0_VDE1);

  if (State != NULL) {
    State[3] = MmioRead32 (Spm);
  }

  return TRUE;
}

/**
  Ungate GCE-D in mminfra_config and set it up the way cmdq_clk_enable() and
  cmdq_init_cpu() do.  Every other thread is stopped first: a thread LK left
  enabled would otherwise resume in memory that has been reused since.

  @param  Clocks  OPTIONAL, the gate status before and after the write.
**/
STATIC
inline
VOID
YuechuGcePrepare (
  OUT UINT32 *Clocks OPTIONAL
  )
{
  UINT32 Mminfra = FixedPcdGet32 (PcdMminfraBase);
  UINT32 Gce     = FixedPcdGet32 (PcdGceBase);
  UINT32 Thread;
  UINT32 Event;
  UINTN  Reset;

  if (Clocks != NULL) {
    Clocks[0] = MmioRead32 (Mminfra + YUECHU_MMINFRA_CG0_STA);
    Clocks[1] = MmioRead32 (Mminfra + YUECHU_MMINFRA_CG1_STA);
  }

  MmioWrite32 (Mminfra + YUECHU_MMINFRA_CG0_CLR,
               YUECHU_MMINFRA_CK_GCE_D | YUECHU_MMINFRA_CK_SMI);
  MmioWrite32 (Mminfra + YUECHU_MMINFRA_CG1_CLR, YUECHU_MMINFRA_CK_GCE_26M);

  if (Clocks != NULL) {
    Clocks[2] = MmioRead32 (Mminfra + YUECHU_MMINFRA_CG0_STA);
    Clocks[3] = MmioRead32 (Mminfra + YUECHU_MMINFRA_CG1_STA);
  }

  for (Thread = 0; Thread < YUECHU_GCE_THREAD_COUNT; Thread++) {
    UINT32 Base = YuechuGceThreadBase (Thread);

    MmioWrite32 (Base + YUECHU_GCE_THR_ENABLE_TASK, 0);
    MmioWrite32 (Base + YUECHU_GCE_THR_WARM_RESET, YUECHU_GCE_THR_DO_WARM_RESET);
    for (Reset = 0; Reset < 100; Reset++) {
      if ((MmioRead32 (Base + YUECHU_GCE_THR_WARM_RESET) & YUECHU_GCE_THR_DO_WARM_RESET) == 0) {
        break;
      }
      MicroSecondDelay (10);
    }
  }

  MmioWrite32 (Gce + YUECHU_GCE_TPR_MASK, YUECHU_GCE_TPR_EN);
  MmioWrite32 (Gce + YUECHU_GCE_OUTPIN_EVENT, YUECHU_GCE_OUTPIN_EVENT_EN);
  // gce_mminfra is set on mt6895, so cmdq_ultra_en() runs as well.
  MmioWrite32 (Gce + YUECHU_GCE_BUS_GCTL, YUECHU_GCE_ULTRA_EN);
  MmioWrite32 (Gce + YUECHU_GCE_THR_SLOT_CYCLES, YUECHU_GCE_THR_ACTIVE_SLOT_CYCLES);

  // Clear every sync token so a stale event cannot release a wait early.
  for (Event = 0; Event <= YUECHU_GCE_EVENT_MAX; Event++) {
    MmioWrite32 (Gce + YUECHU_GCE_SYNC_TOKEN_UPD, Event);
  }
}

/**
  Run PacketAddress on the trigger-loop thread (cmdq_mbox_send_data()).
**/
STATIC
inline
BOOLEAN
YuechuGceThreadStart (
  IN EFI_PHYSICAL_ADDRESS PacketAddress,
  IN UINTN                PacketSize
  )
{
  UINT32 Base    = YuechuGceThreadBase (YUECHU_GCE_LOOP_THREAD);
  UINT32 Gce     = FixedPcdGet32 (PcdGceBase);
  UINTN  Reset;

  // The warm reset clears pc, end, priority, irq and enable of the thread.
  MmioWrite32 (Base + YUECHU_GCE_THR_WARM_RESET, YUECHU_GCE_THR_DO_WARM_RESET);
  for (Reset = 0; Reset < 100; Reset++) {
    if ((MmioRead32 (Base + YUECHU_GCE_THR_WARM_RESET) & YUECHU_GCE_THR_DO_WARM_RESET) == 0) {
      break;
    }
    MicroSecondDelay (10);
  }
  if (Reset == 100) {
    return FALSE;
  }

  MmioWrite32 (Gce + YUECHU_GCE_THR_SLOT_CYCLES, YUECHU_GCE_THR_ACTIVE_SLOT_CYCLES);
  MmioWrite32 (Base + YUECHU_GCE_THR_INST_CYCLES, 0);
  MmioWrite32 (Base + YUECHU_GCE_THR_CFG, YUECHU_GCE_LOOP_PRIORITY);
  MmioWrite32 (Base + YUECHU_GCE_THR_END_ADDR,
               YUECHU_GCE_ADDR (PacketAddress + PacketSize));
  MmioWrite32 (Base + YUECHU_GCE_THR_CURR_ADDR, YUECHU_GCE_ADDR (PacketAddress));
  // Nothing acknowledges GCE interrupts once the OS runs, so none are raised.
  MmioWrite32 (Base + YUECHU_GCE_THR_IRQ_ENABLE, 0);
  MmioWrite32 (Base + YUECHU_GCE_THR_ENABLE_TASK, YUECHU_GCE_THR_ENABLED);
  return TRUE;
}

STATIC
inline
VOID
YuechuGceThreadStop (
  VOID
  )
{
  UINT32 Base = YuechuGceThreadBase (YUECHU_GCE_LOOP_THREAD);

  MmioWrite32 (Base + YUECHU_GCE_THR_ENABLE_TASK, 0);
  MmioWrite32 (Base + YUECHU_GCE_THR_WARM_RESET, YUECHU_GCE_THR_DO_WARM_RESET);
  MicroSecondDelay (100);
}

STATIC
inline
VOID
YuechuGceThreadPeek (
  OUT YUECHU_GCE_THREAD_STATE *State
  )
{
  UINT32 Base = YuechuGceThreadBase (YUECHU_GCE_LOOP_THREAD);

  State->Count  = MmioRead32 (Base + YUECHU_GCE_THR_CNT);
  State->Pc     = MmioRead32 (Base + YUECHU_GCE_THR_CURR_ADDR);
  State->Wait   = MmioRead32 (Base + YUECHU_GCE_THR_WAIT_TOKEN);
  State->Irq    = MmioRead32 (Base + YUECHU_GCE_THR_IRQ_STATUS);
  State->Status = MmioRead32 (Base + YUECHU_GCE_THR_CURR_STATUS);
}

// cmdq_pkt_eoc(): the end of a packet, no interrupt is ever raised here.
STATIC
inline
VOID
YuechuCmdqEoc (
  IN OUT YUECHU_CMDQ_PKT *Pkt
  )
{
  YuechuCmdqAppend (
    Pkt,
    YuechuCmdqEncode (YUECHU_CMDQ_OP_EOC, 0, 0, 0, 0, YUECHU_CMDQ_IMMEDIATE,
                      YUECHU_CMDQ_IMMEDIATE, YUECHU_CMDQ_IMMEDIATE)
    );
}

/**
  Make sure the thread really fetches and runs instructions before the frame
  loop relies on it.  An invalid opcode runs first, so that the error bits of
  a failed fetch can be told from those of a bad instruction; a
  three-instruction packet then stores a magic value in a GCE register.

  @param  PacketAddress  Reserved page used for both packets.

  @retval TRUE   The magic value arrived: fetch and execution work.
**/
STATIC
inline
BOOLEAN
YuechuGceProbe (
  IN EFI_PHYSICAL_ADDRESS PacketAddress
  )
{
  YUECHU_CMDQ_PKT         Pkt;
  YUECHU_GCE_THREAD_STATE  BadOp;
  YUECHU_GCE_THREAD_STATE  Store;
  UINT32                  Gce   = FixedPcdGet32 (PcdGceBase);
  UINT32                  Magic = 0x5A5A1234U;
  UINT32                  Gpr;

  Pkt.Inst     = (UINT64 *)(UINTN)PacketAddress;
  Pkt.Capacity = EFI_PAGE_SIZE / sizeof (UINT64);

  ZeroMem ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);
  Pkt.Count = 0;
  YuechuCmdqAppend (&Pkt, 0xFFFFFFFFFFFFFFFFULL);
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);
  if (!YuechuGceThreadStart (PacketAddress, sizeof (UINT64))) {
    return FALSE;
  }
  gBS->Stall (1000);
  YuechuGceThreadPeek (&BadOp);
  YuechuGceThreadStop ();

  // cmdq_pkt_write_value_addr() into GCE_GPR_R0.
  ZeroMem ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);
  Pkt.Count = 0;
  YuechuCmdqWrite (&Pkt, Gce + YUECHU_GCE_GPR_R0, Magic, ~0U);
  YuechuCmdqEoc (&Pkt);
  MmioWrite32 (Gce + YUECHU_GCE_GPR_R0, 0);
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);
  if (!YuechuGceThreadStart (PacketAddress, Pkt.Count * sizeof (UINT64))) {
    return FALSE;
  }
  gBS->Stall (1000);
  Gpr = MmioRead32 (Gce + YUECHU_GCE_GPR_R0);
  YuechuGceThreadPeek (&Store);
  YuechuGceThreadStop ();

  DEBUG ((EFI_D_ERROR,
          "SimpleFbDxe: GCE probe: bad op irq %x st %x cnt %x pc %x; store gpr %08x irq %x st %x cnt %x pc %x\n",
          BadOp.Irq, BadOp.Status, BadOp.Count, BadOp.Pc,
          Gpr, Store.Irq, Store.Status, Store.Count, Store.Pc));
  return Gpr == Magic;
}

/**
  The GCE fetches through the mdp IOMMU (iommus = <&mdp_iommu 0x401>,
  virtual larb 32, SKIP_CFG_PORT: the port is never bypassed).  LK leaves
  the IOMMU with no page table, so every fetch walks a table at PA 0 and
  fails.  Give it a flat ARMv7 short-descriptor table (MediaTek 34-bit
  variant: 16384 level-1 entries) that maps every 1 MiB section of the low
  4 GiB onto itself, the same attributes io-pgtable-arm-v7s uses for the
  kernel (NS, nG, S, TEX=1, no permissions).  The table is reserved memory,
  so it stays valid under the OS.
**/
#define YUECHU_IOMMU_PT_BASE      0x000U
#define YUECHU_IOMMU_INVALIDATE   0x020U
#define YUECHU_IOMMU_INV_SEL      0x02CU
#define YUECHU_IOMMU_MISC_CTRL    0x048U
#define YUECHU_IOMMU_DCM_DIS      0x050U
#define YUECHU_IOMMU_CTRL         0x110U
#define YUECHU_IOMMU_L1_ENTRIES   16384U
#define YUECHU_IOMMU_SECTION_ATTR 0x00081002U | (0xC4U << 10)

STATIC
inline
VOID
YuechuMdpIommuIdentity (
  IN EFI_PHYSICAL_ADDRESS PacketAddress
  )
{
  EFI_PHYSICAL_ADDRESS Table;
  EFI_PHYSICAL_ADDRESS Raw;
  ARM_SMC_ARGS         Smc;
  UINT32               *Pte;
  UINT32               Base = YUECHU_MDP_IOMMU_BASE;
  UINT32               Old;
  UINT32               Val;
  UINT32               Sa;
  UINT32               Ea;
  UINTN                Index;
  UINTN                Size = YUECHU_IOMMU_L1_ENTRIES * sizeof (UINT32);

  Old = MmioRead32 (Base + YUECHU_IOMMU_PT_BASE);
  if (Old != 0) {
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: mdp iommu already has table %08x\n", Old));
    return;
  }

  // 64 KiB table, 64 KiB aligned, below 4 GiB.
  Raw = 0xFFFFFFFFULL;
  if (EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiReservedMemoryType,
                                     EFI_SIZE_TO_PAGES (2 * Size), &Raw))) {
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: mdp iommu table allocation failed\n"));
    return;
  }
  Table = ALIGN_VALUE (Raw, Size);
  Pte   = (UINT32 *)(UINTN)Table;

  ZeroMem (Pte, Size);
  for (Index = 0; Index < 4096; Index++) {
    Pte[Index] = ((UINT32)Index << 20) | (YUECHU_IOMMU_SECTION_ATTR);
  }
  WriteBackInvalidateDataCacheRange (Pte, Size);

  // mtk_iommu_hw_program() for mt6895_data_mdp.
  Val = MmioRead32 (Base + YUECHU_IOMMU_CTRL) | (1U << 3) | (1U << 1);
  MmioWrite32 (Base + YUECHU_IOMMU_CTRL, Val);
  MmioWrite32 (Base + YUECHU_IOMMU_DCM_DIS, 0);
  Val = MmioRead32 (Base + YUECHU_IOMMU_MISC_CTRL) & ~((1U << 3) | (1U << 19) | (1U << 1) | (1U << 17));
  MmioWrite32 (Base + YUECHU_IOMMU_MISC_CTRL, Val);

  MmioWrite32 (Base + YUECHU_IOMMU_PT_BASE, (UINT32)Table & 0xFFFFFF80U);
  MmioWrite32 (Base + YUECHU_IOMMU_INV_SEL, 0x3U);
  MmioWrite32 (Base + YUECHU_IOMMU_INVALIDATE, 0x2U);
  MicroSecondDelay (10);

  // On MT6895 with hyp-mmu type2 enabled, EL2 owns the real MM_IOMMU table
  // (read back as 0x7D100000).  Invalidate the section via HYP_PMM so EL2
  // picks up the mapping for PacketAddress.
  ZeroMem (&Smc, sizeof (Smc));
  Smc.Arg0 = 0xBB00FFA4U;  // HYP_PMM_GET_HYPMMU_TYPE2_EN
  ArmCallSmc (&Smc);
  if (Smc.Arg0 == 1) {
    Sa = (UINT32)PacketAddress & 0xFFF00000U;
    Ea = Sa + 0x000FF000U;
    ZeroMem (&Smc, sizeof (Smc));
    Smc.Arg0 = 0xBB00FFA7U;  // HYP_PMM_HYPMMU_TYPE2_INV
    Smc.Arg1 = Sa;
    Smc.Arg2 = Ea;
    Smc.Arg3 = 0;  // MM_TABLE
    ArmCallSmc (&Smc);
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: hypmmu type2 inv %08x..%08x ret=%lx\n",
            Sa, Ea, (UINT64)Smc.Arg0));
  }

  DEBUG ((EFI_D_ERROR, "SimpleFbDxe: mdp iommu identity table %lx: pt %08x ctrl %08x misc %08x\n",
          Table, MmioRead32 (Base + YUECHU_IOMMU_PT_BASE),
          MmioRead32 (Base + YUECHU_IOMMU_CTRL), MmioRead32 (Base + YUECHU_IOMMU_MISC_CTRL)));
}

/**
  Build the frame loop: one iteration is YuechuDispPathEnable() followed by
  YuechuDsiSendFrame(), the DSI frame-done wait of the kernel trigger loop
  and the RACK handshake of its DSI interrupt handler.

  @param  Pkt            Packet being built; Inst points at PacketAddress.
  @param  PacketAddress  Physical address of the command buffer.
  @param  TeSync         Wait for the panel's TE before each frame, like the
                         kernel loop and LK.  Without it the frames are
                         pushed back to back and may tear, which LK also
                         accepts when its TE wait times out.
**/
STATIC
inline
VOID
YuechuGceBuildFrameLoop (
  IN OUT YUECHU_CMDQ_PKT      *Pkt,
  IN     EFI_PHYSICAL_ADDRESS PacketAddress,
  IN     BOOLEAN              TeSync
  )
{
  UINT32 Dsi    = FixedPcdGet32 (PcdDsiBase);
  UINT32 Mmsys  = FixedPcdGet32 (PcdMmsys0Base);
  UINT32 Mutex0 = FixedPcdGet32 (PcdDispMutexBase);
  UINT32 Mutex1 = YUECHU_MUTEX1_BASE;
  UINTN  Loop;
  UINTN  JumpIdle;
  UINTN  JumpLimit;
  UINTN  AfterLoop;
  UINTN  Te;

  if (TeSync) {
    // A TE left over from the previous frame must not release the first wait.
    YuechuCmdqWfe (Pkt, YUECHU_GCE_EVENT_TE, YUECHU_CMDQ_WFE_CLEAR);
    for (Te = 0; Te < YUECHU_GCE_TE_PER_FRAME; Te++) {
      YuechuCmdqWfe (Pkt, YUECHU_GCE_EVENT_TE, YUECHU_CMDQ_WFE_WAIT_CLEAR);
    }
  }

  // YuechuDispPathEnable()
  YuechuCmdqWrite (Pkt, Mutex0 + YUECHU_MUTEX_MOD (0), YUECHU_MUTEX_MOD_PATH,
                   YUECHU_MUTEX_MOD_PATH);
  YuechuCmdqWrite (Pkt, Mutex0 + YUECHU_MUTEX_SOF (0), 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex0 + YUECHU_MUTEX_CFG, 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex0 + YUECHU_MUTEX_EN (0), 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex0 + YUECHU_MUTEX_EN (0), 1, ~0U);

  YuechuCmdqWrite (Pkt, Mutex1 + YUECHU_MUTEX_CFG, 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex1 + YUECHU_MUTEX_SOF (0), 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex1 + YUECHU_MUTEX_EN (0), 0, ~0U);
  YuechuCmdqWrite (Pkt, Mutex1 + YUECHU_MUTEX_EN (0), 1, ~0U);

  // YuechuDsiSendFrame()
  YuechuCmdqWrite (Pkt, Mmsys + YUECHU_MMSYS_MISC, YUECHU_MMSYS_MISC_DSI,
                   YUECHU_MMSYS_MISC_DSI);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_CMDQ0, YUECHU_DSI_CMDQ_FRAME, ~0U);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_CMDQ_SIZE, 1, 0xFFU);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_CMDQ_SIZE, YUECHU_DSI_CMDQ_SIZE_SEL,
                   YUECHU_DSI_CMDQ_SIZE_SEL);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_CON_CTRL, YUECHU_DSI_CON_RESET,
                   YUECHU_DSI_CON_RESET);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_CON_CTRL, 0, YUECHU_DSI_CON_RESET);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_START, 0, ~0U);
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_START, 1, ~0U);

  // mtk_dsi_poll_for_idle() waits for the frame-done event first.
  YuechuCmdqWfe (Pkt, YUECHU_GCE_EVENT_DSI_EOF, YUECHU_CMDQ_WFE_WAIT_CLEAR);

  // mtk_dsi_irq(): "RACK while busy".  No CPU handles the interrupt here,
  // so the thread repeats the acknowledge itself, bounded by a counter.
  YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_COUNTER, 0);
  Loop = Pkt->Count;
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_RACK, 1, ~0U);
  YuechuCmdqRead (Pkt, Dsi + YUECHU_DSI_INTSTA, YUECHU_CMDQ_SPR_POLL);
  YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_TEMP, YUECHU_DSI_BUSY);
  YuechuCmdqLogic (Pkt, YUECHU_CMDQ_LOGIC_AND, YUECHU_CMDQ_SPR_POLL,
                   YUECHU_CMDQ_SPR_POLL, YUECHU_CMDQ_SPR_TEMP, TRUE);
  JumpIdle = YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_TEMP, 0);
  YuechuCmdqCondJump (Pkt, YUECHU_CMDQ_SPR_TEMP, YUECHU_CMDQ_SPR_POLL, 0,
                      YUECHU_CMDQ_EQUAL);
  YuechuCmdqLogic (Pkt, YUECHU_CMDQ_LOGIC_ADD, YUECHU_CMDQ_SPR_COUNTER,
                   YUECHU_CMDQ_SPR_COUNTER, 1, FALSE);
  JumpLimit = YuechuCmdqAssign (Pkt, YUECHU_CMDQ_SPR_TEMP, 0);
  YuechuCmdqCondJump (Pkt, YUECHU_CMDQ_SPR_TEMP, YUECHU_CMDQ_SPR_COUNTER,
                      YUECHU_GCE_RACK_TRIES, YUECHU_CMDQ_GREATER_EQUAL);
  YuechuCmdqJump (Pkt, PacketAddress + (Loop * sizeof (UINT64)));
  AfterLoop = Pkt->Count;
  Pkt->Inst[JumpIdle]  = (Pkt->Inst[JumpIdle] & 0xFFFFFFFF00000000ULL) |
                         YUECHU_GCE_ADDR (PacketAddress + (AfterLoop * sizeof (UINT64)));
  Pkt->Inst[JumpLimit] = (Pkt->Inst[JumpLimit] & 0xFFFFFFFF00000000ULL) |
                         YUECHU_GCE_ADDR (PacketAddress + (AfterLoop * sizeof (UINT64)));

  // ... then clears the completed status bits (written back as 0).
  YuechuCmdqWrite (Pkt, Dsi + YUECHU_DSI_INTSTA, 0, YUECHU_DSI_DONE_FLAGS);

  // cmdq_pkt_finalize_loop(): EOC bumps THR_CNT once per iteration.
  YuechuCmdqEoc (Pkt);
  YuechuCmdqJump (Pkt, PacketAddress);
}

/**
  Start the hardware frame loop and make sure it really cycles.

  The command buffer lives in reserved memory: the OS must not hand it out,
  the thread fetches from it for as long as the platform is up.

  @retval TRUE   The GCE thread pushes frames on its own.
  @retval FALSE  GCE did not run the loop; the thread is stopped again.
**/
STATIC
BOOLEAN
YuechuGceFrameLoopStart (
  VOID
  )
{
  EFI_PHYSICAL_ADDRESS     PacketAddress;
  YUECHU_CMDQ_PKT          Pkt;
  YUECHU_GCE_THREAD_STATE  Before;
  YUECHU_GCE_THREAD_STATE  After;
  UINT32                   Vde1[4];
  UINT32                   Clocks[4];
  UINT32                   Larb;
  UINT32                   LarbCon;
  UINT32                   Dsi;
  UINT32                   IntEn;
  UINT32                   IntSta;
  UINT64                   Stuck;
  UINTN                    StuckIndex;
  UINTN                    Pass;

  // Below 4 GiB where possible: the thread registers only hold a 32-bit
  // shifted address.
  PacketAddress = 0xFFFFFFFFULL;
  if (EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiReservedMemoryType, 1,
                                     &PacketAddress))) {
    PacketAddress = 0;
    if (EFI_ERROR (gBS->AllocatePages (AllocateAnyPages, EfiReservedMemoryType, 1,
                                       &PacketAddress))) {
      DEBUG ((EFI_D_ERROR, "SimpleFbDxe: GCE command buffer allocation failed\n"));
      return FALSE;
    }
  }

  // larb 4 first: without its domain every instruction fetch faults.
  Vde1[0] = Vde1[1] = Vde1[2] = Vde1[3] = 0;
  if (!YuechuVde1PowerOn (Vde1)) {
    Vde1[3] = MmioRead32 (YUECHU_SPM_BASE + YUECHU_SPM_VDE1_PWR_CON);
  }

  // The command buffer is addressed physically, so the GCE port must not go
  // through the page table of the mdp IOMMU (the kernel maps its buffer with
  // an identity IOVA instead).
  Larb = YUECHU_SMI_LARB4_BASE + YUECHU_SMI_LARB_NONSEC_CON (YUECHU_SMI_LARB4_GCE_PORT);
  LarbCon = MmioRead32 (Larb);
  MmioWrite32 (Larb, LarbCon & ~YUECHU_SMI_F_MMU_EN);

  DEBUG ((EFI_D_ERROR,
          "SimpleFbDxe: GCE vde1 pwr %08x->%08x cfg16 %08x larb_clk %08x; larb4 con %08x->%08x iommu pt %08x ctl %08x flt %08x\n",
          Vde1[0], Vde1[3], Vde1[1], Vde1[2], LarbCon, MmioRead32 (Larb),
          MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x000U),
          MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x110U),
          MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x134U)));

  YuechuGcePrepare (Clocks);
  DEBUG ((EFI_D_ERROR, "SimpleFbDxe: GCE clock gates 0x%08x/0x%08x -> 0x%08x/0x%08x\n",
          Clocks[0], Clocks[1], Clocks[2], Clocks[3]));

  YuechuMdpIommuIdentity (PacketAddress);

  if (!YuechuGceProbe (PacketAddress)) {
    DEBUG ((EFI_D_ERROR, "SimpleFbDxe: mdp iommu after probe: st %08x fault0 %08x int %08x va %08x pa %08x\n",
            MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x008U),
            MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x130U),
            MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x134U),
            MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x13CU),
            MmioRead32 (YUECHU_MDP_IOMMU_BASE + 0x140U)));
    return FALSE;
  }

  // mtk_dsi_set_interrupt_enable(): in command mode the kernel enables the
  // panel's TE as an interrupt source before the trigger loop waits on it.
  // Nothing takes the interrupt itself here, the GIC line stays masked.
  Dsi     = FixedPcdGet32 (PcdDsiBase);
  IntEn   = MmioRead32 (Dsi + YUECHU_DSI_INTEN);
  MmioWrite32 (Dsi + YUECHU_DSI_INTEN, IntEn | YUECHU_DSI_TE_RDY);
  IntSta  = MmioRead32 (Dsi + YUECHU_DSI_INTSTA);
  DEBUG ((EFI_D_ERROR, "SimpleFbDxe: GCE frame loop: dsi inten %08x->%08x intsta %08x con %08x mode %08x\n",
          IntEn, IntEn | YUECHU_DSI_TE_RDY, IntSta,
          MmioRead32 (Dsi + YUECHU_DSI_CON_CTRL), MmioRead32 (Dsi + YUECHU_DSI_MODE_CTRL)));

  Pkt.Inst     = (UINT64 *)(UINTN)PacketAddress;
  Pkt.Capacity = EFI_PAGE_SIZE / sizeof (UINT64);

  // First like the kernel: one frame per TE.  A loop parked on its TE wait
  // means the panel gives no TE here, so the second pass pushes frames back
  // to back, which LK also does once its own TE wait has timed out.
  for (Pass = 0; Pass < 2; Pass++) {
    ZeroMem ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);
    Pkt.Count = 0;

    YuechuGceBuildFrameLoop (&Pkt, PacketAddress, Pass == 0);
    // GCE reads the buffer through DMA; the CPU never writes it again.
    WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)PacketAddress, EFI_PAGE_SIZE);

    if (!YuechuGceThreadStart (PacketAddress, Pkt.Count * sizeof (UINT64))) {
      DEBUG ((EFI_D_ERROR, "SimpleFbDxe: GCE thread %u warm reset timed out\n",
              YUECHU_GCE_LOOP_THREAD));
      return FALSE;
    }

    // A loop stuck on an event that never fires freezes the panel just like
    // no loop at all, so the program counter has to be seen moving.  The
    // frame count over a longer window is the rate the panel will show.
    gBS->Stall (20000);
    YuechuGceThreadPeek (&Before);
    gBS->Stall (500000);
    YuechuGceThreadPeek (&After);

    if (Before.Pc != After.Pc || Before.Count != After.Count) {
      DEBUG ((EFI_D_ERROR,
              "SimpleFbDxe: GCE thread %u running the frame loop%s: %u frames in 500 ms, %u instructions, intsta %08x wait %08x\n",
              YUECHU_GCE_LOOP_THREAD, Pass == 0 ? "" : " without TE",
              After.Count - Before.Count, (UINT32)Pkt.Count,
              MmioRead32 (Dsi + YUECHU_DSI_INTSTA), After.Wait));
      return TRUE;
    }

    Stuck      = ((UINT64)After.Pc << 3) - 0x40000000ULL - PacketAddress;
    StuckIndex = (UINTN)(Stuck / sizeof (UINT64));
    YuechuGceThreadStop ();
    DEBUG ((EFI_D_ERROR,
            "SimpleFbDxe: GCE thread %u stalled at +%x: %016lx pc %08x cnt %u wait %08x irq %x status %x intsta %08x\n",
            YUECHU_GCE_LOOP_THREAD, (UINT32)Stuck,
            StuckIndex < Pkt.Count ? Pkt.Inst[StuckIndex] : 0, After.Pc, After.Count,
            After.Wait, After.Irq, After.Status,
            MmioRead32 (Dsi + YUECHU_DSI_INTSTA)));

    // Only a loop parked on a TE wait gains anything from the next pass.
    if (StuckIndex >= 1U + YUECHU_GCE_TE_PER_FRAME) {
      return FALSE;
    }
  }

  return FALSE;
}

#endif /* YUECHU_GCE_FRAME_H_ */
