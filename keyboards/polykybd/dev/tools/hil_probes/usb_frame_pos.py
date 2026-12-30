# SPDX-License-Identifier: GPL-2.0-only
"""Probe: does the moment a raw HID reply gets ready decide whether it is lost?

Run 52832395960: 29 losses in 63705 requests, and none of the lost replies was armed
350..700 us after SOF, where 52 % of the delivered ones were. The host fetches replies
about 380 us after SOF. This probe has the keyboard hold each reply until a set moment, and
records other USB traffic, so a connection can be told from a cause.

Run it with::

    tier: debug   probe: usb_frame_pos
"""
import collections
import glob
import os
import struct
import time

NAME = "probe: frame position of lost raw HID replies"
RUN_S = 300.0
READ_MS = 60
HOLD = (0, 10, 25, 50, 60, 80, 95)      # x 10 us after SOF. 0: no hold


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
    seq, odd = 0, collections.Counter()

    def exchange(op=0, val=0):
        """(sequence, packets done before this reply, records of the last 4) or None."""
        nonlocal seq
        seq += 1
        dev.write(_frame(bytes([H.POLY_CHANNEL, 0x7E, op, val]) + struct.pack("<I", seq)))
        while True:
            r = bytes(dev.read(64, timeout=READ_MS) or b"")
            if not r:
                return None
            if len(r) >= 52 and r[1] == 0x7E and struct.unpack_from("<I", r, 4)[0] == seq:
                return (seq, struct.unpack_from("<I", r, 8)[0],
                        [struct.unpack_from("<HHHBB", r, 20 + i * 8) for i in range(4)])
            odd[(len(r), r[:3].hex(), seq - struct.unpack_from("<I", r.ljust(8, b"\0"), 4)[0])] += 1

    while dev.read(64, timeout=30):
        pass
    if not any(exchange(4, 1) for _ in range(4)):
        log("[probe] cmd 0x7E is not answered: not a test image")
        return False
    for _ in range(10):
        exchange()

    stat = {h: [0, 0, collections.Counter(), collections.Counter()] for h in HOLD}
    lost, runs, marks = [], collections.Counter(), collections.Counter()
    t0, i, wake = time.perf_counter(), 0, 0.0
    while time.perf_counter() - t0 < RUN_S:
        if time.perf_counter() - wake > 20:
            wake = time.perf_counter()
            link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 1000)
        hold, last = HOLD[i % len(HOLD)], None
        i += 1
        st = stat[hold]
        for _ in range(100):
            st[0] += 1
            r = exchange(5 if hold else 0, hold)
            if r is None:
                continue
            if last and r[0] - last[0] == 1:
                rec = r[2][3]                      # the reply before this one, delivered
                st[2][min(rec[0], 1999) // 100 * 100] += 1
                st[3][rec[3]] += 1
                marks[(rec[4], (r[2][2][4] ^ rec[4]) & 1)] += 1
            elif last:
                n = r[0] - last[0] - 1
                runs[(n, r[1] - last[1])] += 1
                st[1] += 1
                lost.append((hold * 10, r[2]))
            last = r
    exchange(4, 0)
    link.close()

    log(f"[probe] (replies lost, packets done): count {dict(runs)}; other reads {dict(odd)}")
    log(f"[probe] delivered, (mark written + 2 x mark in register, mark changed): {dict(marks)}")
    for h, (n, k, arm, others) in stat.items():
        log(f"[probe] hold {h * 10 if h else 'none'}: {n} requests, {k} losses; armed {dict(sorted(arm.items()))}; "
            f"other IN packets {dict(sorted(others.items()))}")
    log("[probe] each loss: hold, then (armed, done, us since request, other packets, marks) "
        "of: 2 before, 1 before (delivered), lost, lost")
    for h, recs in lost[:80]:
        log(f"[probe]   {h}: " + " ".join(str(x) for x in recs))
    return True
