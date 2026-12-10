#!/usr/bin/env python3
# csec_pyocd.py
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
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1335, USA
"""CSEc provisioning of the NXP MCXE247 through pyOCD, with the onboard
MCU-Link or any other probe pyOCD supports. It does what
e247_csec_pgmpart.cmm and e247_csec_load_test_keys.cmm do with TRACE32:

  csec_pyocd.py check       read-only: print SIM_SDID, SIM_FCFG1, FSTAT and
                            FCSESTAT (default)
  csec_pyocd.py pgmpart     partition the FlexNVM for CSEc (PGMPART), only
                            on a part that has never been partitioned
  csec_pyocd.py load-keys   load the wolfCrypt test keys into KEY_1 and
                            KEY_2 (see csec_key_update.py) and check the
                            M4 and M5 the engine returns
  csec_pyocd.py load-master-key --master-key HEX
                            load MASTER_ECU_KEY (no flags) into an empty
                            slot, needed before erase-keys
  csec_pyocd.py erase-keys --yes-erase-all-keys --master-key HEX
                            CMD_DBG_CHAL and CMD_DBG_AUTH: erase every CSEc
                            key, the EEPROM data and the partition, putting
                            the part back to its factory state

The CPU is reset and held halted while the script runs, so the application
cannot start CSEc or flash commands of its own, then reset and let run. On
an error it is left halted.

pgmpart is a once per device step. It erases the FlexNVM, and once keys are
allocated Erase All Blocks no longer works until CMD_DBG_CHAL and
CMD_DBG_AUTH delete all keys. Do not reset or remove power while it runs or
while a key loads. load-keys only succeeds on empty slots; a slot that
already holds a key is left unchanged.

erase-keys derives its authorization from MASTER_ECU_KEY, passed with
--master-key, --master-key-file or the CSEC_MASTER_KEY environment
variable (the last two keep it out of shell history) and checked against
the GET_ID MAC first. With MASTER_ECU_KEY
empty (GET_ID returns a zero MAC) the MCXE247 refuses DBG_AUTH with
ERC_GENERAL_ERROR whatever the authorization, so the command stops then. A
failed authorization erases nothing.
A write protected key blocks the erase for good. After a successful erase
run pgmpart and load-keys again. Never reset or remove power while it runs.

Needs pyOCD with the MCXE247 pack (pyocd pack install mcxe247vlq) and the
Python cryptography package.
"""

import argparse
import os
import sys
import time

from csec_key_update import (BLANK_KEY, CMD_LOAD_KEY, PRAM, TEST_COUNTER,
                             TEST_KEY, TEST_SLOTS, aes_cmac, m1_to_m5,
                             selftest, she_kdf, words)

SIM_SDID = 0x40048024
SIM_FCFG1 = 0x4004804C
FTFC_FSTAT = 0x40020000
FTFC_FCSESTAT = 0x4002002C
# FCCOB0..FCCOB5 byte addresses (each word holds FCCOB bytes in reverse)
FTFC_FCCOB = [0x40020007, 0x40020006, 0x40020005, 0x40020004,
              0x4002000B, 0x4002000A]

FSTAT_CCIF = 0x80
FSTAT_ACCERR = 0x20
FSTAT_FPVIOL = 0x10
FSTAT_MGSTAT0 = 0x01

CMD_PGMPART = 0x80
# Key size 0x3 (20 slots), SFE 0, FlexRAM load 0, EEESIZE 0x2 (4 KB),
# DEPART 0x4 (64 KB EEPROM backup); see e247_csec_pgmpart.cmm
PGMPART_ARGS = [0x03, 0x00, 0x00, 0x02, 0x04]
DEPART_NONE = 0xF
DEPART_CSEC = 0x4

CMD_INIT_RNG = 0x0A
CMD_GET_ID = 0x10
CMD_DBG_CHAL = 0x12
CMD_DBG_AUTH = 0x13
DEBUG_KEY_C = bytes.fromhex("010353484500800000000000000000b0")
FCSESTAT_RIN = 0x20

MASTER_ECU_KEY_ID = 0x1

ERC_NO_ERROR = 0x0001


class CsecError(Exception):
    pass


def depart(fcfg1):
    return (fcfg1 >> 12) & 0xF


def wait_ccif(target, timeout):
    end = time.monotonic() + timeout
    while True:
        fstat = target.read8(FTFC_FSTAT)
        if fstat & FSTAT_CCIF:
            return fstat
        if time.monotonic() > end:
            return fstat
        time.sleep(0.001)


def status(target):
    sdid = target.read32(SIM_SDID)
    fcfg1 = target.read32(SIM_FCFG1)
    print("SIM_SDID=0x%08x SIM_FCFG1=0x%08x DEPART=0x%x EEERAMSIZE=0x%x" %
          (sdid, fcfg1, depart(fcfg1), (fcfg1 >> 16) & 0xF))
    print("FSTAT=0x%02x FCSESTAT=0x%02x" %
          (target.read8(FTFC_FSTAT), target.read8(FTFC_FCSESTAT)))
    if (sdid & 0x80) == 0:
        raise CsecError("SIM_SDID[7] clear, this part has no CSEc")
    return fcfg1


def cmd_check(target):
    fcfg1 = status(target)
    if depart(fcfg1) == DEPART_NONE:
        print("FlexNVM not partitioned; run pgmpart to partition it")
    else:
        print("FlexNVM partitioned (DEPART=0x%x)" % depart(fcfg1))


def cmd_pgmpart(target):
    fcfg1 = status(target)
    if depart(fcfg1) != DEPART_NONE:
        print("FlexNVM already partitioned (DEPART=0x%x), nothing done" %
              depart(fcfg1))
        return
    if (wait_ccif(target, 1.0) & FSTAT_CCIF) == 0:
        raise CsecError("flash controller busy (CCIF clear)")
    target.write8(FTFC_FSTAT, FSTAT_ACCERR | FSTAT_FPVIOL)
    for addr, val in zip(FTFC_FCCOB, [CMD_PGMPART] + PGMPART_ARGS):
        target.write8(addr, val)
    print("launching PGMPART")
    target.write8(FTFC_FSTAT, FSTAT_CCIF)
    fstat = wait_ccif(target, 30.0)
    print("PGMPART done, FSTAT=0x%02x" % fstat)
    if (fstat & FSTAT_CCIF) == 0:
        raise CsecError("PGMPART still running after 30 s; do not reset")
    if fstat & (FSTAT_ACCERR | FSTAT_FPVIOL | FSTAT_MGSTAT0):
        raise CsecError("PGMPART failed")
    # The partition takes effect at the next reset
    target.reset_and_halt()
    fcfg1 = target.read32(SIM_FCFG1)
    print("after reset: SIM_FCFG1=0x%08x DEPART=0x%x FCSESTAT=0x%02x" %
          (fcfg1, depart(fcfg1), target.read8(FTFC_FCSESTAT)))
    if depart(fcfg1) != DEPART_CSEC:
        raise CsecError("DEPART is not 0x%x after reset" % DEPART_CSEC)


def run_cmd(target, name, header, data, out_off, out_len, timeout):
    """Run one CSEc command: data goes to page 1 onward, out_len bytes are
    read back from out_off bytes into page 1. Returns (erc, out)."""
    if (wait_ccif(target, 1.0) & FSTAT_CCIF) == 0:
        raise CsecError("flash controller busy (CCIF clear)")
    target.write8(FTFC_FSTAT, FSTAT_ACCERR | FSTAT_FPVIOL)
    # Clear the ERC word so a rejected command cannot show an old one
    target.write32(PRAM + 4, 0)
    for i, w in enumerate(words(data)):
        target.write32(PRAM + 16 + 4 * i, w)
    # Writing the header starts the command
    target.write32(PRAM, header)
    fstat = wait_ccif(target, timeout)
    if (fstat & FSTAT_CCIF) == 0:
        raise CsecError("%s did not finish; do not reset" % name)
    erc = target.read32(PRAM + 4) >> 16
    out = b"".join(target.read32(PRAM + 16 + out_off + 4 * i)
                   .to_bytes(4, "big") for i in range(out_len // 4))
    for i in range(28):
        target.write32(PRAM + 16 + 4 * i, 0)
    print("%s FSTAT=0x%02x ERC=0x%04x" % (name, fstat, erc))
    if fstat & (FSTAT_ACCERR | FSTAT_FPVIOL):
        raise CsecError("%s rejected (ACCERR/FPVIOL)" % name)
    return erc, out


def load_key(target, name, key_id, flags, new_key=TEST_KEY):
    m1, m2, m3, _, _ = m1_to_m5(b"\x00" * 15, key_id, key_id, BLANK_KEY,
                                new_key, TEST_COUNTER, flags)
    print("loading %s" % name)
    erc, got = run_cmd(target, name, (CMD_LOAD_KEY << 24) | key_id,
                       m1 + m2 + m3, 0x40, 48, 5.0)
    if erc != ERC_NO_ERROR:
        print("%s: ERC 0x%04x, key not loaded" % (name, erc))
        return False
    uid = got[:15]
    _, _, _, m4, m5 = m1_to_m5(uid, key_id, key_id, BLANK_KEY, new_key,
                               TEST_COUNTER, flags)
    if got[:32] != m4 or got[32:] != m5:
        print("%s: M4/M5 mismatch" % name)
        return False
    print("%s: M4/M5 OK (UID %s)" % (name, uid.hex()))
    return True


def cmd_load_keys(target):
    fcfg1 = status(target)
    if depart(fcfg1) == DEPART_NONE:
        raise CsecError("FlexNVM not partitioned for CSEc; run pgmpart")
    ok = True
    for name, key_id, flags in TEST_SLOTS:
        if not load_key(target, name, key_id, flags):
            ok = False
    print("done, FCSESTAT=0x%02x" % target.read8(FTFC_FCSESTAT))
    return ok


def cmd_load_master_key(target, master_key):
    fcfg1 = status(target)
    if depart(fcfg1) == DEPART_NONE:
        raise CsecError("FlexNVM not partitioned for CSEc; run pgmpart")
    # Never write protected, or the part could never be erased
    return load_key(target, "MASTER_ECU_KEY", MASTER_ECU_KEY_ID, 0,
                    master_key)


def cmd_erase_keys(target, master_key):
    status(target)
    erc, out = run_cmd(target, "GET_ID", CMD_GET_ID << 24, b"\x00" * 16,
                       16, 32, 1.0)
    if erc != ERC_NO_ERROR:
        raise CsecError("GET_ID failed")
    uid, sreg, mac = out[:15], out[15], out[16:]
    print("UID %s SREG=0x%02x MAC %s" % (uid.hex(), sreg, mac.hex()))
    if mac == b"\x00" * 16:
        raise CsecError("MASTER_ECU_KEY is empty; DBG_AUTH cannot erase "
                        "keys until one is loaded")
    if master_key is None:
        raise CsecError("MASTER_ECU_KEY is loaded, pass --master-key")
    elif aes_cmac(master_key, b"\x00" * 16 + out[:16]) != mac:
        raise CsecError("--master-key does not match the GET_ID MAC")
    if (target.read8(FTFC_FCSESTAT) & FCSESTAT_RIN) == 0:
        erc, _ = run_cmd(target, "INIT_RNG", CMD_INIT_RNG << 24, b"", 0, 0,
                         1.0)
        if erc != ERC_NO_ERROR:
            raise CsecError("INIT_RNG failed")
    erc, chal = run_cmd(target, "DBG_CHAL", CMD_DBG_CHAL << 24, b"", 0, 16,
                        1.0)
    if erc != ERC_NO_ERROR:
        raise CsecError("DBG_CHAL failed")
    k = she_kdf(master_key, DEBUG_KEY_C)
    auth = aes_cmac(k, chal + uid)
    print("launching DBG_AUTH (erases all keys)")
    erc, _ = run_cmd(target, "DBG_AUTH", CMD_DBG_AUTH << 24, auth, 0, 0,
                     30.0)
    if erc != ERC_NO_ERROR:
        raise CsecError("DBG_AUTH failed, nothing erased")
    # The erase of the partition takes effect at the next reset
    target.reset_and_halt()
    fcfg1 = target.read32(SIM_FCFG1)
    print("after reset: SIM_FCFG1=0x%08x DEPART=0x%x FCSESTAT=0x%02x" %
          (fcfg1, depart(fcfg1), target.read8(FTFC_FCSESTAT)))
    if depart(fcfg1) != DEPART_NONE:
        raise CsecError("DEPART is not 0x%x after reset" % DEPART_NONE)
    print("all keys erased; run pgmpart and load-keys to provision again")


def main():
    p = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command", nargs="?", default="check",
                   choices=["check", "pgmpart", "load-keys",
                            "load-master-key", "erase-keys"])
    p.add_argument("--yes-erase-all-keys", action="store_true",
                   help="required by erase-keys")
    p.add_argument("--master-key",
                   help="MASTER_ECU_KEY as 32 hex digits, required by "
                   "load-master-key and erase-keys (or use "
                   "--master-key-file or CSEC_MASTER_KEY)")
    p.add_argument("--master-key-file",
                   help="file holding MASTER_ECU_KEY as 32 hex digits")
    p.add_argument("-t", "--target", default="mcxe247vlq",
                   help="pyOCD target type (default mcxe247vlq)")
    p.add_argument("-u", "--uid", help="probe unique ID, if more than one")
    p.add_argument("-f", "--frequency", type=int, default=1000000,
                   help="SWD clock in Hz (default 1000000)")
    args = p.parse_args()
    master_key = None
    if args.command == "erase-keys" and not args.yes_erase_all_keys:
        print("erase-keys deletes every CSEc key and the partition; "
              "add --yes-erase-all-keys")
        return 1
    if args.command in ("load-master-key", "erase-keys"):
        hexkey = args.master_key
        if hexkey is None and args.master_key_file is not None:
            try:
                with open(args.master_key_file) as f:
                    hexkey = f.read()
            except OSError as e:
                print("cannot read --master-key-file: %s" % e)
                return 1
        if hexkey is None:
            hexkey = os.environ.get("CSEC_MASTER_KEY")
        if hexkey is None:
            print("%s needs --master-key, --master-key-file or "
                  "CSEC_MASTER_KEY" % args.command)
            return 1
        try:
            master_key = bytes.fromhex(hexkey.strip())
        except ValueError:
            master_key = b""
        if len(master_key) != 16:
            print("the master key must be 32 hex digits")
            return 1

    selftest()
    try:
        from pyocd.core.helpers import ConnectHelper
    except ImportError:
        print("pyOCD is not installed (pip install pyocd)")
        return 1

    # On an error the CPU stays halted, as a command may still be running
    session = ConnectHelper.session_with_chosen_probe(
        blocking=False, unique_id=args.uid, target_override=args.target,
        options={"frequency": args.frequency, "connect_mode": "halt",
                 "resume_on_disconnect": False})
    if session is None:
        print("no debug probe found")
        return 1
    ok = True
    with session:
        target = session.board.target
        target.reset_and_halt()
        try:
            if args.command == "pgmpart":
                cmd_pgmpart(target)
            elif args.command == "load-keys":
                ok = cmd_load_keys(target)
            elif args.command == "load-master-key":
                ok = cmd_load_master_key(target, master_key)
            elif args.command == "erase-keys":
                cmd_erase_keys(target, master_key)
            else:
                cmd_check(target)
        except CsecError as e:
            print("ERROR: %s" % e)
            return 1
        if not ok:
            print("a key did not load; CPU left halted")
            return 1
        target.reset()
    return 0


if __name__ == "__main__":
    sys.exit(main())
