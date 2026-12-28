[English](UFS_PROTECTION.md) | **简体中文**

# MediaTek MT6895 UFS 双层保护方案

本文档总结 **MediaTek-WOA** 在 MT6895（`yuechu` / `pearl`）上防止 Windows 与误操作损坏 UFS 底层分区和 GPT 分区表的双层保护设计。

## 1. 为什么需要双层保护

1. **Windows 11 24H2 / 25H2 `partmgr.sys` 风险**：在 4K 扇区 UFS 上，系统可能因 GPT 布局差异尝试重写主/备 GPT。MT6895 的所有核心分区都在 **LUN 2** 同一张 GPT 中，GPT 一旦损坏会导致分区丢失或进 BROM/EDL。
2. **底层关键分区风险**：`preloader`、`seccfg`、`nvram`、`proinfo`、`md1img`、`tee`、`lk`、`gz` 等分区被误写会直接导致无法开机或丢失校准数据。
3. **兼顾 Android 正常启动与官方 A/B 无缝 OTA**：不能一刀切把 A/B 两槽都锁死，也不能锁死运行期需要写入的 `nvdata` / `nvcfg` / `persist`。

## 2. 总体分工

| 层级 | 组件 | 职责 |
| :--- | :--- | :--- |
| Windows 驱动层 | `mtkufs.sys` | 隐藏 `Boot LUN 0/1`、仅暴露 `LUN 2`；对主/备 GPT 的写入**静默成功不落盘** |
| Bootloader 层 | LK `core_guard` | 基于 UFS **SWPCB（`WP_POWER_ON`，可清除）** 对当前活动槽与关键底层分区加硬件写保护 |

两层互不冲突：Windows 永远看不到 `preloader` 所在的 Boot LUN，且无法修改 GPT；LK 则在硬件层保护关键分区，同时在 fastboot/recovery 下自动解锁，确保正常刷机与 OTA。

---

## 3. Windows 驱动层（`mtkufs.sys`）

源码：[`MediaTek-WOA/MediaTek-WOA-Drivers`](https://github.com/MediaTek-WOA/MediaTek-WOA-Drivers)（`soc/mt6895/mtkufs/mtkufs.c`）

### 3.1 隐藏 Boot LUN 0 / 1，仅暴露 LUN 2
- `ConfigInfo->MaximumNumberOfLogicalUnits = 1`；
- 驱动本地应答 `REPORT LUNS (0xA0)`，只上报 1 个逻辑 `LUN 0`；
- 所有发往物理 UFS 的 Command UPIU 固定 `cmd[2] = 2`（映射到物理 **LUN 2**）。
- 结果：Windows 无法枚举或触碰存放 `preloader` 的 `Boot LUN 0 / 1`。

### 3.2 主 / 备 GPT 静默防写
- 在 `READ CAPACITY(10/16)` 完成后缓存 `Lun2TotalBlocks`；
- 在 `MtkUfsStartIo()` 拦截 `WRITE(10) (0x2A)` 与 `WRITE(16) (0x8A)`：
  - 命中主 GPT：`LBA < 34`（LBA `0..33`）
  - 命中备份 GPT：`LBA + count > Lun2TotalBlocks - 34`（末尾 34 扇区）
- **策略：静默返回 `SRB_STATUS_SUCCESS` / `SCSISTAT_GOOD`，但不向硬件提交写入。**
  - 相比直接返回错误，静默成功可以避免 Windows 24H2/25H2 `partmgr.sys` 将整盘标记为只读或离线，同时确保物理 GPT 扇区不被改动。

---

## 4. Bootloader 层（LK `core_guard`）

### 4.1 生命周期与清空策略
每个 UFS LUN 只有 **4 个 SWPCB entry**（`SWPWP_ENTRY_NUM = 4`）。因此必须停用/替换原厂 `write_protect_flow()`，统一由 `core_guard` 管理。

每次 LK 启动的流程：
1. 在 `mt_boot_init` 入口先清除 `Boot1` / `Boot2` / `User (LUN2)` 的旧 SWPCB（避免 A→B 切槽后旧 A 槽锁残留，挡住下次 OTA 写 A 槽）；
2. 读取当前实际启动槽（A 或 B）；
3. 仅在 **`NORMAL_BOOT`** 按当前槽位重新加锁（类型固定为可清除的 **`WP_POWER_ON (1)`**，**绝不使用永久锁**）；
4. 进入 **`FASTBOOT_BOOT` / `RECOVERY_BOOT` / `META_BOOT` / `FACTORY_BOOT`** 时保持清空不加锁，保证刷机、救砖和正常维护不受影响。

### 4.2 动态 A/B 槽位锁定范围

- **Boot LUN（不占 LUN2 4 个 entry）**：仅锁**当前活动槽**的 `preloader`，非活动槽留给 OTA。
- **LUN 2（最多使用 3 个 entry，留 1 个备用）**：

| 当前启动槽 | Entry 1 | Entry 2 | Entry 3 | Entry 4 |
| :--- | :--- | :--- | :--- | :--- |
| **A 槽** | `protect1 → proinfo` | `seccfg → tee_a` | 备用 | 备用 |
| **B 槽** | `protect1 → proinfo` | `seccfg → otp` | `md1img_b → tee_b` | 备用 |

> **关键细节**：当前处于 B 槽时，Entry 2 **不能**写成 `seccfg → dram_para`，否则会把非活动的 A 槽一并锁住，导致 OTA 无法写入 A 槽。

### 4.3 明确不锁的分区
- `nvdata`、`nvcfg`：运行期 modem / `nvram_daemon` / Wi-Fi / BT 校准可能会写，暂不锁定，待真机长期验证后再决定是否启用备用 entry；
- `persist`、`misc`、`metadata`、`vbmeta*`、`super`、`cust`、`rescue`、`userdata`、`expdb`、`frp`、`para`、`countrycode`、`flashinfo` 等。

---

## 5. 刷入与上线前检查清单

1. **GPT 顺序核对**：确认目标机型（如 `pearl`）的 LUN 2 分区顺序与 `yuechu` 一致。
2. **SWPCB 粒度对齐实测**：确认芯片 `WriteProtectGranularity` 向上取整后：
   - `protect1 → proinfo` 不会跨入 `nvcfg` / `persist`；
   - `seccfg → tee_a` / `md1img_b → tee_b` 不会跨入 `super`。
3. **功能验证**：
   - 正常启动 Android（Wi-Fi / BT / 基带 / 指纹 / 相机均正常）；
   - 重启进 fastboot，确认可正常刷写 `lk` / `gz` / `tee` / `nvdata`；
   - 在 A/B 两槽间完成一次 OTA 切槽验证，确认旧锁已清且新槽正常加锁。
4. **救砖兜底**：始终保留原厂 `lk.img` 备份与 EDL/BROM 恢复手段。
