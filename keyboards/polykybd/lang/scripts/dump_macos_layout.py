"""Print what each key of a macOS keyboard layout types.

Runs on macOS only. For every installed layout whose input-source ID contains
one of the given names, it prints the character of each key with no modifier,
Shift, Option and Shift+Option, marks dead keys, and lists what each dead key
followed by a letter key produces.

    python3 dump_macos_layout.py Hausa Igbo Yoruba keylayout.US

Each matched layout is also written to <name>.json in the current directory.
lang/layouts/{ha,ig,yo}-osx.json came from this script on a GitHub macos-latest
runner (macOS 26.7.3, 2026-12-15). The built-in layouts ship with macOS:
Igbo since 12, Hausa and Yoruba since 13.3. CLDR has no macOS file for them.
"""

import ctypes
import json
import sys

CF = ctypes.cdll.LoadLibrary("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
CARBON = ctypes.cdll.LoadLibrary("/System/Library/Frameworks/Carbon.framework/Carbon")

CF.CFArrayGetCount.argtypes = [ctypes.c_void_p]
CF.CFArrayGetCount.restype = ctypes.c_long
CF.CFArrayGetValueAtIndex.argtypes = [ctypes.c_void_p, ctypes.c_long]
CF.CFArrayGetValueAtIndex.restype = ctypes.c_void_p
CF.CFStringGetCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long, ctypes.c_uint32]
CF.CFStringGetCString.restype = ctypes.c_bool
CF.CFDataGetBytePtr.argtypes = [ctypes.c_void_p]
CF.CFDataGetBytePtr.restype = ctypes.c_void_p
CF.CFRelease.argtypes = [ctypes.c_void_p]
CF.CFRelease.restype = None

CARBON.TISCreateInputSourceList.argtypes = [ctypes.c_void_p, ctypes.c_bool]
CARBON.TISCreateInputSourceList.restype = ctypes.c_void_p
CARBON.TISGetInputSourceProperty.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
CARBON.TISGetInputSourceProperty.restype = ctypes.c_void_p
CARBON.LMGetKbdType.argtypes = []
CARBON.LMGetKbdType.restype = ctypes.c_uint8
CARBON.UCKeyTranslate.argtypes = [
    ctypes.c_void_p, ctypes.c_uint16, ctypes.c_uint16, ctypes.c_uint32, ctypes.c_uint32,
    ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.c_ulong,
    ctypes.POINTER(ctypes.c_ulong), ctypes.POINTER(ctypes.c_uint16)]
CARBON.UCKeyTranslate.restype = ctypes.c_int32

# macOS virtual key code -> US key label and ISO position (CLDR naming).
KEYS = [
    (50, "`", "E00"), (18, "1", "E01"), (19, "2", "E02"), (20, "3", "E03"), (21, "4", "E04"),
    (23, "5", "E05"), (22, "6", "E06"), (26, "7", "E07"), (28, "8", "E08"), (25, "9", "E09"),
    (29, "0", "E10"), (27, "-", "E11"), (24, "=", "E12"),
    (12, "Q", "D01"), (13, "W", "D02"), (14, "E", "D03"), (15, "R", "D04"), (17, "T", "D05"),
    (16, "Y", "D06"), (32, "U", "D07"), (34, "I", "D08"), (31, "O", "D09"), (35, "P", "D10"),
    (33, "[", "D11"), (30, "]", "D12"), (42, "\\", "C12"),
    (0, "A", "C01"), (1, "S", "C02"), (2, "D", "C03"), (3, "F", "C04"), (5, "G", "C05"),
    (4, "H", "C06"), (38, "J", "C07"), (40, "K", "C08"), (37, "L", "C09"), (41, ";", "C10"),
    (39, "'", "C11"),
    (10, "ISO<>", "B00"), (6, "Z", "B01"), (7, "X", "B02"), (8, "C", "B03"), (9, "V", "B04"),
    (11, "B", "B05"), (45, "N", "B06"), (46, "M", "B07"), (43, ",", "B08"), (47, ".", "B09"),
    (44, "/", "B10"), (49, "Space", "A03"),
]
SPACE = 49
# modifierKeyState is (EventModifiers >> 8) & 0xFF: shift 0x02, caps 0x04, option 0x08.
MODS = {"base": 0, "shift": 0x02, "option": 0x08, "shift+option": 0x0A, "caps": 0x04}


def cfstr(ptr):
    if not ptr:
        return None
    buf = ctypes.create_string_buffer(1024)
    return buf.value.decode() if CF.CFStringGetCString(ptr, buf, len(buf), 0x08000100) else None


def prop(src, name):
    key = ctypes.c_void_p.in_dll(CARBON, name).value
    return CARBON.TISGetInputSourceProperty(src, key)


def translate(layout, code, mods, dead):
    out = (ctypes.c_uint16 * 8)()
    n = ctypes.c_ulong(0)
    err = CARBON.UCKeyTranslate(layout, code, 0, mods, KBD_TYPE, 0, ctypes.byref(dead), 8,
                                ctypes.byref(n), out)
    if err:
        return None
    return bytes(out)[:n.value * 2].decode("utf-16-le", "replace")


def press(layout, code, mods):
    """(text, dead_state). A dead key returns '' and a non-zero state."""
    dead = ctypes.c_uint32(0)
    return translate(layout, code, mods, dead), dead.value


def after_dead(layout, code, mods, then_code, then_mods):
    dead = ctypes.c_uint32(0)
    translate(layout, code, mods, dead)
    return translate(layout, then_code, then_mods, dead)


def dump(layout):
    keys, deads = [], []
    for code, label, iso in KEYS:
        row = {"iso": iso, "us": label}
        for mname, mods in MODS.items():
            text, state = press(layout, code, mods)
            if not text and state:
                # The accent itself: dead key followed by space.
                text = "DEAD:" + (after_dead(layout, code, mods, SPACE, 0) or "")
                deads.append((code, label, iso, mname, mods))
            row[mname] = text
        keys.append(row)
    compositions = []
    for code, label, iso, mname, mods in deads:
        combos = {}
        for c2, l2, _, in KEYS:
            for m2name, m2 in (("base", 0), ("shift", 0x02)):
                plain, _ = press(layout, c2, m2)
                got = after_dead(layout, code, mods, c2, m2)
                if got and got != plain and len(got) <= 3 and not got.endswith(plain or "\0"):
                    combos[f"{l2}/{m2name}"] = got
        compositions.append({"dead_key": f"{mname}+{label} ({iso})", "results": combos})
    return keys, compositions


def main(names):
    arr = CARBON.TISCreateInputSourceList(None, True)  # every installed source
    found = []
    for i in range(CF.CFArrayGetCount(arr)):
        src = CF.CFArrayGetValueAtIndex(arr, i)
        sid = cfstr(prop(src, "kTISPropertyInputSourceID")) or ""
        if not any(n.lower() in sid.lower() for n in names):
            continue
        data = prop(src, "kTISPropertyUnicodeKeyLayoutData")
        found.append(sid)
        if not data:
            print(f"## {sid}: no key layout data")
            continue
        keys, comps = dump(CF.CFDataGetBytePtr(data))
        print(f"## {sid}  ({cfstr(prop(src, 'kTISPropertyLocalizedName'))})")
        cols = list(MODS)
        print("iso  us     " + "  ".join(f"{c:>12}" for c in cols))
        for r in keys:
            print(f"{r['iso']}  {r['us']:<5}  " + "  ".join(f"{(r[c] or '')!r:>12}" for c in cols))
        for c in comps:
            print(f"dead key {c['dead_key']}: " + ", ".join(f"{k}->{v}" for k, v in c["results"].items()))
        print()
        with open(sid.rsplit(".", 1)[-1] + ".json", "w", encoding="utf-8") as f:
            json.dump({"id": sid, "kbd_type": KBD_TYPE, "keys": keys, "dead_keys": comps},
                      f, ensure_ascii=False, indent=1)
            f.write("\n")
    CF.CFRelease(arr)
    print("matched:", found or "nothing")
    return 0 if found else 1


KBD_TYPE = CARBON.LMGetKbdType()

if __name__ == "__main__":
    sys.exit(main(sys.argv[1:] or ["Hausa", "Igbo", "Yoruba"]))
