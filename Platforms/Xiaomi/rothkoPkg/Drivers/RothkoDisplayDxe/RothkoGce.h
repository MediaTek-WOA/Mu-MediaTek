/** @file
  MT6989 GCE-D display trigger loop for the inherited LK command-mode path.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef ROTHKO_GCE_H
#define ROTHKO_GCE_H

#include <Uefi.h>

#define DSI0_BASE                0x1420A000U
#define DSI_START                0x000U
#define DSI_INTSTA               0x00CU
#define DSI_MODE_CTRL            0x014U
#define DSI_CMDQ_SIZE            0x060U
#define DSI_CMD0                 0xD00U
#define DSI_CMDQ_SIZE_MAX        0xFFU
#define DSI_CMDQ_SIZE_SEL        BIT15
#define DSI_WRITE_MEM_START_CMD  0x002C3909U

BOOLEAN
RothkoGceStart (
  IN CONST UINT32  *MutexEn,
  IN UINTN         Count
  );

UINT32
RothkoGceFrames (VOID);

BOOLEAN
RothkoGceStop (VOID);

#endif
