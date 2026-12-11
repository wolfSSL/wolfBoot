#!/bin/bash
# Wrap wolfboot.bin in the i.MX 6 boot ROM header (IVT, boot data, DCD) so the
# ROM loads it into DDR at 0x87800000, from SD byte 0x400 or over USB (SDP).
#
# Usage: tools/scripts/imx6sl/mkimx.sh [wolfboot.bin] [wolfboot.imx]
# Needs mkimage from U-Boot (Debian/Ubuntu package u-boot-tools).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
IN=${1:-wolfboot.bin}
OUT=${2:-wolfboot.imx}
ENTRY=0x87800000

command -v mkimage >/dev/null || { echo "mkimage not found (u-boot-tools)" >&2; exit 1; }
mkimage -n "$HERE/imx6sl_dcd.cfg" -T imximage -e "$ENTRY" -d "$IN" "$OUT"
