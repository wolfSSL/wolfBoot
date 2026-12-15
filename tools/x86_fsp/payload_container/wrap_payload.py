#!/usr/bin/env python3
"""
Wrap an ELF or Linux bzImage in the example payload container parsed by
payload_unwrap_hook.c. Sign the output with the wolfBoot sign tool as usual.

  wrap_payload.py image.elf image_wrapped.bin
  wrap_payload.py --header-size 50 --trailer-size 32 image.elf out.bin
  wrap_payload.py --magic XXXX image.elf bad.bin    (negative test input)
"""
import argparse
import struct
import sys

MAGIC = b"WPCT"
VERSION = 1
HDR_MIN = 16
TYPE_ELF = 1
TYPE_LINUX = 2


def main():
    parser = argparse.ArgumentParser(description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input")
    parser.add_argument("output")
    parser.add_argument("--header-size", type=int, default=64,
        help="payload offset, metadata fills the gap (default 64)")
    parser.add_argument("--trailer-size", type=int, default=0,
        help="bytes appended after the payload (default 0)")
    parser.add_argument("--magic", default=MAGIC.decode(),
        help="override the 4-byte magic (for negative tests)")
    args = parser.parse_args()

    if not HDR_MIN <= args.header_size <= 0xFFFF:
        sys.exit("header size must be %d..65535" % HDR_MIN)
    if args.trailer_size < 0:
        sys.exit("trailer size must not be negative")
    magic = args.magic.encode()
    if len(magic) != 4:
        sys.exit("magic must be 4 bytes")

    with open(args.input, "rb") as f:
        payload = f.read()
    ptype = TYPE_ELF if payload[:4] == b"\x7fELF" else TYPE_LINUX

    hdr = magic + struct.pack("<HHII", VERSION, args.header_size,
                              len(payload), ptype)
    hdr += b"\x00" * (args.header_size - len(hdr))
    with open(args.output, "wb") as f:
        f.write(hdr + payload + b"\xff" * args.trailer_size)
    print("%s: %d byte %s payload at offset %d" % (args.output, len(payload),
          "ELF" if ptype == TYPE_ELF else "Linux", args.header_size))


if __name__ == "__main__":
    main()
