# Rothko Windows 启动与显示问题交接记录

更新时间：2026-12-29
目标仓库：`/build/NEW_PART/Mu-MediaTek`
设备：Redmi K70 Ultra（rothko，MT6989）

## 当前源码改动

`Drivers/RothkoDisplayDxe/RothkoDisplayDxe.c` 已修改扫描层初始化。rothko 继承的 OVL 层控制值是 `0x000021ff`，含逐像素 alpha enable。GOP/Windows framebuffer 使用 BGRX，保留字节不能作为可信 alpha。MT6989 内核在 `mtk_disp_ovl.c` 中对 `DRM_MODE_BLEND_PIXEL_NONE` 设置 OVL pitch 寄存器 bit 28（`DISP_OVL_LAYER_CONST_BLD`）。当前修改在扫描层通过验证后设置该位，并保留其余 pitch 值。此修改解决的是字体及画面像素被误视为透明而显示黑块的问题，已做源码编译。

源码证据路径：`/build/kernels/rothko/rothko-6.18.66-port-XPAaUfkw/common/drivers/gpu/drm/mediatek/mt6989/mediatek_v2/mtk_disp_ovl.c`，层 blend 选择位于 `mtk_ovl_layer_config()`。

## 本次设备 pstore 证据

ADB 当前连接到 rothko，设备序列号 `VKMZZDEI4H759TRS`。普通 root shell 的 SELinux 域 `u:r:ksu:s0` 无法读取 `/sys/fs/pstore`。已临时执行 `setenforce 0`，以 root 将 pstore 文件复制到设备 `/sdcard/Download/rothko-pstore/`，再用 adb 拉回本机，随后成功恢复 `Enforcing`。

原始文件保存在仓库外：

- `/home/woaphone/rothko-pstore-20261229/pmsg-ramoops-0`
- `/home/woaphone/rothko-pstore-20261229/console-ramoops-0`

pmsg 表明本次 UEFI 路径识别 UFS 并发布了多个 BlockIo 设备，随后运行 `[Bds]Booting MsTemp`、加载 `bootmgfw.efi`，并打印 `[KEP] Winload .text Memory Range`。所以 Windows 启动链至少进入 winload 映像加载阶段。pmsg 在此后被 `K70U-UDFI-KEY14: scan=0 char=D` 截断，没有记录 Windows 蓝屏或后续成功状态。console pstore 记录的是 Android 关机过程，不是本轮 UEFI 的显示输出。

本次 pmsg 还确认 `RothkoDisplayDxe` 报告了两层扫描层：L0 地址 `0xFD91F000`、pitch 4992 bytes，L1 地址 `0xFE612000`、pitch 4880 bytes。两层都有 `con=0x000021ff`，对应上述像素 alpha 风险。驱动日志显示画面刷新启动，第二帧 DSI 状态为 `0x800A0004`。

## 刷新与 BCD 判断

当前驱动的 `StopRefresh()` 在 ExitBootServices 时将 `mRefreshActive` 置为 FALSE。Windows 接管后 UEFI timer 不再运行，而 rothko 面板为 DSI command mode，单纯写 framebuffer 无法保证新内容送到面板。这个交接问题仍需修复或通过设备证据确认。不能直接移植 rubens 的 GCE 循环：MT6989 的 GCE 事件、线程、DMA/SMMU 和供电路径不同。

本次 pmsg 已证明 Windows boot manager 继续启动到了 winload 映像加载。它不能证明随后是否卡住，也不能仅凭当前记录把“屏幕没更新”断定为 BCD 卡死。现有 `ConvertPages: failed to find range 0x10000000 - 0x101BAFFF` 发生在 Windows memory protection compatibility 输出中，单凭该行不能判定启动失败。

## 内存映射检查

rothko 固定 DRAM 范围为 `[0x40000000, 0x640000000)`，即 24 GiB。`RothkoHighMemDxe` 日志显示添加高地址内存共 20671 MiB。四个静态高内存范围页对齐、按地址递增、未相互重叠，并处于 PCD DRAM 上界以内。该日志没有显示 `SetMemoryAttributes` 或 `AddMemorySpace` 失败。当前 pmsg 没有支持修改这四段范围的证据。

## 构建和 Git 状态

已运行仓库正常入口 `python3 build_uefi.py -d rothko -r DEBUG`。`RothkoDisplayDxe.efi` 于 2026-12-29 00:54 生成，说明改动已编译。构建进程随后被打断，日志停在生成 FV 文件阶段。`Build/rothkoPkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd` 时间仍为 2026-12-28 20:08，因此它不是本次改动的新镜像，不能用于测试。

构建日志：`Build/BUILDLOG_rothkoPkg.txt`。

当前分支为 `main`，HEAD 为 `fee6d25350bb3274d09a348e66161875dce43d58`。源码工作区只有 `RothkoDisplayDxe.c` 是本轮修改。另有 9 个原有 yunluo ACPI 未跟踪文件，均未动、未暂存。未执行 commit 或 push。

## 接续工作

1. 在 Mu-MediaTek 当前树重新运行 rothko DEBUG 正常构建，等到 FV 和最终 2 MiB FD 完整生成，再核对时间与构建退出码。
2. 依据 MT6989 GCE kernel 路径实现 ExitBootServices 后的 command-mode 刷新交接。需要核实客户端 `CLIENT_TRIG_LOOP0` 的真实线程和事件序列、TE/DSI EOF 同步、GCE domain/power 以及 SMMU 地址规则，保持 UFS 时钟配置不变。
3. 由用户测试新镜像后再次抓 pmsg/console，比较 winload 后的执行记录和新显示效果。当前设备现已进入 Android，已抓到的是该次启动留存的 pstore。
