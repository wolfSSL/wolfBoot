#!/usr/bin/env python3
"""Check ML-DSA public key sizes in keygen for each level in ML_DSA_LEVEL.

Usage: test_ml_dsa_level.py <level that keygen was built for>
"""

import os
import pathlib
import re
import subprocess
import sys
import tempfile


KEYGEN = pathlib.Path(__file__).with_name("keygen").resolve()
PUBKEY_SIZE = {"2": 1312, "3": 1952, "5": 2592}
SLOT_HEADER_SIZE = 16


def run_keygen(directory, level, *args):
    (directory / "src").mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    env.pop("ML_DSA_LEVEL", None)
    if level is not None:
        env["ML_DSA_LEVEL"] = level
    return subprocess.run(
        [str(KEYGEN), "--ml_dsa", "--force", *args],
        cwd=directory, env=env, capture_output=True, text=True,
    )


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def check_slot(directory, public_key, what):
    store = (directory / "keystore.der").read_bytes()
    size = int.from_bytes(store[12:16], sys.byteorder)
    check(size == len(public_key),
          f"{what}: slot size {size}, expected {len(public_key)}")
    slot = store[SLOT_HEADER_SIZE:]
    check(slot[:size] == public_key and not any(slot[size:]),
          f"{what}: slot does not hold the public key")
    source = (directory / "src" / "keystore.c").read_text()
    match = re.search(r"\.pubkey_size = (\w+),\s*\.pubkey = \{(.*?)\}",
                      source, re.DOTALL)
    check(match is not None, f"{what}: no slot in keystore.c")
    check(int(match.group(1)) == len(public_key),
          f"{what}: keystore.c slot size {match.group(1)}, "
          f"expected {len(public_key)}")
    check(bytes(int(byte, 16) for byte in
                re.findall(r"0x[0-9a-fA-F]+", match.group(2))) == public_key,
          f"{what}: keystore.c does not hold the public key")


def check_import(root, level, name, data, valid_key=None):
    directory = root / name.replace(" ", "_")
    directory.mkdir()
    (directory / "import.pub").write_bytes(data)
    result = run_keygen(directory, level, "-i", "import.pub")
    if valid_key is None:
        check(result.returncode == 6 and "Fatal error" in result.stderr,
              f"import of a {name} key was not refused: "
              f"exit {result.returncode} {result.stderr}")
    else:
        check(result.returncode == 0, f"import refused a {name} key")
        check_slot(directory, valid_key, f"{name} import")


def check_level(root, level, build_level):
    size = PUBKEY_SIZE[level or build_level]

    result = run_keygen(root, level, "--exportpubkey", "-g", "raw.key")
    check(result.returncode == 0, f"raw key generation: {result.stderr}")
    public_key = (root / "raw_pub.key").read_bytes()
    check(len(public_key) == size,
          f"raw export has {len(public_key)} bytes, expected {size}")
    check((root / "raw.key").read_bytes().endswith(public_key),
          "raw export is not the public key of the private key file")
    check_slot(root, public_key, "generated key")

    result = run_keygen(root, level, "--der", "--exportpubkey", "-g",
                        "der.key")
    check(result.returncode == 0, f"DER key generation: {result.stderr}")
    der_key = (root / "der_pub.key").read_bytes()
    check(len(der_key) > size, "DER export is not longer than the raw key")

    padding = bytes(PUBKEY_SIZE["5"] - size)
    check_import(root, level, "raw", public_key, public_key)
    check_import(root, level, "zero padded", public_key + padding, public_key)
    check_import(root, level, "truncated", public_key[:-1])
    check_import(root, level, "DER", der_key)
    check_import(root, level, "trailing data", public_key + b"\x01")
    for other, other_size in PUBKEY_SIZE.items():
        if other_size != size:
            check_import(root, level, f"level {other} size",
                         b"\xa5" * other_size)


def main():
    if len(sys.argv) != 2 or sys.argv[1] not in PUBKEY_SIZE:
        sys.exit(__doc__)
    build_level = sys.argv[1]
    failed = False
    with tempfile.TemporaryDirectory() as tmp:
        for level in (None, "2", "3", "5"):
            name = f"ML_DSA_LEVEL={level or 'unset'}"
            root = pathlib.Path(tmp) / name
            root.mkdir()
            try:
                check_level(root, level, build_level)
                print(f"{name}: ok")
            except AssertionError as error:
                print(f"{name}: {error}", file=sys.stderr)
                failed = True
        for level in ("", "4", "3x", "258"):
            result = run_keygen(pathlib.Path(tmp), level, "-g", "bad.key")
            if (result.returncode != 1 or
                    "invalid ML_DSA_LEVEL" not in result.stderr):
                print(f"ML_DSA_LEVEL='{level}' was not refused: "
                      f"exit {result.returncode}", file=sys.stderr)
                failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
