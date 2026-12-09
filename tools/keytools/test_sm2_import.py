#!/usr/bin/env python3
"""Check that importing an SM2 public key preserves its keystore slot."""

import pathlib
import subprocess
import sys
import tempfile


KEYGEN = pathlib.Path(__file__).with_name("keygen").resolve()


def run_keygen(directory, *args):
    (directory / "src").mkdir(exist_ok=True)
    subprocess.run(
        [str(KEYGEN), "--sm2", *args],
        cwd=directory,
        check=True,
        capture_output=True,
        text=True,
    )
    return (directory / "keystore.der").read_bytes()


def assert_sm2_slot(store):
    size = int.from_bytes(store[12:16], sys.byteorder)
    if size != 64 or len(store) != 16 + size or store[16:] == bytes(size):
        raise AssertionError(f"SM2 keystore slot has {size} public-key bytes")


def main():
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        for encoding in ("raw", "der"):
            generated = root / encoding / "generated"
            imported = root / encoding / "imported"
            generated.mkdir(parents=True)
            imported.mkdir(parents=True)
            args = ["--exportpubkey", "-g", "signing.key"]
            if encoding == "der":
                args.insert(0, "--der")
            expected = run_keygen(generated, *args)
            assert_sm2_slot(expected)
            public_key = generated / "signing_pub.key"
            actual = run_keygen(imported, "-i", str(public_key))
            assert_sm2_slot(actual)
            if actual != expected:
                raise AssertionError(
                    f"{encoding} SM2 import differs from generated keystore slot "
                    f"({len(actual)} bytes versus {len(expected)} bytes)"
                )
            print(f"{encoding} SM2 import preserves the keystore slot")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
