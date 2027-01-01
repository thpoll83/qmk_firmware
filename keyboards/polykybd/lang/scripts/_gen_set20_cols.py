#!/usr/bin/env python3
"""Append the 7 layouts of language set 20: Ga and Avatime (Ghana), Tarifit (Morocco), Mmuock and
the languages of Cameroon, French (Togo) and Central Atlas Tamazight in Latin script.

    python3 lang/scripts/_gen_set20_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set20_cols.py --altgr       # after the AltGr hints

French (Togo) gets the column of fr-CM: Windows and macOS have the French layout for both, and
gen_os_legends.py --write adds what the layout of Togo on Linux types. Tamazight gets the column of
kb-DZ, because the layout of Algeria on Linux and Kabyle on macOS have its letters, and the Windows
layout for Tamazight has none of them. Each of the others has a layout on Linux only: the column has
that one, and the keyboard types the same characters as Unicode on the other systems. The AltGr cells
come in as in _gen_set12_cols.py, which has the steps.

docs/lang/language-set-20.md has the decisions and the reasons.
"""
import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

SHARED = {"fr-TG": "fr-CM", "tz-DZ": "kb-DZ"}
# tag: (the system whose layout the column has, a language with the same script)
LAYOUTS = {tag: ("linux", "hw-US") for tag in ("gh-GH", "vn-GH", "rf-MA", "mx-CM", "ag-CM")}
# The dead keys of mx-CM that en-US has as plain signs
DEAD = {("mx-CM", "KC_GRAVE"): ("DK_GRAVE", "DK_TILDE")}


def mark(char, names):
    """The glyph of a combining mark on the dotted circle of the Latin fonts, or None."""
    if char and len(char) == 1 and unicodedata.category(char) == "Mn":
        return next((n for n in (f"{f}_DC_{ord(char):04X}" for f in ("LATN", "VIET")) if n in names), None)
    return None


class Cells(gen_os_legends.Cells):
    """A mark that comes after its letter has the dotted circle of the Latin fonts: the one of another
    script has another size."""

    def of(self, tag, level, char):
        name = mark(char, self.names)
        # Two steps of 2 px down: the mark touches the upper edge otherwise
        return f'U"\\x05\\x05" {name}' if name else super().of(tag, level, char)


def main():
    gen_os_legends.Cells = Cells
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = SHARED, LAYOUTS, set(), set(LAYOUTS), {}
    set14.main()
    change(dead_keys)


def change(edit):
    names, layouts = lut_edit._key_lut()
    gen = gen_os_legends.Generator()
    for _path, cells in layouts:
        tag = cells["header"][0]
        if tag in LAYOUTS:
            edit(tag, cells, legends.as_typed(tag, LAYOUTS[tag][0], gen.typed, gen.contract)["keys"], gen.names)
    lut_edit._save_key_lut(names, layouts)


def dead_keys(tag, cells, _keys, _names):
    for (lang, row), (base, shift) in DEAD.items():
        if lang == tag:
            cells[row] = [base, shift, base, None]


def hints(tag, cells, keys, names):
    """The AltGr cells: the marks as above, æ and ø as large as the letters beside them, and the letter
    ʼ. It looks the same as the quotation mark ’, but the keyboard types the character of the legend."""
    for row, typed in keys.items():
        quad = cells.get(row)
        if quad and quad[3]:
            char = (list(typed) + [None] * 4)[2]
            quad[3] = mark(char, names) or (char if char == "ʼ" else str(quad[3]).replace('U"\\x10" ', ""))


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
        change(hints)
    else:
        main()
