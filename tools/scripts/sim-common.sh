#!/bin/bash
# Helpers shared by the simulator scripts that assemble their own flash
# images: partition layout from .config, signing options, image assembly,
# and boot outcome checks. Source it from the wolfBoot root after building
# test-sim-internal-flash-with-update.

if [ ! -f .config ] || [ ! -x ./wolfboot.elf ] || [ ! -f test-app/image.elf ]; then
    echo "Build the simulator first (make test-sim-internal-flash-with-update)." >&2
    exit 1
fi

cfg() { sed -n "s/^$1?*=//p" .config | tail -1; }

SIM_SIGN=$(cfg SIGN)
SIM_HASH=$(cfg HASH)
SIM_SIGN=${SIM_SIGN:-ED25519}
SIM_HASH=${SIM_HASH:-SHA256}
SIGNOPT="--$(echo "$SIM_SIGN" | tr 'A-Z' 'a-z') --$(echo "$SIM_HASH" | tr 'A-Z' 'a-z')"
KEYGENOPT="--$(echo "$SIM_SIGN" | tr 'A-Z' 'a-z')"
BOOT_ADDR=$(($(cfg WOLFBOOT_PARTITION_BOOT_ADDRESS)))
UPDATE_ADDR=$(($(cfg WOLFBOOT_PARTITION_UPDATE_ADDRESS)))
SWAP_ADDR=$(($(cfg WOLFBOOT_PARTITION_SWAP_ADDRESS)))
SECTOR_SIZE=$(($(cfg WOLFBOOT_SECTOR_SIZE)))
SIM_HDR_SIZE=$(cfg IMAGE_HEADER_SIZE)
SIM_HDR_SIZE=${SIM_HDR_SIZE:-256}
SIM_FAILS=0

# With WOLFBOOT_TPM_POLICY_NV=1 the revocation mask and the security version
# live in the TPM, read and cleared with tools/tpm/policy_nv.
SIM_TPM_POLICY=0
if grep -Eq '^WOLFBOOT_TPM_POLICY_NV\??=1' .config; then
    SIM_TPM_POLICY=1
    [ -x tools/tpm/policy_nv ] || {
        echo "Build tools/tpm/policy_nv first (make tpmtools)." >&2
        exit 1
    }
fi

# sim_policy NAME: "revoked" mask (hex, or none) or "svn" floor from the TPM
sim_policy() {
    ./tools/tpm/policy_nv 2>/dev/null | sed -n "s/^$1 //p"
}

# sim_policy_reset: forget the stored revocation mask and security version
sim_policy_reset() {
    rm -f sim_revoked_keys.dd sim_security_version.dd
    if [ "$SIM_TPM_POLICY" = 1 ]; then
        ./tools/tpm/policy_nv -clear >/dev/null 2>&1 || exit 1
    fi
}

# sim_sign KEY VERSION OUT [sign options...]: sign test-app/image.elf to OUT
sim_sign() {
    local key=$1 ver=$2 out=$3 tmp
    shift 3
    tmp=$(mktemp -d)
    cp test-app/image.elf "$tmp/image.elf"
    ./tools/keytools/sign $SIGNOPT "$@" "$tmp/image.elf" "$key" "$ver" \
        >/dev/null || { echo "sign failed: $out" >&2; exit 1; }
    mv "$tmp/image_v${ver}_signed.bin" "$out"
    rm -rf "$tmp"
}

# sim_append_tlv IN OUT TYPE VALUE32: copy IN to OUT with a 4-byte TLV
# written into the header padding after the signature, outside the signed part
sim_append_tlv() {
    python3 - "$1" "$2" "$3" "$4" "${SIM_HDR_SIZE}" "${5:-4}" <<'PYEOF' || exit 1
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
typ, val, hdr, ln = (int(a, 0) for a in sys.argv[3:7])
img = bytearray(open(src, 'rb').read())
p = end = 8
while p + 4 <= hdr:
    if img[p] == 0xFF:
        p += 1
        continue
    t, l = struct.unpack_from('<HH', img, p)
    if t == 0:
        break
    p += 4 + l
    end = p
if end + 8 > hdr:
    sys.exit("no room for the TLV in the header")
tlv = struct.pack('<HH', typ, ln) + struct.pack('<I', val)[:ln]
img[end:end + len(tlv)] = tlv
open(dst, 'wb').write(img)
PYEOF
}

# sim_assemble BOOT_IMAGE UPDATE_IMAGE ("-" leaves the partition erased)
sim_assemble() {
    local args=(0 wolfboot.bin)
    [ "$1" != "-" ] && args+=("$BOOT_ADDR" "$1")
    [ "$2" != "-" ] && args+=("$UPDATE_ADDR" "$2")
    args+=("$SWAP_ADDR" erased_sec.dd)
    rm -f internal_flash.dd
    ./tools/bin-assemble/bin-assemble internal_flash.dd "${args[@]}" \
        >/dev/null 2>&1 || exit 1
    truncate -s $((SWAP_ADDR + SECTOR_SIZE)) internal_flash.dd
}

# sim_put_update IMAGE: replace the image in the UPDATE partition, keeping
# its trailer (and so its update state)
sim_put_update() {
    dd if="$1" of=internal_flash.dd bs=4096 oflag=seek_bytes \
        seek="$UPDATE_ADDR" conv=notrunc status=none
}

# sim_boot [args...]: prints "BOOT vN", "PANIC" or "RC n"
sim_boot() {
    local v rc
    v=$(timeout 10s ./wolfboot.elf "$@" get_version 2>/dev/null)
    rc=$?
    if [ $rc -eq 0 ] && [ -n "$v" ]; then
        echo "BOOT v$v"
    elif [ $rc -eq 80 ]; then
        echo "PANIC"
    else
        echo "RC $rc"
    fi
}

# sim_expect NAME EXPECTED OBSERVED
sim_expect() {
    if [ "$2" = "$3" ]; then
        printf 'PASS  %-58s %s\n' "$1" "$3"
    else
        printf 'FAIL  %-58s expected "%s", got "%s"\n' "$1" "$2" "$3"
        SIM_FAILS=$((SIM_FAILS + 1))
    fi
}
