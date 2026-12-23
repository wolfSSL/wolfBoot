#!/bin/bash
# Self-contained test for ts50x_sign: builds a synthetic TS50x image and
# signing log, signs it with ECDSA P-384 and ML-DSA-87 (LMS when
# TS50X_TEST_LMS=1, which adds a height-20 key generation), verifies it, and
# checks the failure cases. Needs no Microchip tools.

set -e
cd "$(dirname "$0")"
TOOL=$PWD/ts50x_sign
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
FAILS=0

fail() { echo "FAIL: $*"; FAILS=$((FAILS + 1)); }
expect_fail() {
    local what=$1; shift
    if "$@" >/dev/null 2>&1; then fail "$what was accepted"; else echo "ok: $what rejected"; fi
}
put() { dd if="$1" of="$IMG" bs=1 seek=$(($2)) conv=notrunc status=none; }
# Invert one byte, so the image always changes
flip() {
    local b
    b=$(od -An -tu1 -j $(($2)) -N1 "$1" | tr -d ' ')
    printf "\\$(printf '%03o' $((b ^ 0xff)))" | dd of="$1" bs=1 seek=$(($2)) conv=notrunc status=none
}
digest() { dd if="$IMG" bs=1 skip=$(($1)) count=$(($2)) status=none | sha384sum | cut -d' ' -f1; }

[ -x "$TOOL" ] || make -s
cd "$WORK"
"$TOOL" keygen --alg ecdsa --out ecc >/dev/null
"$TOOL" keygen --alg mldsa --out mldsa >/dev/null
"$TOOL" keygen --alg ecdsa --out other >/dev/null
for f in ecc_priv.pem mldsa_priv.pem; do
    [ "$(ls -l "$f" | cut -c1-10)" = "-rw-------" ] || fail "$f is not mode 0600"
done

# Image: payload at 0x0000-0x7FFF, ECDSA public key 0x8000, signature
# 0x8060, ML-DSA public key 0x9000, signature 0x9A20, total 0xC000.
IMG=$WORK/image.bin
head -c 49152 /dev/urandom > "$IMG"
put ecc_pub.bin 0x8000
put mldsa_pub.bin 0x9000
D=$(digest 0 0x8000)

cat > log.txt <<EOF
file_gen: something_else.bin
start_address: 0x0

sign_image: image.bin
parameter_group: TEST
start_address: 0x0
signing_algorithm: ECDSA
signing_key_index: 0x0
public_key_address: 0x8000
signature_address: 0x8060
sign_digest: $D

sign_image: image.bin
parameter_group: TEST
start_address: 0x0
signing_algorithm: MLDSA
signing_key_index: 0x10
signing_context: wolfBoot
public_key_address: 0x9000
signature_address: 0x9A20
sign_digest: $D

EOF
KEYS="--key ap_keys:0=ecc_priv.pem --key ap_pqc_keys:16=mldsa_priv.pem"

"$TOOL" sign --log log.txt $KEYS >/dev/null || fail "sign"
"$TOOL" verify --log log.txt >/dev/null || fail "verify"
echo "ok: ECDSA P-384 + ML-DSA-87 sign and verify"

[ "$("$TOOL" keyhash ecc_pub.pem)" = "$(xxd -p -c 48 ecc_pub_sha384.bin | tr a-f A-F)" ] \
    || fail "keyhash of PEM differs from keygen"
[ "$("$TOOL" keyhash mldsa_pub.bin)" = "$(sha384sum mldsa_pub.bin | cut -d' ' -f1 | tr a-f A-F)" ] \
    || fail "keyhash of raw key is not SHA-384 of the key"
echo "ok: key hashes"

SIG=$("$TOOL" sign-digest --key mldsa_priv.pem --ctx wolfBoot "$D")
[ ${#SIG} -eq $((2 * 4627)) ] || fail "sign-digest ML-DSA length"
SIG=$("$TOOL" sign-digest --key ecc_priv.pem "$D" "$D")
[ "$(echo "$SIG" | wc -l)" -eq 2 ] || fail "sign-digest two digests"
echo "ok: sign-digest"

cp "$IMG" good.bin
flip "$IMG" 0x8070
expect_fail "corrupted ECDSA signature" "$TOOL" verify --log log.txt
cp good.bin "$IMG"
flip "$IMG" 0x9B00
expect_fail "corrupted ML-DSA signature" "$TOOL" verify --log log.txt
cp good.bin "$IMG"
sed 's/signing_context: wolfBoot/signing_context: wolfboot/' log.txt > ctx.txt
expect_fail "wrong ML-DSA context" "$TOOL" verify --log ctx.txt
sed "s/sign_digest: $D/sign_digest: $(digest 1 0x8000)/" log.txt > dig.txt
expect_fail "wrong digest" "$TOOL" verify --log dig.txt
expect_fail "key that does not match the image" "$TOOL" sign --log log.txt \
    --key ap_keys:0=other_priv.pem --key ap_pqc_keys:16=mldsa_priv.pem
expect_fail "missing key" "$TOOL" sign --log log.txt --key ap_keys:0=ecc_priv.pem
expect_fail "key with no index" "$TOOL" sign --log log.txt \
    --key ap_keys:=ecc_priv.pem --key ap_pqc_keys:16=mldsa_priv.pem
expect_fail "ML-DSA key in the ECDSA slot" "$TOOL" sign --log log.txt \
    --key ap_keys:0=mldsa_priv.pem --key ap_pqc_keys:16=mldsa_priv.pem
sed 's/signature_address: 0x9A20/signature_address: 0xBF00/' log.txt > end.txt
expect_fail "signature past the end of the image" "$TOOL" sign --log end.txt $KEYS
sed 's/sign_image: image.bin/sign_image: ..\/image.bin/' log.txt > path.txt
expect_fail "image path outside the directory" "$TOOL" verify --log path.txt
sed '/sign_digest/d' log.txt > short.txt
expect_fail "block with no digest" "$TOOL" verify --log short.txt
sed 's/signature_address: 0x9A20/signature_address: invalid/' log.txt > num.txt
expect_fail "signature address that is not a number" "$TOOL" sign --log num.txt $KEYS
sed 's/signature_address: 0x9A20/signature_address: 0x9A20x/' log.txt > num.txt
expect_fail "signature address with trailing text" "$TOOL" sign --log num.txt $KEYS
sed 's/signing_key_index: 0x10/signing_key_index: 0x100000000000000000/' log.txt > num.txt
expect_fail "key index out of range" "$TOOL" sign --log num.txt $KEYS
sed 's/signature_address: 0x9A20/signature_address: 0x8080/' log.txt > overlap.txt
expect_fail "signature over another signature" "$TOOL" sign --log overlap.txt $KEYS
sed 's/signature_address: 0x9A20/signature_address: 0x8FF0/' log.txt > overlap.txt
expect_fail "signature over a public key" "$TOOL" sign --log overlap.txt $KEYS
sed '/public_key_address: 0x9000/d' log.txt > nopub.txt
expect_fail "block with no public key address" "$TOOL" sign --log nopub.txt $KEYS
cmp -s good.bin "$IMG" || fail "a rejected run modified the image"
if command -v openssl >/dev/null 2>&1; then
    openssl ec -in ecc_priv.pem -no_public -out ecc_nopub.pem 2>/dev/null
    "$TOOL" sign-digest --key ecc_nopub.pem "$D" >/dev/null \
        || fail "P-384 key without a public key did not load"
    echo "ok: P-384 key without a public key loads"
fi
ls ./*.tmp >/dev/null 2>&1 && fail "a rejected run left a temporary file"

# Two images in one run: both are staged before either is replaced
for f in image.bin image2.bin; do
    cp good.bin "$f"
    dd if=/dev/zero of="$f" bs=1 seek=$((0x8060)) count=96 conv=notrunc status=none
    dd if=/dev/zero of="$f" bs=1 seek=$((0x9A20)) count=4627 conv=notrunc status=none
done
cp image.bin blank.bin
awk 'BEGIN{RS="";ORS="\n\n"} NR==3{sub(/image.bin/,"image2.bin")} {print}' log.txt > multi.txt
sed 's/signature_address: 0x9A20/signature_address: 0xBF00/' multi.txt > multibad.txt
expect_fail "second image of a run with a bad block" "$TOOL" sign --log multibad.txt $KEYS
cmp -s blank.bin image.bin && cmp -s blank.bin image2.bin \
    || fail "a rejected two-image run modified an image"
"$TOOL" sign --log multi.txt $KEYS >/dev/null || fail "sign two images"
"$TOOL" verify --log multi.txt >/dev/null || fail "verify two images"
cmp -s blank.bin image.bin && fail "first image of a two-image run not signed"
cmp -s blank.bin image2.bin && fail "second image of a two-image run not signed"
ls ./*.tmp >/dev/null 2>&1 && fail "a two-image run left a temporary file"
echo "ok: two images signed in one run"
cp good.bin "$IMG"

# An LMS key held by another signer is refused before its state is read
if command -v flock >/dev/null; then
    { printf '\x00\x00\x00\x36'; head -c 48 /dev/zero; head -c 64 /dev/urandom; } > busy.lms
    flock busy.lms.lock sleep 5 &
    sleep 0.5
    expect_fail "LMS key in use by another signer" "$TOOL" sign-digest --key busy.lms "$D"
    kill %1 2>/dev/null || true
    wait 2>/dev/null || true
fi

if [ "${TS50X_TEST_LMS:-0}" = "1" ]; then
    "$TOOL" keygen --alg lms --lms m24 --out lms >/dev/null
    expect_fail "LMS key overwrite" "$TOOL" keygen --alg lms --out lms
    put lms_pub.bin 0xA000
    cat > lms.txt <<EOF
sign_image: image.bin
signing_algorithm: LMS
signing_key_index: 0x10
public_key_address: 0xA000
signature_address: 0xA100
sign_digest: $D

EOF
    cp lms_priv.lms lms_before.lms
    "$TOOL" sign --log lms.txt --key ap_pqc_keys:16=lms_priv.lms >/dev/null || fail "LMS sign"
    "$TOOL" verify --log lms.txt >/dev/null || fail "LMS verify"
    cmp -s lms_before.lms lms_priv.lms && fail "LMS state not advanced"
    echo "ok: LMS SHA256/192 H20 W4 sign, verify and state update"

    "$TOOL" keygen --alg lms --lms m32 --out lms32 >/dev/null
    put lms32_pub.bin 0xB000
    sed -e 's/0xA000/0xB000/' -e 's/0xA100/0xB040/' lms.txt > lms32.txt
    "$TOOL" sign --log lms32.txt --key ap_pqc_keys:16=lms32_priv.lms >/dev/null || fail "LMS m32 sign"
    "$TOOL" verify --log lms32.txt >/dev/null || fail "LMS m32 verify"
    echo "ok: LMS SHA256 H20 W4 sign and verify"
fi

if [ $FAILS -ne 0 ]; then
    echo "$FAILS failure(s)"
    exit 1
fi
echo "All TS50x signing tests passed"
