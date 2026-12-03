#!/bin/bash
# Security version floor (SECURITY_VERSION=1) on the simulator.
#
# Images carry their security version in the signed HDR_SECURITY_VERSION TLV.
# A confirmed image raises the floor kept in sim_security_version.dd; images
# below the floor, without the TLV once a floor is set, or with a malformed
# TLV are refused, and an unconfirmed update does not raise the floor.

set -u
. "$(dirname "$0")/sim-common.sh"

grep -Eq '^SECURITY_VERSION\??=1' .config || {
    echo "SECURITY_VERSION=1 is required in .config." >&2
    exit 1
}

HDR_SECURITY_VERSION=0x37
KEY=wolfboot_signing_private_key.der
W=$(mktemp -d)
trap 'rm -rf "$W"; sim_policy_reset' EXIT

floor() {
    if [ "$SIM_TPM_POLICY" = 1 ]; then
        sim_policy svn
    elif [ -s sim_security_version.dd ]; then
        od -An -tu4 sim_security_version.dd | tr -d ' '
    else
        echo 0
    fi
}

svn() { # VERSION SVN OUT [TLV length, only for a malformed TLV]
    if [ -n "${4:-}" ]; then
        sim_sign "$KEY" "$1" "$3" --custom-tlv $HDR_SECURITY_VERSION "$4" "$2"
    else
        sim_sign "$KEY" "$1" "$3" --security-version "$2"
    fi
}

svn 1 1 "$W/v1s1.bin"
svn 2 2 "$W/v2s2.bin"
svn 3 1 "$W/v3s1.bin"
svn 3 3 "$W/v3s3.bin"
sim_sign "$KEY" 4 "$W/v4nosvn.bin"
svn 4 5 "$W/v4bad.bin" 2
sim_append_tlv "$W/v4nosvn.bin" "$W/v4tail.bin" $HDR_SECURITY_VERSION 5
sim_append_tlv "$W/v4nosvn.bin" "$W/v4empty.bin" $HDR_SECURITY_VERSION 0 0

sim_policy_reset
sim_assemble "$W/v1s1.bin" -
sim_boot success >/dev/null
sim_boot >/dev/null
sim_expect "confirmed SVN 1 image sets the floor" "1" "$(floor)"

sim_assemble "$W/v1s1.bin" "$W/v2s2.bin"
sim_boot update_trigger >/dev/null
sim_boot success >/dev/null
sim_expect "SVN 2 update in TESTING leaves the floor" "1" "$(floor)"
sim_boot >/dev/null
sim_expect "confirmed SVN 2 update raises the floor" "2" "$(floor)"

sim_assemble "$W/v2s2.bin" "$W/v3s1.bin"
sim_boot update_trigger >/dev/null
sim_expect "higher version with lower SVN is refused as update" "BOOT v2" "$(sim_boot)"

sim_assemble "$W/v1s1.bin" -
sim_expect "boot image below the floor is refused" "PANIC" "$(sim_boot)"

sim_assemble "$W/v2s2.bin" "$W/v3s3.bin"
sim_boot update_trigger >/dev/null
sim_boot >/dev/null
sim_expect "unconfirmed SVN 3 update falls back" "BOOT v2" "$(sim_boot)"
sim_expect "fallback leaves the floor" "2" "$(floor)"

sim_assemble "$W/v4nosvn.bin" -
sim_expect "image without SVN TLV is refused once a floor is set" "PANIC" "$(sim_boot)"

# An image for another partition id booted from BOOT never sets the floor
sim_sign "$KEY" 5 "$W/v5s5part2.bin" --id 2 --security-version 5
sim_policy_reset
sim_assemble "$W/v5s5part2.bin" -
sim_boot success >/dev/null
sim_expect "non-application image in BOOT still boots" "BOOT v5" "$(sim_boot)"
sim_expect "non-application image does not set the floor" "0" "$(floor)"

if [ "$SIM_TPM_POLICY" != 1 ]; then
    # A floor that cannot be raised (reads as 0, writes fail even as root):
    # production builds stop, others boot
    sim_policy_reset
    ln -s /dev/full sim_security_version.dd
    sim_assemble "$W/v2s2.bin" -
    sim_boot success >/dev/null
    if grep -Eq '^WOLFBOOT_PRODUCTION\??=1' .config; then
        sim_expect "production build stops when the floor cannot be raised" \
            "PANIC" "$(sim_boot)"
    else
        sim_expect "floor that cannot be raised is reported, boot continues" \
            "BOOT v2" "$(sim_boot)"
    fi
fi

sim_policy_reset
sim_assemble "$W/v4bad.bin" -
sim_expect "malformed SVN TLV is refused" "PANIC" "$(sim_boot)"

sim_policy_reset
sim_assemble "$W/v4tail.bin" -
sim_expect "SVN TLV outside the signed header is refused" "PANIC" "$(sim_boot)"

sim_policy_reset
sim_assemble "$W/v4empty.bin" -
sim_expect "empty SVN TLV is refused" "PANIC" "$(sim_boot)"

if [ "$SIM_TPM_POLICY" = 0 ]; then
    sim_policy_reset
    sim_assemble "$W/v1s1.bin" -
    sim_boot success >/dev/null
    sim_boot >/dev/null
    truncate -s 2 sim_security_version.dd
    sim_expect "unreadable floor refuses every image" "PANIC" "$(sim_boot)"
fi

sim_policy_reset
sim_assemble "$W/v1s1.bin" "$W/v2s2.bin"
sim_boot update_trigger >/dev/null
sim_boot success update_trigger >/dev/null
sim_put_update "$W/v3s1.bin"
sim_expect "update staged with a confirm is checked against its floor" "BOOT v2" "$(sim_boot)"
sim_expect "confirmed image floor committed before the update" "2" "$(floor)"

if [ "$SIM_TPM_POLICY" = 1 ]; then
    svn 2 65 "$W/v2s65.bin"
    sim_assemble "$W/v2s65.bin" -
    sim_expect "security version above the TPM backend's 64 is refused" \
        "PANIC" "$(sim_boot)"

    ./tools/tpm/policy_nv -foreign >/dev/null 2>&1 || exit 1
    sim_assemble "$W/v2s2.bin" -
    sim_expect "SVN index not created by wolfBoot is refused" "PANIC" \
        "$(sim_boot)"
fi

exit $SIM_FAILS
