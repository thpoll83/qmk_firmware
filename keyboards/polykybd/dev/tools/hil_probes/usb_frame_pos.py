# SPDX-License-Identifier: GPL-2.0-only
"""Probe: where in the 1 ms USB frame are the lost raw HID replies sent?

usb_pid_race (run 52821427140) showed that every loss is two replies in a row that the
keyboard counted as delivered, with either way of writing the buffer control register.
Two causes give that picture: the keyboard sends one wrong DATA0/DATA1 mark, or the hub in
front of the keyboard takes a packet and the host never fetches it. Only the second one
depends on the position in the frame.

Run it with::

    tier: debug   probe: usb_frame_pos
"""
import collections
import glob
import os
import struct
import time

NAME = "probe: frame position of lost raw HID replies"
RUN_S = 240.0
READ_MS = 60


def usb_path(log):
    """Speed and class of the keyboard and of every hub above it."""
    for d in glob.glob("/sys/bus/usb/devices/*"):
        def get(name, base=None):
            try:
                with open(os.path.join(base or d, name)) as f:
                    return f.read().strip()
            except OSError:
                return "?"
        if "polykybd" not in (get("manufacturer") + get("product")).lower():
            continue
        p = os.path.realpath(d)
        while os.path.exists(os.path.join(p, "speed")):
            log(f"[probe] usb path: speed {get('speed', p)} Mbit/s, class {get('bDeviceClass', p)}, "
                f"protocol {get('bDeviceProtocol', p)}, VIA {get('idVendor', p) == '2109'}, "
                f"root {get('idVendor', p) == '1d6b'}")
            p = os.path.dirname(p)


def hist(values, step=50):
    c = collections.Counter("mixed" if v == 0xFFFF else min(v, 1999) // step * step for v in values)
    return " ".join(f"{k}:{c[k]}" for k in sorted(c, key=lambda k: (isinstance(k, str), k)))


def probe(raw, log):
    from station import hil_tests as H
    from station.fw_update import _FwLink
    from station.hid import _frame

    usb_path(log)
    link = _FwLink(raw._vid, raw._pid)
    if not link.open(timeout_s=10.0):
        log(f"  cannot open the raw HID interface: {link.last_error}")
        return False
    dev = link._dev
    seq = 0

    def exchange(op=0, val=0):
        """(sequence, packets done before this reply, [(arm, done)] of the last 8)."""
        nonlocal seq
        seq += 1
        dev.write(_frame(bytes([H.POLY_CHANNEL, 0x7E, op, val]) + struct.pack("<I", seq)))
        while True:
            r = bytes(dev.read(64, timeout=READ_MS) or b"")
            if not r:
                return None
            if len(r) >= 52 and r[1] == 0x7E and struct.unpack_from("<I", r, 4)[0] == seq:
                v = struct.unpack_from("<16H", r, 20)
                return seq, struct.unpack_from("<I", r, 8)[0], list(zip(v[::2], v[1::2]))

    while dev.read(64, timeout=30):
        pass
    if not any(exchange(4, 1) for _ in range(4)):
        log("[probe] cmd 0x7E is not answered: not a test image")
        return False
    for _ in range(10):
        exchange()

    pos, first, second, runs = {}, [], [], collections.Counter()
    last, t0, n, wake = None, time.perf_counter(), 0, 0.0
    while time.perf_counter() - t0 < RUN_S:
        if time.perf_counter() - wake > 20:
            wake = time.perf_counter()
            link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 1000)
            last = None
        n += 1
        r = exchange()
        if r is None:
            continue
        # This reply is packet done + 1. The keyboard sends one packet for each request.
        for i, p in enumerate(r[2]):
            pos[r[1] - 7 + i] = p
        if last and r[0] - last[0] > 1:
            lost = r[0] - last[0] - 1
            runs[(lost, r[1] - last[1])] += 1
            first.append(last[1] + 2)
            second += range(last[1] + 3, last[1] + 2 + lost)
        last = r
    exchange(4, 0)
    link.close()

    gone = set(first) | set(second)
    good = [p for k, p in pos.items() if k not in gone]
    log(f"[probe] {n} requests, (replies lost, packets done): count {dict(runs)}")
    for name, group in (("delivered", good), ("first lost", [pos[k] for k in first if k in pos]),
                        ("second lost", [pos[k] for k in second if k in pos])):
        log(f"[probe] {name}: {len(group)} packets")
        log(f"[probe]   done, us after SOF:  {hist([p[1] for p in group])}")
        log(f"[probe]   armed, us after SOF: {hist([p[0] for p in group])}")
    log("[probe] first lost, (armed, done): " + " ".join(str(pos[k]) for k in first if k in pos))
    return bool(good)
