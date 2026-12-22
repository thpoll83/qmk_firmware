#!/usr/bin/env python3
"""Write lang/os_typed.yaml: what each OS layout named in lang/os_layouts.yaml types.

    python3 lang/scripts/snapshot_os_layouts.py --cldr <cldr-release-42>/keyboards \\
        --microsoft <dir with default.html and values.html> --klc <dir> \\
        --host <PolyKybdHost>

lang/os_layouts.yaml (written by hand) names the reference layout of every language on
every OS. This script reads those layouts from their sources and stores the characters, so
lang/scripts/check_legends_os.py needs no download and runs in CI:

  windows  CLDR release-42 keyboards/windows, the file whose <name> is the KLID's name;
  linux    xkb through libxkbcommon.

What Caps Lock does is read from Microsoft's own layout DLLs, as <klc>/<KLID>.klc:
  curl -L -o <klc>/<KLID>.klc https://kbdlayout.info/<KLID>/download/klc
CLDR 42 is wrong for it: where Caps Lock acts on AltGr only (Cherokee Nation, the comma of
US-International) it has the Shift character for Caps Lock alone.

It also checks the contract itself, and stops when it is wrong:

  - a Windows KLID that is not the one Microsoft installs for the language needs a `why`
    (learn.microsoft.com, "Default input locales for Windows language packs");
  - the Linux layout must be the one the host app selects.

The two Microsoft pages (save them with `curl -L`):
  default.html  .../windows-hardware/manufacture/desktop/default-input-locales-for-windows-language-packs
  values.html   .../windows-hardware/manufacture/desktop/windows-language-pack-default-values
"""
import argparse
import glob
import html
import os
import re
import sys

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [HERE, LANG]
import gen_altgr_levels as gal  # noqa: E402
import lang_sets  # noqa: E402

CONTRACT = os.path.join(LANG, "os_layouts.yaml")
TYPED = os.path.join(LANG, "os_typed.yaml")
SCRIPTS = ("Latn", "Cyrl", "Arab", "Cans", "Cher")
# Microsoft lists Serbian under both scripts; sr-RS is the Cyrillic table here.
CULTURE = {"sr-RS": "sr-Cyrl-RS", "iu-CA": "iu-Cans-CA"}
# KLIDs whose name differs between Microsoft's page and CLDR.
CLDR_OF_KLID = {
    "0000042c": "az-t-k0-windows",             # Azerbaijani Latin
    "00000813": "nl-BE-t-k0-windows-var",      # Belgian (Period)
    "0000080c": "fr-BE-t-k0-windows",          # Belgian French
}


def table(path):
    s = open(path, encoding="utf-8").read()
    for row in re.findall(r"<tr[^>]*>(.*?)</tr>", s, re.S):
        yield [re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", " ", c))).strip()
               for c in re.findall(r"<td[^>]*>(.*?)</td>", row, re.S)]


def microsoft(d):
    """({culture: default KLID}, {KLID: layout name})."""
    names, defaults = {}, {}
    for r in table(os.path.join(d, "values.html")):
        k = next((c for c in r if re.fullmatch(r"(0x)?[0-9A-Fa-f]{8}", c)), None)
        if k and len(r) >= 2:
            names[k[-8:].lower()] = r[0]
    for r in table(os.path.join(d, "default.html")):
        m = len(r) > 1 and re.match(r"([A-Za-z-]+): .*? keyboard \(\w{4}:(\w{8})\)", r[1])
        if m:
            defaults.setdefault(m[1], m[2].lower())
    return defaults, names


def language_tags():
    """{table header "ck-US": language tag "chr-US"} for every built-in language."""
    sets = lang_sets.load()
    codes = lang_sets.codes_of(sets, sets[-1][0])
    return {f"{c[:2]}-{c[2:]}": t for c, t in zip(codes, lang_sets.tags_of())}


def default_klid(head, tag, defaults):
    """The KLID Microsoft installs for a language, or None when it lists none."""
    lang, country = tag.split("-")[0], tag.split("-")[-1]
    for c in [CULTURE.get(head), tag, f"{lang}-{country}"] + [f"{lang}-{s}-{country}" for s in SCRIPTS]:
        if c in defaults:
            return defaults[c]
    return None


def cldr_by_name(root):
    out = {}
    for f in sorted(glob.glob(os.path.join(root, "windows", "*.xml"))):
        m = re.search(r'<name value="([^"]*)"', open(f, encoding="utf-8").read())
        if m:
            out.setdefault(plain(html.unescape(m[1])), os.path.basename(f)[:-4])
    return out


def plain(name):
    return re.sub(r"[^a-z0-9]", "", name.lower().replace("bengali", "bangla"))


def quads(layout):
    """{key_lut row: [base, shift, altgr, shift+altgr]}, without trailing nulls."""
    out = {}
    for iso, row in gal.ISO_KC.items():
        lv = layout.get("BKSL" if iso == "C12" else iso) or {}
        q = [gal.printable(lv.get(x)) for x in gal.LEVELS]
        while q and q[-1] is None:
            q.pop()
        if q:
            out[row] = q
    return out


SCAN = {0x29: "KC_GRAVE", 0x0C: "KC_MINUS", 0x0D: "KC_EQUAL", 0x1A: "KC_LBRC", 0x1B: "KC_RBRC",
        0x2B: "KC_BACKSLASH", 0x27: "KC_SEMICOLON", 0x28: "KC_QUOTE", 0x33: "KC_COMMA",
        0x34: "KC_DOT", 0x35: "KC_SLASH", 0x56: "KC_NONUS_BACKSLASH", 0x0B: "KC_0"}
SCAN.update({1 + i: f"KC_{i}" for i in range(1, 10)})
for _first, _keys in ((0x10, "QWERTYUIOP"), (0x1E, "ASDFGHJKL"), (0x2C, "ZXCVBNM")):
    SCAN.update({_first + i: f"KC_{c}" for i, c in enumerate(_keys)})
# Keys where X11 programs (Xlib) and programs on libxkbcommon differ with Caps Lock: both
# characters are right. Typed into xterm on an X server, 2026-12-22.
XLIB_CAPS = {("az", "KC_I"): "İ", ("az", "KC_SEMICOLON"): "I",
             ("gr", "KC_W"): "Σ", ("gr(polytonic)", "KC_W"): "Σ"}


def klc_caps(path, keys):
    """{key_lut row: character while Caps Lock is on}, only the keys it changes."""
    s = open(path, encoding="utf-16").read()
    lines = [x.split("\t//")[0].split() for x in s[s.index("LAYOUT"):s.index("KEYNAME")].split("\n")]
    out = {}
    for n, x in enumerate(lines):
        if len(x) < 5 or not re.fullmatch("[0-9a-f]{2}", x[0]) or int(x[0], 16) not in SCAN:
            continue
        row = SCAN[int(x[0], 16)]
        base, shift = ((keys.get(row) or []) + [None] * 2)[:2]
        if x[2] == "SGCap":          # the next line has the characters for Caps Lock
            c = lines[n + 1][3].rstrip("@")
            on = gal.printable(c if len(c) == 1 else chr(int(c, 16)) if c != "-1" else None)
        else:                        # bit 0: Caps Lock is Shift; bit 2: on AltGr only
            on = shift if int(x[2], 16) & 1 else base
        if on != base:
            out[row] = on
    return out


def caps(layout, locked):
    """{key_lut row: character while Caps Lock is on}, only the keys it changes."""
    out = {}
    for iso, row in gal.ISO_KC.items():
        iso = "BKSL" if iso == "C12" else iso
        if iso in locked:
            on = gal.printable(locked[iso])
            if on != gal.printable((layout.get(iso) or {}).get("base")):
                out[row] = on
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cldr", required=True)
    ap.add_argument("--microsoft", required=True)
    ap.add_argument("--klc", required=True)
    ap.add_argument("--host", required=True)
    a = ap.parse_args()

    contract = yaml.safe_load(open(CONTRACT, encoding="utf-8"))
    defaults, names = microsoft(a.microsoft)
    by_name, pick, xkb = cldr_by_name(a.cldr), gal.linux_picker(a.host), gal.Xkb()
    errors, typed = [], {"windows": {}, "linux": {}}
    for head, tag in language_tags().items():
        entry = contract["languages"].get(head) or {}
        win = entry.get("windows") or {}
        want = default_klid(head, tag, defaults)
        klid = win.get("klid")
        if want and klid != want and not win.get("why"):
            errors.append(f"{head}: Microsoft installs {want} ({names.get(want)}), the contract says "
                          f"{klid} without a `why`")
        if klid and klid not in typed["windows"]:
            f = CLDR_OF_KLID.get(klid) or by_name.get(plain(names.get(klid, "")))
            p = f and os.path.join(a.cldr, "windows", f + ".xml")
            if p and os.path.exists(p):
                gal.CLDR_FILE["xx-XX"] = f
                lay = gal.cldr_layout(a.cldr, "xx-XX")[1]
                typed["windows"][klid] = {"name": names.get(klid, ""), "source": f"CLDR 42 {f}",
                                          "keys": quads(lay)}
                typed["windows"][klid]["caps"] = klc_caps(os.path.join(a.klc, klid + ".klc"),
                                                          typed["windows"][klid]["keys"])
            elif not win.get("not_compared"):
                errors.append(f"{head}: CLDR has no file for {klid} ({names.get(klid)}); add `not_compared`")
        lin = entry.get("linux") or {}
        picked = pick(head)
        picked = picked and f"{picked[0]}({picked[1]})" if picked and picked[1] else (picked and picked[0])
        if lin.get("xkb") != picked:
            errors.append(f"{head}: the host selects xkb {picked}, the contract says {lin.get('xkb')}")
        if picked and picked not in typed["linux"]:
            name = re.fullmatch(r"(\w+)(?:\((.*)\))?", picked).groups()
            lay = xkb.layout(*name)
            on = caps(lay, xkb.caps(*name))
            for (x, row), c in XLIB_CAPS.items():
                if x == picked:
                    on[row] = [on.get(row, lay[next(i for i, r in gal.ISO_KC.items() if r == row)]["base"]), c]
            typed["linux"][picked] = {"keys": quads(lay), "caps": on}
    if errors:
        sys.exit("\n".join(errors))
    with open(TYPED, "w", encoding="utf-8") as f:
        f.write("# What the OS layouts named in os_layouts.yaml type: key_lut row ->\n"
                "# [base, shift, altgr, shift+altgr], trailing empty levels left out;\n"
                "# caps: the character while Caps Lock is on, only for the keys it changes\n"
                "# (a list: the programs differ, each one is right).\n"
                "# Written by lang/scripts/snapshot_os_layouts.py; do not edit by hand.\n")
        for os_name in typed:
            f.write(f"{os_name}:\n")
            for lay, d in sorted(typed[os_name].items()):
                f.write(f"  {lay!r}:\n".replace("'", '"'))
                for k in ("name", "source"):
                    if d.get(k):
                        f.write(f"    {k}: {yaml_str(d[k])}\n")
                f.write("    keys:\n")
                for row, q in d["keys"].items():
                    f.write(f"      {row}: [{', '.join('null' if c is None else yaml_str(c) for c in q)}]\n")
                if d["caps"]:
                    f.write("    caps: {" + ", ".join(
                        f"{r}: {yaml_caps(c)}" for r, c in d["caps"].items()) + "}\n")
    print(f"wrote {TYPED}: {len(typed['windows'])} Windows and {len(typed['linux'])} xkb layouts")


def yaml_caps(c):
    if isinstance(c, list):
        return "[" + ", ".join(map(yaml_str, c)) + "]"
    return "null" if c is None else yaml_str(c)


def yaml_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


if __name__ == "__main__":
    main()
