/**
  rubens (Redmi K50) display handoff for the MIPI DSI command-mode OLED.

  The panel (l11a_38_0a_0a_dsc_cmd) is a DSC panel encoded in two slices
  (slice_width = 1440 / 2, slice_mode = 1).  LK and the kernel both drive it
  through the dual display pipe of the MT6895:

    left half   dispsys0: OVL1_2L -> OVL0 -> RDMA0 -> ... -> PQ0_DL ->
                          DSC_WRAP0_L
    right half  dispsys1: OVL3_2L -> OVL1 -> RDMA2 -> ... -> DLO_ASYNC4 ->
                          (async link) -> DLI_ASYNC0 -> DLI0_SOUT ->
                          DSC_WRAP0_R
    both halves DSC_WRAP0 -> MAIN0 -> DSI0

  Each half is 720 pixels wide: OVL0/OVL1_2L and the dispsys1 overlays have
  ROI 720x3200, RDMA0 SIZE_CON 720x3200 and DSC has DSC_IN_SRC_SEL set.  The
  display mutex 0 is split across the two subsystems: 0x14001000 releases the
  left half, 0x14401000 the right half (mtk_disp_mutex_enable_cmdq() writes
  both).

  LK powers the whole path up and draws its logo through it, then switches
  the DSI engine and both mutexes off.  The UEFI driver takes over by enabling
  both mutexes, pointing the overlay layers at the UEFI framebuffer (left
  half at column 0, right half at column 720) and pushing frames the way
  mtk_dsi_config_trigger() does in command mode:

    MMSYS_MISC (0xf0) bit 0 = 1
    DSI_CMDQ0 (0xd00) = 0x002c3909         memory write continue
    DSI_CMDQ_SIZE (0x60): size = 1, bit 15 (CMDQ_SIZE_SEL)
    DSI_CON_CTRL (0x10) bit 0: 1 then 0    engine reset pulse
    DSI_START (0x00): 0 then 1             trigger

  After a frame the engine reports DSI_BUSY (and CMD_DONE/FRAME_DONE) until
  the RACK handshake is performed: the kernel interrupt handler repeats
  "RACK while busy" and clears the completed bits (written back as 0).

  Register offsets, bits and the dual-pipe layout follow the kernel sources
  (drivers/gpu/drm/mediatek/mediatek_v2, mt6895).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef RUBENS_DSI_FRAME_H_
#define RUBENS_DSI_FRAME_H_

#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>

#define RUBENS_DSI_START          0x000U
#define RUBENS_DSI_INTEN          0x008U
#define RUBENS_DSI_INTSTA         0x00CU
#define RUBENS_DSI_CON_CTRL       0x010U
#define RUBENS_DSI_MODE_CTRL      0x014U
#define RUBENS_DSI_CMDQ_SIZE      0x060U
#define RUBENS_DSI_RACK           0x084U
#define RUBENS_DSI_CMDQ0          0xD00U

#define RUBENS_DSI_CON_RESET      (1U << 0)
#define RUBENS_DSI_CON_EN         (1U << 1)

#define RUBENS_DSI_LPRX_RD_RDY    (1U << 0)
#define RUBENS_DSI_CMD_DONE       (1U << 1)
#define RUBENS_DSI_TE_RDY         (1U << 2)
#define RUBENS_DSI_VM_DONE        (1U << 3)
#define RUBENS_DSI_FRAME_DONE     (1U << 4)
#define RUBENS_DSI_BUSY           (1U << 31)

// Status bits the kernel interrupt handler acknowledges with RACK.
#define RUBENS_DSI_DONE_FLAGS \
  (RUBENS_DSI_LPRX_RD_RDY | RUBENS_DSI_CMD_DONE | RUBENS_DSI_VM_DONE | \
   RUBENS_DSI_FRAME_DONE)

#define RUBENS_DSI_CMDQ_FRAME       0x002C3909U
#define RUBENS_DSI_CMDQ_SIZE_SEL    (1U << 15)

// Display mutex (MT6895_DISP_MUTEX0_SOF = 0x2c, _MOD0 = 0x30).
#define RUBENS_MUTEX_CFG            0x008U
#define RUBENS_MUTEX_EN(n)          (0x020U + (0x020U * (n)))
#define RUBENS_MUTEX_SOF(n)         (0x02CU + (0x020U * (n)))
#define RUBENS_MUTEX_MOD(n)         (0x030U + (0x020U * (n)))

// The second display mutex, on the dispsys1 register block (0x14400000).
#define RUBENS_MUTEX1_BASE          0x14401000U

// MT6895_MUTEX_MOD0_*: OVL0, RDMA0, DSC0, DSI0.
#define RUBENS_MUTEX_MOD_PATH \
  ((1U << 0) | (1U << 4) | (1U << 19) | (1U << 22))

// MMSYS_MISC: the kernel sets bit 0 before every trigger.
#define RUBENS_MMSYS_MISC           0x0F0U
#define RUBENS_MMSYS_MISC_DSI       (1U << 0)

// Dispsys0/1 display module bases used by the handoff.
#define RUBENS_OVL0_BASE            0x14002000U
#define RUBENS_OVL1_2L_BASE         0x14004000U
#define RUBENS_OVL1_BASE            0x14402000U
#define RUBENS_OVL3_2L_BASE         0x14404000U

/**
  Read-modify-write helper, same semantics as the kernel's mtk_dsi_mask() /
  cmdq_pkt_write(..., value, mask): only the Mask bits are changed.
**/
STATIC
inline
VOID
RubensRegMask (
  IN UINT32 Base,
  IN UINT32 Offset,
  IN UINT32 Mask,
  IN UINT32 Value
  )
{
  UINT32 Cur = MmioRead32 (Base + Offset);

  MmioWrite32 (Base + Offset, (Cur & ~Mask) | (Value & Mask));
}

/**
  Wait for the DSI engine to become idle.  While a completed frame is pending
  acknowledgement the RACK handshake is repeated; a frame that is still being
  transferred is left alone.

  @param  TimeoutUs  How long to wait, 0 for a single poll.

  @retval TRUE   The engine is idle and accepts a new trigger.
  @retval FALSE  Still busy after TimeoutUs.
**/
STATIC
inline
BOOLEAN
RubensDsiWaitIdle (
  IN UINTN TimeoutUs
  )
{
  UINT32 DsiBase = FixedPcdGet32 (PcdDsiBase);

  while (TRUE) {
    UINT32 IntSta = MmioRead32 (DsiBase + RUBENS_DSI_INTSTA);

    if ((IntSta & RUBENS_DSI_BUSY) == 0) {
      return TRUE;
    }

    if ((IntSta & RUBENS_DSI_DONE_FLAGS) != 0) {
      // Kernel irq handler: RACK handshake while busy, then clear the
      // completed interrupt status bits (written back as 0).
      MmioWrite32 (DsiBase + RUBENS_DSI_RACK, 1);
      MmioWrite32 (DsiBase + RUBENS_DSI_INTSTA, IntSta & ~RUBENS_DSI_DONE_FLAGS);
    }

    if (TimeoutUs == 0) {
      return FALSE;
    }

    if (TimeoutUs >= 50) {
      TimeoutUs -= 50;
      MicroSecondDelay (50);
    } else {
      MicroSecondDelay (TimeoutUs);
      TimeoutUs = 0;
    }
  }
}

/**
  Switch the DSI engine on (mtk_dsi_enable).
**/
STATIC
inline
VOID
RubensDsiEnable (
  VOID
  )
{
  RubensRegMask (
    FixedPcdGet32 (PcdDsiBase), RUBENS_DSI_CON_CTRL,
    RUBENS_DSI_CON_EN, RUBENS_DSI_CON_EN
    );
}

/**
  Release one frame on the display path.

  mtk_disp_mutex_enable_cmdq() clears MUTEX_CFG and writes MUTEX_EN = 0 -> 1
  on BOTH display mutex blocks: 0x14001000 (dispsys0, left half) and
  0x14401000 (dispsys1, right half).  The LK module and source-of-frame
  settings are preserved.
**/
STATIC
inline
VOID
RubensDispPathEnable (
  VOID
  )
{
  UINT32 MmsysBase = FixedPcdGet32 (PcdMmsys0Base);
  UINT32 MutexBase = FixedPcdGet32 (PcdDispMutexBase);

  RubensRegMask (MmsysBase, RUBENS_MMSYS_MISC,
                 RUBENS_MMSYS_MISC_DSI, RUBENS_MMSYS_MISC_DSI);

  RubensRegMask (MutexBase, RUBENS_MUTEX_MOD (0),
                 RUBENS_MUTEX_MOD_PATH, RUBENS_MUTEX_MOD_PATH);
  MmioWrite32 (MutexBase + RUBENS_MUTEX_SOF (0), 0);
  MmioWrite32 (MutexBase + RUBENS_MUTEX_CFG, 0);
  MmioWrite32 (MutexBase + RUBENS_MUTEX_EN (0), 0);
  MmioWrite32 (MutexBase + RUBENS_MUTEX_EN (0), 1);

  MmioWrite32 (RUBENS_MUTEX1_BASE + RUBENS_MUTEX_CFG, 0);
  MmioWrite32 (RUBENS_MUTEX1_BASE + RUBENS_MUTEX_SOF (0), 0);
  MmioWrite32 (RUBENS_MUTEX1_BASE + RUBENS_MUTEX_EN (0), 0);
  MmioWrite32 (RUBENS_MUTEX1_BASE + RUBENS_MUTEX_EN (0), 1);
}

/**
  Trigger one frame, mtk_dsi_config_trigger(MTK_TRIG_FLAG_TRIGGER):
  MMSYS_MISC bit, frame command in DSI_CMDQ0, CMDQ_SIZE, engine reset pulse,
  then DSI_START 0 -> 1.  The caller is expected to have waited for idle.
**/
STATIC
inline
VOID
RubensDsiSendFrame (
  VOID
  )
{
  UINT32 DsiBase   = FixedPcdGet32 (PcdDsiBase);
  UINT32 MmsysBase = FixedPcdGet32 (PcdMmsys0Base);
  UINT32 Value;

  RubensRegMask (MmsysBase, RUBENS_MMSYS_MISC,
                 RUBENS_MMSYS_MISC_DSI, RUBENS_MMSYS_MISC_DSI);
  MmioWrite32 (DsiBase + RUBENS_DSI_CMDQ0, RUBENS_DSI_CMDQ_FRAME);

  Value = MmioRead32 (DsiBase + RUBENS_DSI_CMDQ_SIZE);
  MmioWrite32 (DsiBase + RUBENS_DSI_CMDQ_SIZE, (Value & ~0xFFU) | 1U);
  MmioWrite32 (DsiBase + RUBENS_DSI_CMDQ_SIZE,
               (Value & ~0xFFU) | 1U | RUBENS_DSI_CMDQ_SIZE_SEL);

  RubensRegMask (DsiBase, RUBENS_DSI_CON_CTRL,
                 RUBENS_DSI_CON_RESET, RUBENS_DSI_CON_RESET);
  RubensRegMask (DsiBase, RUBENS_DSI_CON_CTRL, RUBENS_DSI_CON_RESET, 0);

  MmioWrite32 (DsiBase + RUBENS_DSI_START, 0);
  MmioWrite32 (DsiBase + RUBENS_DSI_START, 1);
}

#endif /* RUBENS_DSI_FRAME_H_ */
