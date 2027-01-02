/** @file
  Differentiated System Description Table (DSDT) for yuechu (MT6895).

  Minimal bring-up DSDT: the 8 processor devices (ACPI0007) with _UIDs
  matching the MADT GICC entries. Platform devices (UFS, USB, keys, RTC)
  will be added incrementally.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "YUECHU", "YUECHUMT", 1)
{
  Scope (\_SB_)
  {
    // Platform-Wide OSPM Capabilities (_OSC) so Windows FxPPM enables
    // ACPI 6.3 CPPC v3 (_CPC, bits 5 & 6) and _LPI (bit 9).
    Method (_OSC, 4, NotSerialized)
    {
      CreateDWordField (Arg3, 0, STS0)
      CreateDWordField (Arg3, 4, CAP0)
      If (LEqual (Arg0, ToUUID ("0811B06E-4A27-44F9-8D60-3CBBC22E7B48")))
      {
        If (LEqual (Arg1, One))
        {
          And (CAP0, 0x0000027F, CAP0)
        }
        Else
        {
          Or (STS0, 0x08, STS0)
        }
      }
      Else
      {
        Or (STS0, 0x04, STS0)
      }
      Return (Arg3)
    }

    // Enable ACPI CPPC v3 (_CPC + _PSD) via reserved 4 KiB SystemMemory mailbox
    // at 0x4817F000 (end of UEFI Log reserved region), bridged by mtkcpufreq.sys.
#define MT6896_CPPC_ENABLE  1
    // Shared MT6896/MT6895 CPU devices + _LPI package.
#include <Acpi/Mt6896Cpu.asl>

    // Arm Mali-G610 MC6 (MT6895 MFG). Mt6895GpuDxe powers MFG1..12 and sets
    // a fixed 610 MHz core clock in Phase 0A; the CSF MCU is not started yet.
    // Interrupts: GPU=SPI512 (GSIV544), MMU=SPI513 (545), JOB=SPI514 (546).
    Device (GPU0)
    {
      Name (_HID, "ARMG0610")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x13000000, 0x00480000)  // MT6895 MFG / Mali-G610
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 544, 545, 546 }
      })
    }

    // MT6895 SSUSB XHCI host controller (xhci0@11200000, GIC_SPI 129 -> GSIV 161).
    // MtkUsbDxe enables IPPC, U2 PHY host mode, and MT6375 VBUS before EBS.
    Device (USB0)
    {
      Name (_HID, "PNP0D10")
      Name (_CID, "PNP0D10")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11200000, 0x00001000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 161 }
      })
    }

    // MT6895 JEDEC UFSHCI 3.1 host controller (ufshci@112b0000, GIC_SPI 137 -> GSIV 169).
    Device (UFS0)
    {
      Name (_HID, "MTKU0001")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x112B0000, 0x00003000)
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 169 }
      })
    }

    // Xiaomi Civi 3 Synaptics S3907 TCM-SPI touchscreen on SPI2 (0x11012000),
    // IRQ GPIO135, Reset GPIO3, PERICFG_AO SPI2 clock gate (0x11036000+0x3c bit 19).
    Device (TCH0)
    {
      Name (_HID, "SYNA3907")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11012000, 0x00001000)  // SPI2
        Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)  // PIO (GPIO135/GPIO3)
        Memory32Fixed (ReadWrite, 0x11036000, 0x00001000)  // PERICFG_AO
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 237 }
      })
    }

    // TI BQ28Z610 fuel gauge on I2C7 (0x11D04000) + MT6375 PMIC on I2C5 (0x11280000).
    Device (BAT0)
    {
      Name (_HID, "MTKB6375")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11D04000, 0x00001000)  // I2C7 (BQ28Z610 @ 0x55)
        Memory32Fixed (ReadWrite, 0x11280000, 0x00001000)  // I2C5 (MT6375 @ 0x34)
      })
    }

    // Hardware buttons: Power + Volume Down (MT6363 via PMIF 0x1C804000) + Volume Up (KPD 0x1C00E000).
    Device (BTN0)
    {
      Name (_HID, "MTKK0001")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x1C804000, 0x00001000)  // PMIF SPMI
        Memory32Fixed (ReadWrite, 0x1C00E000, 0x00001000)  // KPD matrix
      })
    }

    // MT6895 LVTS (Low Voltage Thermal Sensor) MMIO regions pre-initialized by LK.
    // Formula (soc_temp_lvts.c lvts_raw_to_temp_v2, nominal golden_temp=60, a=199410):
    //   temp_mC = ((199410 << 14) / raw) + 30000 - 199410 = (3267133440 / raw) - 169410
    //   temp_dK = (temp_mC / 100) + 2732 = (32671334 / raw) + 1038
    // Note: smaller raw count means hotter temperature.
    OperationRegion (LVMU, SystemMemory, 0x10316000, 0x0300)
    Field (LVMU, DWordAcc, NoLock, Preserve)
    {
      Offset (0x090),
      ML00, 32,   // MCU_CTRL0 TS1_0: cpu_little1
      ML01, 32,   // MCU_CTRL0 TS1_1: cpu_little2
      ML02, 32,   // MCU_CTRL0 TS1_2: cpu_little3
      ML03, 32,   // MCU_CTRL0 TS1_3: cpu_little4
      Offset (0x190),
      MB00, 32,   // MCU_CTRL1 TS2_0: cpu_big1
      MB01, 32,   // MCU_CTRL1 TS2_1: cpu_big2
      MB02, 32,   // MCU_CTRL1 TS2_2: cpu_big3
      MB03, 32,   // MCU_CTRL1 TS2_3: cpu_big4
      Offset (0x290),
      MP00, 32,   // MCU_CTRL2 TS3_0: cpu_big5
      MP01, 32,   // MCU_CTRL2 TS3_1: cpu_bigbig1 (A78 Prime)
      MP02, 32,   // MCU_CTRL2 TS3_2: cpu_big6
      MP03, 32    // MCU_CTRL2 TS3_3: cpu_bigbig2 (A78 Prime)
    }

    OperationRegion (LVAP, SystemMemory, 0x10315000, 0x0300)
    Field (LVAP, DWordAcc, NoLock, Preserve)
    {
      Offset (0x090),
      AG00, 32,   // AP_CTRL0 TS5_0: gpu1
      AG01, 32,   // AP_CTRL0 TS5_1: gpu2
      Offset (0x298),
      AS00, 32    // AP_CTRL2 TS7_2: soc_top
    }

    // Convert 16-bit LVTS MSR raw count to ACPI decikelvins (0.1 K).
    Method (LVR2, 1, Serialized)
    {
      Local0 = (Arg0 & 0xFFFF)
      If ((Local0 < 4000) || (Local0 > 30000))
      {
        Return (3032)  // Safe 30.0 C fallback if sensor not ready
      }
      Divide (32671334, Local0, Local1, Local2)
      Return (Local2 + 1038)
    }

    // Return the hottest (smallest valid raw count) of two LVTS MSR readings.
    Method (LVHN, 2, Serialized)
    {
      Local0 = (Arg0 & 0xFFFF)
      Local1 = (Arg1 & 0xFFFF)
      If ((Local0 < 4000) || (Local0 > 30000)) { Return (Local1) }
      If ((Local1 < 4000) || (Local1 > 30000)) { Return (Local0) }
      If (Local0 < Local1) { Return (Local0) }
      Return (Local1)
    }

    // Thermal Zone 0: CPU Big + Prime cluster hottest sensor
    ThermalZone (TZ00)
    {
      Name (_CRT, 3882)  // 115.0 C critical trip
      Name (_TZP, 50)    // Poll every 5.0 s
      Method (_TMP, 0, Serialized)
      {
        Local0 = LVHN (MP01, MP03)
        Local0 = LVHN (Local0, MP00)
        Local0 = LVHN (Local0, MP02)
        Local0 = LVHN (Local0, MB00)
        Local0 = LVHN (Local0, MB01)
        Local0 = LVHN (Local0, MB02)
        Local0 = LVHN (Local0, MB03)
        Return (LVR2 (Local0))
      }
    }

    // Thermal Zone 1: CPU Little cluster hottest sensor
    ThermalZone (TZ01)
    {
      Name (_CRT, 3882)  // 115.0 C critical trip
      Name (_TZP, 50)    // Poll every 5.0 s
      Method (_TMP, 0, Serialized)
      {
        Local0 = LVHN (ML00, ML01)
        Local0 = LVHN (Local0, ML02)
        Local0 = LVHN (Local0, ML03)
        Return (LVR2 (Local0))
      }
    }

    // Thermal Zone 2: GPU (Mali-G610) hottest sensor
    ThermalZone (TZ02)
    {
      Name (_CRT, 3882)  // 115.0 C critical trip
      Name (_TZP, 50)    // Poll every 5.0 s
      Method (_TMP, 0, Serialized)
      {
        Return (LVR2 (LVHN (AG00, AG01)))
      }
    }

    // Thermal Zone 3: SoC Top sensor
    ThermalZone (TZ03)
    {
      Name (_CRT, 3882)  // 115.0 C critical trip
      Name (_TZP, 50)    // Poll every 5.0 s
      Method (_TMP, 0, Serialized)
      {
        Return (LVR2 (AS00))
      }
    }
  }
}
