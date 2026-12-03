#!/bin/bash
# Signing key revocation (KEY_REVOCATION=1) on the simulator.
#
# Rebuilds the keystore with two keys (slot 0 and slot 1), then checks that a
# confirmed image signed by key 1 carrying HDR_KEY_REVOKE=0x1 revokes key 0,
# that images signed by key 0 are then refused, that an unconfirmed update
# does not revoke, and that an image cannot revoke the key that signed it.
# The revocation mask lives in sim_revoked_keys.dd.

set -u
. "$(dirname "$0")/sim-common.sh"

grep -Eq '^KEY_REVOCATION\??=1' .config || {
    echo "KEY_REVOCATION=1 is required in .config." >&2
    exit 1
}

HDR_KEY_REVOKE=0x36
W=$(mktemp -d)
trap 'rm -rf "$W"; sim_policy_reset' EXIT

rm -f src/keystore.c
./tools/keytools/keygen $KEYGENOPT -g "$W/key0.der" -g "$W/key1.der" \
    >/dev/null || exit 1
make -s wolfboot.elf wolfboot.bin >/dev/null || exit 1

revoked() {
    if [ "$SIM_TPM_POLICY" = 1 ]; then
        sim_policy revoked
    elif [ -s sim_revoked_keys.dd ]; then
        od -An -tx4 sim_revoked_keys.dd | tr -d ' '
    else
        echo none
    fi
}

sim_sign "$W/key0.der" 1 "$W/k0v1.bin"
sim_sign "$W/key1.der" 2 "$W/k1v2rev.bin" --revoke-keys 0x1
sim_sign "$W/key0.der" 3 "$W/k0v3.bin"
sim_sign "$W/key1.der" 2 "$W/k1v2self.bin" --revoke-keys 0x2
sim_sign "$W/key1.der" 2 "$W/k1v2.bin"
sim_sign "$W/key1.der" 2 "$W/k1v2short.bin" --custom-tlv $HDR_KEY_REVOKE 2 0x1
sim_append_tlv "$W/k1v2.bin" "$W/k1v2tail.bin" $HDR_KEY_REVOKE 0x1

sim_policy_reset
sim_assemble "$W/k0v1.bin" "$W/k1v2rev.bin"
sim_expect "key 0 image boots before revocation" "BOOT v1" "$(sim_boot update_trigger)"
sim_boot success >/dev/null
sim_expect "unconfirmed update does not revoke" "none" "$(revoked)"
sim_boot >/dev/null
sim_expect "confirmed key 1 image revokes key 0" "00000001" "$(revoked)"

sim_assemble "$W/k1v2rev.bin" "$W/k0v3.bin"
sim_boot update_trigger >/dev/null
sim_expect "newer update signed by revoked key is refused" "BOOT v2" "$(sim_boot)"
sim_assemble "$W/k0v1.bin" -
sim_expect "boot image signed by revoked key is refused" "PANIC" "$(sim_boot)"

sim_policy_reset
sim_assemble "$W/k0v1.bin" "$W/k1v2rev.bin"
sim_boot update_trigger >/dev/null
sim_boot >/dev/null
sim_expect "unconfirmed revoking update falls back to key 0 image" "BOOT v1" "$(sim_boot)"
sim_expect "fallback leaves key 0 valid" "none" "$(revoked)"

sim_policy_reset
sim_assemble "$W/k0v1.bin" "$W/k1v2self.bin"
sim_boot update_trigger >/dev/null
sim_expect "update revoking its own signing key is refused" "BOOT v1" "$(sim_boot)"
sim_expect "image cannot revoke its own signing key" "none" "$(revoked)"

sim_policy_reset
sim_assemble "$W/k1v2tail.bin" -
sim_expect "revocation mask outside the signed header is refused" "PANIC" "$(sim_boot)"
sim_expect "unsigned revocation mask revokes nothing" "none" "$(revoked)"

if [ "$SIM_TPM_POLICY" = 1 ]; then
    ./tools/tpm/policy_nv -foreign >/dev/null 2>&1 || exit 1
    sim_assemble "$W/k1v2.bin" -
    sim_expect "revocation index not created by wolfBoot is refused" "PANIC" \
        "$(sim_boot)"
fi

sim_policy_reset
sim_assemble "$W/k1v2short.bin" -
sim_expect "revocation mask that is not 4 bytes is refused" "PANIC" "$(sim_boot)"

if [ "$SIM_TPM_POLICY" = 0 ]; then
    sim_policy_reset
    sim_assemble "$W/k0v1.bin" -
    printf 'xx' > sim_revoked_keys.dd
    sim_expect "unreadable revocation mask refuses every key" "PANIC" "$(sim_boot)"
fi

sim_policy_reset
sim_assemble "$W/k0v1.bin" "$W/k1v2rev.bin"
sim_boot update_trigger >/dev/null
sim_boot success update_trigger >/dev/null
sim_put_update "$W/k0v3.bin"
sim_expect "update staged with a confirm is checked against its mask" "BOOT v2" "$(sim_boot)"
sim_expect "confirmed image mask committed before the update" "00000001" "$(revoked)"

exit $SIM_FAILS
