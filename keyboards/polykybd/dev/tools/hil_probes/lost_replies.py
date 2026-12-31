# SPDX-License-Identifier: GPL-2.0-only
"""Count the answers that a computer loses from a PolyKybd.

It sends one request, waits for the answer, then sends the next. Both requests only read:
"which language is active" and a retired command that the keyboard refuses. Every 20 s it
also tells the keyboard to stay awake: an idle keyboard answers slowly, and slow answers
were never lost on the rig (run 52845152881). No setting changes. It runs with any released
firmware.

On a computer: quit PolyKybdHost, then run this file with PolyKybdHost's Python, from the
PolyKybdHost folder::

    .venv\\Scripts\\python.exe lost_replies.py          (Windows)
    .venv/bin/python lost_replies.py                   (Linux, macOS)

Option: the number of requests, default 50000. Ctrl+C stops early and prints the result.

On the test rig: tier: debug   probe: lost_replies
"""
import collections
import os
import platform
import sys
import time

NAME = "probe: count lost raw HID replies"
VID, PIDS = 0x2021, (0x2007, 0x2008)
USAGE_PAGE, USAGE = 0xFF61, 0x62
CMDS = (7, 8)  # GET_LANG, and the retired GET_LANG_LIST
WAIT_MS = 100  # no answer after this time: lost
AWAKE = 15  # IDLE_STATE, with 0: not idle
AWAKE_S = 20
QUICK_MS = 1.5  # an answer this fast was collected in the next USB cycle


def stay_awake(dev):
    """Sent between two counted requests. Its own answer is not counted."""
    dev.write(bytes([0, 0x50, AWAKE, 0]) + bytes(61))
    end = time.perf_counter() + 0.5
    while time.perf_counter() < end:
        r = bytes(dev.read(64, timeout=100) or b"")
        if r[:2] == bytes([0x50, AWAKE]):
            return


def count(dev, requests, log):
    """Send the requests and log the result. Returns the number of losses."""
    while dev.read(64, timeout=50):
        pass
    times = collections.Counter()  # answer time in 0.25 ms steps
    runs = collections.Counter()  # how many answers were lost in a row
    unsure = late = other = done = lost_now = lost = 0
    t0 = shown = time.perf_counter()
    awake = 0.0
    try:
        while done < requests:
            if not lost_now and time.perf_counter() - awake > AWAKE_S:
                stay_awake(dev)
                awake = time.perf_counter()
            cmd = CMDS[done % 2]
            dev.write(bytes([0, 0x50, cmd]) + bytes(62))
            t = time.perf_counter()
            done += 1
            while True:
                left = WAIT_MS - (time.perf_counter() - t) * 1000
                r = bytes(dev.read(64, timeout=max(1, int(left))) or b"") if left > 0 else b""
                if not r or (r[0] == 0x50 and r[1] == cmd):
                    break
                if r[0] == 0x50 and r[1] in CMDS:
                    late += 1  # the answer to an earlier request
                else:
                    other += 1  # an answer to another program
            if not r:
                lost += 1
                lost_now += 1
            else:
                # After two losses this can be the late answer to the same command before.
                if lost_now >= len(CMDS):
                    unsure += 1
                else:
                    times[min(int((time.perf_counter() - t) * 4000), 40)] += 1
                if lost_now:
                    runs[lost_now] += 1
                    lost_now = 0
            if lost_now == 50:
                log("50 requests in a row got no answer. Stopped.")
                break
            if time.perf_counter() - shown > 15:
                shown = time.perf_counter()
                log(f"  {done} of {requests} requests, {sum(runs.values())} losses")
    except KeyboardInterrupt:
        log("Stopped with Ctrl+C.")
    if lost_now:
        runs[lost_now] += 1
    n = sum(times.values()) or 1
    cycles = collections.Counter()
    for step, c in times.items():
        cycles[min(step // 4, 4)] += c
    log("---- result ----")
    log(f"system: {platform.system()} {platform.release()}, "
        f"{done} requests in {time.perf_counter() - t0:.0f} s")
    log(f"losses: {sum(runs.values())}   answers lost: {lost}   "
        f"lost in a row: {dict(sorted(runs.items()))}")
    log("answer time after the request: " + ", ".join(f"{'4 ms or more' if c == 4 else f'{c}-{c + 1} ms'}: {100 * cycles[c] / n:.1f}%" for c in sorted(cycles)))
    quick = sum(c for step, c in times.items() if step < QUICK_MS * 4)
    log(f"quick answers (under {QUICK_MS} ms), only these start a loss: {quick}")
    log("in 0.25 ms steps: " + " ".join(f"{s / 4:g}:{times[s]}" for s in sorted(times)))
    log(f"answers after two or more losses, not in the times above: {unsure}")
    log(f"late answers: {late}   answers to another program: {other}")
    if other:
        log("Another program is using the keyboard. Quit PolyKybdHost and run this again.")
    log("----------------")
    return sum(runs.values())


def probe(raw, log):
    from station.fw_update import _FwLink
    link = _FwLink(raw._vid, raw._pid)
    if not link.open(timeout_s=10.0):
        log(f"  cannot open the raw HID interface: {link.last_error}")
        return False
    try:
        count(link._dev, 50000, lambda s: log(f"[probe] {s}"))
    finally:
        link.close()
    return True


def load_hid():
    """The hid package, with the hidapi library that PolyKybdHost brings."""
    for folder in (os.getcwd(), os.path.dirname(os.path.abspath(__file__)), os.path.join(os.environ.get("LOCALAPPDATA", ""), "PolyKybdHost")):
        if os.path.isfile(os.path.join(folder, "polyhost", "device", "hid_helper.py")):
            sys.path.insert(0, folder)
            from polyhost.device import hid_helper
            return hid_helper.hid
    try:
        import hid
        return hid
    except ImportError:
        sys.exit("Run this from the PolyKybdHost folder, with PolyKybdHost's own Python.")


def main():
    try:
        requests = int(sys.argv[1]) if len(sys.argv) > 1 else 50000
    except ValueError:
        requests = 0
    if requests < 1:
        sys.exit("The option must be a number of requests, for example 50000.")
    hid = load_hid()
    found = [d for d in hid.enumerate(VID, 0) if d["product_id"] in PIDS and d["usage_page"] == USAGE_PAGE and d["usage"] == USAGE]
    if not found:
        sys.exit("No PolyKybd found. Is it plugged in?")
    dev = hid.Device(path=found[0]["path"])
    print(f"Sending {requests} requests to {found[0]['product_string']}. "
          "50000 take about 3 to 5 minutes.", flush=True)
    try:
        count(dev, requests, lambda s: print(s, flush=True))
    except hid.HIDException as e:
        sys.exit(f"The connection to the keyboard broke: {e}")
    finally:
        dev.close()


if __name__ == "__main__":
    main()
