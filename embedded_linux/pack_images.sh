#!/usr/bin/env bash
# Package complete flash-ready SPI NAND image bundle for DATN RV1106G2 (Winbond W25N02KVZEIR 256 MB)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EMB_DIR="${ROOT_DIR}/embedded_linux"
SDK_DIR="${EMB_DIR}/sdk"
UBOOT_DIR="${SDK_DIR}/sysdrv/source/uboot/u-boot"
KERNEL_OUT="${EMB_DIR}/build/kernel"
BR_OUT="${EMB_DIR}/build/buildroot-2023.02.6/output"
IMG_DIR="${EMB_DIR}/images"
MKFS_UBIFS="${SDK_DIR}/sysdrv/tools/pc/mtd-utils/mkfs.ubifs"
UBINIZE="${SDK_DIR}/sysdrv/tools/pc/mtd-utils/ubinize"
FAKEROOT_BIN="${BR_OUT}/host/bin/fakeroot"
MKENVIMAGE="${UBOOT_DIR}/tools/mkenvimage"

mkdir -p "${IMG_DIR}"

make_ubi_part() {
    local src_dir="$1"
    local vol_name="$2"
    local part_mb="$3"
    local out_img="${IMG_DIR}/${vol_name}.img"

    # Winbond W25N02KVZEIR geometry:
    # Page size (min I/O) = 2048 bytes (2 KB)
    # Physical eraseblock = 131072 bytes (128 KB = 0x20000)
    # Logical eraseblock  = 131072 - 2*2048 = 126976 bytes (0x1f000)
    local min_io=2048
    local peb_size=131072
    local leb_size=126976
    local max_leb_cnt=$(( (part_mb * 1024 * 1024) / leb_size ))

    local tmp_dir="${EMB_DIR}/build/ubi_tmp_${vol_name}"
    rm -rf "${tmp_dir}"
    mkdir -p "${tmp_dir}"

    local ubifs_img="${tmp_dir}/${vol_name}.ubifs"
    local ubinize_cfg="${tmp_dir}/${vol_name}_ubinize.cfg"
    local fake_script="${tmp_dir}/run_fake.sh"

    cat > "${ubinize_cfg}" <<EOF
[ubifs]
mode=ubi
vol_id=0
vol_type=dynamic
vol_name=${vol_name}
vol_alignment=1
vol_flags=autoresize
image=${ubifs_img}
EOF

    cat > "${fake_script}" <<EOF
#!/bin/sh
set -e
chown -h -R 0:0 "${src_dir}"
"${MKFS_UBIFS}" -x lzo -e ${leb_size} -m ${min_io} -c ${max_leb_cnt} -d "${src_dir}" -F -o "${ubifs_img}"
"${UBINIZE}" -o "${out_img}" -m ${min_io} -p ${peb_size} "${ubinize_cfg}"
EOF
    chmod 0755 "${fake_script}"

    FAKEROOTDONTTRYCHOWN=1 "${FAKEROOT_BIN}" -- "${fake_script}"
    rm -rf "${tmp_dir}"
}

echo "[1/5] Copying USB loader, SPL/idblock, U-Boot, and kernel FIT boot.img..."
cp -v "${UBOOT_DIR}"/rv1106_download_v*.bin "${IMG_DIR}/download.bin"
cp -v "${UBOOT_DIR}"/rv1106_idblock_v*.img "${IMG_DIR}/idblock.img"
cp -v "${UBOOT_DIR}/uboot.img" "${IMG_DIR}/uboot.img"
cp -v "${KERNEL_OUT}/boot.img" "${IMG_DIR}/boot.img"

echo "[2/5] Generating U-Boot env.img (256 KB, CMA=8M, W25N02KV 256 MB partition layout)..."
cat > "${IMG_DIR}/env.txt" <<'EOF'
mtdparts=spi-nand0:256K(env),256K@256K(idblock),512K(uboot),4M(boot),16M(oem),16M(userdata),210M(rootfs)
sys_bootargs=root=ubi0:rootfs rootfstype=ubifs ubi.mtd=6 rk_dma_heap_cma=8M
EOF
"${MKENVIMAGE}" -s 0x40000 -p 0x0 -o "${IMG_DIR}/env.img" "${IMG_DIR}/env.txt"

echo "[3/5] Extracting Buildroot rootfs.tar and building UBIFS rootfs.img (210 MB, 2KB page / 128KB block)..."
STAGE_ROOTFS="${EMB_DIR}/build/rootfs_stage"
rm -rf "${STAGE_ROOTFS}"
mkdir -p "${STAGE_ROOTFS}"
tar xf "${BR_OUT}/images/rootfs.tar" -C "${STAGE_ROOTFS}"
make_ubi_part "${STAGE_ROOTFS}" rootfs 210

echo "[4/5] Building clean UBIFS userdata.img (16 MB) and oem.img (16 MB)..."
EMPTY_DIR="${EMB_DIR}/build/empty_part"
rm -rf "${EMPTY_DIR}"
mkdir -p "${EMPTY_DIR}"
make_ubi_part "${EMPTY_DIR}" userdata 16
make_ubi_part "${EMPTY_DIR}" oem 16

echo "[5/6] Packaging single-file Rockchip RV1106 update.img..."
rm -f "${IMG_DIR}/update.img"
"${SDK_DIR}/tools/linux/Linux_Pack_Firmware/mk-update_pack.sh" -id rv1106 -i "${IMG_DIR}"

echo "[6/6] Writing SocToolKit / upgrade_tool flash partition table..."
cat > "${IMG_DIR}/flash_partition_table.txt" <<'EOF'
# DATN RV1106G2 WiFi-to-Ethernet Converter — Winbond W25N02KVZEIR (256 MB SPI NAND)
# Flash offsets (hex byte offset for SocToolKit / rkdeveloptool):
#
# Partition  | Offset       | Size    | Image file
# -----------|--------------|---------|----------------
# Loader     | USB MaskROM  | -       | download.bin
# env        | 0x00000000   | 256 KB  | env.img
# idblock    | 0x00040000   | 256 KB  | idblock.img
# uboot      | 0x00080000   | 512 KB  | uboot.img
# boot       | 0x00100000   | 4 MB    | boot.img
# oem        | 0x00500000   | 16 MB   | oem.img
# userdata   | 0x01500000   | 16 MB   | userdata.img
# rootfs     | 0x02500000   | 210 MB  | rootfs.img
EOF

echo "=== SPI NAND Image Bundle Ready in ${IMG_DIR} ==="
ls -lh "${IMG_DIR}"
