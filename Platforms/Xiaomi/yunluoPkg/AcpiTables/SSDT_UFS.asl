/* MT6789 yunluo UFS runtime device contract for Windows ACPI. */
DefinitionBlock ("", "SSDT", 2, "XIAOMI", "YUNUFS", 0x00000003)
{
    External (_SB_, DeviceObj)

    Scope (_SB)
    {
        Device (UFSC)
        {
            Name (_HID, "MTK0F01")
            Name (_CID, "MTK0F01")
            /* Dedicated MTK miniport owns this live-link handoff. */
            /* The paired MTK firmware driver and vendor DT use noncoherent DMA. */
            Name (_CCA, Zero)
            Name (_UID, 0)
            Name (_STA, 0x0F)
            Name (_DDN, "MediaTek MT6789 UFS Host Controller")
            Method (_CRS, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    Memory32Fixed (ReadWrite, 0x11270000, 0x00002300, )
                    /* GIC_SPI 137 is INTID/GSI 137 + 32, not GSI 137. */
                    Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, , ) { 169 }
                })
            }
            Method (_DSD, 0, NotSerialized)
            {
                Return (Package () {
                    ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
                    Package () {
                        Package (2) { "compatible", "mediatek,mt6789-ufshci" },
                        Package (2) { "mmio-length", 0x2300 },
                        Package (2) { "interrupt-gic-spi", 137 },
                        Package (2) { "interrupt-gsi", 169 },
                        Package (2) { "interrupt-trigger", "level-high" }
                    }
                })
            }
        }
    }
}
