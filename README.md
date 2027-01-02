**English** | [简体中文](README.zh-CN.md)

# Mu-MediaTek

Community Project Mu (EDK2) UEFI firmware ports for **MediaTek Dimensity / Helio** ARM64 devices under **[MediaTek-WOA](https://github.com/MediaTek-WOA)**.

> **Disclaimer:** This is an unofficial community project for running Windows on ARM and Linux via custom UEFI firmware. It is **not** affiliated with or endorsed by MediaTek Inc.

## Supported & In-Progress Devices

| Brand | Device | Codename | SoC | UEFI | Windows Boot | Notes |
| :--- | :--- | :--- | :--- | :---: | :---: | :--- |
| Xiaomi | Civi 3 | `yuechu` | MT6896 (Dimensity 8200) | ✅ | ✅ | 8-core SMP, 60/90/120 Hz OLED + WDDM 2.4 Mali-G610 (D3D11/OpenGL/Vulkan/GPU temp), UFS 3.1 (661 MB/s), USB xHCI, Wi-Fi, Touch, Battery (live %), Buttons, CPUFreq |
| OnePlus / OPPO | Ace Racing Edition / K10 5G | `qqcandy` | MT6895Z (Dimensity 8100-Max) | ✅ | 🚧 | Shared codename for OnePlus Ace Racing Edition & OPPO K10 5G; 8-core SMP under GZ, 12 GiB / 8 GiB RAM (`DEVICE_MODEL`), 2 MiB-aligned `MemoryMapLib` + local `RamManagerLib`, Display, UFS 3.1 (`mtkufs`), USB xHCI; WinPE boots cleanly and Win11 25H2 offline deploy reaches late `specialize` / OOBE; `nvt36672c` touch driver added |
| Redmi | Note 12T Pro | `pearl` | MT6895 (Dimensity 8200-Ultra) | ✅ | 🚧 | Dual-pipe display, ACPI/GICR/GTDT/FADT aligned |
| Redmi | K50 | `rubens` | MT6895 (Dimensity 8100) | ✅ | ✅ | 2K 60Hz GCE OLED (true-color OVL), 3-cluster DVFS, UFS 3.1 HPB LUN 2, ST FingerTip S 5-point touch, USB 2.0 HS/FS/LS OTG (U-disk, keyboard/mouse & hotplug), Battery, Buttons (1 core under GZ) |
| Redmi | K70 Ultra | `rothko` | MT6989 (Dimensity 9300) | ✅ | ✅ | Windows boots with 8-core SMP under both GZ (EL1 parking protocol + `HalpPowerPsciCpuOn` errata patch) and noGZ (HYP disabled). GT9916 touch driver and WinPE diagnostics added |
| Redmi | Pad | `yunluo` | MT6789 (Helio G99) | ✅ | ✅ | Boots into full Windows 11 desktop; 2000×1200 display lit; 8-core SMP under GZ (EL1 parking protocol + `HalpPowerPsciCpuOn` errata patch); UFS, UEFI USB MSD (VolDown) & ramoops log working; ACPI `DSDT.asl` updated with Mali-G57 GPU/display/clock/SPM/protect windows, DSI0 GSI 333, split exclusive IRQs, PMIC key masks, `I2C` IMPC/IMPW clocks & 45 GPU OPPs; `MediaTek-WOA-Drivers` has `yunluomali` `0.3.0.4` (desktop & D3D11 readback working; glyphs & 60/90 Hz WIP), `yunluo_keys`, `yunluo_power`, `yunluo_i2c` |

Want to add your MediaTek device? See the [Porting Guide](#how-to-port-a-new-mediatek-device) below and open a Pull Request!

## Repository Structure

```text
Silicon/MediaTek/<SoC>Pkg/      # Shared SoC drivers, memory/register headers, ACPI helpers
Platforms/<Vendor>/<Device>Pkg/ # Per-device DSC/FDF, MemoryMapLib, AcpiTables (DSDT/MADT/PPTT/GTDT/FADT)
docs/                           # Architecture & protection documentation
```

- **Windows ARM64 Drivers:** Kept in a separate repository: [`MediaTek-WOA/MediaTek-WOA-Drivers`](https://github.com/MediaTek-WOA/MediaTek-WOA-Drivers)

## Documentation

- [UFS Dual-Layer Protection Design](docs/UFS_PROTECTION.md) ([简体中文](docs/UFS_PROTECTION.zh-CN.md))
- [Status](Status.md)
- [Building](Building.md)
- [Project Silicium Guides](https://github.com/Project-Silicium/Guides/blob/main/README.md)

## How to Port a New MediaTek Device

1. **Gather stock firmware info**
   - Extract the device tree (`.dtb`/`.dts`), kernel config, and stock `lk.img` / `boot.img`.
   - Record key hardware addresses: RAM layout & reserved regions, GICD/GICR bases & stride, generic timer (`CntControl`/`CntRead`), display OVL/DSI pipes, UFS, USB xHCI/PHY, I2C/SPI/SPMI, PMIC, and CPU DVFS domains.
2. **Add or reuse SoC package (`Silicon/MediaTek/<SoC>Pkg/`)**
   - If your SoC already exists (e.g., `MT6895Pkg`), reuse its shared drivers and only add device-specific overrides.
   - For a new SoC, copy the closest existing `MTxxxxPkg` and update register offsets, interrupt mappings, and clock/power sequences.
3. **Create the device package (`Platforms/<Vendor>/<Device>Pkg/`)**
   - Copy a working reference package (such as `Platforms/Xiaomi/yuechuPkg` or `pearlPkg`).
   - Update `MemoryMapLib.c` (strictly match your device's DRAM and reserved-memory map).
   - Update `AcpiTables/`:
     - `Madt.aslc` (exact CPU count, MPIDR, `EfficiencyClass`, GICD/GICR)
     - `Pptt.aslc` (cluster and L1/L2/L3 cache topology)
     - `Gtdt.aslc` & `Fadt.aslc` (timer bases and GSIVs)
     - `Dsdt.asl` (CPUs, USB, UFS, touch, battery/charger, buttons)
   - Configure panel resolution and pixel format in your display configuration (check BGRX/RGBX swap if colors are inverted).
4. **Build & Test**
   - See [Building.md](Building.md) for toolchain and build instructions.
   - Keep a backup of your stock `lk.img` / `boot.img` and ensure you have fastboot/BROM recovery access before flashing.
   - **Never modify** unrelated device packages or the `Mu_Basecore` submodule unless required for your PR.
5. **Submit a Pull Request**
   - Include device codename, SoC, what works (UEFI / GOP / USB / UFS / Windows / Linux), and serial or photo test results.
   - **Do not commit** private signing keys, firmware dumps, or compiled binaries.

## Credits

- [Project Silicium](https://github.com/Project-Silicium/Mu-Silicium) — upstream UEFI platform base
- [Microsoft](https://github.com/microsoft/) — [Project Mu](https://microsoft.github.io/mu/)
- [WOA-Project](https://github.com/WOA-Project/) — [mu_andromeda_platforms](https://github.com/WOA-Project/mu_andromeda_platforms/)
- [Project Aloha](https://github.com/Project-Aloha/) — [mu_aloha_platforms](https://github.com/Project-Aloha/mu_aloha_platforms/)
- [Open Surface RT](https://openrt.gitbook.io/open-surfacert/) — Tegra references
- [sonic011gamer](https://github.com/sonic011gamer/) and [halal-beef](https://github.com/halal-beef/) — Exynos references

## License

All code except drivers in `GPLDrivers`, `GPLApplications`, and `GPLLibrary` directories is licensed under BSD-2-Clause.
GPL drivers are licensed under GPLv2 or later.
