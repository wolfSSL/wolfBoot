# wolfBoot Key Tools

`keygen` and `sign` are two command line tools to be used on a PC (or automated
server) environment to manage wolfBoot private keys and sign the initial
firmware and all the updates for the target.

## C Key Tools

A standalone C version of the key tools is available in: `./tools/keytools`.

These can be built in `tools/keytools` using `make` or from the wolfBoot root using `make keytools`.

#### Building against an installed wolfSSL

By default the key tools compile the wolfCrypt sources from the `lib/wolfssl`
submodule with the settings in `tools/keytools/user_settings.h`. To link them
against an already configured and installed wolfSSL instead, build with
`WOLFSSL_LIB=1`:

```sh
make -C tools/keytools WOLFSSL_LIB=1
# or, for a library installed outside the default search paths:
make -C tools/keytools WOLFSSL_LIB=1 WOLFSSL_INCDIR=/opt/wolfssl/include WOLFSSL_LIBDIR=/opt/wolfssl/lib
```

When `WOLFSSL_INCDIR` and `WOLFSSL_LIBDIR` are not given, `pkg-config wolfssl`
is consulted, so exporting `PKG_CONFIG_PATH=<prefix>/lib/pkgconfig` works as
well. The tools are then compiled with the library's own `options.h` (through
`WOLFSSL_USE_OPTIONS_H`), so the library must have been configured with every
algorithm the tools support, for example:

```sh
./configure --enable-cryptonly --enable-keygen --enable-ed25519 --enable-ed448 \
    --enable-rsapss --enable-aesctr --enable-shake128 --enable-shake256 \
    --enable-experimental --enable-lms --enable-xmss --enable-mldsa
```

A library missing one of these fails at compile time.

This only affects the host keytools: building wolfBoot itself still needs the
wolfSSL sources from the submodule.

#### Windows Visual Studio

Project files can be found in [`[WOLFBOOT_ROOT]/IDE/VisualStudio`](../IDE/VisualStudio/README.md).

Use the `wolfBootSignTool.vcxproj` Visual Studio project to build the `sign.exe` and `keygen.exe` tools for use on Windows.

If you see any error about missing `target.h` this is a generated file based on your .config using the make process. It is needed for `WOLFBOOT_SECTOR_SIZE` used in delta updates.


## Command Line Usage

### Keygen tool

Usage: `keygen [OPTIONS] [-g new-keypair.der] [-i existing-pubkey.der] [...]`

`keygen` is used to populate a keystore with existing and new public keys.
The following options are supported:

- `-g privkey.der` to generate a new keypair, add the public key to the keystore and save the private key in a new file `privkey.der`
- `-i existing.der` to import an existing public key from `existing.der`. ML-DSA public keys are imported in raw format only.
- `--der` save generated private key in DER format.
- `--exportpubkey` to export the public key (corresponding to the private key generated with `-g`) to a file. ML-DSA public keys are written in raw format unless `--der` is also given, or keygen was built with `RENESAS_KEY` set to 1, 2 or 3, where DER is the default. This option only has an effect if used in conjunction with the `-g` option.
- `--nolocalkeys` to generate a keystore entry with zeroized key material. This option is only useful on platforms that support using an external key by reference, such as wolfHSM. Only has an effect if used in conjunction with the `-g` option.
- `--no-overwrite` to avoid prompt warning that keyfiles files already exist. This option ensures existing files are not overwritten.

Arguments are not exclusive, and can be repeated more than once to populate a keystore with multiple keys.

One option must be specified to select the algorithm enabled in the keystore (e.g. `--ed25519` or `--rsa3072`). See the section "Public key signature options" for the sign tool for the available options.

For ML-DSA, set `ML_DSA_LEVEL` to 2, 3 or 5 in the environment to select the security category of the keys to generate or import. Without it, keygen uses the level it was built for: `make keytools` takes `ML_DSA_LEVEL` from `.config`, and the default is 2. After changing the level, run `make -C tools/keytools clean` to rebuild the tools. The ML-DSA private key file is always raw, with the private key followed by the public key, even with `--der`.

The files generate by the keygen tool is the following:

- A C file `src/keystore.c`, which is normally linked with the wolfBoot image, when the keys are provisioned through generated C code.
- A binary file `keystore.img` that can be used to provision the public keys through an alternative storage
- The private key, for each `-g` option provided from command line

For more information about the keystore mechanism, see [keystore.md](keystore.md).


### Sign tool

`sign` produces a signed firmware image by creating a manifest header
in the format supported by wolfBoot.

Usage: `sign [OPTIONS] IMAGE.BIN KEY.DER VERSION`

`IMAGE.BIN`:  A file containing the binary firmware/software to sign
`KEY.DER`:    Private key file, in DER format, to sign the binary image
`VERSION`:    The version associated with this signed software
`OPTIONS`:    Zero or more options, described below

#### Image header size

By default, the manifest header size used by SIGN tool depends on the ideal
value for the configuration chosen. In some cases however, it is necessary to use
a different value than the default. To override the `IMAGE_HEADER_SIZE` value,
set an environment variable with the same name and the desired value, via `setenv`,
`export`, or simply inlining it with the sign command:

```
IMAGE_HEADER_SIZE=2048 sign [OPTIONS] IMAGE.BIN KEY.DER VERSION
```


#### Public key signature options

If none of the following arguments is given, the tool will try to guess the key
size from the format and key length detected in KEY.DER.

  * `--ed25519` Use ED25519 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--ed448` Use ED448 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--ecc256` Use ecc256 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--ecc384` Use ecc384 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--ecc521` Use ecc521 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--rsa2048` Use rsa2048 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--rsa3072` Use rsa3072 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--rsa4096` Use rsa4096 for signing the firmware. Assume that the given KEY.DER
file is in this format.

  * `--sm2` Use SM2 (ShangMi, GB/T 32918.2) for signing the firmware. Assume
that the given KEY.DER file is in this format. Requires the `lib/wolfsm`
submodule, see [SM.md](SM.md).

  * `--lms` Use LMS/HSS for signing the firmware. Assume that the given KEY.DER
file is in this format. Stateful scheme, see "Stateful signatures" below.

  * `--xmss` Use XMSS/XMSS^MT for signing the firmware. Assume that the given KEY.DER
file is in this format. Stateful scheme, see "Stateful signatures" below.

#### Stateful signatures (LMS/HSS, XMSS/XMSS^MT)

LMS/HSS and XMSS/XMSS^MT are stateful hash-based signature schemes (NIST SP
800-208). "Stateful" means every signature permanently consumes one-time
components of the private key: if a consumed component is ever reused, the
security of the whole key is broken. Unlike ML-DSA or Ed25519, the private
key changes with every signature.

Practical consequences when using the key tools:

- The LMS/XMSS private key file (`KEY.DER`) is the signing authority itself,
  not just a copy of a secret: `sign` rewrites it in place after every
  signature, advancing the key state. The file must be kept safe, and its
  storage must be atomic and durable, so a crash mid-write never leaves a
  state that can be reloaded with a reused index.
- The key tools therefore treat the LMS/XMSS file-based flow as a
  **demo/development pattern only**, and print a warning whenever `keygen`
  generates an LMS/XMSS key or `sign` signs with one. Do not use it in
  production. For production signing prefer a stateless algorithm (e.g.
  ML-DSA), or keep the stateful key in protected storage (HSM, secure
  element) behind the persistence callbacks.
- `sign` needs the explicit `--lms` / `--xmss` option: the key type is not
  auto-detected, and `SIGN_AUTO` is not supported for these schemes.

See [PQ.md](PQ.md) for the algorithm tradeoffs and the configuration options
(`LMS_LEVELS`, `LMS_HEIGHT`, `LMS_WINTERNITZ`, `XMSS_PARAMS`).

  * `--no-sign` Disable secure boot signature verification. No signature
    verification is performed in the bootloader, and the KEY.DER argument should
    not be supplied.

#### Hash digest options

If none of the following is used, '--sha256' is assumed by default.

  * `--sha256` Use sha256 for digest calculation on binary images and public keys.

  * `--sha384` Use sha384 for digest calculation on binary images and public keys.

  * `--sha3` Use sha3-384 for digest calculation on binary images and public keys.

  * `--sm3` Use SM3 (ShangMi, GB/T 32905) for digest calculation on binary images
and public keys. Requires the `lib/wolfsm` submodule, see [SM.md](SM.md).

#### Certificate Chain Options

wolfBoot also supports verifying firmware images using certificate chains instead of raw public keys. In this mode of operation, a certificate chain is included in the image manifest header, and the image is signed with the private key corresponding to the leaf certificate identity (signer cert). On boot, wolfBoot verifies the trust of the certificate chain (and therefore the signer cert) against a trusted root CA stored in the wolfHSM server, and if the chain is trusted, verifies the authenticity of the firmware image using the public key from the image signer certificate.

To generate an image for use with this mode, pass the `--cert-chain CERT_CHAIN.der` option to the sign tool, where `CERT_CHAIN.der` is a der encoded certificate chain containing one or more certificates in SSL order (leaf/signer cert last). Note that the sign tool still expects a signing private key to be provided as described above, and assumes that the public key of the signer cert in the chain corresponds to the signing private key.

When building wolfBoot and the test app with the Makefile, the `USER_*` variables provide a convenience for using your own locally-managed keys and certificate chain, avoiding manual `keygen -i` and file placement steps:

- `CERT_CHAIN_VERIFY=1`: Enables certificate chain verification mode
- `USER_PRIVATE_KEY`: Path to your leaf signing key (DER format)
- `USER_PUBLIC_KEY`: Path to your leaf public key (DER format)
- `USER_CERT_CHAIN`: Path to your certificate chain (DER format)

Example:

```sh
make CERT_CHAIN_VERIFY=1 \
     USER_PRIVATE_KEY=my-leaf-private-key.der \
     USER_PUBLIC_KEY=my-leaf-pubkey.der \
     USER_CERT_CHAIN=my-cert-chain.der
```

Note that `USER_PUBLIC_KEY` and `USER_PRIVATE_KEY` must correspond to the leaf certificate identity in the chain.

If `USER_CERT_CHAIN` is not provided when `CERT_CHAIN_VERIFY=1`, a dummy certificate hierarchy is auto-generated for testing. See the [Compiling wolfBoot](compile.md#pre-existing-local-keys-for-test-app-builds) documentation for full details on these options.

**Note:** If your private key is managed by a third party and you only have access to the public key, use `keygen -i` to import it instead. See the [Keygen tool](#keygen-tool) section above.

Certificate chain verification of images is currently limited to use in conjunction with wolfHSM. See [wolfHSM.md](wolfHSM.md) for more details.

#### Target partition id (Multiple partition images, "self-update" feature)

If none of the following is used, "--id=1" is assumed by default. On systems
with a single image to verify (e.g. microcontroller with a single active
partition), ID=1 is the default identifier for the firmware image to stage.
ID=0 is reserved for wolfBoot 'self-update', and refers to the partition where
the bootloader itself is stored.

  * `--id N` Set image partition id to "N".

  * `--wolfboot-update` Indicate that the image contains a signed self-update
package for the bootloader. Equivalent to `--id 0`.

#### Header-only output (wolfBoot self header)

Use `--header-only` to emit only the manifest header without copying the
firmware bytes into the output file. This is useful when persisting
wolfBoot's own header at a separate flash address for external measurement:

```
$ tools/keytools/sign --wolfboot-update --header-only wolfboot.bin key.der 1
# Produces wolfboot_v1_header.bin (header only)
$ tools/keytools/sign --wolfboot-update wolfboot.bin key.der 1
# Produces wolfboot_v1_signed.bin (header + firmware)
```

For complete documentation of the self-header feature - including
configuration, update flow, and runtime verification - see
[firmware_update.md](firmware_update.md#self-header-persisting-the-bootloader-manifest).

#### Compressed images

An image for a compressed update partition is produced with:

  * `--compress[=<bits>]` sign the image, compress it, and sign the container. The payload is a
    complete signed image, so the boot partition it is installed into stays an ordinary wolfBoot
    partition. `<bits>` selects the LZ77 window as a power of two, 12 to 15, and defaults to the
    window the bootloader was configured with. Needs the tool built against zlib.

The output is named `<image>_v<N>_signed_compressed.bin`. This requires the bootloader to be built
with `COMPRESSED_UPDATE=1`, and cannot be combined with `--delta` or with a wolfBoot self-update.
See [Compression.md](Compression.md).

#### Encryption using a symmetric key

Although signed to be authenticated, by default the image is not encrypted and
it's distributed as plain text. End-to-end encryption from the firmware
packaging to the update process can be used if the firmware is stored on
external non-volatile memories. Encrypted updates can be produced using a
pre-shared, secret symmetric key,  by passing the following option:

  * `--encrypt SHAREDKEY.BIN` use the file SHAREKEY.BIN to encrypt the image.


The format of the file depends on the algorithm selected for the encryption.
If no format is specified, and the `--encrypt SHAREDKEY.BIN` option is present,
`--chacha` is assumed by default.

See options below.

  * `--chacha` Use ChaCha20 algorithm for encrypting the image. The file
    SHAREDKEY.BIN is expected to be exactly 44 bytes in size, of which 32 will
be used for the key, 12 for the initialization of the IV.

  * `--aes128` Use AES-128 algorithm in counter mode for encrypting the image. The file
    SHAREDKEY.BIN is expected to be exactly 32 bytes in size, of which 16 will
be used for the key, 16 for the initialization of the IV.

  * `--aes256` Use AES-256 algorithm in counter mode for encrypting the image. The file
    SHAREDKEY.BIN is expected to be exactly 48 bytes in size, of which 32 will
be used for the key, 16 for the initialization of the IV.

  * `--sm4` Use SM4 (ShangMi, GB/T 32907) algorithm in counter mode for
    encrypting the image. The file SHAREDKEY.BIN is expected to be 32 bytes in
size, of which 16 will be used for the key, 16 for the initialization of the
IV. Requires the `lib/wolfsm` submodule, see [SM.md](SM.md).

#### Delta updates (incremental updates from a known version)

An incremental update is created using the sign tool when the following option
is provided:

  * `--delta BASE_SIGNED_IMG.BIN` This option creates a binary diff file between
    `BASE_SIGNED_IMG.BIN` and the new image signed starting from `IMAGE.BIN`. The
result is stored in a file ending in `_signed_diff.bin`.

The compression scheme used is Bentley-McIlroy.

Options:
  * `--no-base-sha` : Avoid adding the sha of the base image to the manifest header.
    By default, the sign tool appends the sha of the base image to the manifest header,
    so wolfBoot will refuse to start a delta update if the sha does not match the
    one of the existing image. However, this takes up 32 to 48 bytes extra in the
    manifest header, so this option is available to provide compatibility on
    existing installations without this feature, where the header size does not
    allow to accommodate the field


#### Policy signing (for sealing/unsealing with a TPM)

Provides a PCR mask and digest to be signed and included in the header. The signing key is used to sign the digest.

  * `--policy policy.bin`: This argument is multi-purpose.
  By default the file should contain a 4-byte PCR mask and SHA2-256 PCR digest to be signed.
  If using `--manual-sign` then the file should contain the 4-byte PCR mask and signature.
  The PCR mask and signature will be included in the `HDR_POLICY_SIGNATURE` header tag.
  A copy of the final signed policy (including 4 byte PCR mask) will be output to `[inputname].sig`.
  Note: This may require increasing the `IMAGE_HEADER_SIZE` as two signatures will be stored in the header.

#### Adding custom fields to the manifest header

Provides a value to be set with a custom tag

   * `--custom-tlv tag len val`: Adds a TLV entry to the manifest header, corresponding
   to the type identified by `tag`, with length `len` bytes, and assigns the value `val`.
   Values can be decimal or hex numbers (prefixed by '0x').  The tag is a 16-bit number.
   Valid tags are in the range between 0x0030 and 0xFEFE.

   * `--custom-tlv-buffer tag value`: Adds a TLV entry with arbitrary length to the manifest
   header, corresponding to the type identified by `tag`, and assigns the value `value`. The
   tag is a 16-bit number. Valid tags are in the range between 0x0030 and 0xFEFE. The length
   is implicit, and is the length of the value. The maximum length is 65524 bytes.
   Value argument is in the form of a hex string, e.g. `--custom-tlv-buffer 0x0030 AABBCCDDEE`
   will add a TLV entry with tag 0x0030, length 5 and value 0xAABBCCDDEE.

   * `--custom-tlv-string tag ascii-string`: Adds a TLV entry with arbitrary length to the manifest
   header, corresponding to the type identified by `tag`, and assigns the value of `ascii-string`. The
   tag is a 16-bit number. Valid tags are in the range between 0x0030 and 0xFEFE. The length
   is implicit, and is the length of the `ascii-string`. The maximum length is 65524 bytes.
   `ascii-string` argument is in the form of a string,
   e.g. `--custom-tlv-string 0x0030 "Version-1"` will add a TLV entry with tag 0x0030,
   length 9 and value Version-1.

   * `--custom-tlv-file tag filename`: Adds a TLV entry with arbitrary length to the manifest
   header, corresponding to the type identified by `tag`, with the value read as raw bytes
   from the file `filename`. The tag is a 16-bit number. Valid tags are in the range between
   0x0030 and 0xFEFE. The length is implicit, and is the size of the file. The maximum length
   is 65524 bytes. Unlike `--custom-tlv-buffer`, the value is not passed on the command line,
   so large binary values are not subject to the OS argument length limits.

   * `--custom-tlv-pubkey-der tag filename`: Adds a TLV entry to the manifest header,
   corresponding to the type identified by `tag`, with the value extracted from the
   DER-encoded public key (SubjectPublicKeyInfo) in `filename`. The tag is a 16-bit
   number. Valid tags are in the range between 0x0030 and 0xFEFE. The key algorithm is
   detected automatically (ECC, Ed25519, Ed448 or RSA) and the stored value uses the
   same format as the wolfBoot keystore: the raw `X||Y` point coordinates for ECC, the
   raw public key bytes for Ed25519/Ed448, and the DER-encoded public key for RSA.
   This avoids a manual ASN.1-stripping step before `--custom-tlv-file` when embedding
   an application-level public key (e.g. for verifying payloads at runtime, or for key
   rotation) in the signed manifest.

   * `--cmdline "ascii-string"`: Adds the OS command line as a signature-covered TLV using the
   wolfBoot-reserved tag `HDR_CMDLINE` (0x0034). This is a shorthand for
   `--custom-tlv-string 0x0034 "ascii-string"` (max 255 bytes). The EFI targets (`aarch64_efi`,
   `x86_64_efi`) read this authenticated command line from the verified image and pass it to the
   Linux kernel EFI stub via `LoadOptions`, so kernel arguments (e.g. `root=`, `init=`) cannot be
   altered without breaking the image signature. Example:
   `--cmdline "root=/dev/mmcblk0p2 rw rootwait console=ttyTCU0,115200"`.

   * `--security-version n`: Sets the image security version, the 4-byte signed TLV
   `HDR_SECURITY_VERSION` (0x37) checked against the floor with `SECURITY_VERSION=1`
   (see [firmware_update.md](firmware_update.md#security-version-floor)).

   * `--revoke-keys mask`: Sets the key revocation mask, the 4-byte signed TLV
   `HDR_KEY_REVOKE` (0x36), one bit per keystore slot, applied with `KEY_REVOCATION=1`
   (see [keystore.md](keystore.md#key-revocation)).

   Both take a decimal or `0x` hex value up to 32 bits and may each be given once per image.

   * `--dts filename`: Binds a raw (non-FIT) device tree blob to the firmware image. The sign
   tool hashes exactly the first `totalsize` bytes of the `.dtb`, per that header field (validating the FDT magic
   and version the same way the bootloader does) with the image hash algorithm and stores the
   digest as a signature-covered TLV using the wolfBoot-reserved tag `HDR_DEVICE_TREE_DIGEST`
   (0x35). At boot, the non-FIT MMU path (`src/update_ram.c`) hashes the DTB it loads from the
   raw DTS partition or `hal_get_dts_address()` and compares it against this digest before
   handing the tree to the kernel; a mismatch triggers `wolfBoot_panic()`. This prevents an
   attacker who can write the DTS flash region from altering `/chosen/bootargs` or other
   kernel-visible policy while leaving the signed kernel intact. Example: `--dts board.dtb`.
   Note: the DTB and the kernel image are signed together, so re-signing the kernel is required
   whenever the device tree changes. A DTB delivered inside a signed FIT image is already
   covered by the FIT's signature and does not need `--dts`.

   Enforcement of a *missing* digest is opt-in for backward compatibility: a firmware image that
   carries the digest is always verified, but a raw DTB with no `HDR_DEVICE_TREE_DIGEST` only
   warns and boots unless wolfBoot is built with `WOLFBOOT_REQUIRE_SIGNED_DTB=1` (see
   `options.mk`), which makes the missing digest a hard failure. Adopt `--dts` on every raw-DTB
   payload first, then set `WOLFBOOT_REQUIRE_SIGNED_DTB=1` to fail closed. A digest found outside
   the signed part of the header (after the image digest TLV) counts as missing.

   The 65524-byte maximum is the largest TLV value the wolfBoot header parser can walk
   past when locating the fields that follow it, such as the signature.

   If the custom TLVs do not fit in the configured header size, the sign tool automatically
   increases the size of the manifest header, rounding up to the next power of two. wolfBoot
   must be built with a matching `IMAGE_HEADER_SIZE`, or it will fail to locate the firmware
   image at boot.

Note: all options, including `--cmdline`, `--dts`, and the `--custom-tlv*` options, must appear
**before** the positional `image key version` arguments.

#### Three-steps signing using external provisioning tools

If the private key is not accessible, while it's possible to sign payloads using
a third-party tool, the sign mechanism can be split in three phases:

- Phase 1: Only create the sha digest for the image, and prepare an intermediate
  file that can be signed by third party tool.

This is done using the following option:

   * `--sha-only` When this option is selected, the sign tool will create an
     intermediate image including part of the manifest that must be signed,
ending in `_digest.bin`. In this case, KEY.DER contains the public part of the
key that will be used to sign the firmware in Phase 2.

- Phase 2: The intermediate image `*_digest.bin` is signed by an external tool,
  an HSM or a third party signing service. The signature is then exported in
its raw format and copied to a file, e.g. IMAGE_SIGNATURE.SIG

- Phase 3: use the following option to build the final authenticated firmware
  image, including its manifest header in front:

  * `--manual-sign` When this option is provided, the KEY.DER argument contains
    the public part of the key that was used to sign the firmware in Phase 2.
This option requires one extra argument at the end, after VERSION, which should
be the filename of the signature that was the output of the previous phase, so
`IMAGE_SIGNATURE.SIG`

For a real-life example, see the section below.

## Examples

### Signing Firmware

1. Load the private key to use for signing into `./wolfboot_signing_private_key.der`
2. Run the signing tool with asymmetric algorithm, hash algorithm, file to sign, key and version.

```sh
./tools/keytools/sign --rsa2048 --sha256 test-app/image.bin wolfboot_signing_private_key.der 1
```

Note: The last argument is the "version" number.

### Signing Firmware with External Private Key (HSM)

Steps for manually signing firmware using an external key source.

```sh
# Create file with Public Key
openssl rsa -inform DER -outform DER -in my_key.der -out rsa2048_pub.der -pubout

# Add the public key to the wolfBoot keystore using `keygen -i`
./tools/keytools/keygen --rsa2048 -i rsa2048_pub.der

# Generate Hash to Sign
./tools/keytools/sign --rsa2048 --sha-only --sha256 test-app/image.bin rsa2048_pub.der 1

# Sign hash Example (here is where you would use an HSM)
openssl pkeyutl -sign -keyform der -inkey my_key.der -in test-app/image_v1_digest.bin > test-app/image_v1.sig

# Generate final signed binary
./tools/keytools/sign --rsa2048 --sha256 --manual-sign test-app/image.bin rsa2048_pub.der 1 test-app/image_v1.sig

# Combine into factory image (0xc0000 is the WOLFBOOT_PARTITION_BOOT_ADDRESS)
tools/bin-assemble/bin-assemble factory.bin 0x0 wolfboot.bin \
                              0xc0000 test-app/image_v1_signed.bin
```

### Signing Firmware with Azure Key Vault

See [docs/azure_keyvault.md](/docs/azure_keyvault.md).
