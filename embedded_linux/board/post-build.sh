#!/bin/sh
# Post-build hook for DATN RV1106G2 WiFi-to-Ethernet Converter RootFS
set -eu

TARGET_DIR="$1"

# Disable stock Buildroot dnsmasq/dhcpcd init scripts so datn_app + network_sharing.sh
# own wlan0 (STA/AP) and eth0 (DHCP + NAT) deterministically per D-010.
rm -f "${TARGET_DIR}/etc/init.d/S80dnsmasq"
rm -f "${TARGET_DIR}/etc/init.d/S41dhcpcd"

# Ensure persistent userdata mountpoint and runtime dirs exist
mkdir -p "${TARGET_DIR}/userdata" "${TARGET_DIR}/oem" "${TARGET_DIR}/var/run/datn"

# Ensure executable bits on our overlay binaries & scripts
chmod 0755 "${TARGET_DIR}/usr/bin/datn_app"
chmod 0755 "${TARGET_DIR}/usr/bin/network_sharing.sh"
chmod 0755 "${TARGET_DIR}/etc/init.d/S45wifi_aic8800"
chmod 0755 "${TARGET_DIR}/etc/init.d/S99datn"
