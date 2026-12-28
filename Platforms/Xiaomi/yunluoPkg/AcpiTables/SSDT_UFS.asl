        // Included in the DSDT under \_SB. Publish UFSC only once.
        Device (UFSC)
        {
            Name (_HID, "MTK0F01")
            /* Dedicated MTK miniport owns this live-link handoff. */
            /* The paired MTK firmware driver and vendor DT use noncoherent DMA. */
            Name (_CCA, Zero)
            Name (_UID, 0)
            Name (_STA, 0x0F)
            Name (_DDN, "MediaTek MT6789 UFS Host Controller")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x11270000, 0x00002300)
                // GIC SPI 137 maps to GSI 169.
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 169 }
            })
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
