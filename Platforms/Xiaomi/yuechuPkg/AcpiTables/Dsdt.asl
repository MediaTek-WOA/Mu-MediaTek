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

    Device (CPU0)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x0)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU1)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x1)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU2)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x2)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU3)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x3)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU4)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x4)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU5)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x5)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU6)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x6)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    Device (CPU7)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0x7)
      Method (_STA) { Return (0xf) }
      Method (_LPI) { Return (LPI1) }
    }

    // Arm Mali-G610 MC6 placeholder (no WDDM 3D driver yet; display stays on UEFI GOP).
    Device (GPU0)
    {
      Name (_HID, "ARMG0610")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x13000000, 0x00100000)  // MT6895 MFG / Mali-G610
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
  }
}
