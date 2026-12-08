#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OVERLAY_DIR="$PROJECT_ROOT/embedded_linux/rootfs_overlay"
BINARY_PATH="${1:-$PROJECT_ROOT/build_arm/datn_app.stripped}"

if [ ! -x "$BINARY_PATH" ]; then
    echo "ERROR: Binary not found or not executable: $BINARY_PATH" >&2
    echo "Hint: Cross-compile first with: make arm" >&2
    exit 1
fi

mkdir -p "$OVERLAY_DIR/usr/bin"
mkdir -p "$OVERLAY_DIR/usr/share/datn/static"
mkdir -p "$OVERLAY_DIR/etc/datn"
mkdir -p "$OVERLAY_DIR/etc/init.d"

cp "$BINARY_PATH" "$OVERLAY_DIR/usr/bin/datn_app"
chmod 0755 "$OVERLAY_DIR/usr/bin/datn_app"

cp "$PROJECT_ROOT/scripts/network_sharing.sh" "$OVERLAY_DIR/usr/bin/network_sharing.sh"
chmod 0755 "$OVERLAY_DIR/usr/bin/network_sharing.sh"

chmod 0755 "$OVERLAY_DIR/etc/init.d/S45wifi_aic8800"
chmod 0755 "$OVERLAY_DIR/etc/init.d/S99datn"

cp -r "$PROJECT_ROOT/web_interface/static/." "$OVERLAY_DIR/usr/share/datn/static/"

echo "Packed RootFS overlay at: $OVERLAY_DIR"
echo "Binary info:"
file "$OVERLAY_DIR/usr/bin/datn_app"
