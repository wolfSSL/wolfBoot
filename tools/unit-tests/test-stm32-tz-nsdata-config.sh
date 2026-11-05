#!/bin/sh

# test-stm32-tz-nsdata-config.sh
#
# Placement rules of the STM32 TrustZone non-secure data window
# (WOLFBOOT_NS_DATA_ADDRESS, WOLFBOOT_NS_DATA_SIZE in hal/stm32_tz.c): each
# bad placement must stop the build with its own error, and a good one must
# build. Uses the stm32h5-tz.config layout of unit-stm32-tz-nsdata.c.
#
# Copyright (C) 2026 wolfSSL Inc.
#
# This file is part of wolfBoot.
#
# wolfBoot is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.
#
# wolfBoot is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <https://www.gnu.org/licenses/>.

set -eu

DIR=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
CC=${CC:-gcc}
CFLAGS="-I$DIR -I$DIR/../../src -I$DIR/../../include \
-I$DIR/../../lib/wolfssl -I$DIR/../.. -DUNIT_TEST -DWOLFSSL_USER_SETTINGS \
-std=gnu17"

compile()
{
    # shellcheck disable=SC2086
    $CC $CFLAGS -fsyntax-only "$@" "$DIR/unit-stm32-tz-nsdata.c" 2>&1
}

expect_rejected()
{
    expected=$1
    shift
    if output=$(compile "$@"); then
        printf 'placement unexpectedly accepted: %s\n' "$*" >&2
        exit 1
    fi
    if ! printf '%s\n' "$output" | grep -Fq "$expected"; then
        printf 'placement %s: expected "%s", got:\n%s\n' "$*" "$expected" \
            "$output" >&2
        exit 1
    fi
}

expect_accepted()
{
    if ! output=$(compile "$@"); then
        printf 'placement unexpectedly refused: %s\n%s\n' "$*" "$output" >&2
        exit 1
    fi
}

window()
{
    printf -- '-DWOLFBOOT_NS_DATA_ADDRESS=%s -DWOLFBOOT_NS_DATA_SIZE=%s' "$1" "$2"
}

# shellcheck disable=SC2046
{
expect_accepted $(window 0x081A2000 0x6000)
expect_accepted $(window 0x0C1A2000 0x6000)
expect_accepted $(window 0x081B0000 0x2000)

expect_rejected "non-zero multiples of 32" $(window 0x081A2000 0)
expect_rejected "non-zero multiples of 32" $(window 0x081A2010 0x6000)
expect_rejected "non-zero multiples of 32" $(window 0x081A2000 0x6010)
expect_rejected "inside internal flash" $(window 0x081FFFE0 0x40)
expect_rejected "inside internal flash" $(window 0x0C1FFFE0 0x40)
expect_rejected "inside internal flash" $(window 0x08200000 0x2000)
expect_rejected "must be above wolfBoot" $(window 0x08040000 0x2000)
expect_rejected "overlaps the boot partition" $(window 0x08080000 0x2000)
expect_rejected "overlaps the update partition" $(window 0x08110000 0x2000)
expect_rejected "overlaps the update partition" $(window 0x081B0000 0x2000) \
    -DWOLFBOOT_PARTITION_UPDATE_SIZE=0xC0000
expect_rejected "overlaps the swap partition" $(window 0x081A0000 0x2000)
expect_rejected "not PULL_LINKER_DEFINES" $(window 0x081A2000 0x6000) \
    -DPULL_LINKER_DEFINES
}

printf 'stm32 TrustZone non-secure data window placements: ok\n'
