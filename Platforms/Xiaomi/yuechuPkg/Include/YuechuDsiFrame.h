/**
  yuechu (Xiaomi Civi 3) frame trigger for the MIPI DSI command-mode OLED.

  The panel (m9_42_02_0a_dsc_cmd) has its own GRAM: LK pushes the logo and
  keeps the OVL -> RDMA -> DSI path powered, but in command mode nothing
  reaches the panel until the DSI engine is triggered.  Writing to the
  framebuffer alone leaves the LK logo on screen forever.

  A frame is triggered exactly like the kernel driver does it
  (mtk_dsi_start / DSI_trigger): DSI_START is written 0 then 1.  After a
  frame completes the engine reports DSI_BUSY until the RACK handshake is
  performed - the kernel interrupt handler repeats "RACK while busy" - and
  further triggers are dropped until then.

  Register offsets and bits follow drivers/gpu/drm/mediatek/mediatek_v2/
  mtk_dsi.c (mt6895).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#ifndef YUECHU_DSI_FRAME_H_
#define YUECHU_DSI_FRAME_H_

#include <Library/IoLib.h>
#include <Library/PcdLib.h>
#include <Library/TimerLib.h>

#define YUECHU_DSI_START      0x000U
#define YUECHU_DSI_INTSTA     0x00CU
#define YUECHU_DSI_CON_CTRL   0x010U
#define YUECHU_DSI_MODE_CTRL  0x014U
#define YUECHU_DSI_TXRX_CTRL  0x018U
#define YUECHU_DSI_RACK       0x084U

#define YUECHU_DSI_LPRX_RD_RDY  (1U << 0)
#define YUECHU_DSI_CMD_DONE     (1U << 1)
#define YUECHU_DSI_TE_RDY       (1U << 2)
#define YUECHU_DSI_VM_DONE      (1U << 3)
#define YUECHU_DSI_FRAME_DONE   (1U << 4)
#define YUECHU_DSI_BUSY         (1U << 31)

// Status bits the kernel interrupt handler acknowledges with RACK.
#define YUECHU_DSI_DONE_FLAGS \
  (YUECHU_DSI_LPRX_RD_RDY | YUECHU_DSI_CMD_DONE | YUECHU_DSI_VM_DONE | YUECHU_DSI_FRAME_DONE)

#define YUECHU_MUTEX_EN(n)    (0x020U + (0x020U * (n)))
#define YUECHU_MUTEX_RST(n)   (0x028U + (0x020U * (n)))
#define YUECHU_MUTEX_MOD(n)   (0x02CU + (0x020U * (n)))
#define YUECHU_MUTEX_SOF(n)   (0x030U + (0x020U * (n)))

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
YuechuDsiWaitIdle (
  IN UINTN TimeoutUs
  )
{
  UINT32 DsiBase = FixedPcdGet32 (PcdDsiBase);

  while (TRUE) {
    UINT32 IntSta = MmioRead32 (DsiBase + YUECHU_DSI_INTSTA);

    if ((IntSta & YUECHU_DSI_BUSY) == 0) {
      return TRUE;
    }

    if ((IntSta & YUECHU_DSI_DONE_FLAGS) != 0) {
      MmioWrite32 (DsiBase + YUECHU_DSI_RACK, 1);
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
  Trigger one frame (DSI_START 0 -> 1).  The caller must make sure the engine
  is idle, see YuechuDsiWaitIdle().
**/
STATIC
inline
VOID
YuechuDsiTrigger (
  VOID
  )
{
  UINT32 DsiBase = FixedPcdGet32 (PcdDsiBase);

  MmioWrite32 (DsiBase + YUECHU_DSI_START, 0);
  MmioWrite32 (DsiBase + YUECHU_DSI_START, 1);
}

#endif /* YUECHU_DSI_FRAME_H_ */
