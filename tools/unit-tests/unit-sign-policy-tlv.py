#!/usr/bin/env python3
# unit-sign-policy-tlv.py
#
# The sign tool's --security-version and --revoke-keys options write the
# 4-byte little-endian HDR_SECURITY_VERSION (0x37) and HDR_KEY_REVOKE (0x36)
# TLVs, refuse a value that does not fit 32 bits, and refuse a second TLV
# with either tag (the option twice, or alongside --custom-tlv).
#
# Copyright (C) 2026 wolfSSL Inc.
#
# This file is part of wolfBoot.
#
# wolfBoot is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.
#
# wolfBoot is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

import os
import subprocess
import sys
import tempfile

HDR_PADDING = 0xFF
HDR_KEY_REVOKE = 0x36
HDR_SECURITY_VERSION = 0x37

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(THIS_DIR, "..", ".."))
SIGN = os.path.join(ROOT, "tools", "keytools", "sign")
NAME = "unit-sign-policy-tlv"


def skip(msg):
    print("SKIP %s: %s" % (NAME, msg))
    sys.exit(0)

def find_tlv_bytes(data, want_type, scan_end):
    """Return raw value bytes for a TLV entry (mirrors wolfBoot_find_header)."""
    p = 8  # skip 4-byte magic + 4-byte image size
    while p + 4 <= scan_end:
        htype = data[p] | (data[p + 1] << 8)
        if htype == 0:
            break
        if data[p] == HDR_PADDING or (p & 1) != 0:
            p += 1
            continue
        length = data[p + 2] | (data[p + 3] << 8)
        if htype == want_type:
            if p + 4 + length > scan_end:
                return None
            return bytes(data[p + 4:p + 4 + length])
        p += 4 + length
    return None


def ensure_sign():
    if os.path.exists(SIGN):
        return True
    try:
        subprocess.run(["make", "sign"],
                       cwd=os.path.join(ROOT, "tools", "keytools"),
                       check=True, capture_output=True, text=True)
    except (subprocess.CalledProcessError, OSError):
        return False
    return os.path.exists(SIGN)


def make_ed25519_key(path):
    """Write a 64-byte raw ed25519 key (seed + public) as expected by sign."""
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import \
            Ed25519PrivateKey
        from cryptography.hazmat.primitives import serialization
    except Exception:
        return False
    seed = b"\x42" * 32
    sk = Ed25519PrivateKey.from_private_bytes(seed)
    pub = sk.public_key().public_bytes(serialization.Encoding.Raw,
                                        serialization.PublicFormat.Raw)
    with open(path, "wb") as f:
        f.write(seed + pub)
    return True


def sign(work, image, key, opts):
    signed = image.replace(".bin", "_v1_signed.bin")
    if os.path.exists(signed):
        os.remove(signed)
    cmd = [SIGN, "--ed25519", "--sha256"] + opts + [image, key, "1"]
    r = subprocess.run(cmd, cwd=work, capture_output=True, text=True)
    if r.returncode != 0 or not os.path.exists(signed):
        return None
    with open(signed, "rb") as f:
        return f.read(512)


def le32(v):
    return bytes([v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF,
                  (v >> 24) & 0xFF])


GOOD = [
    (["--security-version", "3"], {HDR_SECURITY_VERSION: le32(3)}),
    (["--revoke-keys", "0x80000001"], {HDR_KEY_REVOKE: le32(0x80000001)}),
    (["--security-version", "4294967295", "--revoke-keys", "0x6"],
     {HDR_SECURITY_VERSION: le32(0xFFFFFFFF), HDR_KEY_REVOKE: le32(0x6)}),
]

BAD = [
    ["--security-version", "0x100000000"],
    ["--security-version", "0x"],
    ["--revoke-keys", "0x"],
    ["--security-version", "-1"],
    ["--revoke-keys", "abc"],
    ["--revoke-keys", "0x1z"],
    ["--security-version", "1", "--security-version", "2"],
    ["--revoke-keys", "0x1", "--custom-tlv", "0x36", "4", "0x2"],
]


def main():
    if not ensure_sign():
        skip("could not build tools/keytools/sign")

    failures = []
    with tempfile.TemporaryDirectory() as work:
        key = os.path.join(work, "priv.der")
        if not make_ed25519_key(key):
            skip("python cryptography module not available")
        image = os.path.join(work, "image.bin")
        with open(image, "wb") as f:
            f.write(bytes(range(256)) * 8)

        for opts, want in GOOD:
            data = sign(work, image, key, opts)
            if data is None:
                failures.append("%s: sign failed" % " ".join(opts))
                continue
            for tag, expected in want.items():
                got = find_tlv_bytes(data, tag, len(data))
                if got != expected:
                    failures.append("%s: tag 0x%02x got %s, want %s" % (
                        " ".join(opts), tag,
                        None if got is None else got.hex(), expected.hex()))
        for opts in BAD:
            if sign(work, image, key, opts) is not None:
                failures.append("%s: accepted" % " ".join(opts))

    if failures:
        for msg in failures:
            print("FAIL %s: %s" % (NAME, msg))
        sys.exit(1)
    print("%s: OK" % NAME)
    sys.exit(0)


if __name__ == "__main__":
    main()
