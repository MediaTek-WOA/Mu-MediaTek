/** @file
  Differentiated System Description Table (DSDT) for qqcandy (MT6895Z).

  Describes the 8 processor devices (ACPI0007) matching the MADT GICC entries
  plus MT6895Z platform devices observed on the live device: Mali-G610 GPU,
  USB XHCI, UFS 3.1, Novatek NT36672C / ILI7807S SPI touch, MT6375 charger /
  gauge on I2C5, MT6363/PIO buttons and LVTS thermal zones.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "QQCAND", "QQCANDMT", 1)
{
  Scope (\_SB_)
  {
    // Shared MT6895 CPU devices + _LPI package.  _UIDs match MADT GICC 0..7.
#include <Acpi/Mt6895Cpu.asl>

    // Arm Mali-G610 MC6 (MT6895 MFG).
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
    // The live qqcandy device uses a Samsung KLUEG4RHGB-B0E1 UFS LU.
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

    // OnePlus Ace Racing Edition touchscreen: Novatek NF_NT36672C (Tianma) /
    // ILI7807S (CSOT) on SPI2 (spi2@11012000, reg size 0x100), IRQ GPIO135,
    // panel coords 1080x2412.  Same SPI2 controller and PERICFG_AO clock gate
    // as pearl; LK leaves the touch rails powered, so no PMIC VTP sequence.
    Device (TCH0)
    {
      Name (_HID, "NVT36672")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11012000, 0x00001000)  // SPI2
        Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)  // PIO (GPIO135)
        Memory32Fixed (ReadWrite, 0x11036000, 0x00001000)  // PERICFG_AO
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 237 }
      })
    }

    // Backlight: qqcandy drives the panel backlight through disp_pwm0
    // (0x1100e000) and exposes it as /sys/class/leds/lcd-backlight; there is
    // no LM36273 I2C backlight controller on this board.

    // Battery / charger: MediaTek MT6375 on I2C5 (i2c5@11280000, 0x34/0x4e)
    // with the built-in MTK gauge (mtk-gauge).  No BQ28Z610 on I2C7.
    Device (BAT0)
    {
      Name (_HID, "MTKB6375")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11280000, 0x00001000)  // I2C5 (MT6375 @ 0x34)
      })
    }

    // Hardware buttons: Volume Down is a dedicated GPIO EINT on PIO GPIO127
    // (pio@10005000, func0 input, active-low; it is NOT on the KPD matrix,
    // per MT6895-Mainline 6.18-mt6895-oplus-qqcandy qqcandy DTS).  MT6363 on
    // SPMI SID4 (pmif@1c804000) TOPSTATUS bit 1 is Power and bit 3 (home) is
    // Volume Up (both active-low).
    Device (BTN0)
    {
      Name (_HID, "MTKK0001")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x1C804000, 0x00001000)  // PMIF SPMI
        Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)  // PIO (GPIO127)
      })
    }

    // MT6895 LVTS (Low Voltage Thermal Sensor) MMIO regions pre-initialized
    // by LK: AP@0x10315000 and MCU@0x10316000, same 26-zone SoC layout.
    //   temp_mC = ((199410 << 14) / raw) + 30000 - 199410
    //   temp_dK = (32671334 / raw) + 1038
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
