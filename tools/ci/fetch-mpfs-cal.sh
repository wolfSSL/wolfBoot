#!/bin/sh
# fetch-mpfs-cal.sh -- fetch Microchip's PolarFire SoC user-crypto (CAL)
# headers and archive, services/crypto of hart-software-services, at a pinned
# release, for the MPFS_ATHENA builds (MPFS_ATHENA_CAL_DIR=<dir>/services/crypto).
#
# usage: tools/ci/fetch-mpfs-cal.sh [dir]   (default: tools/ci/mpfs_cal)

set -e

OUT="${1:-tools/ci/mpfs_cal}"

if [ -e "$OUT" ]; then
    echo "$OUT already exists" >&2
    exit 1
fi
git -c advice.detachedHead=false clone -q --depth 1 --branch v2026.10 \
    --filter=blob:none --sparse \
    https://github.com/polarfire-soc/hart-software-services "$OUT"
git -C "$OUT" sparse-checkout set services/crypto
