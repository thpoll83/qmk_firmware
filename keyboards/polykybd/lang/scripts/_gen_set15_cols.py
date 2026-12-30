#!/usr/bin/env python3
"""Append the 6 layouts of language set 15: Pite, Ume and Kildin Sami, Uzbek in Arabic script, Mon
and Rohingya in the Hanifi script.

    python3 lang/scripts/_gen_set15_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set15_cols.py --altgr       # after the AltGr hints

Pite and Ume Sami share the Sami layout of Windows and Linux with Northern Sami, and Uzbek shares
the Pashto layout of Windows, so they get that column. gen_os_legends.py --write adds what the
other systems type. Each of the others has a layout on one system only, macOS for Kildin Sami and
Rohingya and Linux for Mon. The column has that one, and the keyboard types the same characters as
Unicode on the other systems. The AltGr cells come in as in _gen_set12_cols.py, which has the steps.

docs/lang/language-set-15.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

ORDER = ("pj-SE", "uj-SE", "dj-RU", "uz-AF", "mw-MM", "rh-MM")
# tag: the language whose column and Linux legends it gets
SHARED = {"pj-SE": "se-SE", "uj-SE": "se-SE", "uz-AF": "ps-AF"}
# tag: (the system whose layout the column has, a language with the same script)
LAYOUTS = {"dj-RU": ("macos", "ba-RU"), "mw-MM": ("linux", "my-MM"), "rh-MM": ("macos", "ff-GN")}
# Kildin Sami: a capital on a number key waits for Shift, as in Kalmyk and Udmurt
HELD = {("dj-RU", f"KC_{n}") for n in range(10)}
# Mon: the Latin character that AltGr types on the key, for orientation, as on my-MM
LATIN = {f"KC_{c.upper()}": c for c in "abcdefghijklmnopqrstuvwxyz"} | {f"KC_{n}": str(n) for n in range(10)} | {
    "KC_LBRC": "[", "KC_RBRC": "]", "KC_BACKSLASH": "BACKSLASH", "KC_SEMICOLON": ";", "KC_GRAVE": "GRAVE_ACCENT",
    "KC_COMMA": "COMMA", "KC_DOT": ".", "KC_SLASH": "/"}
# The AltGr letters at rest (maintainer, 2026-12-30): 1 = the small font, also for ø æ ǯ on the symbol
# keys of Sami; 2 = cut to half, for the Latin letters of Mon. The small Shift letters of Mon are not in
# this script (docs/lang/burmese-mon-hints.md)
HALF = {"pj-SE": 1, "uj-SE": 1, "dj-RU": 1, "mw-MM": 2}
HALF_SIGNS = ("LATIN_00F8", "LETTER_AE_SMALL", "LATIN_01EF")
# Rohingya has one case, so the letter that Shift types stands beside the other one at rest
SETTINGS = {"rh-MM": {"{letter.hoffset}": [None, 38, None, 50], "{letter.voffset}": [None, 0, None, 12]}}

# Shift legends that are not at the usual place: the marks of Rohingya 4 px lower, because they are
# high above their dotted circle, and / of Mon 6 px to the right, beside the wide ဩ
NUDGED = {"rh-MM": {row: rf'U"\x05\x05" ROHG_DC_{cp}' for row, cp in (
              ("KC_Y", "10D24"), ("KC_S", "10D25"), ("KC_GRAVE", "10D26"), ("KC_W", "10D27"))},
          "mw-MM": {"KC_RBRC": r'U"\x06\x06\x06/"'}}


def main():
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = SHARED, LAYOUTS, HELD, set(), {}
    set14.main()
    names, layouts = lut_edit._key_lut()
    mine = {cells["header"][0]: cells for _path, cells in layouts if cells["header"][0] in ORDER}
    rest = [(path, cells) for path, cells in layouts if cells["header"][0] not in ORDER]
    for path, cells in layouts:
        if cells["header"][0] in ORDER:
            os.remove(path)
    for tag in ORDER:
        cells = mine[tag] | SETTINGS.get(tag, {})
        for row, text in NUDGED.get(tag, {}).items():
            cells[row][1] = text
        for row, text in LATIN.items() if tag == "mw-MM" else ():
            cells[row][3] = text
        if tag in HALF:
            cells["{letter.altgrhalf}"] = [None, None, None, HALF[tag]]
            for row in ("KC_SEMICOLON", "KC_QUOTE", "KC_NONUS_BACKSLASH"):
                if cells[row][3] in HALF_SIGNS:
                    cells[row][3] = rf'U"\x10" {cells[row][3]}'
        rest.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(rest):03d}-{tag.lower()}.yaml"), cells))
    lut_edit._save_key_lut(names, rest)


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
    else:
        main()
