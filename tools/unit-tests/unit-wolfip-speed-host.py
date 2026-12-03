#!/usr/bin/env python3
# unit-wolfip-speed-host.py
#
# Host-side tests for tools/scripts/wolfip_speed.py, the client of the
# test-app wolfIP throughput server (unit-wolfip-speed.c tests the board
# side). Fake sockets stand in for the board: reply decoding and its layout
# version, matching a stats reply to this host's test, receiver thread
# errors and the pacer deadline.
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

import importlib.util
import os
import socket
import struct
import sys
import time
import unittest

sys.dont_write_bytecode = True   # no __pycache__ next to the script

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "scripts", "wolfip_speed.py")
_spec = importlib.util.spec_from_file_location("wolfip_speed", SCRIPT)
ws = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ws)

ADDR = ("192.0.2.1", 9)


def reply(proto=2, active=0, session=0, test_num=1, version=None,
          ms=1000, rx_pkts=0, rx_bytes=0, polls=0):
    """An 'S' reply as speed_reply() writes it."""
    r = bytearray(ws.REPLY_LEN)
    r[0] = ws.MAGIC
    r[1] = ord("S")
    r[2] = ws.REPLY_VERSION if version is None else version
    r[3] = proto
    r[4] = ord("r")
    r[5] = active
    struct.pack_into(">I", r, 8, ms)
    struct.pack_into(">I", r, 16, rx_pkts)
    struct.pack_into(">Q", r, 32, rx_bytes)
    struct.pack_into(">3I", r, 104, polls, session, test_num)
    return bytes(r)


class FakeSock:
    """Answers each sendto() with the next batch of datagrams; recvfrom()
    times out when none is left."""

    def __init__(self, batches):
        self.batches = list(batches)
        self.queue = []
        self.sent = []

    def settimeout(self, t):
        pass

    def setblocking(self, flag):
        pass

    def sendto(self, data, addr):
        self.sent.append(bytes(data))
        if self.batches:
            self.queue.extend(self.batches.pop(0))
        return len(data)

    def recvfrom(self, n):
        if not self.queue:
            raise socket.timeout()
        return self.queue.pop(0), ADDR


class TestStats(unittest.TestCase):
    def test_decode(self):
        st = ws.Stats(reply(proto=1, active=1, session=0x1234, test_num=7,
                            ms=2500, rx_pkts=9, rx_bytes=1 << 33, polls=42))
        self.assertEqual((st.proto, st.active, st.ms), (1, 1, 2500))
        self.assertEqual((st.rx_pkts, st.rx_bytes), (9, 1 << 33))
        self.assertEqual((st.polls, st.session, st.test_num), (42, 0x1234, 7))

    def test_valid(self):
        self.assertTrue(ws.Stats.valid(reply()))
        self.assertFalse(ws.Stats.valid(reply(version=1)))
        self.assertFalse(ws.Stats.valid(reply()[:-1]))
        bad = bytearray(reply())
        bad[0] = 0
        self.assertFalse(ws.Stats.valid(bytes(bad)))


class TestQuery(unittest.TestCase):
    def test_udp_matches_session(self):
        sock = FakeSock([[reply(session=5, active=1),       # still running
                          reply(session=6),                 # another client
                          reply(session=5, version=1),      # old layout
                          reply(session=5, rx_pkts=3)]])
        st = ws.query(sock, ADDR, 2, session=5, timeout=2)
        self.assertEqual((st.session, st.rx_pkts), (5, 3))

    def test_tcp_matches_test_number(self):
        sock = FakeSock([[reply(proto=1, test_num=3, active=1)],
                         [reply(proto=1, test_num=3)]])
        st = ws.query(sock, ADDR, 1, test_num=3, timeout=2)
        self.assertEqual(st.test_num, 3)

    def test_tcp_newer_test_fails(self):
        sock = FakeSock([[reply(proto=1, test_num=4)]])
        with self.assertRaises(RuntimeError):
            ws.query(sock, ADDR, 1, test_num=3, timeout=2)

    def test_tcp_number_wraps(self):
        sock = FakeSock([[reply(proto=1, test_num=0xFFFFFFFF)],
                         [reply(proto=1, test_num=0)]])
        st = ws.query(sock, ADDR, 1, test_num=0, timeout=2)
        self.assertEqual(st.test_num, 0)

    def test_any_reply(self):
        sock = FakeSock([[reply(proto=2, test_num=9, active=1)]])
        self.assertEqual(ws.query(sock, ADDR, timeout=2).test_num, 9)

    def test_no_reply(self):
        with self.assertRaises(RuntimeError):
            ws.query(FakeSock([]), ADDR, 2, session=5, timeout=0.5)


class FailingRxSock(FakeSock):
    """Opens the test, then fails every receive."""

    def __init__(self, session):
        opened = ws.HDR.pack(ws.MAGIC, ord("O"), 0, 0, 0, session)
        super().__init__([[opened]])
        self.opened = False

    def recvfrom(self, n):
        if not self.opened and self.queue:
            self.opened = True
            return self.queue.pop(0), ADDR
        raise OSError("receive failed")


class TestUdpTest(unittest.TestCase):
    def test_receiver_error_fails_test(self):
        with self.assertRaises(OSError):
            ws.udp_test(FailingRxSock(7), ADDR, "t", 0.2, 100, 0, 7)


class TestPacer(unittest.TestCase):
    def test_deadline(self):
        pacer = ws.Pacer(0.001, 1472)      # 12 s between datagrams
        t0 = time.monotonic()
        pacer.wait(None, t0 + 0.2)
        self.assertLess(time.monotonic() - t0, 2.0)

    def test_unpaced(self):
        pacer = ws.Pacer(0, 1472)
        t0 = time.monotonic()
        pacer.wait(None, t0 + 10)
        self.assertLess(time.monotonic() - t0, 0.5)


if __name__ == "__main__":
    sys.exit(0 if unittest.main(exit=False).result.wasSuccessful() else 1)
