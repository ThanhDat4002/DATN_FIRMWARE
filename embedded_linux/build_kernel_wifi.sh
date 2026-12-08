#!/usr/bin/env bash
# Reproducible build script for Linux 5.10.160 kernel + custom RV1106G2 PCB DTB + AIC8800D80 SDIO modules
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
EMB_DIR="${ROOT_DIR}/embedded_linux"
SDK_DIR="${EMB_DIR}/sdk"
KERNEL_SRC="${SDK_DIR}/sysdrv/source/kernel"
KERNEL_OUT="${EMB_DIR}/build/kernel"
AIC_SRC="${EMB_DIR}/drivers/aic8800/src/SDIO/driver_fw/driver/aic8800"
AIC_FW="${EMB_DIR}/drivers/aic8800/src/SDIO/driver_fw/fw/aic8800D80"
OVERLAY_DIR="${EMB_DIR}/rootfs_overlay"
TOOLCHAIN_PREFIX="${SDK_DIR}/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-"
JOBS="$(nproc)"

echo "[1/4] Syncing custom RV1106G2 PCB DTS, kernel config fragment, and BoardConfig..."
cp "${EMB_DIR}/board/rv1106g2-wifi2eth.dts" "${KERNEL_SRC}/arch/arm/boot/dts/"
cp "${EMB_DIR}/board/rv1106g2-wifi2eth.config" "${KERNEL_SRC}/arch/arm/configs/"
cp "${EMB_DIR}/board/BoardConfig-SPI_NAND-Buildroot-RV1106G2_WiFi2Eth.mk" \
   "${SDK_DIR}/project/cfg/BoardConfig_IPC/"

echo "[2/4] Configuring and building Linux 5.10.160 zImage + rv1106g2-wifi2eth.dtb..."
mkdir -p "${KERNEL_OUT}"
make -C "${KERNEL_SRC}" O="${KERNEL_OUT}" ARCH=arm CROSS_COMPILE="${TOOLCHAIN_PREFIX}" \
    luckfox_rv1106_linux_defconfig rv1106g2-wifi2eth.config
make -C "${KERNEL_SRC}" O="${KERNEL_OUT}" ARCH=arm CROSS_COMPILE="${TOOLCHAIN_PREFIX}" \
    zImage rv1106g2-wifi2eth.dtb modules -j"${JOBS}"

KREL="$(cat "${KERNEL_OUT}/include/config/kernel.release")"
echo "Kernel release: ${KREL}"

echo "[3/4] Cross-compiling AIC8800D80 SDIO modules (aic8800_bsp.ko, aic8800_fdrv.ko)..."
make -C "${KERNEL_OUT}" M="${AIC_SRC}" ARCH=arm CROSS_COMPILE="${TOOLCHAIN_PREFIX}" clean
make -C "${KERNEL_OUT}" M="${AIC_SRC}" ARCH=arm CROSS_COMPILE="${TOOLCHAIN_PREFIX}" \
    KCFLAGS="-Wno-unused-function" \
    CONFIG_AIC8800_BTLPM_SUPPORT=n \
    CONFIG_AIC8800_WLAN_SUPPORT=m \
    CONFIG_AIC_WLAN_SUPPORT=m \
    CONFIG_AIC_FW_PATH=/lib/firmware/aic8800D80 \
    CONFIG_OOB=n \
    CONFIG_GPIO_WAKEUP=n \
    CONFIG_USE_5G=y \
    CONFIG_PLATFORM_UBUNTU=y \
    CONFIG_PLATFORM_ROCKCHIP=n \
    CONFIG_PLATFORM_ROCKCHIP2=n \
    -j"${JOBS}" modules

echo "[4/4] Stripping and staging modules + firmware into RootFS overlay..."
MOD_DST="${OVERLAY_DIR}/lib/modules/${KREL}/extra"
FW_DST="${OVERLAY_DIR}/lib/firmware/aic8800D80"
mkdir -p "${MOD_DST}" "${FW_DST}"
cp "${AIC_SRC}/aic8800_bsp/aic8800_bsp.ko" "${AIC_SRC}/aic8800_fdrv/aic8800_fdrv.ko" "${MOD_DST}/"
"${TOOLCHAIN_PREFIX}strip" --strip-unneeded "${MOD_DST}"/*.ko
cp -r "${AIC_FW}"/* "${FW_DST}/"

echo "Done!"
ls -lh "${KERNEL_OUT}/arch/arm/boot/zImage" \
       "${KERNEL_OUT}/arch/arm/boot/dts/rv1106g2-wifi2eth.dtb" \
       "${MOD_DST}"/*.ko
