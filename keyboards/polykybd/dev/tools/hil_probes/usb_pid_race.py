# SPDX-License-Identifier: GPL-2.0-only
"""Probe: does the RP2040 USB driver send a packet with the wrong DATA0/DATA1 mark?

The driver writes PID, length and AVAILABLE to the buffer control register in one store.
The datasheet ("Concurrent access") asks for AVAILABLE some cycles later, because the
register is read by the 48 MHz clock and written at 200 MHz. A host drops a packet with
the wrong mark without an error: that packet and the next one are lost, two in a row.

HIL images of this branch have cmd 0x7E: echo a sequence number, with the counts of
completed raw IN and OUT transfers, and switch the write order while running.

Run it with::

    tier: debug   probe: usb_pid_race
"""
import struct
import time

NAME = "probe: lost raw HID replies, one write against AVAILABLE last"

BLOCK_S = 6.0
BLOCKS = 25           # per method
READ_MS = 60


def probe(raw, log):
    from station import hil_tests as H
    from station.fw_update import _FwLink
    from station.hid import _frame

    link = _FwLink(raw._vid, raw._pid)
    if not link.open(timeout_s=10.0):
        log(f"  cannot open the raw HID interface: {link.last_error}")
        return False
    dev = link._dev
    seq = [0]

    def write(op=0, val=0):
        seq[0] += 1
        dev.write(_frame(bytes([H.POLY_CHANNEL, 0x7E, op, val]) + struct.pack("<I", seq[0])))
        return seq[0]

    def read(ms):
        """(seq, IN transfers done, OUT transfers done, method) or None."""
        r = bytes(dev.read(64, timeout=ms) or b"")
        if len(r) < 17 or r[1] != 0x7E:
            return None
        return struct.unpack_from("<III", r, 4) + (r[16],)

    def drain():
        while dev.read(64, timeout=30):
            pass

    def exchange(first_op=0, val=0):
        s = write(first_op, val)
        while True:
            r = read(READ_MS)
            if r is None or r[0] == s:
                return s, r

    def block(seconds, depth):
        """Returns (requests, list of lost runs). A lost run is (length, IN transfers the
        keyboard counted for it, OUT transfers it counted, expected OUT)."""
        t0, n, runs = time.perf_counter(), 0, []
        last = None
        miss = 0
        while time.perf_counter() - t0 < seconds:
            sent = [write() for _ in range(depth)]
            n += depth
            got = {}
            while len(got) < depth:
                r = read(READ_MS)
                if r is None:
                    break
                got[r[0]] = r
            for s in sent:
                r = got.get(s)
                if r is None:
                    miss += 1
                    continue
                if miss and last:
                    runs.append((miss, r[1] - last[1], r[2] - last[2], r[0] - last[0]))
                miss, last = 0, r
        if miss:
            runs.append((miss, None, None, None))
        return n, runs

    drain()
    if exchange()[1] is None and exchange()[1] is None and exchange()[1] is None:
        log("[probe] cmd 0x7E is not answered: not a test image")
        return False

    # 1. One wrong mark on purpose, five times each way.
    for op, name in ((2, "IN (reply)"), (3, "OUT (request)")):
        for _ in range(5):
            exchange(1, 1)
            exchange()
            exchange(op)
            pattern = "".join("." if exchange()[1] else "x" for _ in range(8))
            log(f"[probe] one wrong mark {name}: next 8 requests {pattern}")
            drain()

    # 2. The two methods in turn. Depth 1 is GET_ID's pattern, 3 keeps the endpoint busy.
    total = {}
    for i in range(BLOCKS * 2):
        method = i % 2 if (i // 2) % 2 == 0 else 1 - i % 2
        depth = 1 if (i // 2) % 2 == 0 else 3
        if i % 2 == 0:
            link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 1000)
        for _ in range(6):
            r = exchange(1, method)[1]
            if r and r[3] == method:
                break
        else:
            log("[probe] could not switch the method")
            return False
        n, runs = block(BLOCK_S, depth)
        t = total.setdefault((method, depth), [0, []])
        t[0] += n
        t[1] += runs
    for (method, depth), (n, runs) in sorted(total.items()):
        log(f"[probe] {'AVAILABLE last' if method else 'one write     '} depth {depth}: {n} requests, "
            f"{len(runs)} losses, {sum(r[0] for r in runs)} replies lost")
        if runs:
            log("[probe]    (replies lost, IN done, OUT done, sequence step): "
                + " ".join(str(r) for r in runs[:14]))
    exchange(1, 1)
    link.close()
    return True
