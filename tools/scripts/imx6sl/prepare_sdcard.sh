#!/bin/bash
# Lay out an i.MX 6SoloLite wolfBoot SD card.
#
# The boot ROM reads its image from byte 0x400 of the card, which is where a
# GPT keeps its partition entries, so the card is MBR-partitioned:
#   0x400            wolfboot.imx (raw, before the first partition)
#   p1   64 MiB      signed image A (BOOT_PART_A=0)
#   p2   64 MiB      signed image B (BOOT_PART_B=1)
#
# Usage:
#   sudo tools/scripts/imx6sl/prepare_sdcard.sh /dev/sdX [image_A] [image_B]
# The images default to test-app/image_v1_signed.bin for both partitions.
# Everything on the card is lost.
set -euo pipefail
DEV=${1:?usage: $0 /dev/sdX [image_A] [image_B]}
IMG_A=${2:-test-app/image_v1_signed.bin}
IMG_B=${3:-$IMG_A}
IMX=${IMX:-wolfboot.imx}

[ -b "$DEV" ] || { echo "$DEV is not a block device" >&2; exit 1; }
[ "$(lsblk -dno TYPE "$DEV")" = "disk" ] || \
    { echo "$DEV is not a whole disk (pass /dev/sdX, not a partition)" >&2; exit 1; }
for f in "$IMX" "$IMG_A" "$IMG_B"; do
    [ -f "$f" ] || { echo "missing $f" >&2; exit 1; }
done
if [ "$(stat -c %s "$IMX")" -gt $(( (8 * 1024 * 1024) - 1024 )) ]; then
    echo "$IMX does not fit before the first partition" >&2; exit 1
fi
for f in "$IMG_A" "$IMG_B"; do
    if [ "$(stat -c %s "$f")" -gt $(( 64 * 1024 * 1024 )) ]; then
        echo "$f does not fit a 64 MiB slot" >&2; exit 1
    fi
done

for name in $(lsblk -lnpo NAME,TYPE "$DEV" | awk '$2 == "part" { print $1 }'); do
    while findmnt -rn -S "$name" >/dev/null; do
        umount "$name" || { echo "cannot unmount $name" >&2; exit 1; }
    done
done

sfdisk --wipe always "$DEV" <<SFDISK
label: dos
start=8MiB, size=64MiB, type=83
start=72MiB, size=64MiB, type=83
SFDISK
partprobe "$DEV" 2>/dev/null || true

# udev creates the partition nodes some time after the table is read back
PARTS=()
for _ in 1 2 3 4 5; do
    sleep 1
    mapfile -t PARTS < <(lsblk -lnpo NAME,TYPE "$DEV" | \
        awk '$2 == "part" { print $1 }' | sort -V)
    [ "${#PARTS[@]}" -eq 2 ] && [ -b "${PARTS[0]}" ] && [ -b "${PARTS[1]}" ] && break
done
[ "${#PARTS[@]}" -eq 2 ] && [ -b "${PARTS[0]}" ] && [ -b "${PARTS[1]}" ] || \
    { echo "expected 2 partitions on $DEV, found: ${PARTS[*]:-none}" >&2; exit 1; }

dd if="$IMX" of="$DEV" bs=512 seek=2 conv=fsync status=none
dd if="$IMG_A" of="${PARTS[0]}" bs=1M conv=fsync status=none
dd if="$IMG_B" of="${PARTS[1]}" bs=1M conv=fsync status=none
sync
echo "wolfboot.imx at 0x400, A=$IMG_A, B=$IMG_B written to $DEV"
