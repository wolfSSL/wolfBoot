# TS50x image signing with wolfCrypt

`ts50x_sign` generates keys for and signs the images a Microchip TS50x (TS500 TrustFLEX) platform root of trust verifies before it releases the application processor from reset. It uses wolfCrypt for ECDSA P-384, ML-DSA-87 and LMS, in place of the Python signer in the TS50x tools.

The TS50x tools still generate the images. Their image generator (`ts50x_spi`) writes the images with empty signature fields plus a signing log, `sign_binaries_info.txt`, that lists each digest to sign and where its public key and signature go. `ts50x_sign` reads that log.

## Build

```sh
make -C tools/ts50x
make -C tools/ts50x test
```

The build uses the wolfSSL submodule in `lib/wolfssl` and `tools/ts50x/user_settings.h`.

## Formats

| Algorithm | Public key | Signature | Signs |
|---|---|---|---|
| ECDSA P-384 | 96 bytes, X \|\| Y | 96 bytes, r \|\| s | the SHA-384 digest |
| ML-DSA-87 | 2592 bytes | 4627 bytes | the SHA-384 digest as the message, with the log's context |
| LMS SHA-256/192 H20 W4 | 48 bytes | 1740 bytes | the SHA-384 digest as the message |
| LMS SHA-256 H20 W4 | 56 bytes | 2828 bytes | the SHA-384 digest as the message |

A key hash, the value provisioned into TS50x OTP, is SHA-384 over the raw public key.

## Commands

Generate keys:

```sh
ts50x_sign keygen --alg ecdsa --out ap_ecc0
ts50x_sign keygen --alg mldsa --out ap_mldsa0
ts50x_sign keygen --alg lms --lms m24 --out ap_lms0
```

Each writes `<prefix>_pub.bin` (raw), `<prefix>_pub_sha384.bin` (key hash) and, for ECDSA and ML-DSA, `<prefix>_priv.pem` and `<prefix>_pub.pem` in the forms the TS50x tools load. An ML-DSA private key holds both the seed and the expanded key.

LMS keys are stateful. Loading one rebuilds its height-20 tree, which takes about as long as generating it (about 2 minutes on a desktop x86_64), so sign a release's digests in one run.

The LMS key file holds the parameter set, the public key and the private state. `<prefix>_priv.lms` is rewritten after every signature, before the signature is used, through a temporary file and a rename, so a crash leaves either the old or the new state. While a key is loaded, `<prefix>_priv.lms.lock` is locked and a second signer using the same key is refused. Never copy, restore or share an LMS key file: signing twice from the same state breaks the key. `keygen` refuses to overwrite an existing LMS key.

Sign every block in a log, from the directory holding the images:

```sh
ts50x_sign sign --log sign_binaries_info.txt \
    --key ap_keys:0=ap_ecc0_priv.pem \
    --key ap_pqc_keys:16=ap_mldsa0_priv.pem
```

The key groups are the TS50x tools' own: `ap_keys` and `ap_pqc_keys` for application processor images, `ec_keys` and `ecfw_pqc_keys` for `spi_image_internal.bin`. The index is the log's `signing_key_index`. Before writing anything, each block is checked: the public key already in the image must match the signing key, the signature must verify, and it must fit inside the image without overlapping another block's signature or public key. The signed images are then written to temporary files and renamed into place only once all of them are written, so a run that fails signing or checking changes no image, and each image is replaced whole.

Verify the signatures in signed images:

```sh
ts50x_sign verify --log sign_binaries_info.txt
```

The log does not say which LMS parameter set a block uses, so LMS signatures are checked against both.

Sign digests directly, one hex signature per line:

```sh
ts50x_sign sign-digest --key ap_mldsa0_priv.pem --ctx <context> <hex digest> ...
```

Print the key hash of a PEM or raw public key:

```sh
ts50x_sign keyhash ap_ecc0_pub.pem
```

## Signing through the TS50x tools

`hsm_sign.py` plugs `ts50x_sign` into the TS50x signer's `hsm_sign` hook, so the TS50x tools still write their intermediate files and provisioning archive while wolfCrypt holds the keys. With the TS50x utilities installed:

```sh
cat > keys.txt <<EOF
ap_keys:0=/path/to/ap_ecc0_priv.pem
ap_pqc_keys:16=/path/to/ap_mldsa0_priv.pem
EOF
python3 tools/ts50x/hsm_sign.py --keys keys.txt
```

The hook passes no ML-DSA context. When the log has a `signing_context`, give it with `--ctx`.

## Compatibility

Checked against `tpds_ts50x_utilities` 1.0.0 with an ECDSA plus ML-DSA-87 hybrid application image:

- `ts50x_sign verify` accepts the images that tool signs.
- That tool's verifier accepts the images `ts50x_sign` signs, both directly and through `hsm_sign.py`.
- That tool loads `ts50x_sign` keys, and the key hashes match.
- `pyhsslms`, which that tool installs, verifies `ts50x_sign` LMS SHA-256/192 signatures.
