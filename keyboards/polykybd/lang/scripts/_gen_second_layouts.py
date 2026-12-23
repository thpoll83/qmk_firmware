#!/usr/bin/env python3
"""Append the second layouts of language set 5: Serbian Latin (rl-RS), Turkish F
(tf-TR), Bulgarian phonetic (bp-BG) and Greek polytonic (gp-GR).

    python3 lang/scripts/_gen_second_layouts.py     # writes lang/lut/key_lut/NNN-*.yaml

The columns follow the Windows layouts in CLDR release-42 keyboards/windows:
  rl-RS  sr-Latn-t-k0-windows            Serbian (Latin), KLID 0000081a
  tf-TR  tr-t-k0-windows-legacy          Turkish F, KLID 0001041f
  bp-BG  bg-t-k0-windows-qwerty-legacy   Bulgarian (Phonetic Traditional), 00040402
  gp-GR  el-POLYTON-t-k0-windows         Greek Polytonic, 00060408
Where xkb or macOS types another character, lang/os_legends.yaml has the cell.
Each column starts as a copy of its language's first layout, whose settings rows
(legend offsets) it keeps. A cell is key_lut source text: a glyph name, U"..." or text.
"""
import copy
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lut_edit  # noqa: E402


def cyr(name):
    return [f"CYRILLIC_SM_{name}", f"CYRILLIC_{name}", None, None]


def gk(name, altgr=None):
    return [f"GREEK_SM_{name}", f"GREEK_{name}", None, altgr]


def sym(base, shift, altgr=None):
    """A digit or symbol key: Caps Lock keeps the base character."""
    return [base, shift, base, altgr]


SR = {
    "KC_K": [None, None, None, "LATIN_0142"], "KC_L": [None, None, None, "LATIN_0141"],
    "KC_M": [None, None, None, 'U"\\f\\f\\f" SECTION'],
    "KC_LBRC": ['U"\\f\\f" LATIN_0161', "LATIN_0160", None, "DEVISION_SIGN"],
    "KC_RBRC": ['U"\\f\\f" LATIN_0111', "LATIN_0110", None, "MUL_SIGN"],
    "KC_BACKSLASH": ['U"\\f\\f" LATIN_017E', "LATIN_017D", None, "CURRENCY_SIGN"],
    "KC_QUOTE": ['U"\\f\\f" LATIN_0107', "LATIN_0106", None, "ESZETT"],
    "KC_GRAVE": sym("LOW_9_QUOTE", "~"),
    "KC_COMMA": sym("COMMA", ";", "<"), "KC_DOT": sym(".", ":", ">"), "KC_SLASH": sym("-", "_"),
    "KC_NONUS_BACKSLASH": sym("<", ">"), "KC_W": [None, None, None, "|"],
}

TR = {
    "KC_Q": ["f", "F", None, "@"], "KC_W": ["g", "G", None, None],
    "KC_E": ["G_WITH_BREVE_SMALL", "G_WITH_BREVE", None, None],
    "KC_R": ["I_DOTLESS_SMALL", "I", None, 'U"\\f\\f" PILCROW'],
    "KC_T": ["o", "O", None, None], "KC_Y": ["d", "D", None, "YEN_SIGN"],
    "KC_U": ["r", "R", None, None], "KC_I": ["n", "N", None, None],
    "KC_O": ["h", "H", None, "LATIN_00F8"], "KC_P": ["p", "P", None, 'U"\\f\\f\\f" POUND_SIGN'],
    "KC_A": ["u", "U", None, "LETTER_AE_SMALL"], "KC_S": ["i", "I_WITH_DOT", None, "ESZETT"],
    "KC_D": ["e", "E", None, "EURO_SIGN"], "KC_F": ["a", "A", None, None],
    "KC_G": ["UMLAUT_U_SMALL", "UMLAUT_U", None, None], "KC_H": ["t", "T", None, "LATIN_20BA"],
    "KC_J": ["k", "K", None, None], "KC_K": ["m", "M", None, None], "KC_L": ["l", "L", None, None],
    "KC_Z": ["j", "J", None, "DBL_ANGLE_QMARK_L"],
    "KC_X": ["UMLAUT_O_SMALL", "UMLAUT_O", None, "DBL_ANGLE_QMARK_R"],
    "KC_C": ["v", "V", None, "CENT_SIGN"], "KC_V": ["c", "C", None, None],
    "KC_B": ["C_WITH_CEDILLA_SMALL", "C_WITH_CEDILLA", None, None],
    "KC_N": ["z", "Z", None, None], "KC_M": ["s", "S", None, 'U"\\f\\f\\f" MICRO_SIGN'],
    "KC_1": sym(1, "!", "SUPER_SCRIPT_1"), "KC_2": sym(2, "QUOTE", "SUPER_SCRIPT_2"),
    "KC_3": sym(3, "^", "#"), "KC_4": sym(4, "$", "QUATER_SIGN"),
    "KC_5": sym(5, "%", "HALF_SIGN"), "KC_6": sym(6, "&", "THREE_QUATER_SIGN"),
    "KC_7": sym(7, "'", "{"), "KC_8": sym(8, "(", "["), "KC_9": sym(9, ")", "]"),
    "KC_0": sym("ZERO", "EQUALS", "}"),
    "KC_GRAVE": sym("+", "*", "NOT_SIGN"), "KC_MINUS": sym("/", "?", "BACKSLASH"),
    "KC_EQUAL": sym("-", "_", "|"), "KC_LBRC": ["q", "Q", None, "DIAERESIS"],
    "KC_RBRC": ["w", "W", None, "~"], "KC_BACKSLASH": ["x", "X", None, "GRAVE_ACCENT"],
    "KC_SEMICOLON": ["y", "Y", None, "ACUTE_ACCENT"],
    "KC_QUOTE": ["S_WITH_CEDILLA_SMALL", "S_WITH_CEDILLA", None, None],
    "KC_COMMA": ["b", "B", None, "MUL_SIGN"], "KC_DOT": sym(".", ":", "DEVISION_SIGN"),
    "KC_SLASH": sym("COMMA", ";"), "KC_NONUS_BACKSLASH": sym("<", ">", "|"),
}

BG = {
    "KC_Q": cyr("YA"), "KC_W": cyr("VE"), "KC_E": cyr("IE"), "KC_R": cyr("ER"), "KC_T": cyr("TE"),
    "KC_Y": cyr("HARD_SIGN"), "KC_U": cyr("U"), "KC_I": cyr("I"), "KC_O": cyr("O"),
    "KC_P": cyr("PE"), "KC_A": cyr("A"), "KC_S": cyr("ES"), "KC_D": cyr("DE"), "KC_F": cyr("EF"),
    "KC_G": cyr("GHE"), "KC_H": cyr("HA"), "KC_J": cyr("SHORT_I"), "KC_K": cyr("KA"),
    "KC_L": cyr("EL"), "KC_Z": cyr("ZE"),
    "KC_X": ["CYRILLIC_SM_SOFT_SIGN", "CYRILLIC_SM_I_W_GRAVE", None, None],
    "KC_C": cyr("TSE"), "KC_V": cyr("ZHE"), "KC_B": cyr("BE"), "KC_N": cyr("EN"), "KC_M": cyr("EM"),
    "KC_1": sym(1, "!"), "KC_2": sym(2, "@"), "KC_3": sym(3, "NUMERO_SIGN"), "KC_4": sym(4, "$"),
    "KC_5": sym(5, "%"), "KC_6": sym(6, "EURO_SIGN"), "KC_7": sym(7, 'U"\\f\\f\\f" SECTION'),
    "KC_8": sym(8, "*"), "KC_9": sym(9, "("), "KC_0": sym("ZERO", ")"),
    "KC_GRAVE": cyr("CHE"), "KC_MINUS": sym("-", "_"), "KC_EQUAL": sym("EQUALS", "+"),
    "KC_LBRC": cyr("SHA"), "KC_RBRC": cyr("SHCHA"), "KC_BACKSLASH": cyr("YU"),
    "KC_SEMICOLON": sym(";", ":"), "KC_QUOTE": sym("'", "QUOTE"), "KC_COMMA": sym("COMMA", "<"),
    "KC_DOT": sym(".", ">"), "KC_SLASH": sym("/", "?"), "KC_NONUS_BACKSLASH": cyr("YU"),
}

# The accent keys are dead keys. CLDR lists what each types with Space ("/" on the
# psili-oxia key); the legend is the accent it adds, as docs/lang/dead-keys.md asks.
EL = {
    "KC_Z": gk("ZETA"),
    "KC_1": sym(1, "!", "GREEK_STIGMA"), "KC_2": sym(2, "@", "GREEK_KOPPA"),
    "KC_3": sym(3, "#", "GREEK_SAMPI"), "KC_8": sym(8, "*", "CURRENCY_SIGN"),
    "KC_GRAVE": sym("DK_DIALYTIKA_TONOS", "DK_DIALYTIKA_VARIA"),
    "KC_MINUS": sym("DK_MACRON", "MOD_BREVE", 'U"\\f\\f\\f" PLUS_MINUS'),
    "KC_EQUAL": sym("DK_PSILI_PERISPOMENI", "DK_DASIA_PERISPOMENI"),
    "KC_LBRC": sym("DK_PERISPOMENI", "DK_YPOGEGRAMMENI"),
    "KC_RBRC": sym("DK_GRAVE", "}"),
    "KC_BACKSLASH": sym("DK_PSILI_VARIA", "DK_DASIA_VARIA"),
    "KC_SEMICOLON": sym("DK_ACUTE", "GREEK_DIALYTIKA", "GREEK_DIALYTIKA_TONOS"),
    "KC_QUOTE": sym("DK_PSILI", "DK_DASIA"),
    "KC_SLASH": sym("DK_PSILI_OXIA", "DK_DASIA_OXIA"),
    "KC_NONUS_BACKSLASH": sym("<", ">"),
}

LAYOUTS = [("rl-RS", "hr-HR", 0x081A, SR), ("tf-TR", "tr-TR", 0x041F, TR),
           ("bp-BG", "bg-BG", 0x0402, BG), ("gp-GR", "el-GR", 0x0408, EL)]
SPARE_ROWS = ("row71", "row72", "row74", "KC_NONUS_HASH")   # notes, and a key no keymap has


def main():
    names, layouts = lut_edit._key_lut()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    for code, source, lcid, keys in LAYOUTS:
        if code in have:
            sys.exit(f"{code} is already in key_lut; delete its file first")
        cells = {k: copy.copy(v) for k, v in have[source].items() if k not in SPARE_ROWS}
        cells.update({k: list(v) for k, v in keys.items()})
        cells["header"] = [code, None, None, lcid]
        path = os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{code.lower()}.yaml")
        layouts.append((path, cells))
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    main()
