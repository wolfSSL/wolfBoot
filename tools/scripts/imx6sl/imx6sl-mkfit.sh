#!/bin/bash
# imx6sl-mkfit.sh - build and sign the FIT (zImage plus device tree,
# hal/imx6sl.its) wolfBoot boots on the i.MX 6SoloLite.
#
#   tools/scripts/imx6sl/imx6sl-mkfit.sh <zImage> <version> <key.der> <board.dtb>
#
# Output: imx6sl-fitImage_v<version>_signed.bin in the wolfBoot root. Write it
# to MBR partition 1 or 2 of the SD card (config/examples/imx6sl_sdcard.config).
set -e
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
USAGE="usage: $0 <zImage> <version> <key.der> <board.dtb>"
KERNEL="${1:?$USAGE}"
VERSION="${2:?$USAGE}"
KEY="${3:?$USAGE}"
DTB="${4:?$USAGE}"
ITS="$ROOT/hal/imx6sl.its"
SIGN_OPTS="${SIGN_OPTS:---ecc384 --sha384}"
# The kernel loads at 0x80800000 (hal/imx6sl.its), below the FIT staged at
# WOLFBOOT_LOAD_ADDRESS 0x82000000
KERNEL_MAX=$(( 0x82000000 - 0x80800000 ))
export IMAGE_HEADER_SIZE="${IMAGE_HEADER_SIZE:-1024}"

[ -f "$KERNEL" ] || { echo "!! kernel not found: $KERNEL"; exit 1; }
[ "$(stat -L -c %s "$KERNEL")" -le "$KERNEL_MAX" ] || \
    { echo "!! $KERNEL is larger than $KERNEL_MAX bytes and would overwrite the staged FIT"; exit 1; }
[ -f "$DTB" ] || { echo "!! dtb not found: $DTB"; exit 1; }
[ -f "$KEY" ] || { echo "!! signing key not found: $KEY"; exit 1; }
KEY="$(cd "$(dirname "$KEY")" && pwd)/$(basename "$KEY")"
command -v mkimage >/dev/null || { echo "!! mkimage not found (u-boot-tools)"; exit 1; }

[ "$KERNEL" -ef "$ROOT/zImage" ] || cp -L "$KERNEL" "$ROOT/zImage"
[ "$DTB" -ef "$ROOT/imx6sl.dtb" ] || cp -L "$DTB" "$ROOT/imx6sl.dtb"
echo "== building FIT ($ITS) =="
mkimage -f "$ITS" "$ROOT/imx6sl-fitImage" >/dev/null
echo "== signing the FIT (v$VERSION, $SIGN_OPTS) =="
( cd "$ROOT" && ./tools/keytools/sign $SIGN_OPTS imx6sl-fitImage "$KEY" "$VERSION" >/dev/null )
OUT="$ROOT/imx6sl-fitImage_v${VERSION}_signed.bin"
[ -f "$OUT" ] || { echo "!! signing failed"; exit 1; }
ls -l "$OUT"
