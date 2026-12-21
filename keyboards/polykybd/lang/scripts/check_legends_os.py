#!/usr/bin/env python3
"""Check the base and Shift keycap legends against what the OS layouts type.

    python3 scripts/check_legends_os.py --cldr <cldr-release-42>/keyboards --host <PolyKybdHost>
    python3 scripts/check_legends_os.py ... --only cs-CZ,pt-BR      # some languages
    python3 scripts/check_legends_os.py ... --update-baseline       # accept today's state

For every key_lut table and every ISO key, at the base and Shift levels, the legend the
keyboard draws on an OS is compared with the character that OS layout types:

  windows  the table with lang/os_legends.yaml's windows entries, against CLDR release-42
           keyboards/windows/<locale>-t-k0-windows.xml (the source docs/lang/os-legends.md
           and gen_altgr_levels.py use);
  linux    the table with the linux entries, against xkb through libxkbcommon with the
           layout the host picks (gen_altgr_levels.linux_picker).

An empty base cell takes base and Shift from en-US, as translate_keycode() does. Cursor
codes (< U+0020) are dropped, a DK_* glyph counts as its accent, and ~/˜, ^/ˆ, °/˚ are
the same legend (docs/lang/dead-keys.md). A language with no layout for an OS is skipped
for that OS, and so is one where more than a third of the letters differ: then the
reference is another layout (another script or arrangement), listed as "not compared".

lang/legend_os_accept.yaml lists the differences that are known: intended ones with a
reason, and ones still to fix. The script exits 1 on a difference that is not listed, and
reports listed entries that no longer differ, so the list only shrinks. Needs Linux with
libxkbcommon; macOS is not checked (no layout data in the container).
"""
import argparse
import os
import sys
import unicodedata

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [HERE, LANG]
import gen_altgr_levels as gal  # noqa: E402
from shift_preview import _fold_dead_keys, resolve_cell  # noqa: E402

LEVELS = ("base", "shift")
# Locales whose Windows layout is not the CLDR file of their language code: every
# Latin-American Spanish table follows Windows Latin American, and Portuguese outside
# Brazil follows Windows Portuguese (Portugal), not pt-t-k0-windows (Brazil ABNT2).
gal.CLDR_ALIAS.update({t: "es-419" for t in "es-EC es-GT es-DO es-BO es-PY es-CR es-SV "
                       "es-HN es-PA es-UY es-NI".split()})
gal.CLDR_ALIAS.update({"pt-AO": "pt-PT", "pt-MZ": "pt-PT"})
ACCEPT = os.path.join(LANG, "legend_os_accept.yaml")
SAME = str.maketrans({"˜": "~", "ˆ": "^", "˚": "°"})
# ISO name -> key_lut row. The key beside Enter is KC_BACKSLASH: the Split72 keymap
# has no KC_NONUS_HASH, so that row is never drawn and not compared.
ISO_ROW = dict(gal.ISO_KC)
LETTERS = [iso for iso, row in ISO_ROW.items() if len(row) == 4 and row[3].isalpha()]   # KC_A .. KC_Z


def names_to_cp():
    out = {}
    for n, h in yaml.safe_load(open(os.path.join(LANG, "lut", "named_glyphs.yaml"), encoding="utf-8"))["glyphs"]:
        try:
            out[n] = int(str(h), 16)
        except (TypeError, ValueError):
            pass
    return out


def text(cell, names):
    if cell is None:
        return None
    if cell == "":
        return ""
    cps = _fold_dead_keys(resolve_cell(cell, names), names)
    if cps is None:
        return str(cell)                    # unresolvable: compare the raw text
    return "".join(chr(c) for c in cps if c >= 0x20)


def norm(s):
    if not s:
        return None
    return unicodedata.normalize("NFC", s).strip().translate(SAME) or None


def tables():
    out = {}
    for f in sorted(os.listdir(os.path.join(LANG, "lut", "key_lut"))):
        if f[:3].isdigit():
            cells = yaml.safe_load(open(os.path.join(LANG, "lut", "key_lut", f), encoding="utf-8"))["cells"]
            out[cells["header"][0]] = cells
    return out


def drawn(tag, os_name, cells, en, overrides, names):
    """{iso: {level: legend}} the keyboard draws for `tag` on `os_name`."""
    out = {}
    ov = (overrides.get(tag) or {}).get(os_name) or {}
    for iso, row in ISO_ROW.items():
        # The OS entry replaces a cell first; an empty base then takes the whole key,
        # Shift included, from en-US (lang_cell() and translate_keycode()).
        own = list(cells.get(row) or [None] * 4)
        for i, lv in enumerate(LEVELS):
            if lv in (ov.get(row) or {}):
                own[i] = ov[row][lv] or None
        quad = own if own[0] not in (None, "") else (en.get(row) or [None] * 4)
        out[iso] = {"base": text(quad[0], names), "shift": text(quad[1], names)}
    return out


def reference(layout):
    if not layout:
        return None
    return {("BKSL" if iso == "C12" else iso): v for iso, v in layout.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cldr", required=True, help="CLDR release-42 checkout's keyboards/ directory")
    ap.add_argument("--host", required=True, help="PolyKybdHost checkout (the xkb layout the host picks)")
    ap.add_argument("--only", help="comma-separated language tags")
    ap.add_argument("--update-baseline", action="store_true")
    a = ap.parse_args()

    names = names_to_cp()
    tabs = tables()
    en = tabs["en-US"]
    overrides = yaml.safe_load(open(os.path.join(LANG, "os_legends.yaml"), encoding="utf-8")) or {}
    pick, xkb = gal.linux_picker(a.host), gal.Xkb()
    only = set(a.only.split(",")) if a.only else None
    if only and only - set(tabs):
        sys.exit("unknown language tag(s): " + ", ".join(sorted(only - set(tabs))))

    found = {}                                # tag -> os -> row -> {level: [OS types, drawn]}
    checked = {"windows": 0, "linux": 0}
    compared = set()                          # (tag, os) pairs that were compared
    other = {"windows": [], "linux": []}
    for tag, cells in tabs.items():
        if only and tag not in only:
            continue
        refs = {"windows": reference(gal.cldr_layout(a.cldr, tag)[1])}
        lay = pick(tag)
        refs["linux"] = reference(xkb.layout(*lay)) if lay else None
        for os_name, ref in refs.items():
            if not ref:
                continue
            mine = drawn(tag, os_name, cells, en, overrides, names)
            off = sum(1 for iso in LETTERS
                      if norm((ref.get(iso) or {}).get("base")) not in (None, norm(mine[iso]["base"])))
            if off * 3 > len(LETTERS):
                # More than a third of the letters differ: the reference is another layout
                # (a different script or arrangement), not a few wrong legends.
                other[os_name].append(f"{tag} ({off} of {len(LETTERS)} letters)")
                continue
            checked[os_name] += 1
            compared.add((tag, os_name))
            for iso, row in ISO_ROW.items():
                key = "BKSL" if iso == "C12" else iso
                for lv in LEVELS:
                    want = norm((ref.get(key) or {}).get(lv))
                    have = norm(mine.get(iso, {}).get(lv))
                    if want is not None and have != want:
                        found.setdefault(tag, {}).setdefault(os_name, {}).setdefault(row, {})[lv] = [want, have]

    doc = {}
    if os.path.exists(ACCEPT):
        doc = yaml.safe_load(open(ACCEPT, encoding="utf-8")) or {}
    accept = doc.get("differences") or {}

    if a.update_baseline:
        # With --only, only the selected languages' entries are replaced.
        keep = (lambda t: only is not None and t not in only)
        diffs = {t: v for t, v in accept.items() if keep(t)}
        diffs.update(found)
        old_other = doc.get("other_layout") or {}
        doc = {"differences": diffs, "other_layout": {
            k: sorted({t for t in (old_other.get(k) or []) if keep(t)} | {t.split(" (")[0] for t in v})
            for k, v in other.items()}}
        found = diffs
        head = ("# Known differences between the keycap legends and what the OS layout types,\n"
                "# base and Shift levels: lang -> os -> key_lut row -> {level: [what the OS types,\n"
                "# what the keyboard draws]}; null is an empty legend.\n"
                "# Written by lang/scripts/check_legends_os.py --update-baseline. Each entry is\n"
                "# either intended (say why in docs/lang/os-legends.md) or a legend still to fix.\n"
                "# Fixing one: correct the table or os_legends.yaml, then delete the entry.\n")
        open(ACCEPT, "w", encoding="utf-8").write(head + yaml.safe_dump(doc, allow_unicode=True, sort_keys=True, width=120, default_flow_style=None))
        n = sum(len(lv) for t in found.values() for o in t.values() for lv in o.values())
        print(f"baseline written: {n} cells in {len(found)} languages")
        return 0

    new, stale = [], []
    for tag, oss in found.items():
        for os_name, rows in oss.items():
            for row, lvs in rows.items():
                for lv, pair in lvs.items():
                    if ((((accept.get(tag) or {}).get(os_name) or {}).get(row) or {}).get(lv)) != pair:
                        new.append(f"{tag} {os_name} {row} {lv}: the OS types {pair[0]!r}, "
                                   f"the keyboard draws {pair[1]!r}")
    for tag, oss in accept.items():
        if only and tag not in only:
            continue
        for os_name, rows in (oss or {}).items():
            if (tag, os_name) not in compared:
                continue                      # no reference, or another layout: not checked
            for row, lvs in (rows or {}).items():
                for lv in lvs or {}:
                    if lv not in ((((found.get(tag) or {}).get(os_name) or {}).get(row)) or {}):
                        stale.append(f"{tag} {os_name} {row} {lv}")
    print(f"checked: {checked['windows']} languages against Windows (CLDR 42), "
          f"{checked['linux']} against xkb")
    unchecked = sorted({f"{t} {o}" for t, oss in accept.items() for o in (oss or {})
                        if (not only or t in only) and (t, o) not in compared})
    if unchecked:
        print("listed but not compared (no reference or another layout): " + ", ".join(unchecked))
    for os_name, tags in other.items():
        if tags:
            print(f"not compared on {os_name}, the reference is another layout: " + ", ".join(tags))
    for line in new:
        print("NEW DIFFERENCE  " + line)
    for line in stale:
        print("NO LONGER DIFFERS (delete from legend_os_accept.yaml)  " + line)
    if not new and not stale:
        print("OK: every difference is listed in legend_os_accept.yaml")
    return 1 if new or stale else 0


if __name__ == "__main__":
    sys.exit(main())
