#!/usr/bin/env python3
"""Append the two cuneiform alphabets of language set 7: Ugaritic (ut-SY) and Old
Persian (op-IR).

    python3 lang/scripts/_gen_cuneiform_cols.py     # writes lang/lut/key_lut/NNN-*.yaml

ut-SY  xkb ancient(uga), the layout that Linux has. Windows and macOS have none.
op-IR  no system has a layout. The letters are those of the Keyman keyboard "Old Persian"
       1.0 (SIL, MIT licence), by sound: T types ta, Shift+T types tu. Five things differ:
         Shift+M   mi; the Keyman keyboard types ma there again and has no mi
         '         the word divider, which stands between all words. The Keyman keyboard has
                   none; the one for Ugaritic (same author) has its divider on this key
         AltGr     the 8 word signs, on the key of their first sound, and ' on its own key
         AltGr+1-5 the numbers 1, 2, 10, 20 and 100
         Shift     types the sign of the key where there is no second one; the Keyman
                   keyboard types nothing there

docs/lang/cuneiform.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lut_edit  # noqa: E402

NOTHING = 'U" "'       # the key types nothing, and the keycap is empty

# {row: (key, key with Shift)}, None: nothing
UGARITIC = {
    "KC_GRAVE": ("𐎏", None), "KC_MINUS": ("-", "_"), "KC_EQUAL": ("=", "+"),
    "KC_Q": ("𐎝", None), "KC_W": ("𐎕", None), "KC_E": ("𐎘", None), "KC_R": ("𐎖", None),
    "KC_T": ("𐎔", None), "KC_Y": ("𐎙", None), "KC_U": ("𐎓", "`"), "KC_I": ("𐎅", "÷"),
    "KC_O": ("𐎃", "×"), "KC_P": ("𐎈", ";"), "KC_LBRC": ("𐎂", ">"), "KC_RBRC": ("𐎄", "<"),
    "KC_A": ("𐎌", "⟨"), "KC_S": ("𐎒", "⟩"), "KC_D": ("𐎊", "["), "KC_F": ("𐎁", "]"),
    "KC_G": ("𐎍", None), "KC_H": ("𐎀", None), "KC_J": ("𐎚", None), "KC_K": ("𐎐", None),
    "KC_L": ("𐎎", "/"), "KC_SEMICOLON": ("𐎋", ":"), "KC_QUOTE": ("𐎉", '"'),
    "KC_BACKSLASH": ("\\", "|"), "KC_NONUS_BACKSLASH": ("|", "–"),
    "KC_Z": ("𐎛", "«"), "KC_X": (None, "»"), "KC_C": ("𐎜", "{"), "KC_V": ("𐎗", "}"),
    "KC_B": ("𐎟", "‹"), "KC_N": ("?", "›"), "KC_M": ("ʼ", "'"), "KC_COMMA": ("𐎆", ","),
    "KC_DOT": ("𐎇", "."), "KC_SLASH": ("𐎑", "·"),
}

# {row: (key, Shift, AltGr, Shift+AltGr)}
OLD_PERSIAN = {
    "KC_Q": "𐎤", "KC_W": "𐎸", "KC_E": "𐎯", "KC_R": "𐎼𐎽", "KC_T": "𐎫𐎬", "KC_Y": "𐎹", "KC_U": "𐎢",
    "KC_I": "𐎡", "KC_O": "𐎰", "KC_P": "𐎱", "KC_A": "𐎠 𐏈𐏉", "KC_S": "𐎿𐏁", "KC_D": "𐎭𐎮𐏌𐏍",
    "KC_F": "𐎳", "KC_G": "𐎥𐎦", "KC_H": "𐏃 𐏊", "KC_J": "𐎩𐎪", "KC_K": "𐎣", "KC_L": "𐎾",
    "KC_Z": "𐏀", "KC_X": "𐎧 𐏋", "KC_C": "𐎨𐏂", "KC_V": "𐎺𐎻", "KC_B": "𐎲 𐏎𐏏", "KC_N": "𐎴𐎵",
    "KC_M": "𐎶𐎷", "KC_QUOTE": "𐏐\"'",
    "KC_1": "1!𐏑", "KC_2": "2@𐏒", "KC_3": "3#𐏓", "KC_4": "4$𐏔", "KC_5": "5%𐏕",
}
US = dict(zip([f"KC_{d}" for d in "1234567890"], zip("1234567890", "!@#$%^&*()")))
US_SYMBOLS = {"KC_MINUS": "-_", "KC_EQUAL": "=+", "KC_LBRC": "[{", "KC_RBRC": "]}", "KC_BACKSLASH": "\\|",
              "KC_SEMICOLON": ";:", "KC_GRAVE": "`~", "KC_COMMA": ",<", "KC_DOT": ".>", "KC_SLASH": "/?",
              "KC_NONUS_BACKSLASH": "\\|"}
# Two word signs are wider than the keycap while AltGr is held: \b moves 2 px to the left,
# \x06 2 px to the right. (before the first sign, between the two)
NUDGE = {"𐏈𐏉": ("", r"\b\b\b"), "𐏎𐏏": ("", r"\b\b\b"), "𐏌𐏍": (r"\x06\x06", r"\b\b")}
# Glyph names: characters that a cell cannot have as plain text
NAMES = {"0": "ZERO", "=": "EQUALS", "\\": "BACKSLASH", '"': "QUOTE", "`": "GRAVE_ACCENT", ",": "COMMA",
         "«": "DBL_ANGLE_QMARK_L", "»": "DBL_ANGLE_QMARK_R", "×": "MUL_SIGN", "÷": "DEVISION_SIGN"}

SETTINGS = {
    "{letter.hoffset}": [None, 36, None, 50], "{letter.voffset}": [None, 0, None, 12],
    "{num.hoffset}": [None, 32, None, 50], "{num.voffset}": [None, 0, None, 12],
    "{sym.hoffset}": [None, 36, None, 50], "{sym.voffset}": [None, 0, None, 12],
    "{letter.altgrhalf}": [None, None, None, 1], "{num.altgrhalf}": [None, None, None, 1],
    "{letter.heldhoffset}": [None, None, None, -56],
}


def cell(c):
    return None if c in (None, " ", "") else int(c) if c in "123456789" else NAMES.get(c, c)


def row(base, shift, altgr=None, both=None):
    """[base, shift, caps, altgr]. Caps Lock changes nothing: an empty cell would show the
    Shift sign."""
    before, between = NUDGE.get(f"{altgr}{both}", ("", ""))
    hint = f'U"{before}{altgr}{between}{both}"' if both else cell(altgr)
    base = cell(base) if base else NOTHING
    return [base, cell(shift) if shift else NOTHING, base, hint]


def persian_row(signs):
    """A key with one sign types it with Shift too."""
    base, shift, *altgr = (None if c == " " else c for c in signs)
    return row(base, shift or base, *altgr)


def main():
    names, layouts = lut_edit._key_lut()
    have = {cells["header"][0] for _path, cells in layouts}
    ugaritic = {k: row(*v) for k, v in {**US, **UGARITIC}.items()}
    digits = {k: "".join(v) for k, v in US.items()}
    persian = {k: persian_row(v.ljust(2)) for k, v in {**digits, **US_SYMBOLS, **OLD_PERSIAN}.items()}
    for code, keys in (("ut-SY", ugaritic), ("op-IR", persian)):
        if code in have:
            sys.exit(f"{code} is already in key_lut; delete its file first")
        cells = {"header": [code, None, None, None], **keys, **{k: list(v) for k, v in SETTINGS.items()}}
        if code == "ut-SY":              # no key has an AltGr legend
            cells = {k: v[:3] + [None] if k in SETTINGS else v for k, v in cells.items()
                     if k not in SETTINGS or any(v[:3])}
        path = os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{code.lower()}.yaml")
        layouts.append((path, cells))
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    main()
