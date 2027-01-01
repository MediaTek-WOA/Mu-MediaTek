    // Shared MT6895 (Dimensity 8100) CPU description: ARM64 WFI Low-Power
    // Idle (_LPI) package plus the 8 ACPI0007 processor devices whose _UIDs
    // match the MADT GICC entries.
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
