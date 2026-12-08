#!/bin/bash

#################################################
#   Board Config: DATN RV1106G2 WiFi-to-Ethernet
#################################################
export LF_ORIGIN_BOARD_CONFIG=BoardConfig-SPI_NAND-Buildroot-RV1106G2_WiFi2Eth.mk

# Target CHIP (RV1106G2: 128 MB DDR3L, pin-compatible with RV1106G3)
export RK_CHIP=rv1106

# Reduced CMA for 128 MB RAM without camera/NPU/ISP (down from 66M)
export RK_BOOTARGS_CMA_SIZE="8M"

# Custom PCB Device Tree
export RK_KERNEL_DTS=rv1106g2-wifi2eth.dts

#################################################
#   BOOT_MEDIUM (Winbond W25N02KVZEIR, 256 MB)
#################################################
export RK_BOOT_MEDIUM=spi_nand
export RK_UBOOT_DEFCONFIG_FRAGMENT=rk-sfc.config

# 256 MB SPI NAND partition layout (total ~256M)
export RK_PARTITION_CMD_IN_ENV="256K(env),256K@256K(idblock),512K(uboot),4M(boot),16M(oem),16M(userdata),210M(rootfs)"
export RK_PARTITION_FS_TYPE_CFG=rootfs@IGNORE@ubifs,oem@/oem@ubifs,userdata@/userdata@ubifs

#################################################
#   TARGET_ROOTFS
#################################################
export LF_TARGET_ROOTFS=buildroot
export RK_BUILDROOT_DEFCONFIG=luckfox_pico_defconfig

#################################################
#   Defconfig & Toolchain
#################################################
export RK_ARCH=arm
export RK_TOOLCHAIN_CROSS=arm-rockchip830-linux-uclibcgnueabihf
export RK_MISC=wipe_all-misc.img
export RK_UBOOT_DEFCONFIG=luckfox_rv1106_uboot_defconfig
export RK_KERNEL_DEFCONFIG=luckfox_rv1106_linux_defconfig
export RK_KERNEL_DEFCONFIG_FRAGMENT=rv1106g2-wifi2eth.config

# Disable unused IPC / Camera / RK test features
export RK_ENABLE_ROCKCHIP_TEST=n
export RK_ENABLE_WIFI=n
