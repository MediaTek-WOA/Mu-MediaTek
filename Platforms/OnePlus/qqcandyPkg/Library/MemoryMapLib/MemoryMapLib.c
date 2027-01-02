/*
 * qqcandy (OnePlus Ace Racing Edition, PGZ110 / OP5911, MT6895Z) memory map
 * for Mu-Silicium.
 *
 * The DDR layout is derived from the running device's /proc/iomem and the
 * live reserved-memory device tree: every range Linux reports as reserved
 * (mblock reservations, TEE/GZ, BL31, modem, CONNSYS EMI, WLAN DMA pool,
 * LK framebuffer, ramoops, ...) is reserved here as well, and the remaining
 * System RAM gaps become DXE heap / conventional memory.
 *
 * Named regions looked up by the Silicium framework:
 *   "DXE Heap"          - first match is the HOB/UEFI memory area (Sec.c)
 *   "Display Reserved"  - LK framebuffer (Sec.c clear, SimpleFbDxe)
 *   "WatchDog Timer"    - MTK watchdog
 *   "Display OVL*"      - MT6895 dual-pipe display overlay blocks
 *   "GIC Distributor" / "GIC Redistributors" - HandoffQuiesceDxe
 *   "CPU DVFS"          - Mt6895CpuLib
 */
#include <Library/MemoryMapLib.h>

STATIC
EFI_MEMORY_REGION_DESCRIPTOR
gMemoryDescriptor[] = {
  // Name, Address, Length, HobOption, ResourceType, ResourceAttribute, MemoryType, ArmAttribute

  // DDR Regions (total 12 GiB: 0x40000000 - 0x33FFFFFFF)
  // Keep every post-UEFI ConventionalMemory region strictly 2 MiB-aligned and
  // away from EMI-MPU/sub-16 MiB reserved gaps so Windows Mm never allocates
  // non-paged pool pages into protected/unaligned slivers (0x50 PAGE_FAULT).
  {"UEFI DDR Low",      0x040000000, 0x000c00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"UEFI Stack",        0x040c00000, 0x000040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"CPU Vectors",       0x040c40000, 0x000010000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},
  {"DXE Heap",          0x040c50000, 0x001930000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res 0x042580000",   0x042580000, 0x000310000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DXE Heap",          0x042890000, 0x0053f0000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res 0x047c80000",   0x047c80000, 0x000400000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"Res log/pstore",    0x048080000, 0x000100000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},
  {"Res BL31/crypto",   0x048180000, 0x000480000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x048600000",   0x048600000, 0x007a00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"UEFI FD",           0x050000000, 0x000700000, AddMem, SYS_MEM, SYS_MEM_CAP, BsCode, WRITE_BACK},
  {"Res aee_lk",        0x050700000, 0x000900000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x051000000",   0x051000000, 0x015e00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res 0x066e00000",   0x066e00000, 0x002800000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x069600000",   0x069600000, 0x006a00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res TEE/SSPM",      0x070000000, 0x010200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x080200000",   0x080200000, 0x006e00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res MD/CONSYS/APU", 0x087000000, 0x009000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x090000000",   0x090000000, 0x00f600000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res 0x09f600000",   0x09f600000, 0x000a00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x0a0000000",   0x0a0000000, 0x01b000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res WiFi/VCP/SCP",  0x0bb000000, 0x005000000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x0c0000000",   0x0c0000000, 0x010000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res MD 0xd0000000", 0x0d0000000, 0x00ce00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x0dce00000",   0x0dce00000, 0x010800000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res MD 0xed600000", 0x0ed600000, 0x000a00000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x0ee000000",   0x0ee000000, 0x00a000000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res ADSP/PreFB",    0x0f8000000, 0x0061af000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  // mblock-14-framebuffer: LK scanout base 0xfe1af000, 1088x2412x32bpp x3 layers
  // (0xfe1af000..0xffffefff).
  {"Display Reserved",  0x0fe1af000, 0x001e50000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH_XN},
  {"Res 4G Guard",      0x0fffff000, 0x000001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x100000000",   0x100000000, 0x0bfe00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res dramc",         0x1bfe00000, 0x000200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"DDR 0x1c0000000",   0x1c0000000, 0x169e00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"Res Top CMA",       0x329e00000, 0x016200000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},

  // Register Regions
  {"CPU DVFS", 0x000011B000, 0x00002000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"GIC Distributor", 0x000C000000, 0x000040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"GIC Redistributors", 0x000C040000, 0x000200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Top Ck Gen", 0x0010000000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Infra Cfg AO", 0x0010001000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Pinctrl", 0x0010005000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"AP Mixed", 0x001000C000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"EMI", 0x0010219000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  // MT6895 LVTS MMIO regions used by the ACPI ThermalZones.
  {"LVTS AP", 0x0010315000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"LVTS MCU", 0x0010316000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"WatchDog Timer", 0x001C007000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  // Dual-pipe OVL blocks: left OVL0 0x14002000 / OVL1_2L 0x14004000,
  // right OVL1 0x14402000 / OVL3_2L 0x14404000 (aliases ovl0/ovl4, ovl1/ovl6).
  {"Display OVL", 0x0014002000, 0x00002000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display OVL1_2L", 0x0014004000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display OVL1", 0x0014402000, 0x00002000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display OVL3_2L", 0x0014404000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"UFS Host", 0x00112B0000, 0x00020000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"USB XHCI", 0x0011200000, 0x00010000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PERICFG AO", 0x0011036000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"SPI2", 0x0011012000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"I2C5", 0x0011280000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"I2C6", 0x0011281000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"I2C7", 0x0011D04000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"U2 PHY", 0x0011E40000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  // Mali-G610 GPU block referenced by the DSDT GPU0 device.
  {"GPU", 0x0013000000, 0x00480000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Keypad", 0x001C00E000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PMIF", 0x001C804000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"SPMIMST", 0x001C801000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
};

VOID
GetMemoryMap (
  OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor,
  OUT UINT8                         *MemoryDescriptorCount)
{
  *MemoryDescriptor      = gMemoryDescriptor;
  *MemoryDescriptorCount = ARRAY_SIZE (gMemoryDescriptor);
}
