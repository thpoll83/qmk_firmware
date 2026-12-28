#!/usr/bin/env python3
"""Append the three ancient scripts of language set 8: runes (fk-SE), Gothic (gt-UA) and
Ogham (og-IE).

    python3 lang/scripts/_gen_ancient_cols.py     # writes lang/lut/key_lut/NNN-*.yaml

The columns are the Windows layouts "Futhark" (00120C00), "Gothic" (000C0C00) and "Ogham"
(00040C00), as scripts/dump_windows_layouts.py of PolyKybdHost read them on Windows. What
Linux types instead, xkb ancient(got) and ie(ogam), is written to os_legends.yaml by
gen_os_legends.py --write.

docs/lang/ancient-scripts.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lut_edit  # noqa: E402

NOTHING = 'U" "'       # the key types nothing, and the keycap is empty
DIGITS = [f"KC_{d}" for d in "1234567890"]
SYMBOLS = ["KC_MINUS", "KC_EQUAL", "KC_LBRC", "KC_RBRC", "KC_BACKSLASH", "KC_SEMICOLON", "KC_QUOTE",
           "KC_GRAVE", "KC_COMMA", "KC_DOT", "KC_SLASH", "KC_NONUS_BACKSLASH"]
KEYS = [f"KC_{c}" for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"] + DIGITS + SYMBOLS

# {row: "key" or "key, key with Shift"}; a key that is not here types nothing
# Shift and Caps Lock have the runes of the Younger Futhark
FUTHARK = {
    "KC_Q": "ᚦ", "KC_W": "ᚹ", "KC_E": "ᛖ", "KC_R": "ᚱᛦ", "KC_T": "ᛏ", "KC_Y": "ᛇ", "KC_U": "ᚢ",
    "KC_I": "ᛁ", "KC_O": "ᛟ", "KC_P": "ᛈ", "KC_A": "ᚨᚬ", "KC_S": "ᛊᛋ", "KC_D": "ᛞ", "KC_F": "ᚠ",
    "KC_G": "ᚷ", "KC_H": "ᚺᚼ", "KC_J": "ᛃᛅ", "KC_K": "ᚲᚴ", "KC_L": "ᛚ", "KC_Z": "ᛉ", "KC_B": "ᛒ",
    "KC_N": "ᚾ", "KC_M": "ᛗᛘ", "KC_SEMICOLON": "ᛜ", "KC_QUOTE": "ᛝ", "KC_GRAVE": "ᚻ",
    "KC_COMMA": "᛫", "KC_DOT": "᛬", "KC_SLASH": "᛭", "KC_BACKSLASH": "\\|",
    "KC_7": "ᛮ", "KC_8": "ᛯ", "KC_9": "ᛰ", "KC_0": "0",
}
GOTHIC = {
    "KC_Q": "𐌵", "KC_W": "𐍅", "KC_E": "𐌴", "KC_R": "𐍂", "KC_T": "𐍄", "KC_Y": ["GOTH_CJ_10339_0308"],
    "KC_U": "𐌿", "KC_I": "𐌹", "KC_O": "𐍉", "KC_P": "𐍀", "KC_LBRC": "𐍁[", "KC_RBRC": "𐍊]",
    "KC_A": "𐌰", "KC_S": "𐍃", "KC_D": "𐌳", "KC_F": "𐍆", "KC_G": "𐌲", "KC_H": "𐌷", "KC_J": "𐌾",
    "KC_K": "𐌺", "KC_L": "𐌻", "KC_SEMICOLON": ":;", "KC_QUOTE": "'\"", "KC_Z": "𐌶", "KC_X": "𐍇",
    "KC_C": "𐌸", "KC_V": "𐍈", "KC_B": "𐌱", "KC_N": "𐌽", "KC_M": "𐌼", "KC_COMMA": ",<", "KC_DOT": ".>",
    "KC_SLASH": "·/", "KC_MINUS": "-_", "KC_EQUAL": "=+",
    "KC_BACKSLASH": ["GOTH_DC_0305", "\\"], "KC_GRAVE": ["GOTH_CJ_0331_0304", "~"],
    **dict(zip(DIGITS, map("".join, zip("1234567890", "!@#$%^&*()")))),
}
OGHAM = {
    "KC_Q": "ᚊ", "KC_W": "ᚕ", "KC_E": "ᚓ", "KC_R": "ᚏ", "KC_T": "ᚈ", "KC_Y": "ᚘ", "KC_U": "ᚒ",
    "KC_I": "ᚔ", "KC_O": "ᚑ", "KC_P": "ᚚ", "KC_A": "ᚐ", "KC_S": "ᚄ", "KC_D": "ᚇ", "KC_F": "ᚃ",
    "KC_G": "ᚌ", "KC_H": "ᚆ", "KC_J": "ᚗ", "KC_K": "ᚖ", "KC_L": "ᚂ", "KC_QUOTE": "\u1680",
    "KC_BACKSLASH": "᚛᚜", "KC_Z": "ᚎ", "KC_X": "ᚙ", "KC_C": "ᚉ", "KC_V": "ᚍ", "KC_B": "ᚁ", "KC_N": "ᚅ",
    "KC_M": "ᚋ",
}
# Glyph names: characters that a cell cannot have as plain text, and those with a larger glyph
NAMES = {"0": "ZERO", "=": "EQUALS", "\\": "BACKSLASH", '"': "QUOTE", ",": "COMMA", "\u1680": "OGHAM_1680",
         "·": 'U"\\f\\f" MIDDLE_DOT'}     # 4 px up: beside the period it reads as one

SETTINGS = {
    "{letter.hoffset}": [None, 36, None, 50], "{letter.voffset}": [None, 0, None, 12],
    "{num.hoffset}": [None, 32, None, 50], "{num.voffset}": [None, 0, None, 12],
    "{sym.hoffset}": [None, 36, None, 50], "{sym.voffset}": [None, 0, None, 12],
}


def cell(c):
    return int(c) if c in tuple("123456789") else NAMES.get(c, c)


def row(signs, digit=None, caps=False):
    """[base, shift, caps, altgr]. A key without a Shift legend keeps its sign while Shift is
    held. An empty Caps cell shows the Shift legend, so the sign is there twice."""
    base, shift = (list(map(cell, signs)) + [None] * 2)[:2] if signs else (NOTHING, None)
    return [base, shift, base if shift and not caps else None, digit and cell(digit)]


def main():
    names, layouts = lut_edit._key_lut()
    have = {cells["header"][0] for _path, cells in layouts}
    for code, table in (("fk-SE", FUTHARK), ("gt-UA", GOTHIC), ("og-IE", OGHAM)):
        if code in have:
            sys.exit(f"{code} is already in key_lut; delete its file first")
        cells = {"header": [code, None, None, None]}
        for key in KEYS:
            # A layout without a digit: the keyboard types it with AltGr (altgr_digits.py)
            digit = key[3:] if key in DIGITS and key[3:] not in "".join(map("".join, table.values())) else None
            # Caps Lock types the Shift rune, not on the dead key
            caps = code == "fk-SE" and key != "KC_BACKSLASH"
            cells[key] = row(table.get(key, ""), digit, caps)
        cells.update({k: list(v) for k, v in SETTINGS.items()})
        path = os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{code.lower()}.yaml")
        layouts.append((path, cells))
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    main()
