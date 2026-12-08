#!/usr/bin/env bash
# 1-command SPI NAND flash tool for DATN RV1106G2 PCB (Ubuntu host via SDK Linux_Upgrade_Tool)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EMB_DIR="${ROOT_DIR}/embedded_linux"
IMG_DIR="${EMB_DIR}/images"
TOOL_DIR="${EMB_DIR}/sdk/tools/linux/Linux_Upgrade_Tool"
export PATH="${TOOL_DIR}:${PATH}"
UPGRADE_TOOL="${TOOL_DIR}/upgrade_tool"
RKDOWNLOAD="${TOOL_DIR}/rkdownload.sh"

MODE="update"
DRY_RUN=0

usage() {
    cat <<EOF
Usage: sudo $0 [option]

Options (choose one):
  --update        Flash complete single-file update.img (default, recommended)
  --partitions    Flash all partitions from embedded_linux/images/ via rkdownload.sh
  --boot-only     Flash only boot.img (kernel + rv1106g2-wifi2eth.dtb)
  --rootfs-only   Flash only rootfs.img (UBIFS RootFS)
  --erase         Erase entire Winbond W25N02KV SPI NAND Flash
  --check         Check images and list connected USB MaskROM/Loader RV1106 devices
  --dry-run       Print exact commands without executing USB transfers
  -h, --help      Show this help message

Pre-flight on PCB (T6):
  1. Complete cold continuity & current-limited power checks first!
  2. Hold SW2 (BOOT/Recovery, SARADC_IN0) while plugging USB-C (U4) into PC.
  3. Optional non-root udev rule:
     sudo cp ${TOOL_DIR}/88-rockusb.rules /etc/udev/rules.d/ && sudo udevadm control --reload-rules
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --update)      MODE="update" ;;
        --partitions)  MODE="partitions" ;;
        --boot-only)   MODE="boot-only" ;;
        --rootfs-only) MODE="rootfs-only" ;;
        --erase)       MODE="erase" ;;
        --check)       MODE="check" ;;
        --dry-run)     DRY_RUN=1 ;;
        -h|--help)     usage; exit 0 ;;
        *)             echo "ERROR: Unknown option: $1" >&2; usage; exit 2 ;;
    esac
    shift
done

run_cmd() {
    echo "+ $*"
    if [ "${DRY_RUN}" -eq 0 ]; then
        "$@"
    fi
}

require_file() {
    if [ ! -f "$1" ]; then
        echo "ERROR: Missing required file: $1" >&2
        echo "Hint: Run ./embedded_linux/pack_images.sh first." >&2
        exit 1
    fi
}

if [ ! -x "${UPGRADE_TOOL}" ]; then
    echo "ERROR: upgrade_tool not found at ${UPGRADE_TOOL}" >&2
    exit 1
fi

if [ "${DRY_RUN}" -eq 0 ] && [ "$(id -u)" -ne 0 ] && [ "${MODE}" != "check" ]; then
    echo "WARNING: Running without root privileges. If USB access fails, re-run with sudo or install 88-rockusb.rules." >&2
fi

case "${MODE}" in
    check)
        echo "=== Image Bundle Check (${IMG_DIR}) ==="
        for f in update.img download.bin env.img idblock.img uboot.img boot.img oem.img userdata.img rootfs.img; do
            if [ -f "${IMG_DIR}/${f}" ]; then
                ls -lh "${IMG_DIR}/${f}"
            else
                echo "MISSING: ${IMG_DIR}/${f}"
            fi
        done
        echo "=== Connected Rockchip USB Devices ==="
        run_cmd "${UPGRADE_TOOL}" ld
        ;;
    update)
        require_file "${IMG_DIR}/update.img"
        echo "Flashing complete single-file RV1106G2 SPI NAND image (update.img)..."
        run_cmd "${UPGRADE_TOOL}" uf "${IMG_DIR}/update.img"
        ;;
    partitions)
        require_file "${IMG_DIR}/download.bin"
        require_file "${IMG_DIR}/env.img"
        require_file "${IMG_DIR}/rootfs.img"
        echo "Flashing all partitions from ${IMG_DIR} via rkdownload.sh..."
        run_cmd "${RKDOWNLOAD}" -d "${IMG_DIR}"
        ;;
    boot-only)
        require_file "${IMG_DIR}/download.bin"
        require_file "${IMG_DIR}/env.img"
        require_file "${IMG_DIR}/boot.img"
        echo "Flashing boot.img only (kernel + rv1106g2-wifi2eth.dtb)..."
        run_cmd "${RKDOWNLOAD}" -f "${IMG_DIR}/download.bin" "${IMG_DIR}/env.img" "${IMG_DIR}/boot.img"
        ;;
    rootfs-only)
        require_file "${IMG_DIR}/download.bin"
        require_file "${IMG_DIR}/rootfs.img"
        echo "Flashing rootfs.img only (UBI partition 0x69000@0x12800, preserving /userdata)..."
        run_cmd "${UPGRADE_TOOL}" db "${IMG_DIR}/download.bin"
        run_cmd "${UPGRADE_TOOL}" wl 0x12800 0x69000 "${IMG_DIR}/rootfs.img"
        run_cmd "${UPGRADE_TOOL}" rd
        ;;
    erase)
        require_file "${IMG_DIR}/download.bin"
        echo "Erasing entire Winbond W25N02KV SPI NAND Flash..."
        run_cmd "${RKDOWNLOAD}" -e "${IMG_DIR}/download.bin"
        ;;
esac
