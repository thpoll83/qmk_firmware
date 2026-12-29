#!/usr/bin/env python3
"""Append the layouts of language set 9: Mongolian script (mn-CN), Javanese script (jw-ID) and
Adlam (ff-GN).

    python3 lang/scripts/_gen_mong_java_adlam_cols.py     # writes lang/lut/key_lut/NNN-*.yaml

The base, Shift and Caps cells are what the Windows layouts "Traditional Mongolian (Standard)"
(00010850), "Javanese" (00110C00) and "ADLaM" (00140C00) type, from os_typed.yaml. What Linux
and macOS type instead is written to os_legends.yaml by gen_os_legends.py --write, and the
AltGr cells by gen_altgr_hints.py.

docs/lang/mongolian-javanese-adlam.md has the decisions and the reasons.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import check_legends_os as legends  # noqa: E402
import lut_edit  # noqa: E402

BLANK = 'U" "'         # the key types nothing without a modifier
LAYOUTS = (("mn-CN", "00010850"), ("jw-ID", "00110c00"), ("ff-GN", "00140c00"))
# Characters that a cell cannot have as plain text
NAMES = {"=": "EQUALS", "\\": "BACKSLASH", '"': "QUOTE", ",": "COMMA", "0": "ZERO", "\u202f": "MONGOLIAN_202F"}
# Zero-width characters are the dashed boxes of Unifont
BOXES = {"\u200b": "BOX_ZWSP", "\u200c": "BOX_ZWNJ", "\u200d": "BOX_ZWJ"}

# Positions: [base, Shift, Caps, AltGr]; letters, digits, symbols. HIDE: no capital at rest.
SETTINGS = {
    "mn-CN": (([36, 0], [50, 12]), ([32, 0], [50, 12]), ([32, 0], [50, 12])),
    "jw-ID": (([44, -8], [58, 15]), ([42, -8], [63, 16]), ([44, -8], [56, 16])),
    "ff-GN": ((["HIDE", "HIDE"], [50, 12]), ([32, 0], [56, 14]), ([32, 0], [50, 12])),
}
# Shift legends in the script of the language at the small size of the hint fonts, because two
# letters at full size fill the keycap. While Shift is held they have the full size.
SHIFT_SMALL = {"jw-ID": re.compile("[\ua980-\ua9df]")}
# Ornaments: to the left on [ and ], away from the AltGr hint; up and to the right edge on 6, 7, 8
NUDGE = {**dict.fromkeys("꧁꧂", "\\b\\b\\b"), **dict.fromkeys("꧃꧄꧅", "\\f\\f" + "\\x06" * 5)}
# The AltGr hints of the letter and number keys at half size
ALTGR_HALF = ("jw-ID",)


def glyphs():
    """{character or characters: glyph name}, only the signs and joined letters of these scripts."""
    names, joined, out = legends.names_to_cp(), legends.joined_glyphs(), {}
    for name, cp in names.items():
        if name.startswith(("JAVA_", "ADLM_")):
            out[joined.get(cp) or chr(cp)] = name
    return out


def cell(char, known, hint=False):
    if char in known:
        return known[char]
    if char in BOXES:
        return ('U"\\x10" ' if hint else "") + BOXES[char]
    return int(char) if char in tuple("123456789") else NAMES.get(char, char)


def small(text, char):
    """The cell at the small size: a glyph name, or the character as a literal."""
    return f'U"\\x10{NUDGE.get(char, "")}" ' + (f'U"{text}"' if text == char else text)


def main():
    names, layouts = lut_edit._key_lut()
    have = {cells["header"][0] for _path, cells in layouts}
    known, typed = glyphs(), legends.load("os_typed.yaml")["windows"]
    rows = [row for row in layouts[0][1] if row.startswith("KC_") and row not in legends.NOT_COMPARED | {"KC_SPACE"}]
    for tag, klid in LAYOUTS:
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        cells, layout = {"header": [tag, None, None, None]}, typed[klid]
        for row in rows:
            base, shift = ((layout["keys"].get(row) or []) + [None] * 2)[:2]
            caps = layout.get("caps", {}).get(row, base)
            quad = [cell(base, known) if base else BLANK, cell(shift, known, True) if shift else None, None, None]
            # An empty Caps cell shows the Shift legend, so the base legend is there twice
            if shift and caps == base:
                quad[2] = quad[0]
            if tag in SHIFT_SMALL and shift and SHIFT_SMALL[tag].search(shift):
                quad[1] = small(quad[1], shift)
            cells[row] = quad
        for name, (shift, altgr) in zip(("letter", "num", "sym"), SETTINGS[tag]):
            cells[f"{{{name}.hoffset}}"] = [None, shift[0], None, altgr[0]]
            cells[f"{{{name}.voffset}}"] = [None, shift[1], None, altgr[1]]
        if tag in ALTGR_HALF:
            cells["{letter.altgrhalf}"] = cells["{num.altgrhalf}"] = [None, None, None, 1]
        for name, v in (("letter", -15), ("num", -13), ("sym", -15)):      # the AltGr legend while AltGr is held
            cells[f"{{{name}.heldhoffset}}"] = [None, None, None, -56 if name == "letter" else -cells[f"{{{name}.hoffset}}"][3]]
            cells[f"{{{name}.heldvoffset}}"] = [None, None, None, v]
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    main()
