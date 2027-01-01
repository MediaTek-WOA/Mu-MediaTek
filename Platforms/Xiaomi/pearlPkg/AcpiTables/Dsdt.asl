/** @file
  Differentiated System Description Table (DSDT) for pearl (MT6895).

  Describes the 8 processor devices (ACPI0007) matching the MADT GICC entries
  plus MT6895 platform devices: Mali-G610 GPU, USB XHCI, UFS 3.1, Novatek
  NT36672E SPI touch, LM36273 I2C LCD backlight, BQ28Z610/MT6375 battery,
  MT6363/KPD buttons and LVTS thermal zones.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "PEARLM", "PEARL ", 1)
{
  Scope (\_SB_)
  {
    // Shared ARM64 WFI Low-Power Idle (_LPI) package referenced by CPU0..CPU7.
    Name (LPI1, Package ()
    {
      0, // Revision
      0, // LevelId
      1, // Count
      Package ()
      {
        100,    // MinResidency (us)
        100,    // WorstCaseWakeupLatency (us)
        1,      // Flags: enabled
        0,      // ArchContextLostFlags
        0,      // ResidencyCounterFrequency
        0,      // EnabledParentState
        ResourceTemplate ()
        {
          Register (FFixedHW, 0x20, 0x00, 0x0000000000000000, 0x03) // ARM WFI
        },
        ResourceTemplate ()
        {
          Register (SystemMemory, 0x00, 0x00, 0x0000000000000000, 0x00)
        },
        "WFI"
      }
    })

    Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, 0x0) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU1) { Name (_HID, "ACPI0007") Name (_UID, 0x1) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU2) { Name (_HID, "ACPI0007") Name (_UID, 0x2) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU3) { Name (_HID, "ACPI0007") Name (_UID, 0x3) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU4) { Name (_HID, "ACPI0007") Name (_UID, 0x4) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU5) { Name (_HID, "ACPI0007") Name (_UID, 0x5) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU6) { Name (_HID, "ACPI0007") Name (_UID, 0x6) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU7) { Name (_HID, "ACPI0007") Name (_UID, 0x7) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }

    // Arm Mali-G610 MC6 (MT6895 MFG).  Mt6895GpuDxe powers MFG1..12 and
    // sets a fixed 610 MHz core clock in Phase 0A; the CSF MCU is not started.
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
    // Pearl stock DT confirms ufshci@112b0000; mtkufs.sys matches MTKU0001.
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

    // Pearl Novatek NT36672E (NT36672C family) SPI touchscreen on SPI2
    // (spi2@11012000, reg size 0x100), SPI2_A pins GPIO109..112, IRQ GPIO135,
    // and PERICFG_AO SPI2 clock gate (0x11036000+0x3c bit 19).  Stock DT
    // compatible is "novatek,NVT-ts-spi" with 10x super-resolution (fw01
    // Tianma / fw02 CSOT).  HID is pearl-specific; do not copy yuechu's
    // Synaptics SYNA3907 node.  No PMIC VTP 3.0V sequence is required here.
    Device (TCH0)
    {
      Name (_HID, "NVT36672")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11012000, 0x00001000)  // SPI2
        Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)  // PIO (GPIO109..112,135)
        Memory32Fixed (ReadWrite, 0x11036000, 0x00001000)  // PERICFG_AO
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 237 }
      })
    }

    // Pearl LCD backlight: LM36273 on I2C6 (i2c6@11281000), 7-bit address
    // 0x11, SCL6/SDA6 = GPIO31/32 function 1.  LK inherits brightness through
    // registers 0x04/0x05 (cfg1=0x30, enable&0x17=0x17); no UEFI writes.
    // Use the 8-character ACPI string ID ACPI\LM362730 (7-character
    // "LM36273" would be parsed as a malformed EISA ID by iasl).
    Device (BL0)
    {
      Name (_HID, "LM362730")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11281000, 0x00001000)  // I2C6
        Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)  // PIO (GPIO31/32)
      })
    }

    // Pearl battery: TI BQ28Z610 fuel gauge on I2C7 (i2c7@11d04000, 0x55)
    // + MediaTek MT6375 charger/TCPC on I2C5 (i2c5@11280000, 0x34/0x4e).
    // Confirmed from pearl stock DTBO and Pearl-XNU bq28z610/mt6375 sources;
    // MTKB6375 is retained for the existing mtkbat.sys, not copied from yuechu.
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

    // Hardware buttons: KPD matrix (kp@1c00e000, KP_MEM1 bit 0 active-low)
    // is Volume Down on pearl; MT6363 on SPMI SID4 (pmif@1c804000) TOPSTATUS
    // bit 1 is Power and bit 3 is Volume Up (both active-low).  This matches
    // pearl UEFI KeypadDeviceLib and rubens polarity, not yuechu's swapped map.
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

    // MT6895 LVTS (Low Voltage Thermal Sensor) MMIO regions pre-initialized
    // by LK.  Both pearl and yuechu use AP@0x10315000 and MCU@0x10316000 with
    // the same 26-zone SoC layout (pearl DTS thermal_zones list matches).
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
