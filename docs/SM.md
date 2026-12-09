# ShangMi (SM2/SM3/SM4) support

wolfBoot can authenticate and encrypt firmware images with the Chinese
national standard (ShangMi) algorithms:

| Algorithm | Standard     | Use in wolfBoot                              | Build option                   |
|-----------|--------------|----------------------------------------------|--------------------------------|
| SM2       | GB/T 32918.2 | Image signature (verify only on the target)  | `SIGN=SM2`                     |
| SM3       | GB/T 32905   | Image, header and public key digest          | `HASH=SM3`                     |
| SM4       | GB/T 32907   | Update image encryption (CTR mode)           | `ENCRYPT=1 ENCRYPT_WITH_SM4=1` |

SM2 can be used with any image hash (`HASH=SHA256`, `SHA384`, `SHA3`,
`SM3`). SM3 is not supported with RSA signing; both the build and the
`sign` tool reject that combination. SM4 can be used with any supported
signature/hash combination.

## Prerequisites: wolfSM

The SM implementations come from [wolfSM](https://github.com/wolfSSL/wolfsm),
included as the `lib/wolfsm` submodule, which `git submodule update --init`
populates together with the other submodules. To fetch it alone:

```
git submodule update --init lib/wolfsm
```

wolfSSL's own tree only ships placeholder `sm2.h`/`sm3.h`/`sm4.h` headers. The
build maps `<wolfssl/wolfcrypt/smX.h>` onto `lib/wolfsm` through symlinks
generated in `build-wolfsm/` (git-ignored), so nothing is copied into
`lib/wolfssl`. A different wolfSM checkout can be selected with
`WOLFBOOT_LIB_WOLFSM=<path>`.

The key tools in `tools/keytools` enable `--sm2`, `--sm3` and `--sm4`
automatically when `lib/wolfsm` is populated. With an empty submodule they are
built without any SM code.

Note: wolfSM is licensed separately from wolfSSL/wolfBoot. Contact wolfSSL for
commercial licensing.

## Configuration

```
SIGN=SM2
HASH=SM3
```

- SM2 uses the SM2P256V1 curve: 64-byte public key, 64-byte signature.
- Hybrid signatures are not supported with SM2: `SIGN=SM2` together with
  `SIGN_SECONDARY`, or `SIGN_SECONDARY=SM2`, is rejected at configuration time.
  The `sign` tool also rejects `--sm2` combined with another signing algorithm,
  in either argument order.
- Math: with `SPMATH=1` the SP implementation from wolfSM matching the target
  (`sp_sm2_c32`, `sp_sm2_c64`, `sp_sm2_cortexm`, `sp_sm2_armthumb`,
  `sp_sm2_arm32`, `sp_sm2_arm64`, `sp_sm2_x86_64`, ...) is linked in, following
  the SP objects selected by `arch.mk`. Without it the generic ECC code is used
  (`USE_FAST_MATH`). Note that configurations setting `ARCH` (all the
  examples) do not get the `SPMATH?=1` default from `tools/config.mk`.
- `WOLFBOOT_SMALL_STACK=1` is supported with `SPMATH=1` only: the SM2
  verification buffers are served from a static pool in `src/xmalloc.c`, sized
  for the SP implementation of the target. The generic math path allocates ECC
  points on the heap, so `WOLFBOOT_SMALL_STACK=1` with `SIGN=SM2` and without
  `SPMATH=1` is rejected at configuration time.
- Measured boot (`MEASURED_BOOT=1`) with `HASH=SM3` extends the PCR with
  `TPM_ALG_SM3_256`; the TPM must support SM3.

Stack and static pool usage of one SM2 verification (wolfSM SP code, `-Os`):

| SP implementation                     | Stack (default) | Stack (`WOLFBOOT_SMALL_STACK`) | Static pool |
|---------------------------------------|----------------:|-------------------------------:|------------:|
| Cortex-M asm (`sp_sm2_cortexm`)       | 6932 B          | 884 B                          | 4944 B      |
| Thumb asm (`sp_sm2_armthumb`, M0)     | 6968 B          | 904 B                          | 4944 B      |
| C, 32-bit (`sp_sm2_c32`)              | 4428 B          | 804 B                          | 2408 B      |
| AArch64 asm (`sp_sm2_arm64`)          | -               | -                              | 8424 B      |

Example configurations for the simulator:

- `config/examples/sim-shangmi.config`: SM2 + SM3.
- `config/examples/sim-shangmi-encrypt-update.config`: SM2 + SM3 + SM4, update
  partition on (encrypted) external flash.
- `config/examples/sim-encrypt-sm4-update.config`: SM4 encryption with the
  default ED25519 signature.

## Image format

- `HDR_SM3` (0x0017): 32-byte SM3 digest of the header (up to this TLV) and the
  firmware, when `HASH=SM3`.
- `HDR_PUBKEY`: digest of the raw public key, computed with the image hash.
- Keystore: SM2 public key stored as raw `X || Y` (64 bytes), key type
  `AUTH_KEY_SM2` (0x0F), image type `HDR_IMG_TYPE_AUTH_SM2` (0x0F00).
- `HDR_SIGNATURE`: raw `r || s`, 64 bytes.

The signed message M is the image digest stored in the header (32 bytes for
SM3/SHA-256). As specified by GB/T 32918.2, the value actually signed is
e = SM3(Z_A || M), where Z_A is computed from the signer ID and the public key.
The signer ID is the GB/T 32918.2 default `1234567812345678` (`CERT_SIG_ID` in
wolfSM). Any compliant SM2 implementation can therefore produce the signature
from the digest, see "Signing with an external key" below.

## Key tools

```
./tools/keytools/keygen --sm2 -g wolfboot_signing_private_key.der
./tools/keytools/sign --sm2 --sm3 test-app/image.bin wolfboot_signing_private_key.der 1
```

As for ECC, the private key file written by `keygen` is raw `X || Y || d` by
default, or DER (RFC 5915 `ECPrivateKey`, SM2 curve) with `--der`; `sign`
accepts both. `--exportpubkey` also writes the public key
(`<name>_pub.der`, SubjectPublicKeyInfo with `--der`).

### Signing with an external key

The image can be signed outside of the sign tool, as for the other algorithms
(see [Signing.md](Signing.md)). The external signer has to apply the SM2
signature scheme to the digest M, i.e. compute e = SM3(Z_A || M) with the
default signer ID; for example with OpenSSL 3:

```
# 1. Header and digest only (KEY is the public key)
./tools/keytools/sign --sm2 --sm3 --sha-only test-app/image.bin \
    wolfboot_signing_private_key_pub.der 1
# 2. Sign the digest M
openssl pkeyutl -sign -keyform der -inkey sm2_priv_pkcs8.der -rawin \
    -in test-app/image_v1_digest.bin -digest sm3 \
    -pkeyopt distid:1234567812345678 -out image_v1.sig.der
# 3. Convert the DER signature to raw r || s (each left-padded to 32 bytes)
#    into image_v1.sig, then build the signed image
./tools/keytools/sign --sm2 --sm3 --manual-sign test-app/image.bin \
    wolfboot_signing_private_key_pub.der 1 image_v1.sig
```

OpenSSL 3.0 does not load an SM2 key in the RFC 5915 form written by
`keygen --der`; wrap it in PKCS#8 (`PrivateKeyInfo` with algorithm
id-ecPublicKey / SM2 curve) first.

## Current limitations

- `keygen --sm2 -i <pubkey>` (importing an existing SM2 public key into the
  keystore) is not supported yet: the key is not recognized and an empty slot
  is written. The signing key pair has to be generated with `keygen --sm2`.
- For the same reason, the binary keystore `keystore.der` written by `keygen`
  holds an empty SM2 slot; the generated `src/keystore.c` is correct.
- Delta updates (`DELTA_UPDATES=1`) are not supported with `HASH=SM3`.
- Disk updates with encryption (`update_disk.c`) do not support SM4.

## SM4 encrypted updates

SM4 is used in counter mode, exactly like AES-CTR (see
[encrypted_partitions.md](encrypted_partitions.md)): the update image is
encrypted by the sign tool and decrypted by wolfBoot when it reads the update
from the encrypted external partition.

- Key: 16 bytes, IV (nonce): 16 bytes. The counter block for 16-byte block *n*
  of the partition is the IV, read as a big-endian 128-bit number, plus *n*.
- The key and IV are stored with `wolfBoot_set_encrypt_key(key, nonce)`, or
  supplied by the platform with `CUSTOM_ENCRYPT_KEY`, as for AES.
- `ENCRYPT_WITH_SM4=1` is selected instead of `ENCRYPT_WITH_AES128/256`;
  without any of them `ENCRYPT=1` uses ChaCha20.

```
# SHAREDKEY.BIN: 16 bytes key followed by 16 bytes IV
./tools/keytools/sign --sm2 --sm3 --encrypt SHAREDKEY.BIN --sm4 \
    test-app/image.bin wolfboot_signing_private_key.der 2
```

The output `*_signed_and_encrypted.bin` is plain SM4-CTR over the signed image
(padded with 0xFF to a 16-byte boundary), so it can also be produced or checked
with other implementations, e.g. OpenSSL 3:

```
openssl enc -d -sm4-ctr -K <key hex> -iv <iv hex> -nopad \
    -in image_v2_signed_and_encrypted.bin -out image_v2_signed.dec
```

## Testing on the simulator

```
git submodule update --init lib/wolfsm
cp config/examples/sim-shangmi.config .config
make test-sim-internal-flash-with-update
make test-sim-update-flash

cp config/examples/sim-shangmi-encrypt-update.config .config
make clean
make test-sim-external-flash-with-enc-sm4-update
tools/scripts/sim-sunnyday-update.sh
```

These are the steps run by `.github/workflows/test-sim-shangmi.yml`.
