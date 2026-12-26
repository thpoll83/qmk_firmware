#!/usr/bin/env python3
"""Type every key of the Linux layouts in lang/os_typed.yaml on a real X server and compare.

    python3 lang/scripts/type_linux_layouts.py              # all layouts, about 1 minute
    python3 lang/scripts/type_linux_layouts.py --only de,il,ara

Runs in a container: it starts its own Xvfb, selects each layout with setxkbmap, presses the
keys through the XTEST extension into an xterm and reads what arrives, once without and once
with Caps Lock. Needs Xvfb, setxkbmap, xterm and python-xlib. Shift and AltGr are not typed.
A space follows each key, so a dead key gives its accent. Exit 1 on a difference that is
not in KNOWN.
"""
import argparse
import concurrent.futures as cf
import os
import re
import string
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import check_legends_os as check  # noqa: E402
import gen_altgr_levels as gal  # noqa: E402
from snapshot_os_layouts import typed_text  # noqa: E402

KEYS = {code: gal.ISO_KC[iso] for iso, code in gal.EVDEV.items()}
SPACE, RETURN, SHIFT, CAPS = 65, 36, 50, 66
# What the accent of a dead key is with Space in the C locale.
ACCENT = {"'": "´", '"': "¨", ",": "¸"}
# The snapshot has no text for dead_iota, and Compose turns this Khmer keysym into two signs.
KNOWN = {("gr(polytonic)", "KC_RBRC"), ("kh", "KC_COMMA")}
# With Caps Lock, X11 programs type something else here than programs on libxkbcommon 1.13
# (Wayland), which the tables follow.
X11_CAPS = {("be", "KC_BACKSLASH"), ("sn", "KC_BACKSLASH"),
            *(("ge", f"KC_{c}") for c in string.ascii_uppercase)}
READER = ("import os,sys,tty\ntty.setraw(0)\nf=open(sys.argv[1],'wb',0)\n"
          "while True:\n b=os.read(0,4096)\n if not b: break\n f.write(b)\n")


def type_layouts(number, layouts, tmp):
    """{layout: (records without Caps Lock, records with it)}"""
    from Xlib import X, display
    from Xlib.ext import xtest
    name, out = f":{number}", {}
    env = {**os.environ, "DISPLAY": name, "LC_ALL": "C.UTF-8"}
    server = subprocess.Popen(["Xvfb", name, "-screen", "0", "640x480x8"], stderr=subprocess.DEVNULL)
    try:
        time.sleep(1.5)
        d = display.Display(name)
        root = d.screen().root

        def tap(*codes):
            for c in codes:
                xtest.fake_input(d, X.KeyPress, c)
            for c in reversed(codes):
                xtest.fake_input(d, X.KeyRelease, c)

        def locked():
            d.sync()
            return bool(root.query_pointer().mask & X.LockMask)

        for lay in layouts:
            m = re.fullmatch(r"(\w+)(?:\((.*)\))?", lay)
            subprocess.run(["setxkbmap", "-model", "pc105", "-layout", m[1], "-variant", m[2] or ""],
                           env=env, check=True, stderr=subprocess.DEVNULL)
            path = os.path.join(tmp, lay)
            term = subprocess.Popen(["xterm", "-u8", "-e", sys.executable, "-c", READER, path], env=env,
                                    stderr=subprocess.DEVNULL)
            for _ in range(200):
                time.sleep(0.05)
                if os.path.exists(path):
                    break
            win = [w for w in root.query_tree().children if w.get_attributes().map_state == X.IsViewable]
            win[-1].set_input_focus(X.RevertToParent, X.CurrentTime)
            d.sync()
            time.sleep(0.2)

            def run():
                for code in KEYS:
                    tap(code), tap(SPACE), tap(RETURN)
                d.sync()
                size = -1
                while os.path.getsize(path) != size:
                    size = os.path.getsize(path)
                    time.sleep(0.25)

            run()
            tap(CAPS)
            caps = [CAPS]
            if not locked():             # jp: Caps Lock is on Shift+Caps
                caps = [SHIFT, CAPS]
                tap(*caps)
            on = locked()
            run()
            tap(*caps)
            off = not locked()
            term.terminate()
            term.wait()
            r = [b.decode("utf-8", "replace") for b in open(path, "rb").read().split(b"\r")][:-1]
            if not (on and off and len(r) == 2 * len(KEYS)):
                sys.exit(f"{lay}: {len(r)} records, Caps Lock on {on}, off {off}: the run is not valid")
            out[lay] = r[:len(KEYS)], r[len(KEYS):]
    finally:
        server.terminate()
        server.wait()
    return out


def clean(record):
    if len(record) > 1 and record[-1] in " \xa0\u3000\u0F0B\u200B":     # Space types a tsheg on bt, U+200B on kh
        record = record[:-1]
    return record.strip() or None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", help="comma-separated xkb layouts")
    ap.add_argument("--jobs", type=int, default=4)
    a = ap.parse_args()
    typed = check.load("os_typed.yaml")["linux"]
    todo = [x for x in typed if not a.only or x in a.only.split(",")]
    got, bad = {}, 0
    with tempfile.TemporaryDirectory() as tmp, cf.ThreadPoolExecutor(a.jobs) as pool:
        for part in pool.map(lambda i: type_layouts(120 + i, todo[i::a.jobs], tmp), range(min(a.jobs, len(todo)))):
            got.update(part)
    for lay in todo:
        keys, caps = typed[lay]["keys"], typed[lay].get("caps") or {}
        for level, records in zip(("base", "caps"), got[lay]):
            for row, rec in zip(KEYS.values(), records):
                want = (keys.get(row) or [None])[0]
                want = caps.get(row, want) if level == "caps" else want
                want = {check.norm(want)}
                c = typed_text(clean(rec))
                have = {check.norm(c)} | ({check.norm(ACCENT[c])} if c in ACCENT else set())
                known = KNOWN | X11_CAPS if level == "caps" else KNOWN
                if not have & want and (lay, row) not in known:
                    bad += 1
                    print(f"DIFFERS  {lay} {row} {level}: os_typed.yaml {want}, typed {c!r}")
    print(f"{len(todo)} layouts, {2 * len(KEYS) * len(todo)} keys typed, {bad} differ")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
