#!/usr/bin/env python3
"""Append the 12 layouts of language set 19, scripts of the past: Church Slavonic, the same in
Glagolitic letters, Coptic, Ottoman Turkish, Avestan, Old Turkic, Old Hungarian, Old Italic, old
Georgian, Phags-pa, Marathi in Modi script and Albanian in Vithkuqi letters.

    python3 lang/scripts/_gen_set19_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set19_cols.py --altgr       # after the AltGr hints

Each has a layout on one system only: Windows for Old Italic, old Georgian and Phags-pa, Linux for
the others. The column has that one, and the keyboard types the same characters as Unicode on the
other systems. The AltGr cells come in as in _gen_set12_cols.py, which has the steps.

docs/lang/language-set-19.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

# tag: (the system whose layout the column has, a language with the same script or a similar one)
LAYOUTS = {
    "cu-RU": ("linux", "ru-RU"), "cl-BG": ("linux", "ol-IN"), "cp-EG": ("linux", "el-GR"),
    "ot-TR": ("linux", "fa-IR"), "ae-IR": ("linux", "sy-SY"), "ok-MN": ("linux", "ff-GN"),
    "rv-HU": ("linux", "ff-GN"), "ec-IT": ("windows", "gt-UA"), "gk-GE": ("windows", "ka-GE"),
    "pg-CN": ("windows", "mn-CN"), "mv-IN": ("linux", "mr-IN"), "vq-AL": ("linux", "oz-US"),
}

# A mark of these two comes after its letter, so it is no dead key: drawn on a dotted circle
AFTER = {("cu-RU", "KC_EQUAL"): "VIET_DC_0301", ("cp-EG", "KC_GRAVE"): "SYRC_DC_0307",
         ("cp-EG", "KC_EQUAL"): "SYRC_DC_0308", ("cp-EG", "KC_BACKSLASH"): "SYRC_DC_0304"}
# Two large letters fill the keycap: the Shift and AltGr letters are small (20 px), as in Hindi
SMALL = {"cl-BG": (0x2C00, 0x2C5F), "ae-IR": (0x10B00, 0x10B35), "ok-MN": (0x10C00, 0x10C48),
         "pg-CN": (0xA840, 0xA873), "mv-IN": (0x11600, 0x11643)}
HALF = ("cl-BG", "pg-CN", "mv-IN")     # the AltGr hints of their letter keys are small
HINT_SMALL = r'U"\x10"'


def small(column):
    """Mark the Shift (1) or the AltGr (3) letters of the SMALL scripts as small."""
    names, layouts = lut_edit._key_lut()
    for _path, cells in layouts:
        tag = cells["header"][0]
        if tag == "ot-TR" and cells["KC_W"][1] == "\u0656":
            cells["KC_W"][1] = "ARABIC_0656"    # a bare mark in a cell cannot be read
        for row, quad in cells.items() if tag in SMALL else ():
            if not row.startswith("KC_") or not quad[column] or "x10" in str(quad[column]):
                continue
            if column == 3 and tag in HALF and len(row) == 4 and row[3:].isalpha():
                continue            # {letter.altgrhalf} does it for the letter keys
            cell, (first, last) = str(quad[column]), SMALL[tag]
            if cell.startswith(("MODI_DC_", "AVST_CJ_")) or (len(cell) == 1 and first <= ord(cell) <= last):
                quad[column] = f"{HINT_SMALL} " + (cell if len(cell) > 1 else f'U"{cell}"')
        if tag in HALF:
            cells["{letter.altgrhalf}"] = [None, None, None, 1]
        if tag == "ec-IT":      # the digits go to the top left while AltGr is held, as on the others
            cells["{num.heldhoffset}"], cells["{num.heldvoffset}"] = [None, None, None, -50], [None, None, None, -13]
    lut_edit._save_key_lut(names, layouts)


def held():
    """AltGr legends that show only while AltGr is held: the letters above a letter of Church
    Slavonic, and a third letter on a key of Glagolitic and Phags-pa."""
    names, layouts = lut_edit._key_lut()
    for _path, cells in layouts:
        tag = cells["header"][0]
        for row, quad in cells.items() if tag in ("cu-RU", "cl-BG", "pg-CN") else ():
            if not row.startswith("KC_") or not quad[3] or "x19" in str(quad[3]):
                continue
            cell = str(quad[3])
            if cell.startswith("CYRL_DC_"):
                # The letter above the dotted circle would be cut at the top of the display
                quad[3] = f'{gen_os_legends.HELD} U"\\x05\\x05\\x05" {cell}'
            elif tag != "cu-RU" and "x10" in str(quad[1]):
                quad[3] = f'{gen_os_legends.HELD} ' + (cell if len(cell) > 1 else f'U"{cell}"')
    lut_edit._save_key_lut(names, layouts)


def main():
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = {}, LAYOUTS, set(), set(), AFTER
    set14.main()
    small(1)


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
        small(3)
        held()
    else:
        main()
