#!/usr/bin/env python3
# Copyright 2027 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Build the split72 firmware for the browser (README.md).

    qmk compile --compiledb -kb polykybd/split72 -km default
    source <emsdk>/emsdk_env.sh
    python3 keyboards/polykybd/dev/websim/build.py [out_dir] [-k]

The source list, the defines and the include paths come from compile_commands.json, so a
new firmware file is in the browser build without an edit here. Only the files that drive
the RP2040 are left out (DROP); websim.c takes their place.
"""
import concurrent.futures as cf
import hashlib
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TOP = os.path.abspath(os.path.join(HERE, "../../../.."))
SIM = os.path.relpath(HERE, TOP)

DROP = (
    "lib/chibios", "lib/pico-sdk", "platforms/chibios/", "tmk_core/protocol/chibios/",
    "tmk_core/protocol/usb_descriptor.c", "tmk_core/protocol/usb_util.c",
    "quantum/main.c", "quantum/logging/sendchar.c", "quantum/midi/bytequeue/interrupt_setting.c",
    "keyboards/polykybd/lib/chibios_overrides/", "keyboards/polykybd/lib/drivers/crash_record.c",
    "modules/polykybd/polymod_core1/polymod_core1.c", "modules/polykybd/polymod_core1/polymod_core1_owner_hw.c",
)
DROP_INC = ("lib/chibios", "lib/pico-sdk", "platforms/chibios", "chibios_overrides", "polymod_core1")
DROP_DEF = ("__", "PROTOCOL_CHIBIOS", "MCU_RP", "PLATFORM_SUPPORTS_SYNCHRONIZATION", "THUMB", "PICO_", "PORT_",
            "CORTEX", "RP_DMA", "POLY_GIT_BRANCH", "PRINTF_ALIAS")
# GCC-only code clang refuses: the compiler sees the changed text, the file stays as it is.
PATCH = {
    "quantum/rgb_matrix/animations/pixel_flow_anim.h": (   # a function inside a function
        "    inline uint32_t interval(void) {\n        return 3000 / scale16by8(qadd8(rgb_matrix_config.speed, 16), 16);\n    }\n",
        "#define interval() (3000 / scale16by8(qadd8(rgb_matrix_config.speed, 16), 16))\n"),
}


def overlay(out_dir):
    """A clang file overlay with the PATCH files."""
    roots = []
    for f, (old, new) in PATCH.items():
        text = open(f).read()
        if text.count(old) != 1:
            raise SystemExit(f"{f}: the text to patch is not there any more, update PATCH")
        dst = os.path.join(out_dir, os.path.basename(f))
        open(dst, "w").write(text.replace(old, new))
        roots.append({"type": "file", "name": os.path.join(TOP, f), "external-contents": dst})
    path = os.path.join(out_dir, "overlay.json")
    json.dump({"version": 0, "roots": roots}, open(path, "w"))
    return path


def norm(p):
    p = os.path.relpath(os.path.join(TOP, p), TOP)
    return p


def flags(args):
    """The defines, include paths and forced headers of one compile command."""
    out, inc, it = [], [], iter(args)
    for a in it:
        if a == "-include":
            p = next(it)
            if not norm(p).startswith("platforms/chibios"):
                inc += ["-include", p]
        elif a == "-isystem":
            next(it)
        elif a.startswith("-D") and not a[2:].startswith(DROP_DEF):
            out.append(a)
        elif a.startswith("-I") and not any(d in a for d in DROP_INC) and a not in out:
            out.append(a)
    return out, inc


def main():
    keep_going = "-k" in sys.argv
    pos = [a for a in sys.argv[1:] if not a.startswith("-")]
    out_dir = os.path.abspath(pos[0] if pos else os.path.join(TOP, ".build/websim"))
    obj = os.path.join(out_dir, "obj")
    os.makedirs(obj, exist_ok=True)
    os.chdir(TOP)
    db = json.load(open("compile_commands.json"))
    units = {}
    for e in db:
        f = norm(e["file"])
        if not f.endswith(".c") or f.startswith(DROP):
            continue
        units[f] = flags(e["arguments"])
    if not any(f.endswith("keys_com/poly_keymap.c") for f in units):
        raise SystemExit("compile_commands.json is not a split72 build")
    units[f"{SIM}/websim.c"] = units["keyboards/polykybd/keys_com/poly_keymap.c"]

    common = ["-Os", "-std=gnu11", "-fshort-enums", "-funsigned-char", "-fshort-wchar", "-fcommon", "-fno-strict-aliasing",
              "-ffunction-sections", "-fdata-sections", "-DNDEBUG", '-DPOLY_GIT_BRANCH="websim"',
              "-Wno-everything", "-Werror=implicit-function-declaration", "-Werror=incompatible-pointer-types", "-Werror=int-conversion",
              "-DIGNORE_ATOMIC_BLOCK", "-sSUPPORT_LONGJMP=wasm",
              "-ivfsoverlay", overlay(out_dir)]

    def compile_one(item):
        f, (fl, inc) = item
        o = os.path.join(obj, hashlib.sha1(f.encode()).hexdigest()[:10] + "_" + os.path.basename(f)[:-2] + ".o")
        cmd = ["emcc", "-c", *common, *fl, f"-I{SIM}/platform", *inc, "-include", f"{SIM}/websim_config.h", f, "-o", o, "-MMD"]
        r = subprocess.run(cmd, capture_output=True, text=True)
        return f, o, r.returncode, r.stderr

    failed, objs = 0, []
    with cf.ThreadPoolExecutor(os.cpu_count()) as ex:
        for f, o, rc, err in ex.map(compile_one, sorted(units.items())):
            objs.append(o)
            if rc:
                failed += 1
                print(f"---- {f}\n" + "\n".join(err.splitlines()[:8 if keep_going else 30]), flush=True)
    print(f"{len(units)} files, {failed} failed")
    if failed:
        raise SystemExit(1)

    js = os.path.join(out_dir, "polykybd-sim.mjs")
    link = ["emcc", "-Os", *objs, "-o", js, "-Wl,--gc-sections", "-sMODULARIZE=1", "-sEXPORT_ES6=1", "-sEXPORT_NAME=createHalf",
            "-sENVIRONMENT=web,worker,node", "-sINITIAL_MEMORY=12582912", "-sALLOW_MEMORY_GROWTH=0", "-sSTACK_SIZE=65536",
            "-sSUPPORT_LONGJMP=wasm", "-sFILESYSTEM=0", "-sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString", "--no-entry", *(["--profiling-funcs"] if "-g" in sys.argv else [])]
    if subprocess.run(link).returncode:
        raise SystemExit("link failed")
    for f in ("polykybd-sim.mjs", "polykybd-sim.wasm"):
        print(f, os.path.getsize(os.path.join(out_dir, f)))


if __name__ == "__main__":
    main()
