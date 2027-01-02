[English](README.md) | **简体中文**

# Mu-MediaTek

**[MediaTek-WOA](https://github.com/MediaTek-WOA)** 社区发起的 **MediaTek 天玑 / Helio** ARM64 设备 Project Mu (EDK2) UEFI 固件移植项目。

> **免责声明：** 本项目为非官方社区项目，用于通过自定义 UEFI 固件在联发科设备上启动 Windows on ARM 与 Linux，与联发科（MediaTek Inc.）官方无任何关联或背书关系。

## 已支持与适配中的机型

| 品牌 | 机型 | 代号 | SoC | UEFI | Windows 启动 | 备注 |
| :--- | :--- | :--- | :--- | :---: | :---: | :--- |
| Xiaomi | Civi 3 | `yuechu` | MT6896（天玑 8200） | ✅ | ✅ | 8 核 SMP、60/90/120 Hz OLED + WDDM 2.4 Mali-G610（D3D11/OpenGL/Vulkan/GPU 温度）、UFS 3.1（661 MB/s）、USB xHCI、Wi-Fi、触控、电池（实时电量）、按键、CPU 调频 |
| OnePlus / OPPO | 一加 Ace 竞速版 / OPPO K10 5G | `qqcandy` | MT6895Z（天玑 8100-Max） | ✅ | 🚧 | `qqcandy` 为一加 Ace 竞速版与 OPPO K10 5G 共用代号；保留 GZ 下 8 核 SMP，支持 12 GiB / 8 GiB 内存（`DEVICE_MODEL`），2 MiB 对齐 `MemoryMapLib` + 本地 `RamManagerLib`，显示、UFS 3.1（`mtkufs`）、USB xHCI 已打通；WinPE 无蓝屏正常启动，Win11 25H2 离线部署已推进至 `specialize` 尾段 / OOBE；已新增 `nvt36672c` 触控驱动 |
| Redmi | Note 12T Pro | `pearl` | MT6895（天玑 8200-Ultra） | ✅ | 🚧 | 双路显示、ACPI/GICR/GTDT/FADT 已对齐 |
| Redmi | K50 | `rubens` | MT6895（天玑 8100） | ✅ | ✅ | 2K 60Hz GCE OLED 真彩显示、3 簇 DVFS、UFS 3.1 HPB LUN 2、ST FingerTip S 5 点触控、USB 2.0 高/全/低速 OTG（U 盘/键鼠与热插拔）、电池、实体按键（保留 GZ 时单核） |
| Redmi | K70 Ultra | `rothko` | MT6989（天玑 9300） | ✅ | ✅ | Windows 可启动：保留 GZ（EL1 停放协议 + `HalpPowerPsciCpuOn` 补丁）与 noGZ（关闭 HYP）下均已实现 8 核正常。已加入 GT9916 触控驱动与 WinPE 诊断 |
| Redmi | Pad | `yunluo` | MT6789（Helio G99） | ✅ | ✅ | 已进入完整 Windows 11 桌面；2000×1200 屏幕点亮；保留 GZ（EL1 停放协议 + `HalpPowerPsciCpuOn` 补丁）下 8 核正常；UFS、UEFI USB MSD（音量下触发）与 ramoops 日志正常；已更新 `DSDT.asl` 补齐 Mali-G57 GPU/显示引擎/时钟/SPM/protect 窗口、DSI0 GSI 333、独立独占中断、PMIC 按键掩码、`I2C` IMPC/IMPW 时钟映射与 45 档 GPU OPP；`MediaTek-WOA-Drivers` 已加入 `yunluomali` `0.3.0.4`（桌面与 D3D11 回读可用，缺字与 60/90 Hz 排查中）及 `yunluo_keys`/`yunluo_power`/`yunluo_i2c` |

欢迎适配更多联发科设备！请参考下方[新机型适配指南](#如何适配新的联发科设备)并提交 Pull Request。

## 仓库目录结构

```text
Silicon/MediaTek/<SoC>Pkg/      # 共享 SoC 驱动、寄存器/内存定义与 ACPI 辅助代码
Platforms/<Vendor>/<Device>Pkg/ # 机型专属 DSC/FDF、MemoryMapLib、AcpiTables (DSDT/MADT/PPTT/GTDT/FADT)
docs/                           # 架构与分区保护文档
```

- **Windows ARM64 驱动：** 独立存放于 [`MediaTek-WOA/MediaTek-WOA-Drivers`](https://github.com/MediaTek-WOA/MediaTek-WOA-Drivers) 仓库，不与 UEFI 混合。

## 文档

- [UFS 双层保护方案](docs/UFS_PROTECTION.zh-CN.md)（[English](docs/UFS_PROTECTION.md)）
- [设备状态](Status.md)
- [编译说明](Building.md)
- [Project Silicium 指南](https://github.com/Project-Silicium/Guides/blob/main/README.md)

## 如何适配新的联发科设备

1. **收集原厂固件信息**
   - 提取设备树（`.dtb` / `.dts`）、内核配置以及原厂 `lk.img` / `boot.img`。
   - 记录关键硬件地址：内存布局与保留区、GICD/GICR 基址与 stride、通用定时器（`CntControl` / `CntRead`）、显示 OVL/DSI 通路、UFS、USB xHCI/PHY、I2C/SPI/SPMI、PMIC 与 CPU DVFS 域。
2. **新增或复用 SoC 包（`Silicon/MediaTek/<SoC>Pkg/`）**
   - 如果已有对应 SoC（例如 `MT6895Pkg`），直接复用共享驱动，仅覆盖机型差异部分。
   - 如果是新 SoC，复制最接近的 `MTxxxxPkg`，更新寄存器偏移、中断号以及时钟/电源时序。
3. **创建机型包（`Platforms/<Vendor>/<Device>Pkg/`）**
   - 复制已跑通的参考机型（如 `Platforms/Xiaomi/yuechuPkg` 或 `pearlPkg`）。
   - 更新 `MemoryMapLib.c`（严格对齐真实内存与保留内存布局）。
   - 更新 `AcpiTables/`：
     - `Madt.aslc`（准确核数、MPIDR、`EfficiencyClass`、GICD/GICR）
     - `Pptt.aslc`（簇与 L1/L2/L3 缓存拓扑）
     - `Gtdt.aslc` 与 `Fadt.aslc`（定时器基址与中断号）
     - `Dsdt.asl`（CPU、USB、UFS、触摸、电池/充电、按键）
   - 在显示配置中填写正确的面板分辨率与像素格式（如偏色请检查 BGRX/RGBX 交换）。
4. **编译与测试**
   - 构建工具链与命令请参考 [Building.md](Building.md)。
   - 刷机前请务必备份原厂 `lk.img` / `boot.img`，并保留 fastboot / BROM 救砖方式。
   - **不要修改**无关机型包或 `Mu_Basecore` 子模块（除非 PR 明确需要）。
5. **提交 Pull Request**
   - 说明机型代号、SoC、已工作功能（UEFI / GOP / USB / UFS / Windows / Linux）及实机测试日志或照片。
   - **不要提交**签名私钥、固件 dump 或编译产物。

## 致谢

- [Project Silicium](https://github.com/Project-Silicium/Mu-Silicium) — 上游 UEFI 平台基础
- [Microsoft](https://github.com/microsoft/) — [Project Mu](https://microsoft.github.io/mu/)
- [WOA-Project](https://github.com/WOA-Project/) — [mu_andromeda_platforms](https://github.com/WOA-Project/mu_andromeda_platforms/)
- [Project Aloha](https://github.com/Project-Aloha/) — [mu_aloha_platforms](https://github.com/Project-Aloha/mu_aloha_platforms/)
- [Open Surface RT](https://openrt.gitbook.io/open-surfacert/) — Tegra 参考
- [sonic011gamer](https://github.com/sonic011gamer/) 与 [halal-beef](https://github.com/halal-beef/) — Exynos 参考

## 许可证

除 `GPLDrivers`、`GPLApplications`、`GPLLibrary` 目录下的驱动外，所有代码均采用 BSD-2-Clause 许可证。
GPL 驱动采用 GPLv2 或更高版本许可证。
