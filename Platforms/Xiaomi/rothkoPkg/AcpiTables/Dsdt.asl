/** @file
  Processor devices and UFS handoff for Xiaomi rothko (MT6989).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Dsdt.aml", "DSDT", 2, "ROTHKO", "ROTHKOMT", 1)
{
  Scope (\_SB)
  {
    // Leave architectural idle to the OS. No validated platform idle states
    // or coordinated cluster suspend contract are available for WinPE.
    // _UID matches the MADT GICC and the corresponding PPTT leaf.
    Device (CPU0)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 0)
      Name (_STA, 0x0F)
    }

    Device (CPU1)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 1)
      Name (_STA, 0x0F)
    }

    Device (CPU2)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 2)
      Name (_STA, 0x0F)
    }

    Device (CPU3)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 3)
      Name (_STA, 0x0F)
    }

    Device (CPU4)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 4)
      Name (_STA, 0x0F)
    }

    Device (CPU5)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 5)
      Name (_STA, 0x0F)
    }

    Device (CPU6)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 6)
      Name (_STA, 0x0F)
    }

    Device (CPU7)
    {
      Name (_HID, "ACPI0007")
      Name (_UID, 7)
      Name (_STA, 0x0F)
    }

    // SPI6 is dedicated to the touch panel. The HID minidriver polls FIFO
    // status rather than claiming the GPIO EINT as a GIC interrupt.
    Device (GTTP)
    {
      Name (_HID, "ROTH0001")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_DDN, "Rothko Goodix GT9916 Touchscreen")
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x11016000, 0x100)
        Memory32Fixed (ReadOnly, 0x10005000, 0x1000)
      })
    }

    // /soc/ufshci@112b0000. The MTKU0001 StorPort miniport inherits the
    // active UEFI link and uses a single legacy UTRL, not the eight MCQ IRQs.
    Device (UFSC)
    {
      Name (_HID, "MTKU0001")
      Name (_UID, Zero)
      Name (_CCA, Zero)
      Name (_DDN, "MediaTek MT6989 UFS Host Controller")
      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x112B0000, 0x00002A00)
        // Primary interrupt: SPI 0x119 + 32 = GSIV 313.
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 313 }
      })
    }
  }
}
