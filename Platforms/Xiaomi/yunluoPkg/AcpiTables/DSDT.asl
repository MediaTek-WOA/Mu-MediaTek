/*
 * Intel ACPI Component Architecture
 * AML/ASL+ Disassembler version 20230628 (64-bit version)
 * Copyright (c) 2000 - 2023 Intel Corporation
 *
 * Disassembling to symbolic ASL+ operators
 *
 *
 * Original Table Header:
 *     Signature        "DSDT"
 *     Length           0x00000161 (353)
 *     Revision         0x02
 *     Checksum         0x85
 *     OEM ID           "MTK   "
 *     OEM Table ID     "MT6789 "
 *     OEM Revision     0x00000003 (3)
 *     Compiler ID      "INTL"
 *     Compiler Version 0x20240827 (539232295)
 */
DefinitionBlock ("", "DSDT", 2, "MTK   ", "MT6789 ", 0x00000005)
{
    Scope (_SB)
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
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU1)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, One)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU2)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x02)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU3)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x03)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU4)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x04)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU5)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x05)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU6)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x06)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        Device (CPU7)
        {
            Name (_HID, "ACPI0007" /* Processor Device */)  // _HID: Hardware ID
            Name (_UID, 0x07)  // _UID: Unique ID
            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                Return (0x0F)
            }
            Method (_LPI, 0, NotSerialized)
            {
                Return (LPI1)
            }
        }

        // Hardware buttons: PMIC Wrapper (0x10026000, MT6366 keys) for Power / Volume Up,
        // AP KPD (0x10010000, KP_MEM1 bit 0 active-low) for Volume Down.
        // Board-specific HID avoids matching MT6895's MTKK0001 driver.
        Device (YBTN)
        {
            Name (_HID, "YUNB0001")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_DDN, "yunluo hardware buttons")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x10026000, 0x00001000)  // PMIC Wrapper (MT6366 Power / VolUp / Gauge)
                Memory32Fixed (ReadWrite, 0x10010000, 0x00001000)  // AP KPD (VolDown)
                // GIC SPI 252 (pwrap) -> GSIV 284 (Level, ActiveHigh, Shared)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 284 }
                // GIC SPI 106 (kpd) -> GSIV 138 (Edge, ActiveHigh, Exclusive)
                Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 138 }
            })
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "pmic-wrapper-base", 0x10026000 },
                        Package (2) { "pmic-wrapper-gsi", 284 },
                        Package (2) { "kpd-base", 0x10010000 },
                        Package (2) { "kpd-gsi", 138 },
                        Package (2) { "kpd-voldown-mem1-mask", 0x01 },
                        Package (2) { "kpd-debounce", 0x0400 },
                        Package (2) { "pmic-compatible", "mediatek,mt6366-keys" }
                    }
                })
            }
        }

        // CPU performance controller (cpufreq-hw) and DVFSRC/SPM resources.
        // Live yunluo OPPs: A55 cluster (CPU0..5) 500-2000 MHz, A76 cluster (CPU6..7) 725-2200 MHz.
        Device (CPRF)
        {
            Name (_HID, "YCPU0001")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_DDN, "MediaTek MT6789 CPU frequency and DVFSRC")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x0011BC10, 0x00000120)  // performance-domain0 (A55)
                Memory32Fixed (ReadWrite, 0x0011BD30, 0x00000120)  // performance-domain1 (A76)
                Memory32Fixed (ReadWrite, 0x10012000, 0x00001000)  // DVFSRC
                Memory32Fixed (ReadWrite, 0x10006000, 0x00001000)  // SPM / scpsys
            })
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "compatible", "mediatek,cpufreq-hw" },
                        Package (2) { "a55-min-khz", 500000 },
                        Package (2) { "a55-max-khz", 2000000 },
                        Package (2) { "a76-min-khz", 725000 },
                        Package (2) { "a76-max-khz", 2200000 }
                    }
                })
            }
        }

        // Arm Mali-G57 MC2 (Valhall JM, MT6789 mali@13000000).
        // Exact FDT IRQs: GPU=SPI396(428), MMU=SPI397(429), JOB=SPI398(430),
        // EVENT=SPI399(431), PWR=SPI400(432). 44 OPPs: 390 MHz (625 mV) - 1100 MHz (850 mV).
        Device (GPU0)
        {
            Name (_HID, "ARMG0057")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_DDN, "Arm Mali-G57 MC2 (MT6789)")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x13000000, 0x00004000)  // mali@13000000
                Memory32Fixed (ReadWrite, 0x13FBF000, 0x00001000)  // mfg_top_config
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 428, 429, 430, 431, 432 }
            })
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "compatible", "arm,mali-valhall" },
                        Package (2) { "gpu-min-khz", 390000 },
                        Package (2) { "gpu-max-khz", 1100000 },
                        Package (2) { "gpu-opp-count", 44 }
                    }
                })
            }
        }

        // MediaTek MT6789 USB 2.0 MUSB dual-role controller (usb0@11200000) and T-PHY v2 (0x11f40000).
        // NOTE: This is Mentor MUSB, NOT xHCI; do not use PNP0D10.
        // Exact FDT IRQ: mc = SPI 128 (0x80) -> GSIV 160 (Level, ActiveHigh).
        Device (USB0)
        {
            Name (_HID, "YUNU0001")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_DDN, "MediaTek MT6789 MUSB20 OTG Controller")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x11200000, 0x00010000)  // usb0 MUSB MAC
                Memory32Fixed (ReadWrite, 0x11F40000, 0x00010000)  // usb-phy T-PHY v2 / FM
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 160 }
            })
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "compatible", "mediatek,mt6789-usb20" },
                        Package (2) { "dr-mode", "otg" },
                        Package (2) { "num-eps", 16 },
                        Package (2) { "multipoint", 1 },
                        Package (2) { "tphy-eye-vrt-host", 7 },
                        Package (2) { "tphy-eye-term-host", 4 },
                        Package (2) { "tphy-rev6-host", 3 },
                        Package (2) { "tphy-discth-host", 0x0F },
                        Package (2) { "tphy-rx-sqth", 5 },
                        Package (2) { "tphy-rev4", 1 },
                        Package (2) { "typec-i2c-base", 0x11E00000 },
                        Package (2) { "typec-fusb303-addr", 0x21 },
                        Package (2) { "typec-wusb3801-addr", 0x60 },
                        Package (2) { "typec-int-gpio", 26 }
                    }
                })
            }
        }

        // Battery / charger / Type-C CC:
        // - Primary charger: bq25890@0x6A on I2C5 (0x11017000, DMA 0x10217400, SPI 149 -> GSIV 181).
        // - Type-C CC: fusb303@0x21 / wusb3801@0x60 on I2C0 (0x11E00000, DMA 0x10217080, SPI 144 -> GSIV 176).
        // - Fuel gauge: mediatek,mt6358-gauge inside MT6366 PMIC (accessed via PWRAP 0x10026000, owned by YBTN).
        //   Design: 8000 mAh Li-poly, CV 4416 mV.
        Device (YBAT)
        {
            Name (_HID, "YBAT0001")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_DDN, "yunluo BQ25890 charger and MT6366 battery gauge")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x11017000, 0x00001000)  // I2C5 (bq25890 @ 0x6A, rt5133 @ 0x18)
                Memory32Fixed (ReadWrite, 0x10217400, 0x00000080)  // AP_DMA I2C5
                Memory32Fixed (ReadWrite, 0x11E00000, 0x00001000)  // I2C0 (fusb303 @ 0x21, wusb3801 @ 0x60)
                Memory32Fixed (ReadWrite, 0x10217080, 0x00000080)  // AP_DMA I2C0
                // I2C5: SPI 149 (0x95) -> GSIV 181; I2C0: SPI 144 (0x90) -> GSIV 176
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 181, 176 }
            })
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "charger-compatible", "ti,bq25890" },
                        Package (2) { "charger-i2c-base", 0x11017000 },
                        Package (2) { "charger-i2c-addr", 0x6A },
                        Package (2) { "charger-irq-gpio", 4 },
                        Package (2) { "charger-en-gpio", 3 },
                        Package (2) { "switch-sel-en-gpio", 107 },
                        Package (2) { "term-current-ma", 448 },
                        Package (2) { "gauge-compatible", "mediatek,mt6358-gauge" },
                        Package (2) { "gauge-pwrap-base", 0x10026000 },
                        Package (2) { "design-capacity-mah", 8000 },
                        Package (2) { "constant-charge-mv", 4416 },
                        Package (2) { "typec-i2c-base", 0x11E00000 },
                        Package (2) { "typec-fusb303-addr", 0x21 },
                        Package (2) { "typec-wusb3801-addr", 0x60 },
                        Package (2) { "typec-int-gpio", 26 }
                    }
                })
            }
        }

        // MT6789 LVTS (Low Voltage Thermal Sensor @ 0x1100B000), pre-initialized by LK.
        // Verified against device soc_temp_lvts.ko (mt6789_lvts_data):
        //   Uses lvts_raw_to_temp_v1 (linear), coeff_a = -250460, golden_temp = 60.
        //   temp_mC = (60 * 500) + 250460 - ((250460 * raw) >> 14) = 280460 - (15*raw + (4700*raw)/16384)
        //   temp_dK = (temp_mC / 100) + 2732
        // Note: smaller raw count means hotter temperature; critical trip = 113.5 C (3867 dK).
        OperationRegion (LVTS, SystemMemory, 0x1100B000, 0x0400)
        Field (LVTS, DWordAcc, NoLock, Preserve)
        {
            Offset (0x090),
            TL00, 32,   // TC0 MSR0: cpu_little1
            TL01, 32,   // TC0 MSR1: cpu_little2
            TL02, 32,   // TC0 MSR2: cpu_little3
            TL03, 32,   // TC0 MSR3: cpu_little4
            Offset (0x190),
            TB00, 32,   // TC1 MSR0: cpu_big1
            TB01, 32,   // TC1 MSR1: cpu_big2
            TB02, 32,   // TC1 MSR2: cpu_big3
            TB03, 32,   // TC1 MSR3: cpu_big4
            Offset (0x290),
            TG01, 32,   // TC2 MSR0: gpu2
            TG00, 32,   // TC2 MSR1: gpu1
            TS00, 32,   // TC2 MSR2: soc1
            TS01, 32    // TC2 MSR3: soc2
        }

        // Convert 16-bit MT6789 LVTS MSR raw count to ACPI decikelvins (0.1 K).
        Method (LVR1, 1, Serialized)
        {
            Local0 = (Arg0 & 0xFFFF)
            If ((Local0 < 9000) || (Local0 > 20000))
            {
                Return (3032)  // Safe 30.0 C fallback if sensor not ready
            }
            Local1 = (Local0 * 4700)
            Divide (Local1, 16384, , Local3)
            Local4 = (Local0 * 15) + Local3
            If (Local4 >= 280460)
            {
                Return (2732)
            }
            Divide ((280460 - Local4), 100, , Local3)
            Return (Local3 + 2732)
        }

        // Return the hottest (smallest valid raw count) of two LVTS MSR readings.
        Method (LVHN, 2, Serialized)
        {
            Local0 = (Arg0 & 0xFFFF)
            Local1 = (Arg1 & 0xFFFF)
            If ((Local0 < 9000) || (Local0 > 20000)) { Return (Local1) }
            If ((Local1 < 9000) || (Local1 > 20000)) { Return (Local0) }
            If (Local0 < Local1) { Return (Local0) }
            Return (Local1)
        }

        // Thermal Zone 0: CPU Big (A76) cluster hottest sensor
        ThermalZone (TZ00)
        {
            Name (_CRT, 3867)  // 113.5 C critical trip (from FDT soc_max_crit)
            Name (_TZP, 50)    // Poll every 5.0 s
            Method (_TMP, 0, Serialized)
            {
                Local0 = LVHN (TB00, TB01)
                Local0 = LVHN (Local0, TB02)
                Local0 = LVHN (Local0, TB03)
                Return (LVR1 (Local0))
            }
        }

        // Thermal Zone 1: CPU Little (A55) cluster hottest sensor
        ThermalZone (TZ01)
        {
            Name (_CRT, 3867)  // 113.5 C critical trip
            Name (_TZP, 50)    // Poll every 5.0 s
            Method (_TMP, 0, Serialized)
            {
                Local0 = LVHN (TL00, TL01)
                Local0 = LVHN (Local0, TL02)
                Local0 = LVHN (Local0, TL03)
                Return (LVR1 (Local0))
            }
        }

        // Thermal Zone 2: GPU (Mali-G57) hottest sensor
        ThermalZone (TZ02)
        {
            Name (_CRT, 3867)  // 113.5 C critical trip
            Name (_TZP, 50)    // Poll every 5.0 s
            Method (_TMP, 0, Serialized)
            {
                Return (LVR1 (LVHN (TG00, TG01)))
            }
        }

        // Thermal Zone 3: SoC hottest sensor
        ThermalZone (TZ03)
        {
            Name (_CRT, 3867)  // 113.5 C critical trip
            Name (_TZP, 50)    // Poll every 5.0 s
            Method (_TMP, 0, Serialized)
            {
                Return (LVR1 (LVHN (TS00, TS01)))
            }
        }

        // NT36523 GPIO access is owned by the OS touch driver.
        Device (YTCH)
        {
            Name (_HID, "YUNT0001")
            Name (_UID, Zero)
            Name (_DDN, "yunluo NT36523 touchscreen")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)
            })
        }

#include "SSDT_UFS.asl"
    }
}
