/** @file
  Xiaomi Civi 3 (yuechu) MT6895 (Dimensity 8200) Mali-G610 MC6 Phase 0A probe.

  Yuechu-specific board power sequence: MT6368 VBUCK2 (VSTACK), AOC/MFG
  handoff and the 610/538 MHz clock point.  Lives in yuechuPkg because of
  the board PMIC/rail details; other platforms do not include it.

  Power on the MT6895 GPU power domains (MFG1..MFG12) and set a safe fixed
  clock (610 MHz core / 538 MHz stack), then read and log GPU_ID,
  SHADER_PRESENT, SHADER_READY and the SPM power status.

  This is probe-only: the CSF MCU firmware is NOT started.  Do not enable
  PDCv2 here either; with no shader power request active it can power the
  shader MTCMOS domains back off.  ACPI _CCA stays 0 and MFG_AXCOHERENCE is
  intentionally left disabled to match the non-coherent panthor path.

  The stack MTCMOS domains need MT6368 VBUCK2 (VSTACK) enabled before MFG3+
  can acknowledge.  We raise VSTACK to 656.25 mV and enable it through the
  PMIF SWINF2 channel (SPMI SID 5), matching the vendor power-on order
  (AOC -> VSTACK -> MTCMOS).  VGPU/VCORE and VSRAM stay owned by LK/DVFSRC:
  we read and log MT6363 VBUCK2/VBUCK4, but do not write them.  For the fixed
  610 MHz core / 538 MHz stack point, VGPU >= 650 mV and VSTACK >= 631.25 mV
  are required (Fgpu >= 1.1 * Fstack is satisfied).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Protocol/SimpleFileSystem.h>

#define GPU_BIT(n)                (1U << (n))

#define GPU_LOG_SIZE              2048U
#define GPU_LOG_FILE              L"\\gpu_probe.txt"

STATIC CHAR8      mGpuLog[GPU_LOG_SIZE];
STATIC UINTN      mGpuLogLen;
STATIC BOOLEAN    mLogWritten;

STATIC
UINT32
ReadCurrentEl (
  VOID
  )
{
  UINT64  Value;

  __asm__ volatile ("mrs %0, CurrentEL" : "=r" (Value));
  return (UINT32)((Value >> 2) & 3U);
}

STATIC
VOID
EFIAPI
GpuLog (
  IN UINTN        ErrorLevel,
  IN CONST CHAR8  *Format,
  ...
  )
{
  VA_LIST  Marker;
  VA_LIST  LogMarker;
  UINTN    Remaining;
  UINTN    Printed;

  VA_START (Marker, Format);
  VA_COPY (LogMarker, Marker);
  DebugVPrint (ErrorLevel, Format, Marker);
  VA_END (Marker);

  if (mGpuLogLen < GPU_LOG_SIZE - 1) {
    Remaining = GPU_LOG_SIZE - 1 - mGpuLogLen;
    Printed   = AsciiVSPrint (
                  &mGpuLog[mGpuLogLen],
                  Remaining + 1,
                  Format,
                  LogMarker
                  );
    if (Printed > Remaining) {
      Printed = Remaining;
    }

    mGpuLogLen            += Printed;
    mGpuLog[mGpuLogLen]    = '\0';
  }

  VA_END (LogMarker);
}

#define GPU_LOG(Expression)  GpuLog Expression

#define GPU_BASE                  0x13000000U
#define GPU_REG_ID                0x000U
#define GPU_REG_SHADER_PRESENT    0x100U
#define GPU_REG_SHADER_READY      0x140U
#define GPU_EXPECTED_SHADER       0x00130013ULL

#define SPM_BASE                  0x1C001000U
#define SPM_AOC_SEMA_M4           0x6ACU
#define SPM_SOC_BUCK_ISO_CON      0xF30U
#define SPM_PWR_STATUS_SCP        0xF34U
#define SPM_PWR_STATUS_SCP_2ND    0xF38U
#define SPM_PWR_STATUS            0xF3CU
#define SPM_PWR_STATUS_2ND        0xF40U
#define SPM_MFG1_12_MASK          0x3FFCU

#define INFRA_CFG_AO_BASE         0x10001000U
#define TOPCKGEN_BASE             0x10000000U
#define MFG_RPC_BASE              0x13F91000U
#define MFG_PLL_BASE              0x13FA0000U
#define MFG_SCPLL_BASE            0x13FA0C00U
#define MFG_CFG_BASE              0x13FBF000U

#define MFG_DOMAIN_COUNT          12U
#define MFG_CTL_FIRST_OFFS        0xEBCU
#define MFG_CTL_STEP              4U

#define MFG_PWR_ON                GPU_BIT (2)
#define MFG_PWR_ON_2ND            GPU_BIT (3)
#define MFG_PWR_CLK_DIS           GPU_BIT (4)
#define MFG_PWR_ISO               GPU_BIT (1)
#define MFG_PWR_RST_B             GPU_BIT (0)
#define MFG_SRAM_PDN              GPU_BIT (8)
#define MFG_SRAM_PDN_ACK          GPU_BIT (12)
#define MFG_PWR_STATUS_MASK       (GPU_BIT (30) | GPU_BIT (31))

#define GPU_CORE_FREQ_KHZ         610000U
#define GPU_STACK_FREQ_KHZ        538000U
#define GPU_PLL_POSDIV_4          2U

#define PMIF_BASE                  0x1C804000U
#define PMIF_SWINF2_ACC            0x0880U
#define PMIF_SWINF2_WDATA          0x0884U
#define PMIF_SWINF2_RDATA          0x0894U
#define PMIF_SWINF2_VLD_CLR        0x08A4U
#define PMIF_SWINF2_STA            0x08A8U
#define PMIF_CMD_EXT_REG_LONG      3U
#define PMIF_CMD_WRITE             GPU_BIT (29)
#define PMIF_STA_FSM_MASK          0x0000000EU
#define PMIF_STA_FSM_SHIFT         1U
#define PMIF_STA_ERR               GPU_BIT (18)
#define PMIF_FSM_IDLE              0U
#define PMIF_FSM_WFVLDCLR          6U

#define MT6363_SPMI_SID            4U
#define MT6368_SPMI_SID            5U
#define PMIC_BUCK_EN               0x0240U
#define PMIC_BUCK_EN_SET           0x0241U
#define PMIC_BUCK2_VSEL            0x024EU
#define PMIC_BUCK4_VSEL            0x0250U
#define PMIC_BUCK2_EN_MASK         GPU_BIT (2)
#define PMIC_BUCK4_EN_MASK         GPU_BIT (4)
#define PMIC_VSEL_STEP_UV          6250U
#define GPU_VSTACK_VSEL            0x69U

STATIC
UINT32
PmifFsm (
  VOID
  )
{
  return (MmioRead32 (PMIF_BASE + PMIF_SWINF2_STA) & PMIF_STA_FSM_MASK) >>
         PMIF_STA_FSM_SHIFT;
}

STATIC
BOOLEAN
PmifWaitIdle (
  VOID
  )
{
  UINT32  Try;
  UINT32  Sta;

  for (Try = 0; Try < 2000; Try++) {
    Sta = MmioRead32 (PMIF_BASE + PMIF_SWINF2_STA);
    if ((Sta & PMIF_STA_ERR) != 0) {
      return FALSE;
    }

    if (PmifFsm () == PMIF_FSM_IDLE) {
      return TRUE;
    }

    if (PmifFsm () == PMIF_FSM_WFVLDCLR) {
      MmioWrite32 (PMIF_BASE + PMIF_SWINF2_VLD_CLR, 1U);
    }

    gBS->Stall (5);
  }

  return FALSE;
}

STATIC
BOOLEAN
SpmiReadByte (
  IN  UINT8  Sid,
  IN  UINT16 Address,
  OUT UINT8  *Value
  )
{
  UINT32  Command;
  UINT32  Try;
  UINT32  Sta;
  UINT8   Data;

  if (!PmifWaitIdle ()) {
    return FALSE;
  }

  Command = ((UINT32)PMIF_CMD_EXT_REG_LONG << 30) |
            ((UINT32)Sid << 24) |
            (UINT32)Address;
  MmioWrite32 (PMIF_BASE + PMIF_SWINF2_ACC, Command);

  for (Try = 0; Try < 2000; Try++) {
    Sta = MmioRead32 (PMIF_BASE + PMIF_SWINF2_STA);
    if ((Sta & PMIF_STA_ERR) != 0) {
      return FALSE;
    }

    if (PmifFsm () == PMIF_FSM_WFVLDCLR) {
      Data = (UINT8)(MmioRead32 (PMIF_BASE + PMIF_SWINF2_RDATA) & 0xFFU);
      MmioWrite32 (PMIF_BASE + PMIF_SWINF2_VLD_CLR, 1U);
      gBS->Stall (5);
      if (!PmifWaitIdle ()) {
        return FALSE;
      }

      *Value = Data;
      return TRUE;
    }

    gBS->Stall (5);
  }

  return FALSE;
}

STATIC
BOOLEAN
SpmiWriteByte (
  IN UINT8   Sid,
  IN UINT16  Address,
  IN UINT8   Value
  )
{
  UINT32  Command;
  UINT32  Try;
  UINT32  Sta;

  if (!PmifWaitIdle ()) {
    return FALSE;
  }

  MmioWrite32 (PMIF_BASE + PMIF_SWINF2_WDATA, (UINT32)Value);
  Command = ((UINT32)PMIF_CMD_EXT_REG_LONG << 30) |
            PMIF_CMD_WRITE |
            ((UINT32)Sid << 24) |
            (UINT32)Address;
  MmioWrite32 (PMIF_BASE + PMIF_SWINF2_ACC, Command);
  gBS->Stall (10);

  // Writes have no valid-word ACK; they return the channel to IDLE.
  for (Try = 0; Try < 2000; Try++) {
    Sta = MmioRead32 (PMIF_BASE + PMIF_SWINF2_STA);
    if ((Sta & PMIF_STA_ERR) != 0) {
      return FALSE;
    }

    if (PmifFsm () == PMIF_FSM_IDLE) {
      return TRUE;
    }

    gBS->Stall (5);
  }

  return FALSE;
}

STATIC
BOOLEAN
VstackPowerOn (
  VOID
  )
{
  UINT8    EnBefore;
  UINT8    VselBefore;
  UINT8    EnAfter;
  UINT8    VselAfter;
  UINT8    Mt6363En;
  UINT8    VgpuVsel;
  UINT8    VsramVsel;
  BOOLEAN  ReadEn;
  BOOLEAN  ReadVsel;
  BOOLEAN  ReadMt6363En;
  BOOLEAN  ReadVgpu;
  BOOLEAN  ReadVsram;
  BOOLEAN  VstackOk;

  EnBefore = 0xFF;
  VselBefore = 0xFF;
  ReadEn   = SpmiReadByte (MT6368_SPMI_SID, PMIC_BUCK_EN, &EnBefore);
  ReadVsel = SpmiReadByte (MT6368_SPMI_SID, PMIC_BUCK2_VSEL, &VselBefore);

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: VSTACK pre MT6368 BUCK2 en=0x%02x vsel=0x%02x (%u mV)\n",
    ReadEn ? EnBefore : 0xFF,
    ReadVsel ? VselBefore : 0xFF,
    ReadVsel ? ((UINT32)VselBefore * PMIC_VSEL_STEP_UV) / 1000U : 0U
    ));

  // Raise VSTACK to 656.25 mV (one 6.25 mV step above the 538 MHz OPP) before
  // enabling.  Never lower an already higher LK/DVFSRC setting.
  if (!ReadVsel || VselBefore < GPU_VSTACK_VSEL) {
    if (!SpmiWriteByte (MT6368_SPMI_SID, PMIC_BUCK2_VSEL, GPU_VSTACK_VSEL)) {
      GPU_LOG ((DEBUG_ERROR, "GPU: VSTACK VOSEL write failed\n"));
    }

    gBS->Stall (200);
  }

  if (!ReadEn || (EnBefore & PMIC_BUCK2_EN_MASK) == 0) {
    if (!SpmiWriteByte (
           MT6368_SPMI_SID,
           PMIC_BUCK_EN_SET,
           (UINT8)PMIC_BUCK2_EN_MASK
           ))
    {
      GPU_LOG ((DEBUG_ERROR, "GPU: VSTACK EN_SET write failed\n"));
    }
  }

  gBS->Stall (1000);

  EnAfter   = 0xFF;
  VselAfter = 0xFF;
  ReadEn    = SpmiReadByte (MT6368_SPMI_SID, PMIC_BUCK_EN, &EnAfter);
  ReadVsel  = SpmiReadByte (MT6368_SPMI_SID, PMIC_BUCK2_VSEL, &VselAfter);
  VstackOk  = ReadEn && ((EnAfter & PMIC_BUCK2_EN_MASK) != 0) &&
              ReadVsel && (VselAfter >= GPU_VSTACK_VSEL);

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: VSTACK post MT6368 BUCK2 en=0x%02x vsel=0x%02x (%u mV) %a\n",
    ReadEn ? EnAfter : 0xFF,
    ReadVsel ? VselAfter : 0xFF,
    ReadVsel ? ((UINT32)VselAfter * PMIC_VSEL_STEP_UV) / 1000U : 0U,
    VstackOk ? "ok" : "FAILED"
    ));

  // Confirm the other two GPU rails without modifying MT6363 (VGPU is
  // co-buck with VCORE/CPU, VSRAM is owned by SRAMRC/DVFSRC).
  Mt6363En = 0xFF;
  VgpuVsel = 0xFF;
  VsramVsel = 0xFF;
  ReadMt6363En = SpmiReadByte (MT6363_SPMI_SID, PMIC_BUCK_EN, &Mt6363En);
  ReadVgpu     = SpmiReadByte (MT6363_SPMI_SID, PMIC_BUCK2_VSEL, &VgpuVsel);
  ReadVsram    = SpmiReadByte (MT6363_SPMI_SID, PMIC_BUCK4_VSEL, &VsramVsel);

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: VGPU MT6363 BUCK2 en=0x%02x vsel=0x%02x (%u mV) "
    "VSRAM MT6363 BUCK4 en=0x%02x vsel=0x%02x (%u mV)\n",
    ReadMt6363En ? (Mt6363En & PMIC_BUCK2_EN_MASK) : 0xFF,
    ReadVgpu ? VgpuVsel : 0xFF,
    ReadVgpu ? ((UINT32)VgpuVsel * PMIC_VSEL_STEP_UV) / 1000U : 0U,
    ReadMt6363En ? (Mt6363En & PMIC_BUCK4_EN_MASK) : 0xFF,
    ReadVsram ? VsramVsel : 0xFF,
    ReadVsram ? ((UINT32)VsramVsel * PMIC_VSEL_STEP_UV) / 1000U : 0U
    ));

  if (!ReadMt6363En || (Mt6363En & PMIC_BUCK2_EN_MASK) == 0 ||
      !ReadVgpu || VgpuVsel < 0x68U)
  {
    GPU_LOG ((DEBUG_ERROR, "GPU: warning: VGPU/VCORE below 650 mV or disabled\n"));
  }

  if (!ReadMt6363En || (Mt6363En & PMIC_BUCK4_EN_MASK) == 0 ||
      !ReadVsram || VsramVsel < 0x78U)
  {
    GPU_LOG ((DEBUG_ERROR, "GPU: warning: VSRAM below 750 mV or disabled\n"));
  }

  return VstackOk;
}

STATIC
BOOLEAN
MfgDomainPowerOn (
  IN UINT32  Index
  )
{
  UINTN   Address;
  UINT32  Value;
  UINT32  Try;

  Address = SPM_BASE + MFG_CTL_FIRST_OFFS + (Index * MFG_CTL_STEP);
  Value   = MmioRead32 (Address);

  // Only skip the sequence if the domain is already fully on: both power
  // acknowledges, isolation/clock released, reset released, SRAM out of PD.
  if (((Value & MFG_PWR_STATUS_MASK) == MFG_PWR_STATUS_MASK) &&
      ((Value & (MFG_PWR_ISO | MFG_PWR_CLK_DIS)) == 0) &&
      ((Value & MFG_PWR_RST_B) != 0) &&
      ((Value & MFG_SRAM_PDN) == 0) &&
      ((Value & MFG_SRAM_PDN_ACK) == 0))
  {
    return TRUE;
  }

  Value |= MFG_PWR_ON;
  MmioWrite32 (Address, Value);
  Value |= MFG_PWR_ON_2ND;
  MmioWrite32 (Address, Value);

  // Up to ~500 ms, polling at 10 us like scpsys.
  for (Try = 0; Try < 50000; Try++) {
    if ((MmioRead32 (Address) & MFG_PWR_STATUS_MASK) == MFG_PWR_STATUS_MASK) {
      break;
    }

    gBS->Stall (10);
  }

  if (Try == 50000) {
    GPU_LOG ((DEBUG_ERROR, "GPU: MFG%u power-on timeout ctl=0x%08x\n",
            Index + 1, MmioRead32 (Address)));
    return FALSE;
  }

  gBS->Stall (100);

  Value = MmioRead32 (Address);
  Value &= ~MFG_PWR_CLK_DIS;
  MmioWrite32 (Address, Value);
  Value &= ~MFG_PWR_ISO;
  MmioWrite32 (Address, Value);
  Value |= MFG_PWR_RST_B;
  MmioWrite32 (Address, Value);

  Value &= ~MFG_SRAM_PDN;
  MmioWrite32 (Address, Value);

  for (Try = 0; Try < 10000; Try++) {
    if ((MmioRead32 (Address) & MFG_SRAM_PDN_ACK) == 0) {
      break;
    }

    gBS->Stall (10);
  }

  if (Try == 10000) {
    GPU_LOG ((DEBUG_ERROR, "GPU: MFG%u SRAM ack timeout ctl=0x%08x\n",
            Index + 1, MmioRead32 (Address)));
    return FALSE;
  }

  // Give the parent domain time to settle before its children are requested.
  gBS->Stall (200);
  return TRUE;
}

STATIC
VOID
Mfg1BusProtectDisable (
  VOID
  )
{
  // mtk-scpsys-mt6895.c MFG1 bp_table (BUS_PROT_IGN, clear-only), same
  // reverse order as scpsys_bus_protect_disable().
  MmioWrite32 (INFRA_CFG_AO_BASE + 0x0C78U, 0x000C0000U); // EMISYS1 MFG1
  MmioWrite32 (INFRA_CFG_AO_BASE + 0x0C68U, 0x000C0000U); // EMISYS0 MFG1
  MmioWrite32 (MFG_RPC_BASE + 0x0044U,      0x000F0000U); // MFGRPC MFG1
  MmioWrite32 (INFRA_CFG_AO_BASE + 0x0CA8U, 0x0000000FU); // MD0 MFG1
}

STATIC
VOID
AocPowerOn (
  VOID
  )
{
  UINT32  Value;
  UINT32  RawIso;
  UINT32  Try;

  // SPM_SEMA_M4 handshake around the AOC VGPU SRAM isolation release.
  for (Try = 0; Try < 1000; Try++) {
    Value = MmioRead32 (SPM_BASE + SPM_AOC_SEMA_M4);
    MmioWrite32 (SPM_BASE + SPM_AOC_SEMA_M4, Value | 1U);
    if ((MmioRead32 (SPM_BASE + SPM_AOC_SEMA_M4) & 1U) != 0) {
      break;
    }

    gBS->Stall (10);
  }

  GPU_LOG ((DEBUG_ERROR, "GPU: AOC sema tries=%u sema=0x%08x\n",
          Try, MmioRead32 (SPM_BASE + SPM_AOC_SEMA_M4)));

  // AOCISO -> AOCLHENB: release SRAM isolation (bit 9) then the latch
  // (bit 10), matching downstream __gpufreq_aoc_control().
  RawIso = MmioRead32 (SPM_BASE + SPM_SOC_BUCK_ISO_CON);
  Value  = RawIso & ~GPU_BIT (9);
  MmioWrite32 (SPM_BASE + SPM_SOC_BUCK_ISO_CON, Value);
  Value = MmioRead32 (SPM_BASE + SPM_SOC_BUCK_ISO_CON);
  Value &= ~GPU_BIT (10);
  MmioWrite32 (SPM_BASE + SPM_SOC_BUCK_ISO_CON, Value);
  gBS->Stall (10);

  GPU_LOG ((DEBUG_ERROR, "GPU: AOC iso_con=0x%08x->0x%08x\n",
          RawIso, MmioRead32 (SPM_BASE + SPM_SOC_BUCK_ISO_CON)));

  Value = MmioRead32 (SPM_BASE + SPM_AOC_SEMA_M4);
  MmioWrite32 (SPM_BASE + SPM_AOC_SEMA_M4, Value | 1U);
}

STATIC
UINT32
MfgPllCalcPcw (
  IN UINT32  FreqKhz,
  IN UINT32  PosDivCode
  )
{
  UINT64  Value;

  // Same integer arithmetic as downstream __gpufreq_calculate_pcw():
  // PCW = ((((freq / 100) * (1 << posdiv)) << 14) / 26 + 5) / 10
  Value = (UINT64)(FreqKhz / 100U) * (1ULL << PosDivCode);
  Value = (Value << 14) / 26ULL;
  Value = (Value + 5ULL) / 10ULL;
  return (UINT32)Value;
}

STATIC
VOID
MfgPllConfigure (
  IN UINTN   Base,
  IN UINT32  FreqKhz,
  IN UINT32  PosDivCode
  )
{
  UINT32  Value;
  UINT32  Pcw;

  // CON3: PWR_ON=1, ISO_EN=0.
  Value  = MmioRead32 (Base + 0x014U);
  Value |= GPU_BIT (0);
  Value &= ~GPU_BIT (1);
  MmioWrite32 (Base + 0x014U, Value);
  gBS->Stall (2);

  // CON1: POSDIV [26:24], PCW [21:0], PCW_CHG [31].
  Pcw    = MfgPllCalcPcw (FreqKhz, PosDivCode);
  Value  = GPU_BIT (31) | (PosDivCode << 24) | Pcw;
  MmioWrite32 (Base + 0x00CU, Value);
  gBS->Stall (2);

  // CON0: PLL enable=1, then wait for lock.
  Value  = MmioRead32 (Base + 0x008U);
  Value |= GPU_BIT (0);
  MmioWrite32 (Base + 0x008U, Value);
  gBS->Stall (50);
}

STATIC
BOOLEAN
GpuClockInit (
  VOID
  )
{
  UINT32  Value;
  UINT32  Try;

  // Ensure the 26 MHz reference selectors are ungated and selected while
  // the MFG PLLs are being programmed.
  MmioWrite32 (TOPCKGEN_BASE + 0x058U, (3U << 24) | GPU_BIT (31)); // CLK_CFG_4_CLR
  MmioWrite32 (TOPCKGEN_BASE + 0x004U, GPU_BIT (19));              // CLK_CFG_UPDATE
  MmioWrite32 (TOPCKGEN_BASE + 0x068U, 3U | GPU_BIT (7));          // CLK_CFG_5_CLR
  MmioWrite32 (TOPCKGEN_BASE + 0x004U, GPU_BIT (20));
  gBS->Stall (10);

  // Park MFG_SEL_0/1 on the reference clock.
  MmioWrite32 (TOPCKGEN_BASE + 0x1F8U, GPU_BIT (16) | GPU_BIT (17));
  gBS->Stall (10);

  MfgPllConfigure (MFG_PLL_BASE, GPU_CORE_FREQ_KHZ, GPU_PLL_POSDIV_4);
  MfgPllConfigure (MFG_SCPLL_BASE, GPU_STACK_FREQ_KHZ, GPU_PLL_POSDIV_4);

  // Switch MFG_SEL_0/1 to MFGPLL / MFGSCPLL.
  MmioWrite32 (TOPCKGEN_BASE + 0x1F8U, GPU_BIT (16) | GPU_BIT (17));
  MmioWrite32 (TOPCKGEN_BASE + 0x1F4U, GPU_BIT (16) | GPU_BIT (17));
  gBS->Stall (10);

  Value = MmioRead32 (TOPCKGEN_BASE + 0x1F0U);
  if ((Value & (GPU_BIT (16) | GPU_BIT (17))) !=
      (GPU_BIT (16) | GPU_BIT (17)))
  {
    GPU_LOG ((DEBUG_ERROR, "GPU: MFG mux not on PLL, CLK_CFG_30=0x%08x\n", Value));
    return FALSE;
  }

  // mfgcfg BG3D gate bit 0: 0 = clock enabled (setclr gate ops).
  MmioWrite32 (MFG_CFG_BASE + 0x008U, GPU_BIT (0));
  for (Try = 0; Try < 100; Try++) {
    if ((MmioRead32 (MFG_CFG_BASE) & GPU_BIT (0)) == 0) {
      break;
    }

    gBS->Stall (10);
  }

  if (Try == 100) {
    GPU_LOG ((DEBUG_ERROR, "GPU: MFGCFG BG3D gate timeout sta=0x%08x\n",
            MmioRead32 (MFG_CFG_BASE)));
    return FALSE;
  }

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: clocks core=%u kHz stack=%u kHz CLK_CFG_30=0x%08x "
    "CLK_CFG_4=0x%08x CLK_CFG_5=0x%08x PLL_CON1=0x%08x SCPLL_CON1=0x%08x "
    "MFGCFG=0x%08x\n",
    GPU_CORE_FREQ_KHZ,
    GPU_STACK_FREQ_KHZ,
    Value,
    MmioRead32 (TOPCKGEN_BASE + 0x050U),
    MmioRead32 (TOPCKGEN_BASE + 0x060U),
    MmioRead32 (MFG_PLL_BASE + 0x00CU),
    MmioRead32 (MFG_SCPLL_BASE + 0x00CU),
    MmioRead32 (MFG_CFG_BASE)
    ));
  return TRUE;
}

STATIC
EFI_STATUS
FindEspRoot (
  OUT EFI_FILE_PROTOCOL  **EspRoot
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       *Handles;
  UINTN                            Count;
  UINTN                            Index;
  UINTN                            Pass;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL                *Root;
  EFI_FILE_PROTOCOL                *Probe;
  CHAR16                           *Paths[2];

  *EspRoot = NULL;
  Handles  = NULL;
  Count    = 0;
  Status   = gBS->LocateHandleBuffer (
                    ByProtocol,
                    &gEfiSimpleFileSystemProtocolGuid,
                    NULL,
                    &Count,
                    &Handles
                    );
  if (EFI_ERROR (Status) || (Handles == NULL) || (Count == 0)) {
    if (!EFI_ERROR (Status)) {
      Status = EFI_NOT_FOUND;
    }

    return Status;
  }

  Paths[0] = L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi";
  Paths[1] = L"\\EFI";

  for (Pass = 0; Pass < ARRAY_SIZE (Paths); Pass++) {
    for (Index = 0; Index < Count; Index++) {
      Fs = NULL;
      Status = gBS->HandleProtocol (
                      Handles[Index],
                      &gEfiSimpleFileSystemProtocolGuid,
                      (VOID **)&Fs
                      );
      if (EFI_ERROR (Status) || (Fs == NULL)) {
        continue;
      }

      Root = NULL;
      Status = Fs->OpenVolume (Fs, &Root);
      if (EFI_ERROR (Status) || (Root == NULL)) {
        continue;
      }

      Probe = NULL;
      Status = Root->Open (
                       Root,
                       &Probe,
                       Paths[Pass],
                       EFI_FILE_MODE_READ,
                       0
                       );
      if (!EFI_ERROR (Status) && (Probe != NULL)) {
        Probe->Close (Probe);
        *EspRoot = Root;
        gBS->FreePool (Handles);
        return EFI_SUCCESS;
      }

      if (Probe != NULL) {
        Probe->Close (Probe);
      }

      Root->Close (Root);
    }
  }

  gBS->FreePool (Handles);
  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
WriteGpuLogToEsp (
  VOID
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *Root;
  EFI_FILE_PROTOCOL  *File;
  UINTN              Size;

  Root = NULL;
  Status = FindEspRoot (&Root);
  if (EFI_ERROR (Status) || (Root == NULL)) {
    if (!EFI_ERROR (Status)) {
      Status = EFI_NOT_FOUND;
    }

    DEBUG ((DEBUG_ERROR, "GPU: ESP not found for gpu_probe.txt: %r\n", Status));
    return Status;
  }

  // Delete any stale log first so an old longer file cannot leave a tail.
  File = NULL;
  Status = Root->Open (
                   Root,
                   &File,
                   GPU_LOG_FILE,
                   EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE,
                   0
                   );
  if (!EFI_ERROR (Status) && (File != NULL)) {
    Status = File->Delete (File);
    if (Status != EFI_SUCCESS) {
      DEBUG ((DEBUG_ERROR, "GPU: delete gpu_probe.txt failed: %r\n", Status));
      Root->Close (Root);
      return Status;
    }
  } else if (Status != EFI_NOT_FOUND) {
    DEBUG ((DEBUG_ERROR, "GPU: open old gpu_probe.txt failed: %r\n", Status));
    Root->Close (Root);
    return Status;
  }

  File = NULL;
  Status = Root->Open (
                   Root,
                   &File,
                   GPU_LOG_FILE,
                   EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE,
                   0
                   );
  if (EFI_ERROR (Status) || (File == NULL)) {
    if (!EFI_ERROR (Status)) {
      Status = EFI_DEVICE_ERROR;
    }

    DEBUG ((DEBUG_ERROR, "GPU: create gpu_probe.txt failed: %r\n", Status));
    Root->Close (Root);
    return Status;
  }

  Size   = mGpuLogLen;
  Status = File->Write (File, &Size, mGpuLog);
  if (EFI_ERROR (Status) || (Size != mGpuLogLen)) {
    if (!EFI_ERROR (Status)) {
      Status = EFI_DEVICE_ERROR;
    }

    DEBUG ((
      DEBUG_ERROR,
      "GPU: write gpu_probe.txt failed: %r (%u/%u)\n",
      Status,
      Size,
      mGpuLogLen
      ));
    File->Close (File);
    Root->Close (Root);
    return Status;
  }

  Status = File->Flush (File);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GPU: flush gpu_probe.txt failed: %r\n", Status));
    File->Close (File);
    Root->Close (Root);
    return Status;
  }

  Status = File->Close (File);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GPU: close gpu_probe.txt failed: %r\n", Status));
    Root->Close (Root);
    return Status;
  }

  Root->Close (Root);
  mLogWritten = TRUE;
  return EFI_SUCCESS;
}

STATIC
VOID
EFIAPI
GpuReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  (VOID)Event;
  (VOID)Context;

  if (mLogWritten) {
    return;
  }

  WriteGpuLogToEsp ();
}

STATIC
VOID
GpuProbe (
  VOID
  )
{
  UINT32   Value;
  UINT32   GpuId;
  UINT32   ShaderPresentLo;
  UINT32   ShaderPresentHi;
  UINT32   ShaderReadyLo;
  UINT32   ShaderReadyHi;
  UINT32   Index;
  UINT32   Try;
  BOOLEAN  PowerOk;

  GPU_LOG ((DEBUG_ERROR, "GPU: Phase 0A probe start (no MCU) EL=%u\n",
            ReadCurrentEl ()));
  AocPowerOn ();

  if (!VstackPowerOn ()) {
    GPU_LOG ((DEBUG_ERROR,
            "GPU: VSTACK rail not ready, continuing for diagnostics\n"));
  }

  PowerOk = TRUE;
  for (Index = 0; Index < MFG_DOMAIN_COUNT; Index++) {
    if (!MfgDomainPowerOn (Index)) {
      PowerOk = FALSE;
      break;
    }

    if (Index == 0) {
      Mfg1BusProtectDisable ();
    }
  }

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: MFG1..12 power %a SPM1C001F3C=0x%08x SPM1C001F40=0x%08x "
    "SPM1C001F34=0x%08x SPM1C001F38=0x%08x\n",
    PowerOk ? "ok" : "FAILED",
    MmioRead32 (SPM_BASE + SPM_PWR_STATUS),
    MmioRead32 (SPM_BASE + SPM_PWR_STATUS_2ND),
    MmioRead32 (SPM_BASE + SPM_PWR_STATUS_SCP),
    MmioRead32 (SPM_BASE + SPM_PWR_STATUS_SCP_2ND)
    ));
  if (!PowerOk) {
    return;
  }

  if (!GpuClockInit ()) {
    return;
  }

  // Wait up to 100 ms for the shader-core ready bitmap.
  for (Try = 0; Try < 100; Try++) {
    ShaderReadyLo = MmioRead32 (GPU_BASE + GPU_REG_SHADER_READY);
    ShaderReadyHi = MmioRead32 (GPU_BASE + GPU_REG_SHADER_READY + 4U);
    if ((((UINT64)ShaderReadyHi << 32) | ShaderReadyLo) == GPU_EXPECTED_SHADER) {
      break;
    }

    gBS->Stall (1000);
  }

  GpuId           = MmioRead32 (GPU_BASE + GPU_REG_ID);
  ShaderPresentLo = MmioRead32 (GPU_BASE + GPU_REG_SHADER_PRESENT);
  ShaderPresentHi = MmioRead32 (GPU_BASE + GPU_REG_SHADER_PRESENT + 4U);
  ShaderReadyLo   = MmioRead32 (GPU_BASE + GPU_REG_SHADER_READY);
  ShaderReadyHi   = MmioRead32 (GPU_BASE + GPU_REG_SHADER_READY + 4U);
  Value           = MmioRead32 (SPM_BASE + SPM_PWR_STATUS);

  GPU_LOG ((
    DEBUG_ERROR,
    "GPU: GPU_ID=0x%08x (arch=%u.%u rev=%u prod=%u) "
    "SHADER_PRESENT=0x%08x%08x SHADER_READY=0x%08x%08x "
    "SPM1C001F3C=0x%08x SPM1C001F40=0x%08x\n",
    GpuId,
    (GpuId >> 28) & 0xFU,
    (GpuId >> 24) & 0xFU,
    (GpuId >> 20) & 0xFU,
    (GpuId >> 16) & 0xFU,
    ShaderPresentHi,
    ShaderPresentLo,
    ShaderReadyHi,
    ShaderReadyLo,
    Value,
    MmioRead32 (SPM_BASE + SPM_PWR_STATUS_2ND)
    ));

  if ((((UINT64)ShaderPresentHi << 32) | ShaderPresentLo) != GPU_EXPECTED_SHADER ||
      (((UINT64)ShaderReadyHi << 32) | ShaderReadyLo) != GPU_EXPECTED_SHADER)
  {
    GPU_LOG ((DEBUG_ERROR,
            "GPU: expected SHADER_PRESENT/READY=0x0000000000130013\n"));
  }

  if ((Value & SPM_MFG1_12_MASK) != SPM_MFG1_12_MASK) {
    GPU_LOG ((DEBUG_ERROR, "GPU: MFG1..12 not all powered (SPM=0x%08x)\n", Value));
  }
}

EFI_STATUS
EFIAPI
Mt6895GpuEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT   ReadyToBootEvent;
  EFI_STATUS  Status;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  GpuProbe ();

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  GpuReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &ReadyToBootEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GPU: CreateEventEx ReadyToBoot failed: %r\n", Status));
  }

  return EFI_SUCCESS;
}
