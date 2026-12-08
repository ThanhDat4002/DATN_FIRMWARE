#!/bin/sh
# Target-side bring-up & diagnostic helper for RV1106G2 PCB (run via UART J1 in T6/T7)
set -u

echo "============================================================"
echo " DATN RV1106G2 WiFi-to-Ethernet Bring-up Diagnostic (T6/T7)"
echo "============================================================"

echo "[1] Kernel, SoC & Uptime"
uname -a
cat /proc/device-tree/model 2>/dev/null || true
echo ""
cat /proc/uptime
cat /proc/cmdline

echo ""
echo "[2] Memory & CMA (Target: 128 MB DDR3L, rk_dma_heap_cma=8M)"
free -m
grep -i cma /proc/meminfo 2>/dev/null || true

echo ""
echo "[3] SPI NAND Flash (Winbond W25N02KVZEIR) & UBIFS Mounts"
cat /proc/mtd
mount | grep -E "ubi|userdata|rootfs" || true
df -h / /userdata 2>/dev/null || true

echo ""
echo "[4] SDIO WiFi 6 (BL-M8800DS2 / AIC8800D80) & Modules"
lsmod | grep -E "aic8800" || echo "WARN: aic8800 modules not loaded"
dmesg | grep -iE "mmc|sdio|aic|wlan" | tail -n 25 || true
iw dev 2>/dev/null || true

echo ""
echo "[5] Ethernet (HR911105A FEPHY eth0) & Network Status"
ip -br addr show
ethtool eth0 2>/dev/null | grep -iE "Speed|Duplex|Link detected" || true
/usr/bin/network_sharing.sh status 2>/dev/null || true

echo ""
echo "[6] GPIO Check (SW3=gpio99 Active LOW, ETH_LED0=gpio100, ETH_LED1=gpio101)"
for pin in 99 100 101; do
    if [ ! -d "/sys/class/gpio/gpio${pin}" ]; then
        echo "${pin}" > /sys/class/gpio/export 2>/dev/null || true
    fi
done
if [ -d /sys/class/gpio/gpio99 ]; then
    echo in > /sys/class/gpio/gpio99/direction 2>/dev/null || true
    echo "SW3 (gpio99) raw value (1=released, 0=pressed): $(cat /sys/class/gpio/gpio99/value)"
fi

if [ "${1:-}" = "--blink-leds" ]; then
    echo "Blinking ETH_LED0 (gpio100) then ETH_LED1 (gpio101) — verify physical RJ45 LED colors!"
    for pin in 100 101; do
        echo out > "/sys/class/gpio/gpio${pin}/direction" 2>/dev/null || true
        echo "  -> GPIO ${pin} ON (2s)..."
        echo 1 > "/sys/class/gpio/gpio${pin}/value"
        sleep 2
        echo 0 > "/sys/class/gpio/gpio${pin}/value"
        sleep 1
    done
fi

echo ""
echo "[7] Application Service Status (datn_app)"
ps | grep -E "datn_app|wpa_supplicant|hostapd|dnsmasq" | grep -v grep || true
tail -n 20 /var/log/datn_app.log 2>/dev/null || echo "(no /var/log/datn_app.log yet)"

echo ""
echo "Diagnostic finished. Tip: run '$0 --blink-leds' to identify RJ45 LED0/LED1 colors."
