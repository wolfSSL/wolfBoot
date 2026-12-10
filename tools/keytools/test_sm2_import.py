#!/usr/bin/env python3
"""Check that importing an SM2 public key preserves its keystore slot."""

import pathlib
import subprocess
import sys
import tempfile


KEYGEN = pathlib.Path(__file__).with_name("keygen").resolve()
SM2_KEY_TYPE = 0x0F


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
    key_type = int.from_bytes(store[4:8], sys.byteorder)
    size = int.from_bytes(store[12:16], sys.byteorder)
    if (key_type != SM2_KEY_TYPE or size != 64 or
            len(store) != 16 + size or store[16:] == bytes(size)):
        raise AssertionError(
            f"SM2 keystore slot has key type {key_type} and "
            f"{size} public-key bytes"
        )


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

            if encoding == "raw":
                truncated = root / "truncated"
                truncated.mkdir()
                (truncated / "src").mkdir()
                short_key = truncated / "short.pub"
                short_key.write_bytes(public_key.read_bytes()[:40])
                result = subprocess.run(
                    [str(KEYGEN), "--sm2", "-i", str(short_key)],
                    cwd=truncated, capture_output=True, text=True,
                )
                if result.returncode == 0:
                    raise AssertionError("SM2 import accepted a truncated raw public key")
                print("SM2 import rejects a truncated raw public key")

        wrong_curve = root / "p256"
        wrong_curve.mkdir()
        private_key = wrong_curve / "private.pem"
        public_key = wrong_curve / "public.der"
        subprocess.run(
            ["openssl", "ecparam", "-name", "prime256v1", "-genkey",
             "-noout", "-out", str(private_key)],
            check=True, capture_output=True,
        )
        subprocess.run(
            ["openssl", "pkey", "-in", str(private_key), "-pubout",
             "-outform", "DER", "-out", str(public_key)],
            check=True, capture_output=True,
        )
        (wrong_curve / "src").mkdir()
        result = subprocess.run(
            [str(KEYGEN), "--sm2", "-i", str(public_key)],
            cwd=wrong_curve, capture_output=True, text=True,
        )
        if result.returncode == 0:
            raise AssertionError("SM2 import accepted a P-256 DER public key")
        print("SM2 import rejects a P-256 DER public key")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, subprocess.CalledProcessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
