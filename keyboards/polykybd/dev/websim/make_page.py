#!/usr/bin/env python3
# Copyright 2027 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Put the simulator page together: a folder that any static web server can serve.

    make_page.py --sim <build.py out_dir> --model <export_sim.py out_dir>
                 --overlays <make_overlays.py out_dir> --host <PolyKybdHost>
                 --three <unpacked three npm package> [--text] <out_dir>

--text: for a host that serves only common file types (claude.ai artifacts). The model, the
font packs and the overlays are then base64 text in .json files, a third larger.
"""
import argparse
import base64
import json
import os
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
KEYBOARD = os.path.join(HERE, "..", "..")
FONTPACKS = 0x400000            # base/flash_layout: where the font-pack area starts in flash


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("sim", "model", "overlays", "host", "three"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--text", action="store_true")
    ap.add_argument("out")
    a = ap.parse_args()
    shutil.rmtree(a.out, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "web"), a.out)
    # the root .gitignore drops every index.html, so the source has another name
    os.rename(os.path.join(a.out, "page.html"), os.path.join(a.out, "index.html"))
    shutil.copy(os.path.join(HERE, "polykybd-sim.js"), a.out)
    shutil.copy(os.path.join(a.sim, "polykybd-sim.mjs"), a.out)
    for src, dst in (("build/three.module.min.js", ""), ("build/three.core.min.js", ""), ("LICENSE", ""),
                     ("examples/jsm/loaders/GLTFLoader.js", "loaders"), ("examples/jsm/utils/BufferGeometryUtils.js", "utils")):
        os.makedirs(os.path.join(a.out, "vendor", dst), exist_ok=True)
        shutil.copy(os.path.join(a.three, src), os.path.join(a.out, "vendor", dst))

    files, packs = [], []

    def data(src):
        name = os.path.basename(src)
        os.makedirs(os.path.join(a.out, "data"), exist_ok=True)
        entry = {"name": name, "path": "data/" + name}
        if a.text and name.endswith((".glb", ".plyf", ".hid")):
            entry.update(path=f"data/{name}.json", base64=True)
            with open(src, "rb") as f, open(os.path.join(a.out, entry["path"]), "w", encoding="ascii") as o:
                json.dump(base64.b64encode(f.read()).decode(), o)
        else:
            shutil.copy(src, os.path.join(a.out, "data", name))
        files.append({**entry, "size": os.path.getsize(os.path.join(a.out, entry["path"]))})
        return name

    data(os.path.join(a.sim, "polykybd-sim.wasm"))
    for name in ("polykybd-model.glb", "polykybd-model.json", "display_front.jpg", "flex.jpg", "plate_left.webp",
                 "plate_right.webp", "shadow_left.png", "shadow_right.png"):
        data(os.path.join(a.model, name))
    for name in sorted(os.listdir(a.overlays)):
        data(os.path.join(a.overlays, name))
    with open(os.path.join(KEYBOARD, "fonts/generated/fontpack_bundles.manifest.json"), encoding="utf-8") as f:
        bundles = json.load(f)["bundles"]
    for b in bundles:
        src = os.path.join(a.host, "polyhost/res/fontpack", b["id"] + ".plyf")
        if os.path.exists(src):
            packs.append({"file": data(src), "offset": FONTPACKS + b["slot_offset"]})
    with open(os.path.join(a.out, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump({"files": files, "packs": packs}, f, indent=1)
    print(f"{a.out}: {sum(f['size'] for f in files) / 1e6:.1f} MB data in {len(files)} files")


if __name__ == "__main__":
    main()
