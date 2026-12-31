#!/usr/bin/env python3
"""Append the 8 layouts of language set 16: Shan, Lisu, Tai Nüa, Tai Lü, Sora, Hmong in Pahawh
script, Wancho and Lule Sámi in Norway.

    python3 lang/scripts/_gen_set16_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set16_cols.py --altgr       # after the AltGr hints

Lule Sámi in Norway shares the layouts of Windows and Linux with Northern Sámi, so it gets that
column. gen_os_legends.py --write adds what macOS types. Each of the others has a layout on one
system only: Linux for Shan, Windows for Lisu, Tai Nüa, Tai Lü and Sora, macOS for Hmong and Wancho.
The column has that one, and the keyboard types the same characters as Unicode on the other
systems. The AltGr cells come in as in _gen_set12_cols.py, which has the steps.

docs/lang/language-set-16.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

ORDER = ("hn-MM", "lz-CN", "td-CN", "tu-CN", "sb-IN", "hm-US", "wn-IN", "lj-NO")
# tag: the language whose column and Linux legends it gets
SHARED = {"lj-NO": "se-NO"}
# tag: (the system whose layout the column has, a language with the same script or a similar one)
LAYOUTS = {"hn-MM": ("linux", "my-MM"), "lz-CN": ("windows", "ck-US"), "td-CN": ("windows", "ol-IN"),
           "tu-CN": ("windows", "ol-IN"), "sb-IN": ("windows", "ol-IN"), "hm-US": ("macos", "ol-IN"),
           "wn-IN": ("macos", "ol-IN")}
# Shan: the Latin character that AltGr types on the key, for orientation, as on my-MM
LATIN = {f"KC_{c.upper()}": c for c in "abcdefghijklmnopqrstuvwxyz"} | {"KC_SEMICOLON": ";"}
# Legends that the script cannot find: Shift+W and Shift+S of Lisu type two tone marks
TEXT = {"lz-CN": {"KC_W": 'U"ꓹꓼ"', "KC_S": 'U"ꓸꓼ"'}}

# Legends that would touch the one beside them: {tag: {row: (level, nudge)}}
# Lisu: \x19 shows the letter only while Shift is held, because it is the letter of the key, turned
NUDGED = {"lz-CN": {"KC_W": (1, r"\x06\x06")} | {f"KC_{c}": (1, r"\x19") for c in "ABCDEFGJKLPRTUV"},
          "td-CN": {"KC_MINUS": (3, r"\x05\x05")},
          "tu-CN": {"KC_8": (1, r"\b"), "KC_I": (1, r"\b\b\b\b\b\b\b"), "KC_C": (1, r"\b\b\b"), "KC_A": (1, r"\b"),
                    "KC_S": (1, r"\b\b"), "KC_D": (1, r"\b\b")},
          "hm-US": {"KC_RBRC": (3, r"\x10\x1C"), "KC_LBRC": (3, r"\x06\x06"), "KC_SEMICOLON": (3, r"\x06"), "KC_5": (3, r"\x06"),
                    "KC_7": (3, r"\x06"), "KC_1": (3, r"\x06")}}


def nudge():
    gen = gen_os_legends.Generator()
    names, layouts = lut_edit._key_lut()
    for _path, cells in layouts:
        for row, (level, text) in NUDGED.get(cells["header"][0], {}).items():
            cell = gen.literal(str(cells[row][level]))
            small = 'U"\\x10" ' if cell.startswith('U"\\x10" ') else ""
            cells[row][level] = f'{small}U"{text}" {cell[len(small):]}'
    lut_edit._save_key_lut(names, layouts)


def main():
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = SHARED, LAYOUTS, set(), set(), {}
    set14.main()
    gen = gen_os_legends.Generator()
    names, layouts = lut_edit._key_lut()
    mine = {cells["header"][0]: cells for _path, cells in layouts if cells["header"][0] in ORDER}
    rest = [(path, cells) for path, cells in layouts if cells["header"][0] not in ORDER]
    for path, cells in layouts:
        if cells["header"][0] in ORDER:
            os.remove(path)
    for tag in ORDER:
        cells = mine[tag]
        for row, text in TEXT.get(tag, {}).items():
            cells[row][1:3] = [text, cells[row][0]]
        if tag == "hn-MM":
            for row, text in LATIN.items():
                cells[row][3] = text
                # A Shift letter is small at rest (docs/lang/burmese-mon-hints.md)
                cells[row][1] = rf'U"\x10" {gen.literal(cells[row][1])}'
        if tag == "tu-CN":              # three letters on most keys: the Shift and AltGr ones are small
            for row, quad in cells.items():
                if len(row) == 4 and row[3].isalpha() and quad[1]:
                    quad[1] = rf'U"\x10" {gen.literal(quad[1])}'
            cells |= {"{letter.hoffset}": [None, 48, None, 54], "{letter.voffset}": [None, -10, None, 14],
                      "{letter.altgrhalf}": [None, None, None, 1]}
        if tag in ("hm-US", "wn-IN"):   # two letters on most keys: the Shift one is small
            for row, quad in cells.items():
                if row.startswith("KC_") and len(str(quad[1])) == 1 and quad[1] > "\uffff":
                    up = "" if len(row) == 4 and row[3].isalpha() else r"\f\f\f\f"
                    quad[1] = rf'U"\x10{up}" {gen.literal(quad[1])}'
            cells["{letter.hoffset}"][1], cells["{letter.voffset}"][1] = 48, -8
        rest.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(rest):03d}-{tag.lower()}.yaml"), mine[tag]))
    lut_edit._save_key_lut(names, rest)


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
        nudge()
    else:
        main()
