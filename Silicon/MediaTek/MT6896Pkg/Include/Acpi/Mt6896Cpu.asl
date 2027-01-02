    // Shared MT6896 (Dimensity 8200) CPU description: ARM64 WFI Low-Power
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

#ifdef MT6896_CPPC_ENABLE
    // ACPI 6.3 CPPC v3 (_CPC, Table 8-35, 23 entries) + _PSD for the 3 MT6896
    // hardware DVFS domains, backed by 4 KiB reserved SystemMemory mailbox at
    // 0x4817F000 (end of UEFI Log) and bridged by mtkcpufreq.sys.
    //   dom0 (CPU 0..3 A55):  0x4817F000
    //   dom1 (CPU 4..6 A78):  0x4817F040
    //   dom2 (CPU 7    A78P): 0x4817F080
    // Units: 1 perf unit = 10 MHz.
#define MT6896_CPC_PKG(NameSym, HiPerf, NomPerf, LowNonLin, LowPerf, LowFreq, NomFreq, DesAddr, LimAddr, RefAddr, DelAddr) \
    Name (NameSym, Package ()                                               \
    {                                                                       \
      23,                                                                   \
      3,                                                                    \
      HiPerf,                                                               \
      NomPerf,                                                              \
      LowNonLin,                                                            \
      LowPerf,                                                              \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      ResourceTemplate () { Register (SystemMemory, 32, 0, DesAddr, 3) },   \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      0,                                                                    \
      ResourceTemplate () { Register (SystemMemory, 64, 0, RefAddr, 4) },   \
      ResourceTemplate () { Register (SystemMemory, 64, 0, DelAddr, 4) },   \
      ResourceTemplate () { Register (SystemMemory, 32, 0, LimAddr, 3) },   \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      0,                                                                    \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      ResourceTemplate () { Register (SystemMemory, 0, 0, 0, 0) },          \
      NomPerf,                                                              \
      LowFreq,                                                              \
      NomFreq                                                               \
    })

    MT6896_CPC_PKG (CPC0, 200, 200,  80, 45, 450, 2000, 0x4817F000, 0x4817F004, 0x4817F008, 0x4817F010)
    MT6896_CPC_PKG (CPC1, 300, 300,  90, 20, 200, 3000, 0x4817F040, 0x4817F044, 0x4817F048, 0x4817F050)
    MT6896_CPC_PKG (CPC2, 310, 310, 100, 50, 500, 3100, 0x4817F080, 0x4817F084, 0x4817F088, 0x4817F090)

    Name (PSD0, Package () { Package () { 5, 0, 0, 0xFD, 4 } })
    Name (PSD1, Package () { Package () { 5, 0, 1, 0xFD, 3 } })
    Name (PSD2, Package () { Package () { 5, 0, 2, 0xFD, 1 } })

    Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, 0x0) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC0) } Method (_PSD) { Return (PSD0) } }
    Device (CPU1) { Name (_HID, "ACPI0007") Name (_UID, 0x1) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC0) } Method (_PSD) { Return (PSD0) } }
    Device (CPU2) { Name (_HID, "ACPI0007") Name (_UID, 0x2) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC0) } Method (_PSD) { Return (PSD0) } }
    Device (CPU3) { Name (_HID, "ACPI0007") Name (_UID, 0x3) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC0) } Method (_PSD) { Return (PSD0) } }
    Device (CPU4) { Name (_HID, "ACPI0007") Name (_UID, 0x4) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC1) } Method (_PSD) { Return (PSD1) } }
    Device (CPU5) { Name (_HID, "ACPI0007") Name (_UID, 0x5) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC1) } Method (_PSD) { Return (PSD1) } }
    Device (CPU6) { Name (_HID, "ACPI0007") Name (_UID, 0x6) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC1) } Method (_PSD) { Return (PSD1) } }
    Device (CPU7) { Name (_HID, "ACPI0007") Name (_UID, 0x7) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } Method (_CPC) { Return (CPC2) } Method (_PSD) { Return (PSD2) } }
#else
    Device (CPU0) { Name (_HID, "ACPI0007") Name (_UID, 0x0) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU1) { Name (_HID, "ACPI0007") Name (_UID, 0x1) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU2) { Name (_HID, "ACPI0007") Name (_UID, 0x2) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU3) { Name (_HID, "ACPI0007") Name (_UID, 0x3) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU4) { Name (_HID, "ACPI0007") Name (_UID, 0x4) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU5) { Name (_HID, "ACPI0007") Name (_UID, 0x5) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU6) { Name (_HID, "ACPI0007") Name (_UID, 0x6) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
    Device (CPU7) { Name (_HID, "ACPI0007") Name (_UID, 0x7) Method (_STA) { Return (0xf) } Method (_LPI) { Return (LPI1) } }
#endif
