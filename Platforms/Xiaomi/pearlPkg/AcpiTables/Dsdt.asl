/** @file
  Differentiated System Description Table (DSDT) for pearl (MT6895).

  Describes the 8 processor devices (ACPI0007) matching the MADT GICC entries
  plus core MT6895 platform devices (USB XHCI, UFS 3.1, Battery, Buttons).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "PEARLM", "PEARL ", 1)
{
  Scope (\_SB_)
  {
    Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, 0x0) Method (_STA) { Return (0xf) } }
    Device (CPU1) { Name (_HID, "ACPI0007") Name (_UID, 0x1) Method (_STA) { Return (0xf) } }
    Device (CPU2) { Name (_HID, "ACPI0007") Name (_UID, 0x2) Method (_STA) { Return (0xf) } }
    Device (CPU3) { Name (_HID, "ACPI0007") Name (_UID, 0x3) Method (_STA) { Return (0xf) } }
    Device (CPU4) { Name (_HID, "ACPI0007") Name (_UID, 0x4) Method (_STA) { Return (0xf) } }
    Device (CPU5) { Name (_HID, "ACPI0007") Name (_UID, 0x5) Method (_STA) { Return (0xf) } }
    Device (CPU6) { Name (_HID, "ACPI0007") Name (_UID, 0x6) Method (_STA) { Return (0xf) } }
    Device (CPU7) { Name (_HID, "ACPI0007") Name (_UID, 0x7) Method (_STA) { Return (0xf) } }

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

    // TI BQ28Z610 fuel gauge on I2C7 (0x11D04000) + MT6375 PMIC on I2C5 (0x11280000).
    Device (BAT0)
    {
      Name (_HID, "MTKB6375")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11D04000, 0x00001000)
        Memory32Fixed (ReadWrite, 0x11280000, 0x00001000)
      })
    }

    // Hardware buttons: Power + Volume (PMIF 0x1C804000 + KPD 0x1C00E000).
    Device (BTN0)
    {
      Name (_HID, "MTKK0001")
      Name (_UID, 0x0)
      Name (_CCA, 0x0)
      Method (_STA) { Return (0xf) }
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x1C804000, 0x00001000)
        Memory32Fixed (ReadWrite, 0x1C00E000, 0x00001000)
      })
    }
  }
}
