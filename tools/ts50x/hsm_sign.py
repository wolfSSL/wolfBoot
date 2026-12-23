#!/usr/bin/env python3
# hsm_sign.py
#
# Signs TS50x images through the Microchip TS50x tools' hsm_sign hook with
# wolfCrypt (ts50x_sign sign-digest). The TS50x tools keep doing the image
# generation, intermediate files and provisioning archive; the private keys
# are only ever read by ts50x_sign.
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
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
#
# Usage, from the directory holding sign_binaries_info.txt:
#   python3 hsm_sign.py --keys keys.txt [--sign-tool ./ts50x_sign]
#                       [--ctx <ML-DSA context>] [--no_archive]
#
# keys.txt has one "<group>:<index>=<private key>" per line, where group is
# ap_keys, ap_pqc_keys, ec_keys or ecfw_pqc_keys. The hook passes no ML-DSA
# context, so a non-empty signing_context must also be given with --ctx.

import argparse
import os
import subprocess
import sys

KEY_GROUPS = ("ap_keys", "ap_pqc_keys", "ec_keys", "ecfw_pqc_keys")


def load_key_map(path):
    keys = {}
    with open(path, encoding="utf-8") as f:
        for num, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            try:
                spec, key_path = line.split("=", 1)
                group, index = spec.split(":", 1)
                index = int(index, 0)
            except ValueError:
                raise SystemExit(f"{path}:{num}: want <group>:<index>=<file>")
            if group not in KEY_GROUPS:
                raise SystemExit(f"{path}:{num}: unknown key group {group}")
            keys[(group, index)] = key_path.strip()
    return keys


def make_hsm_sign(sign_tool, keys, ctx):
    def hsm_sign(key_type, index, digests):
        key_path = keys.get((key_type, index))
        if key_path is None:
            raise ValueError(f"no key for {key_type}:{index}")
        cmd = [sign_tool, "sign-digest", "--key", key_path]
        if ctx and key_type in ("ap_pqc_keys", "ecfw_pqc_keys"):
            cmd += ["--ctx", ctx]
        cmd += [d.hex() for d in digests]
        out = subprocess.run(cmd, check=True, capture_output=True, text=True)
        sigs = [bytes.fromhex(s) for s in out.stdout.split()]
        if len(sigs) != len(digests):
            raise ValueError(f"{key_type}:{index}: got {len(sigs)} "
                             f"signatures for {len(digests)} digests")
        return sigs
    return hsm_sign


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--keys", required=True)
    parser.add_argument("--sign-tool", default=os.path.join(here, "ts50x_sign"))
    parser.add_argument("--ctx", default="")
    parser.add_argument("--no_archive", action="store_true")
    args = parser.parse_args()

    try:
        from tpds.ts50x_utilities.sign_binaries import __main__ as ts50x
    except ImportError:
        raise SystemExit("install the TS50x utilities (tpds_ts50x_utilities)")

    ts50x.hsm_sign = make_hsm_sign(args.sign_tool, load_key_map(args.keys),
                                   args.ctx)
    ts50x.sign_binaries(None, not args.no_archive, True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
