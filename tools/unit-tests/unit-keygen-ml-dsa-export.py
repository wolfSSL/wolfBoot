#!/usr/bin/env python3
# unit-keygen-ml-dsa-export.py
#
# Tests the raw public key export of the C keygen tool
# (tools/keytools/keygen.c) for ML-DSA. The level is read from the
# environment at run time, and may differ from the level which the tool was
# built for. The exported file must have exactly the public key of that
# level, which is also the end of the private key file.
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

# Public and private key sizes of each ML-DSA level (FIPS 204, Table 2)
KEY_SIZES = {2: (1312, 2560), 3: (1952, 4032), 5: (2592, 4896)}

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(THIS_DIR, "..", ".."))
KEYTOOLS = os.path.join(ROOT, "tools", "keytools")
KEYGEN = os.path.join(KEYTOOLS, "keygen")


def build_keygen():
    # Always run make: it rebuilds keygen if its sources changed.
    try:
        res = subprocess.run(["make", "keygen"], cwd=KEYTOOLS,
                             stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True)
    except OSError as e:
        return str(e)
    if res.returncode != 0:
        return res.stdout
    return None


def check_level(level):
    pub_size, priv_size = KEY_SIZES[level]

    with tempfile.TemporaryDirectory() as tmp:
        os.mkdir(os.path.join(tmp, "src"))
        res = subprocess.run(
            [KEYGEN, "--ml_dsa", "--exportpubkey", "-g", "raw.key"],
            cwd=tmp, env=dict(os.environ, ML_DSA_LEVEL=str(level)),
            capture_output=True, text=True)
        if res.returncode != 0:
            return "keygen failed: " + res.stdout + res.stderr

        with open(os.path.join(tmp, "raw.key"), "rb") as f:
            priv = f.read()
        with open(os.path.join(tmp, "raw_pub.key"), "rb") as f:
            pub = f.read()

    if len(priv) != priv_size + pub_size:
        return "private key file has %d bytes" % len(priv)
    if len(pub) != pub_size:
        return "public key file has %d bytes, expected %d" % (
            len(pub), pub_size)
    if pub != priv[priv_size:]:
        return "public key file does not have the generated public key"
    return None


def main():
    err = build_keygen()
    if err is not None:
        print("FAIL unit-keygen-ml-dsa-export: could not build keygen:")
        print(err)
        return 1

    failed = False
    for level in sorted(KEY_SIZES):
        err = check_level(level)
        if err is not None:
            print("FAIL unit-keygen-ml-dsa-export: level %d: %s" % (
                level, err))
            failed = True

    if failed:
        return 1
    print("PASS unit-keygen-ml-dsa-export")
    return 0


if __name__ == "__main__":
    sys.exit(main())
