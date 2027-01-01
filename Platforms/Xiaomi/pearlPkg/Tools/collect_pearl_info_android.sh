#!/bin/sh
# Pearl (Redmi Note 12T Pro, MT6895/MT6896) read-only hardware collector for
# Android / recovery / Linux shell.  Prints to stdout only; redirect to a file:
#   sh collect_pearl_info_android.sh > /sdcard/pearl-info.txt
# No partitions, firmware, sysfs values or kernel parameters are written.

set -u

section() {
  echo
  echo "======================================================================"
  echo "== $1"
  echo "======================================================================"
}

run() {
  echo
  echo "--- $1 ---"
  shift
  "$@" 2>&1 || echo "(command failed)"
}

file_or_missing() {
  if [ -e "$1" ]; then
    echo
    echo "--- FILE $1 ---"
    cat "$1" 2>&1 || echo "(read failed)"
  else
    echo
    echo "MISSING: $1"
  fi
}

echo "PEARL READ-ONLY HARDWARE REPORT (Android/Linux shell)"
echo "Generated: $(date 2>/dev/null || echo unknown)"
echo "Kernel: $(uname -a 2>/dev/null || echo unknown)"
echo "No system state is modified; only reads are issued."

section "PRODUCT / SOC PROPERTIES"
for prop in \
  ro.product.device ro.product.model ro.product.name ro.product.manufacturer \
  ro.board.platform ro.vendor.soc.model ro.soc.manufacturer \
  ro.boot.hardware ro.boot.slot_suffix ro.boot.verifiedbootstate \
  ro.build.display.id ro.build.fingerprint; do
  val="$(getprop "$prop" 2>/dev/null || true)"
  echo "$prop=$val"
done

section "CPU / MEMORY"
run "cpuinfo" cat /proc/cpuinfo
run "meminfo (head)" sh -c 'head -40 /proc/meminfo 2>/dev/null'
run "iomem reserved summary" sh -c "grep -i -E 'reserved|consys|8e500000|bd000000|fe14f000|wifi|framebuffer' /proc/iomem 2>/dev/null | head -80"

section "DEVICE TREE MODEL / COMPATIBLE"
file_or_missing /sys/firmware/devicetree/base/model
file_or_missing /sys/firmware/devicetree/base/compatible

section "DISPLAY / BACKLIGHT"
run "leds" sh -c 'ls -l /sys/class/leds 2>/dev/null'
for led in /sys/class/leds/lcd-backlight; do
  if [ -d "$led" ]; then
    echo
    echo "--- $led ---"
    for f in brightness max_brightness max_hw_brightness; do
      if [ -r "$led/$f" ]; then
        echo "$f=$(cat "$led/$f" 2>/dev/null)"
      else
        echo "$f=(absent/unreadable)"
      fi
    done
  fi
done
run "drm cards" sh -c 'ls -l /sys/class/drm 2>/dev/null'
run "framebuffer info" sh -c 'for f in /sys/class/graphics/fb0/virtual_size /sys/class/graphics/fb0/stride /sys/class/graphics/fb0/bits_per_pixel; do [ -r "$f" ] && echo "$f=$(cat "$f")"; done'

section "TOUCH / INPUT"
run "input devices" cat /proc/bus/input/devices
run "touch input nodes" sh -c 'ls -l /sys/class/input 2>/dev/null'
run "SPI/I2C device lists" sh -c 'ls -l /sys/bus/spi/devices 2>/dev/null; ls -l /sys/bus/i2c/devices 2>/dev/null'
run "dmesg touch/novatek/panel lines" sh -c "dmesg 2>/dev/null | grep -i -E 'novatek|nt36672|touch|lm36273|gate_ic|backlight' | tail -120"

section "BATTERY / CHARGER"
run "power supplies" sh -c 'ls -l /sys/class/power_supply 2>/dev/null'
for ps in /sys/class/power_supply/*; do
  [ -d "$ps" ] || continue
  echo
  echo "--- $ps/uevent ---"
  cat "$ps/uevent" 2>/dev/null || true
done
run "dmesg battery/charger lines" sh -c "dmesg 2>/dev/null | grep -i -E 'bq28z610|mt6375|battery|charger|mt6363|mt6368' | tail -120"

section "STORAGE / USB"
run "block devices" sh -c 'ls -l /dev/block 2>/dev/null | head -80'
run "ufs scsi devices" sh -c 'for d in /sys/bus/scsi/devices/*; do [ -d "$d" ] || continue; echo "== $d"; cat "$d/model" "$d/vendor" "$d/type" 2>/dev/null; done | head -80'
run "usb controllers" sh -c 'ls -l /sys/bus/platform/drivers/xhci-mtk 2>/dev/null; ls -l /sys/bus/usb/devices 2>/dev/null'

section "WI-FI / CONNECTIVITY"
run "wifi/connectivity nodes" sh -c 'ls -l /sys/class/ieee80211 /sys/kernel/debug/ieee80211 2>/dev/null; ls -l /sys/bus/platform/devices/*18000000* 2>/dev/null'
run "wifi driver and firmware files" sh -c 'ls -l /vendor/firmware 2>/dev/null | grep -i -E "wifi|wlan|conn|mt6635|mt6895|patch|ram" | head -80'
run "dmesg wifi/consys lines" sh -c "dmesg 2>/dev/null | grep -i -E 'wifi|wlan|connsys|consys|mt6635|mt6639|connectivity' | tail -160"

section "KEYS"
run "dmesg key lines" sh -c "dmesg 2>/dev/null | grep -i -E 'keypad|mt6363|mt6363keys|volume|kpd' | tail -80"
run "input event key nodes" sh -c 'grep -A4 -B1 -i -E "gpio-keys|mtk-kpd|mt6363|key" /proc/bus/input/devices 2>/dev/null | head -100'

section "NOTES"
echo
echo "Pearl reference expectations (from stock DT / Pearl-XNU):"
echo "  SoC      : MT6896 (Dimensity 8200-Ultra), not Dimensity 8100 (rubens)."
echo "  Display  : 1080x2460 IPS LCD, pitch 1088/stride 4352, FB base 0xfe14f000."
echo "  Backlight: LM36273 on I2C6 0x11281000 addr 0x11; brightness regs 0x04/0x05."
echo "  Touch    : Novatek NT36672E/NT36672C on SPI2 0x11012000, GPIO109..112, IRQ GPIO135."
echo "  Battery  : BQ28Z610 on I2C7 0x11D04000 addr 0x55 + MT6375 on I2C5 0x11280000 addr 0x34."
echo "  Wi-Fi    : CONNSYS EMI 0x8e500000/8MiB, WLAN DMA 0xbd000000/20MiB."
echo "  Buttons  : KPD bit0 = Volume Down; MT6363 TOPSTATUS bit3 = Volume Up, bit1 = Power."
echo "No system state was modified."
