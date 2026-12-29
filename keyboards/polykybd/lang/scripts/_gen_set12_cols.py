#!/usr/bin/env python3
"""Append the 8 layouts of language set 12: Komi, Mari, Kalmyk, Udmurt, Ingush, Abkhaz,
Azerbaijani in Arabic script (Iran) and Haitian Creole.

    python3 lang/scripts/_gen_set12_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set12_cols.py --altgr       # after the AltGr hints

Each of these languages has a layout on one system only, and the column has that one: Linux
(xkeyboard-config) for six, macOS for Ingush and Haitian Creole. The keyboard types the same
characters as Unicode on the other systems. The AltGr cells come from gen_altgr_hints.py > hints.txt
and <PolyKybdHost>/tools/apply_tuner.py hints.txt --qmk <qmk_firmware>, until the first prints
nothing. That writes them for the one system to os_legends.yaml; --altgr moves them to the column,
so the keycaps show them on every system.

docs/lang/language-set-12.md has the decisions and the reasons.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

BLANK = gen_os_legends.BLANK      # the key types nothing without a modifier
# tag: (the system whose layout the column has, a language with the same script). The new
# language takes the positions and the legends of that one.
LAYOUTS = {
    "kv-RU": ("linux", "cv-RU"), "ma-RU": ("linux", "cv-RU"), "xl-RU": ("linux", "cv-RU"),
    "um-RU": ("linux", "cv-RU"), "ih-RU": ("macos", "cv-RU"), "ab-GE": ("linux", "cv-RU"),
    "az-IR": ("linux", "fa-IR"), "ht-HT": ("macos", "hw-US"),
}
# Shift types these letters and signs of Azerbaijani, so they show at rest; the other Shift
# legends of the Arabic script wait for Shift
SHIFT_AT_REST = {"az-IR": "ۇۆؽئآژ"}


def value(cell):
    return int(cell) if cell and re.fullmatch("[1-9]", cell) else cell


def main():
    names, layouts = lut_edit._key_lut()
    gen = gen_os_legends.Generator()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    rows = [row for row in layouts[0][1] if row.startswith("KC_") and row not in legends.NOT_COMPARED | {"KC_SPACE"}]
    en_us = gen.drawn("en-US", "windows")
    for tag, (os_name, like) in LAYOUTS.items():
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        layout = legends.as_typed(tag, os_name, gen.typed, gen.contract)

        def cell(level, char):
            text = gen.cells.of(like, level, char) if char else None
            if char and not text:
                print(f"{tag}: no glyph for {char!r}")
            return text

        cells = {"header": [tag, None, None, None]}
        for row in rows:
            base, shift = ((layout["keys"].get(row) or []) + [None] * 2)[:2]
            if tag == "ht-HT" and (row == "KC_NONUS_BACKSLASH" or
                                   [legends.norm(base), legends.norm(shift)] == [en_us[row]["base"], en_us[row]["shift"]]):
                continue            # drawn as the key of en-US
            caps = (layout.get("caps") or {}).get(row, base)
            quad = [cell("base", base) or BLANK, cell("shift", shift) if shift != base else None, None, None]
            # An empty Caps cell shows the Shift legend, so another one is there twice
            if quad[1] and caps != shift:
                quad[2] = quad[0] if caps == base else cell("base", caps) or BLANK
            if quad[1] and "\\x19" not in quad[1] and (
                    (row[3:].isdigit() and shift.isalpha())         # a capital on a number key
                    or (tag in SHIFT_AT_REST and len(row) == 4 and row[3].isalpha()
                        and shift not in SHIFT_AT_REST[tag] and ord(shift) > 0x5ff)):
                quad[1] = f"{gen_os_legends.HELD} {gen.literal(quad[1])}"
            cells[row] = [value(c) for c in quad]
        cells |= {k: list(v) for k, v in have[like].items() if k.startswith("{")}
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))
    lut_edit._save_key_lut(names, layouts)


def altgr():
    names, layouts = lut_edit._key_lut()
    over = legends.load("os_legends.yaml")
    for _path, cells in layouts:
        tag = cells["header"][0]
        keys = (over.get(tag) or {}).get(LAYOUTS.get(tag, ("",))[0])
        for row, levels in (keys or {}).items():
            if row in legends.NOT_COMPARED | {"KC_SPACE"} or not levels.get("altgr"):
                continue
            cells.setdefault(row, [None] * 4)[3] = levels.pop("altgr")
    mine = [tag for tag in LAYOUTS if tag in over]
    for tag in mine:
        over[tag] = {name: {row: lv for row, lv in keys.items() if lv} for name, keys in over[tag].items()}
        over[tag] = {name: keys for name, keys in over[tag].items() if keys}
    lut_edit._save_key_lut(names, layouts)
    with open(gen_os_legends.OVERRIDES, encoding="utf-8") as f:
        text = f.read()
    with open(gen_os_legends.OVERRIDES, "w", encoding="utf-8") as f:
        f.write(gen_os_legends.merge(text, over, mine))


if __name__ == "__main__":
    altgr() if sys.argv[1:] == ["--altgr"] else main()
