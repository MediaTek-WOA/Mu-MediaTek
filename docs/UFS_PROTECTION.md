**English** | [简体中文](UFS_PROTECTION.zh-CN.md)

# MediaTek MT6895 Dual-Layer UFS Protection Design

This document describes the dual-layer storage protection architecture used by **MediaTek-WOA** on MT6895 (`yuechu` / `pearl`) to protect the GPT partition table and critical low-level partitions from accidental corruption under Windows and normal Android operation.

## 1. Why Dual-Layer Protection Is Needed

1. **Windows 11 24H2 / 25H2 `partmgr.sys` risk:** On 4K-sector UFS storage, Windows may rewrite the primary/backup GPT when the layout does not match its expectations. On MT6895, all critical partitions live on the same GPT in **LUN 2**; a corrupted GPT can cause partition loss or force the device into BROM/EDL.
2. **Critical firmware partition risk:** Accidental writes to `preloader`, `seccfg`, `nvram`, `proinfo`, `md1img`, `tee`, `lk`, `gz`, etc., can hard-brick the device or erase calibration data.
3. **Android boot & seamless A/B OTA compatibility:** Both A/B slots must not be locked simultaneously, and runtime-writable partitions (`nvdata`, `nvcfg`, `persist`) must stay writable until verified on real hardware.

## 2. Responsibility Split

| Layer | Component | Responsibility |
| :--- | :--- | :--- |
| Windows Driver | `mtkufs.sys` | Hide `Boot LUN 0/1` and expose only `LUN 2`; **silently drop** writes to primary/backup GPT while reporting success |
| Bootloader | LK `core_guard` | Apply clearable UFS **SWPCB (`WP_POWER_ON`)** hardware write protection dynamically for the active A/B slot |

The two layers do not conflict: Windows never sees the Boot LUNs containing `preloader` and cannot modify GPT sectors, while LK protects active firmware partitions and clears all locks in fastboot/recovery.

---

## 3. Windows Driver Layer (`mtkufs.sys`)

Source: [`MediaTek-WOA/MediaTek-WOA-Drivers`](https://github.com/MediaTek-WOA/MediaTek-WOA-Drivers) (`soc/mt6895/mtkufs/mtkufs.c`)

### 3.1 Hide Boot LUN 0 / 1, Expose Only LUN 2
- Set `ConfigInfo->MaximumNumberOfLogicalUnits = 1`.
- Handle `REPORT LUNS (0xA0)` locally and report only a single logical `LUN 0`.
- Force physical Command UPIU `cmd[2] = 2` so all I/O targets physical **LUN 2**.
- Result: Windows cannot enumerate or write to `Boot LUN 0 / 1` (`preloader`).

### 3.2 Silent GPT Write Guard
- Cache `Lun2TotalBlocks` from `READ CAPACITY(10/16)`.
- Intercept `WRITE(10) (0x2A)` and `WRITE(16) (0x8A)` in `MtkUfsStartIo()`:
  - Primary GPT: `LBA < 34` (`LBA 0..33`)
  - Backup GPT: `LBA + count > Lun2TotalBlocks - 34` (last 34 LBAs)
- **Policy: return `SRB_STATUS_SUCCESS` / `SCSISTAT_GOOD` without submitting the write to hardware.**
  - Silently succeeding prevents Windows 24H2/25H2 `partmgr.sys` from marking the entire disk read-only or offline while keeping physical GPT sectors untouched.

---

## 4. Bootloader Layer (LK `core_guard`)

### 4.1 Lifecycle & Clear-Before-Lock Strategy
Each UFS LUN only supports **4 SWPCB entries** (`SWPWP_ENTRY_NUM = 4`). Therefore, the stock `write_protect_flow()` must be disabled/replaced and unified under `core_guard`.

On every LK boot:
1. At `mt_boot_init` entry, **clear existing SWPCB entries** across `Boot1`, `Boot2`, and `User (LUN 2)` (prevents stale slot locks after an A→B OTA switch from blocking future OTAs back to A).
2. Detect the actual active boot slot (`A` or `B`).
3. Only during **`NORMAL_BOOT`**, apply clearable **`WP_POWER_ON (1)`** write protection for the active slot (**never** use permanent write protect).
4. During **`FASTBOOT_BOOT` / `RECOVERY_BOOT` / `META_BOOT` / `FACTORY_BOOT`**, leave all entries cleared so flashing and recovery work normally.

### 4.2 Dynamic A/B Slot Protection Matrix

- **Boot LUN (does not consume LUN 2 entries):** Protect only the **active slot** `preloader`; leave the inactive Boot LUN unlocked for OTA.
- **LUN 2 (uses at most 3 of 4 entries, keeping 1 spare):**

| Active Slot | Entry 1 | Entry 2 | Entry 3 | Entry 4 |
| :--- | :--- | :--- | :--- | :--- |
| **Slot A** | `protect1 → proinfo` | `seccfg → tee_a` | Spare | Spare |
| **Slot B** | `protect1 → proinfo` | `seccfg → otp` | `md1img_b → tee_b` | Spare |

> **Important:** When booted on Slot B, Entry 2 **must not** span `seccfg → dram_para`, because that would also lock the inactive Slot A and block OTA updates to Slot A.

### 4.3 Intentionally Unlocked Partitions
- `nvdata`, `nvcfg`: modem / `nvram_daemon` / Wi-Fi / BT calibration may write at runtime; leave unlocked until verified on real hardware.
- `persist`, `misc`, `metadata`, `vbmeta*`, `super`, `cust`, `rescue`, `userdata`, `expdb`, `frp`, `para`, `countrycode`, `flashinfo`.

---

## 5. Pre-Deployment Verification Checklist

1. **GPT layout check:** Verify the target device's LUN 2 partition order (e.g., `pearl` vs `yuechu`).
2. **SWPCB granularity check:** Verify hardware `WriteProtectGranularity` rounding so that:
   - `protect1 → proinfo` does not bleed into `nvcfg` / `persist`.
   - `seccfg → tee_a` / `md1img_b → tee_b` does not bleed into `super`.
3. **Functional tests:**
   - Normal Android boot (Wi-Fi / BT / cellular / fingerprint / camera).
   - Fastboot flashing of `lk` / `gz` / `tee` / `nvdata`.
   - Full A→B and B→A OTA slot switch verification.
4. **Recovery fallback:** Always keep a stock `lk.img` backup and EDL/BROM recovery path.
