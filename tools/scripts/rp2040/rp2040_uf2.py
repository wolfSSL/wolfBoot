#!/usr/bin/env python3
"""
rp2040_uf2.py - RP2040 image helper for wolfBoot (no pico-sdk or picotool).

Convert a flat binary to a UF2 file for the BOOTSEL mass-storage loader:

    rp2040_uf2.py uf2 factory.bin factory.uf2 [--base 0x10000000]

An image for the start of flash (the default base) must begin with a second
stage whose checksum is correct, because the boot ROM will not run it
otherwise; the conversion fails if it does not.

Print (and check) the checksum of the 256-byte second-stage boot at the
start of a wolfBoot image. After editing the boot2 code in
hal/boards/w5100s_evb_pico/boot2.c put the printed value in its
final .word:

    rp2040_uf2.py boot2-crc wolfboot.bin
"""
import struct
import sys

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY = 0x00002000
UF2_FAMILY_RP2040 = 0xE48BFF56
UF2_PAYLOAD = 256
BOOT2_SIZE = 256
FLASH_BASE = 0x10000000


def crc32_mpeg2(data):
    """CRC-32, polynomial 0x04C11DB7, init 0xFFFFFFFF, not reflected."""
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte << 24
        for _ in range(8):
            if crc & 0x80000000:
                crc = ((crc << 1) ^ 0x04C11DB7) & 0xFFFFFFFF
            else:
                crc = (crc << 1) & 0xFFFFFFFF
    return crc


def boot2_crc(image):
    """Return (computed, stored) checksum of the boot2 at the image start."""
    if len(image) < BOOT2_SIZE:
        raise SystemExit("image is shorter than boot2")
    want = crc32_mpeg2(image[:BOOT2_SIZE - 4])
    have = struct.unpack('<I', image[BOOT2_SIZE - 4:BOOT2_SIZE])[0]
    return want, have


def cmd_uf2(args):
    base = FLASH_BASE
    if '--base' in args:
        i = args.index('--base')
        try:
            base = int(args[i + 1], 0)
        except (IndexError, ValueError):
            raise SystemExit("--base needs an address, e.g. 0x10000000")
        del args[i:i + 2]
    if len(args) != 2:
        raise SystemExit(__doc__)
    with open(args[0], 'rb') as f:
        data = f.read()
    if base % UF2_PAYLOAD:
        raise SystemExit("base must be a multiple of %d" % UF2_PAYLOAD)
    if base == FLASH_BASE:
        want, have = boot2_crc(data)
        if want != have:
            raise SystemExit("boot2 crc is 0x%08X, image has 0x%08X: the "
                             "boot ROM would not run this image" %
                             (want, have))
    if len(data) % UF2_PAYLOAD:
        data += b'\xff' * (UF2_PAYLOAD - len(data) % UF2_PAYLOAD)
    blocks = len(data) // UF2_PAYLOAD
    out = bytearray()
    for n in range(blocks):
        payload = data[n * UF2_PAYLOAD:(n + 1) * UF2_PAYLOAD]
        out += struct.pack('<IIIIIIII', UF2_MAGIC_START0, UF2_MAGIC_START1,
                           UF2_FLAG_FAMILY, base + n * UF2_PAYLOAD,
                           UF2_PAYLOAD, n, blocks, UF2_FAMILY_RP2040)
        out += payload + bytes(476 - UF2_PAYLOAD)
        out += struct.pack('<I', UF2_MAGIC_END)
    with open(args[1], 'wb') as f:
        f.write(out)
    print("wrote %s: %d blocks at 0x%08x" % (args[1], blocks, base))


def cmd_boot2_crc(args):
    if len(args) != 1:
        raise SystemExit(__doc__)
    with open(args[0], 'rb') as f:
        boot2 = f.read(BOOT2_SIZE)
    want, have = boot2_crc(boot2)
    print("boot2 crc 0x%08X, image has 0x%08X: %s" %
          (want, have, "OK" if want == have else "MISMATCH"))
    if want != have:
        sys.exit(1)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    if sys.argv[1] == 'uf2':
        cmd_uf2(sys.argv[2:])
    elif sys.argv[1] == 'boot2-crc':
        cmd_boot2_crc(sys.argv[2:])
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
