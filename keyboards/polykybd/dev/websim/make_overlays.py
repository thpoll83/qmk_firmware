#!/usr/bin/env python3
# Copyright 2027 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Record what PolyKybdHost sends when a program gets the focus.

    python3 keyboards/polykybd/dev/websim/make_overlays.py <PolyKybdHost> <out_dir> [name=template ...]

Runs the host's own overlay sender against a stand-in keyboard and writes its raw HID
reports, 64 bytes each, one file per program: <out_dir>/<name>.hid. The page sends them to
the simulated firmware in the same order. Needs Pillow and numpy, no keyboard.
"""
import glob
import os
import re
import sys
import types

APPS = {"gimp": "gimp_template", "blender": "blender_edit_mesh_template"}


def main():
    host, out = (os.path.abspath(p) for p in sys.argv[1:3])
    apps = dict(a.split("=") for a in sys.argv[3:]) or APPS
    for name in ("hid", "serial", "serial.tools", "serial.tools.list_ports"):
        sys.modules.setdefault(name, types.ModuleType(name))      # no USB here
    sys.path.insert(0, host)
    from polyhost.device.device_settings import DeviceSettings
    from polyhost.device.poly_kybd import PolyKybd
    from tests.device.fake_hid import FakeHidDevice, make_hid_helper
    from tests.device.poly_kybd_cancel_test import StubPolySettings

    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, "../../lib/hid/hid_com.h"), encoding="utf-8") as f:
        text = f.read()
    with open(os.path.join(here, "../../config.h"), encoding="utf-8") as f:
        text += f.read()
    protocol = int(re.search(r"#\s*define\s+PROTOCOL_VERSION\s+(\d+)", text).group(1))
    os.makedirs(out, exist_ok=True)
    for app, template in apps.items():
        device = FakeHidDevice(auto_ack=True)
        kb = PolyKybd(DeviceSettings(), StubPolySettings(delay_time_after_max_hid_messages=0))
        kb.hid, kb.protocol_version = make_hid_helper(device), protocol
        kb._icon_fill_index = lambda: None       # the page does not install icons.plyi
        files = sorted(glob.glob(os.path.join(host, "polyhost/res/overlays", glob.escape(template) + ".*mods.png")))
        if not files or not kb.send_overlays(files):
            raise SystemExit(f"{app}: could not send {template}")
        reports = [bytes(p[:64]).ljust(64, b"\0") for p in device.payloads()]
        with open(os.path.join(out, app + ".hid"), "wb") as f:
            f.write(b"".join(reports))
        print(f"{app}: {len(files)} template files, {len(reports)} reports, {64 * len(reports)} bytes")


if __name__ == "__main__":
    main()
