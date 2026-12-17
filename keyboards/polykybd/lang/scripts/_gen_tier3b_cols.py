#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for tier 3b:
km-KH (Khmer), lo-LA (Lao), my-MM (Burmese), bo-CN (Tibetan), dz-BT (Dzongkha),
dv-MV (Dhivehi), zg-MA (Tamazight, Tifinagh), nq-GN (N'Ko), kl-GL
(Greenlandic), gd-GB (Scottish Gaelic), se-SE and
se-FI (Northern Sami in Sweden and Finland; see EUROPE).

km, lo, my, bo, dz, dv: the CLDR Windows layout (lang/layouts/<lang>-windows.xml)
as it is: base, Shift and AltGr, the same method as si-LK in _gen_tier3a_cols.py.
dv-MV is Windows "Divehi Phonetic".

zg-MA and nq-GN: CLDR has no Windows layout for Tifinagh or N'Ko. The columns are
xkb ma(tifinagh) (the IRCAM standard Moroccan layout, AZERTY) and gn(basic)
(N'Ko AZERTY). Both put their letters on the AZERTY positions of Windows' own
Tifinagh and N'Ko layouts.

zg and nq are 2-letter pseudo-codes: Tamazight (zgh) and N'Ko (nqo) have no
ISO 639-1 code. They are appended to PRIVATE_LANGS in iso_lang_country.py.

A legend of more than one codepoint (Khmer and Lao vowel + sign pairs, the Lao
ຫຼ ligature) or a zero-width / direction mark is not drawn. Combining marks are
drawn on a dotted circle from a matra font per script at a private-use base.
Each font holds only the marks the layouts use, in codepoint order, so the PUA
value is the mark's index in that list.

Settings rows 56-70: th-TH for the Southeast Asian and Tibetan layouts, fa-IR
for Thaana and N'Ko (right-to-left), fr-FR for Tifinagh (AZERTY).

Outputs: /tmp/tier3b_cols.json (for lut_edit.py add-layouts),
         /tmp/tier3b_named.json (for lut_edit.py add-glyphs),
         /tmp/tier3b_marks.json (the matra font sequences for fonts.yaml)
"""
import json
import os
import re
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1  # noqa: E402
import _gen_tier2_cols as t2  # noqa: E402

S = t1.S

# xkb writes Tifinagh and N'Ko letters as 0x100XXXX keysym literals (U+XXXX).
_keysym_char = t2.keysym_char


def keysym_char(ks):
    if re.fullmatch(r"0x100[0-9A-Fa-f]{4}", ks):
        return chr(int(ks, 16) - 0x1000000)
    return _keysym_char(ks)


t2.keysym_char = keysym_char
# The ISO key left of Z. The tier 2 loader has no entry for it, so a layout that
# puts legends there (xkb bt: ། ༑ ༐) would show en-US on it.
t2.XKB_ISO["LSGT"] = "B00"

# script -> (letter prefix, mark prefix, first, last, PUA base or None)
SCRIPTS = {
    "khmer": ("KHMER", "KHMR_DC", 0x1780, 0x17FF, 0xE280),
    "lao": ("LAO", "LAOO_DC", 0x0E80, 0x0EFF, 0xE2A0),
    "myanmar": ("MYANMAR", "MYMR_DC", 0x1000, 0x109F, 0xE2C0),
    "tibetan": ("TIBETAN", "TIBT_DC", 0x0F00, 0x0FFF, 0xE2E0),
    "thaana": ("THAANA", "THAA_DC", 0x0780, 0x07BF, 0xE320),
    "tifinagh": ("TIFINAGH", None, 0x2D30, 0x2D7F, None),
    "nko": ("NKO", "NKOO_DC", 0x07C0, 0x07FF, 0xE340),
}
# PUA room per script: the next base.
PUA_END = {"khmer": 0xE2A0, "lao": 0xE2C0, "myanmar": 0xE2E0, "tibetan": 0xE320, "thaana": 0xE340, "nko": 0xE360}

# lang -> (script, source, settings from)
LAYOUTS = {
    "km-KH": ("khmer", ("cldr", "km"), "th-TH"),
    "lo-LA": ("lao", ("cldr", "lo"), "th-TH"),
    "my-MM": ("myanmar", ("cldr", "my"), "th-TH"),
    "bo-CN": ("tibetan", ("cldr", "bo"), "th-TH"),
    "dz-BT": ("tibetan", ("cldr", "dz"), "th-TH"),
    "dv-MV": ("thaana", ("cldr", "dv"), "fa-IR"),
    "zg-MA": ("tifinagh", ("xkb", "ma", "tifinagh"), "fr-FR"),
    "nq-GN": ("nko", ("xkb", "gn", "basic"), "fa-IR"),
}


def source(spec):
    if spec[0] == "cldr":
        return t2.cldr_uncased(spec[1])
    return t2.load_xkb(spec[1], spec[2])


def is_mark(ch):
    return unicodedata.category(ch).startswith("M")


def script_of(cp):
    for name, (_, _, lo, hi, _) in SCRIPTS.items():
        if lo <= cp <= hi:
            return name
    return None


SRC = {lang: source(spec) for lang, (_, spec, _) in LAYOUTS.items()}

# The xkb layout the host selects on Linux, for the layouts that come from Windows
# (polyhost/input/xkb_variants.py, or the country's default layout). zg-MA and nq-GN
# are xkb already. Every key whose Linux legends differ gets a block in
# lang/os_legends.yaml with all four cells, like si-LK.
LINUX = {"km-KH": ("kh", "basic"), "lo-LA": ("la", "basic"), "my-MM": ("mm", "basic"), "bo-CN": ("cn", "tib"), "dz-BT": ("bt", "basic"), "dv-MV": ("mv", "basic")}
LINUX_SRC = {lang: t2.load_xkb(*spec) for lang, spec in LINUX.items()}

# The marks each script's layouts use, in codepoint order.
MARKS = {s: [] for s in SCRIPTS}
for lang, keys in list(SRC.items()) + list(LINUX_SRC.items()):
    for trip in keys.values():
        for ch in trip:
            if ch and len(ch) == 1 and is_mark(ch) and script_of(ord(ch)):
                MARKS[script_of(ord(ch))].append(ord(ch))
MARKS = {s: sorted(set(v)) for s, v in MARKS.items()}
for s, marks in MARKS.items():
    if marks and SCRIPTS[s][4] + len(marks) > PUA_END[s]:
        sys.exit(f"{s}: {len(marks)} marks do not fit before U+{PUA_END[s]:04X}")

NEW_NAMED = []


def glyph_name(cp):
    s = script_of(cp)
    letter, mark, _, _, pua = SCRIPTS[s]
    if is_mark(chr(cp)):
        name, value = f"{mark}_{cp:04X}", pua + MARKS[s].index(cp)
    else:
        name, value = f"{letter}_{cp:04X}", cp
    if name not in t1.NAMED:
        t1.NAMED[name] = chr(value)
        NEW_NAMED.append([name, f"{value:X}"])
    return name


def cell(ch):
    """One legend as a cell, or None when it is not drawable."""
    if not ch or len(ch) != 1:
        return None
    if not t2.drawable(ch):
        return None
    if unicodedata.category(ch) == "Cn":
        return None  # unassigned: xkb kh and bt use U+17FB..17FF and U+0F48
    if script_of(ord(ch)):
        return S(glyph_name(ord(ch)))
    return t2.cell(ch, False)


def cldr_caps(lang):
    """The Caps Lock map of a CLDR Windows layout, or None when Caps Lock types the
    base. A modifiers value lists alternatives: "caps" alone is the map (my), and
    "shift caps" means Shift or Caps Lock (bo), so Caps Lock types the Shift map.
    "shift+caps?" is Shift with or without Caps Lock and says nothing about Caps
    Lock alone (km, lo, dz, dv)."""
    import xml.etree.ElementTree as ET
    root = ET.parse(os.path.join(t1.LAYOUTS, f"{lang}-windows.xml")).getroot()
    for km in root.iter("keyMap"):
        if "caps" in (km.get("modifiers") or "").split():
            out = {}
            for e in km.iter("map"):
                ch = re.sub(r"\\u\{([0-9A-Fa-f]+)\}", lambda m: chr(int(m.group(1), 16)), e.get("to"))
                for kc in t1.ISO.get(e.get("iso"), []):
                    out[kc] = ch
            return out
    return None


# Base characters that draw nothing: the key shows a short label at half size
# instead, so its Shift and AltGr legends are not lost to the en-US fallback.
INVISIBLE = {"\u200b": "ZWSP", "\u200c": "ZWNJ", "\u200d": "ZWJ"}


def column(lang):
    _, spec, settings = LAYOUTS[lang]
    text = lambda c: t1.cell_text(c) if c else None
    caps = cldr_caps(spec[1]) if spec[0] == "cldr" else None
    out = {}
    for kc, (b, s, a) in SRC[lang].items():
        if kc not in t1.ROW:
            continue
        bc, sc, ac = cell(b), cell(s), cell(a)
        if bc is None and b in INVISIBLE and (sc or ac or s in INVISIBLE):
            bc = ["str", f'U"\\x10" U"{INVISIBLE[b]}"']
            if sc is None and s in INVISIBLE:
                # held-only: no preview at rest, the label while Shift is held
                sc = ["str", f'U"\\x19" U"{INVISIBLE[s]}"']
        if sc is not None and text(sc) == text(bc):
            sc = None
        if ac is not None and text(ac) in (text(bc), text(sc)):
            ac = None
        if bc is None:
            continue  # the key shows en-US
        cc = bc
        if caps is not None and kc in caps:
            cc = cell(caps[kc])
            if cc is None or text(cc) == text(cell(s)):
                cc = None  # an empty Caps cell shows the Shift cell
            elif text(cc) == text(bc):
                cc = bc
        out[t1.ROW[kc]] = [bc, sc, cc, ac]
    out.update(t1.raw_col(settings, 56, t1.LAST_ROW))
    return out


# US QWERTY (base, Shift) for the keys xkb lk(sin_phonetic) takes from "us".
US = {
    **{
        f"KC_{c}": (c.lower(), c)
        for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    },
    **{
        f"KC_{d}": (d, sh)
        for d, sh in zip("1234567890", "!@#$%^&*()")
    }, "KC_MINUS": ("-", "_"),
    "KC_EQUAL": ("=", "+"),
    "KC_LBRC": ("[", "{"),
    "KC_RBRC": ("]", "}"),
    "KC_BACKSLASH": ("\\", "|"),
    "KC_NONUS_HASH": ("\\", "|"),
    "KC_SEMICOLON": (";", ":"),
    "KC_QUOTE": ("'", '"'),
    "KC_GRAVE": ("`", "~"),
    "KC_COMMA": (",", "<"),
    "KC_DOT": (".", ">"),
    "KC_SLASH": ("/", "?"),
    "KC_NONUS_BACKSLASH": ("<", ">")
}


def linux(lang, win):
    """The Linux legends of `lang` as os_legends.yaml cells: every key whose four
    legends differ from the Windows column `win` (after the tuner positions; the
    text is compared, not the nudges). A key xkb leaves to "us" keeps the US
    legends, as in _gen_tier3a_cols.si_linux."""
    xkb = LINUX_SRC[lang]
    text = lambda c: t1.cell_text(c) if c else ""
    out = {}
    for kc, (ub, us) in US.items():
        r = t1.ROW.get(kc)
        if r is None:
            continue
        # A key the layout does not define keeps xkb "pc": US base and Shift, and
        # on LSGT also | on AltGr (level3), which every layout here enables.
        b, s, a = xkb.get(kc, (ub, us, "|" if kc == "KC_NONUS_BACKSLASH" else None))
        bc, sc, ac = cell(b), cell(s), cell(a)
        if sc is not None and text(sc) == text(bc):
            sc = None
        if ac is not None and text(ac) in (text(bc), text(sc)):
            ac = None
        have = win.get(r, [None] * 4)
        if have[0] is None:  # the key shows en-US
            have = [S(ub), S(us), S(ub), None]
        # Where xkb types what Windows types, keep the Windows cell as tuned,
        # including a legend the tuner dropped.
        wb, ws, wa = SRC[lang].get(kc, (ub, us, None))
        quad = [have[0] if b == wb else bc, have[1] if s == ws else sc, None, have[3] if a == wa else ac]
        quad[2] = quad[0]
        if [text(c) for c in quad] != [text(c) for c in have]:
            out[kc] = dict(zip(("base", "shift", "caps", "altgr"), [c[1] if c else "" for c in quad]))
    return out


# Positions set by the maintainer in the keycap tuner (2026-12-16), as in
# _gen_tier3a_cols.py. A None cell is a legend the tuner dropped.
TUNED = {
    "km-KH": {
        "cells": {
            ("KC_Q", "altgr"): r'U"\x05\x05\x05" U"*"',
            ("KC_T", "shift"): r'U"\b\b" KHMER_1791',
            ("KC_Y", "shift"): r'U"\x06\x06" KHMR_DC_17BD',
            ("KC_U", "shift"): r'U"\b\b" KHMR_DC_17BC',
            ("KC_I", "shift"): r'U"\b\b" KHMR_DC_17B8',
            ("KC_O", "base"): r'U"\f" KHMR_DC_17C4',
            ("KC_O", "shift"): r'U"\x10\f\f\x06\x06\x06\x06" KHMR_DC_17C5',
            ("KC_LBRC", "altgr"): r'U"\x06\x06\x06\x06\x06" U"["',
            ("KC_RBRC", "shift"): r'U"\x10\x06\x06\x06\x06\x06\x06" KHMR_DC_17C0',
            ("KC_RBRC", "altgr"): r'U"\x06\x06\x06\x06\x06" U"]"',
            ("KC_A", "shift"): r'U"\x10\x06\x06\x06" KHMR_DC_17C3',
            ("KC_SEMICOLON", "shift"): r'U"\x06\x06" KHMER_17D6',
            ("KC_X", "altgr"): r'U"\x05" U"@"',
            ("KC_N", "shift"): r'U"\b\b\b" KHMER_178E',
            ("KC_N", "altgr"): r'U"\x06\x06\x06" U"("',
            ("KC_M", "altgr"): r'U"\x06\x06\x06" U")"',
        },
        "offsets": {("letter", "shift", "H"): 30,
                    ("letter", "altgr", "H"): 58,
                    ("letter", "altgr", "V"): 15,
                    ("sym", "shift", "H"): 27,
                    ("sym", "altgr", "V"): 16},
    },
    "my-MM": {
        "cells": {
            ("KC_Q", "shift"): r'U"\x06" MYANMAR_1008',
            ("KC_W", "shift"): r'U"\x06\x06" MYANMAR_101D',
            ("KC_E", "shift"): r'U"\b\b" MYANMAR_1023',
            ("KC_U", "shift"): r'U"\x06\x06" MYANMAR_1025',
            ("KC_O", "shift"): r'U"\b" MYANMAR_103F',
            ("KC_P", "shift"): r'U"\b\b\b" MYANMAR_100F',
            ("KC_RBRC", "shift"): r'U"\x10\f\x06\x06" MYANMAR_102A',
            ("KC_X", "shift"): r'U"\x06\x06" MYANMAR_100C',
            ("KC_C", "shift"): r'U"\b\b" MYANMAR_1003',
            ("KC_V", "shift"): r'U"\x06\x06" MYANMAR_1020',
        },
        "offsets": {("letter", "shift", "H"): 30,
                    ("letter", "altgr", "H"): 62,
                    ("letter", "altgr", "V"): 19,
                    ("sym", "shift", "H"): 32,
                    ("sym", "altgr", "H"): 65,
                    ("sym", "altgr", "V"): 18},
    },
    "bo-CN": {
        "cells": {
            ("KC_MINUS", "shift"): r'U"\x10\x06\x06\x06\x06" TIBETAN_0F3C',
            ("KC_EQUAL", "shift"): r'U"\x10\x06\x06\x06\x06" TIBETAN_0F3D',
        },
        "offsets": {("letter", "small", "V"): 2,
                    ("letter", "shift", "H"): 42,
                    ("letter", "shift", "V"): 2},
    },
    "dz-BT": {
        # The subjoined consonants on Shift are held-only (\x19, HINT_HELD): drawn
        # as a preview they repeat the base letter under a dotted circle, so the
        # resting keycap shows none, and holding Shift shows what Shift types.
        "cells": {
            ("KC_GRAVE", "shift"): r'U"\b\b\b\b" TIBETAN_0F0A',
            ("KC_1", "shift"): r'U"\b\b" TIBETAN_0F04',
            ("KC_2", "shift"): r'U"\x06" TIBETAN_0F05',
            ("KC_3", "shift"): r'U"\b\b\b\b" TIBETAN_0F06',
            ("KC_5", "shift"): r'U"\f" TIBETAN_0F0E',
            ("KC_6", "shift"): r'U"\f" TIBETAN_0F08',
            ("KC_9", "shift"): r'U"\x10\x06\x06\x06\x06" TIBETAN_0F3C',
            ("KC_0", "shift"): r'U"\x10\x06\x06\x06\x06\x06\x06" TIBETAN_0F3D',
            ("KC_MINUS", "shift"): r'U"\x05\b\b\b\b\b" TIBT_DC_0F7F',
            ("KC_Q", "shift"): r'U"\x19" TIBT_DC_0F90',
            ("KC_W", "shift"): r'U"\x19" TIBT_DC_0F91',
            ("KC_E", "shift"): r'U"\x19" TIBT_DC_0F92',
            ("KC_E", "altgr"): r'U"\x05\x05" TIBETAN_0F8C',
            ("KC_R", "shift"): r'U"\x19" TIBT_DC_0F94',
            ("KC_R", "altgr"): r'U"\x05\x05\x06" TIBT_DC_0F83',
            ("KC_T", "shift"): r'U"\x06\x06" TIBT_DC_0F80',
            ("KC_T", "altgr"): r'U"\x05\x06\x06\x06\x06" TIBETAN_0F1A',
            ("KC_Y", "shift"): r'U"\x06\x06" TIBT_DC_0F84',
            ("KC_Y", "altgr"): r'U"\x05\x05\x05" TIBETAN_0F1B',
            ("KC_U", "shift"): r'U"\x06\x06" TIBT_DC_0F7B',
            ("KC_U", "altgr"): r'U"\x05\x05\x05" TIBETAN_0F1C',
            ("KC_I", "shift"): r'U"\x06\x06\x06" TIBT_DC_0F7D',
            ("KC_I", "altgr"): r'U"\x06\x06\x06" TIBETAN_0F1D',
            ("KC_O", "shift"): r'U"\x19" TIBT_DC_0F95',
            ("KC_P", "shift"): r'U"\x19" TIBT_DC_0F96',
            ("KC_LBRC", "shift"): r'U"\x19" TIBT_DC_0F97',
            ("KC_RBRC", "shift"): r'U"\x19" TIBT_DC_0F99',
            ("KC_BACKSLASH", "shift"): r'U"\f\f\x06" TIBT_DC_0FAD',
            ("KC_A", "shift"): r'U"\x19" TIBT_DC_0F9F',
            ("KC_S", "shift"): r'U"\x19" TIBT_DC_0FA0',
            ("KC_D", "shift"): r'U"\x19" TIBT_DC_0FA1',
            ("KC_F", "shift"): r'U"\x19" TIBT_DC_0FA3',
            ("KC_G", "shift"): r'U"\x19" TIBT_DC_0FA4',
            ("KC_H", "shift"): r'U"\x19" TIBT_DC_0FA5',
            ("KC_J", "shift"): r'U"\x19" TIBT_DC_0FA6',
            ("KC_K", "shift"): r'U"\x19" TIBT_DC_0FA8',
            ("KC_K", "altgr"): r'U"\x05\x05\x06" TIBT_DC_0F7E',
            ("KC_L", "shift"): r'U"\x19" TIBT_DC_0FA9',
            ("KC_L", "altgr"): r'U"\x05\x05\x06" TIBT_DC_0F39',
            ("KC_SEMICOLON", "shift"): r'U"\x19" TIBT_DC_0FAA',
            ("KC_QUOTE", "shift"): r'U"\x19" TIBT_DC_0FAB',
            ("KC_NONUS_HASH", "shift"): r'U"\f\f\x06" TIBT_DC_0FAD',
            ("KC_Z", "shift"): r'U"\x19" TIBT_DC_0FAE',
            ("KC_Z", "altgr"): r'U"\x05\x05" TIBETAN_0F13',
            ("KC_X", "shift"): r'U"\x19" TIBT_DC_0FAF',
            ("KC_C", "shift"): r'U"\x19" TIBT_DC_0F71',
            ("KC_V", "shift"): r'U"\f\f\x06\x06\x06\x06" TIBT_DC_0FB1',
            ("KC_V", "altgr"): r'U"\x06\x06\x06\x06\x06\x06" TIBETAN_0F0F',
            ("KC_B", "shift"): r'U"\x19" TIBT_DC_0FB2',
            ("KC_N", "shift"): r'U"\x19" TIBT_DC_0FB3',
            ("KC_N", "altgr"): r'U"\x10" TIBETAN_0F12',
            ("KC_M", "shift"): r'U"\x19" TIBT_DC_0FB4',
            ("KC_M", "altgr"): r'U"\x10\x06\x06\x06\x06\x06" TIBETAN_0F65',
            ("KC_COMMA", "shift"): r'U"\x19" TIBT_DC_0FB6',
            ("KC_COMMA", "altgr"): r'U"\f\f\f\f\b\b\b" COMMA',
            ("KC_DOT", "shift"): r'U"\x19" TIBT_DC_0FB7',
            ("KC_DOT", "altgr"): r'U"\f\f\f\b\b\b" U"."',
            ("KC_SLASH", "shift"): r'U"\x19" TIBT_DC_0FB8',
        },
        "offsets": {("letter", "shift", "H"): 28,
                    ("sym", "shift", "H"): 32,
                    ("sym", "altgr", "H"): 64,
                    ("sym", "altgr", "V"): 18},
    },
    "dv-MV": {
        "offsets": {("sym", "shift", "H"): 31,
                    ("sym", "altgr", "H"): 65},
    },
    "zg-MA": {
        "offsets": {("sym", "altgr", "H"): 61},
    },
    "nq-GN": {
        "offsets": {("letter", "shift", "H"): 31,
                    ("num", "altgr", "H"): 55,
                    ("num", "altgr", "V"): 17,
                    ("sym", "shift", "H"): 29,
                    ("sym", "altgr", "H"): 59,
                    ("sym", "altgr", "V"): 16},
    },
}

# Latin layouts that are an existing column plus a few keys: the CLDR Windows layout
# rewrites the keys where it differs (_gen_tier1_cols.diff_column, as for wo-SN).
# lang -> (column the keys and settings come from, CLDR file in lang/layouts).
EUROPE = {
    "kl-GL": ("da-DK", "kl"),  # Greenlandic: Danish + ß ð ĸ þ on AltGr S D K P
    "gd-GB": ("en-GB", "gd"),  # Scottish Gaelic: UK + á é í ó ú ý on AltGr
    "se-SE": ("sv-SE", "se-SE"),  # Northern Sami, Sweden (Sami Extended)
    "se-FI": ("fi-FI", "se-FI")
}  # Northern Sami, Finland (Sami Extended)

ORDER = list(LAYOUTS) + list(EUROPE)

# Linux legends of the EUROPE layouts where xkb types another character than
# Windows on the same key (compiled with setxkbmap -print | xkbcomp,
# xkeyboard-config 2.41). The symbols xkb adds on the shared Latin AltGr level and
# Windows has none for (ª © “ …) are left out, as for the da-DK, en-GB, sv-SE and
# fi-FI columns these come from. kl-GL types Danish (dk) on Linux and differs only
# in those symbols.
LINUX_LATIN = {
    "gd-GB": (
        "xkb gb(gla): grave vowels on AltGr, where Windows Scottish Gaelic has\n"
        "    # acute ones, and the UK grave key", {
            "KC_A": {
                "altgr": "à"
            },
            "KC_E": {
                "altgr": "è"
            },
            "KC_I": {
                "altgr": "ì"
            },
            "KC_O": {
                "altgr": "ò"
            },
            "KC_U": {
                "altgr": "ù"
            },
            "KC_Y": {
                "altgr": ""
            },
            "KC_GRAVE": {
                "shift": "¬",
                "altgr": "|"
            }
        }
    ),
}
_SAMI = ("xkb {}(smi): ± on AltGr+-, | § on the key left of 1, and no AltGr\n"
         "    # legend on å and ŋ", {
             "KC_MINUS": {
                 "altgr": "±"
             },
             "KC_LBRC": {
                 "altgr": ""
             },
             "KC_RBRC": {
                 "altgr": ""
             },
             "KC_GRAVE": {
                 "base": "|",
                 "shift": "§",
                 "caps": "|",
                 "altgr": "`"
             }
         })
LINUX_LATIN["se-SE"] = (_SAMI[0].format("se"), _SAMI[1])
LINUX_LATIN["se-FI"] = (_SAMI[0].format("fi"), _SAMI[1])

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    cols = {n: column(n) for n in LAYOUTS}
    for lang, (base, cldr) in EUROPE.items():
        cols[lang] = t1.diff_column(base, base, t1.load_cldr(cldr))
    t2.TUNED.update(TUNED)
    cols = {n: t2.tuned(n, c) for n, c in cols.items()}
    spec = {n: {str(r): v for r, v in cols[n].items()} for n in ORDER}
    NOTE = {"km-KH": "xkb kh.", "lo-LA": "xkb la.", "my-MM": "xkb mm.", "bo-CN": "xkb cn(tib), which differs from Windows Tibetan (PRC) on every\n    # key.", "dz-BT": "xkb bt.", "dv-MV": "xkb mv."}
    row = lambda kc, q: "    {}: {{{}}}\n".format(kc, ", ".join(f"{k}: {json.dumps(v, ensure_ascii=False)}" for k, v in q.items()))
    with open("/tmp/tier3b_linux.yaml", "w") as f:
        for lang in LINUX:
            keys = linux(lang, cols[lang])
            f.write(
                f"\n{lang}:\n  linux:\n    # The host selects {NOTE[lang]} Every key whose "
                "legends differ from the Windows\n    # column is listed with all four "
                "legends; lang/scripts/_gen_tier3b_cols.py writes\n    # this block "
                "(linux). xkeyboard-config 2.41.\n"
            )
            f.writelines(row(kc, q) for kc, q in keys.items())
            print(f"{lang} Linux: {len(keys)} keys differ from Windows")
        for lang, (note, keys) in LINUX_LATIN.items():
            f.write(f"\n{lang}:\n  linux:\n    # The host selects {note}.\n"
                    "    # lang/scripts/_gen_tier3b_cols.py writes this block (LINUX_LATIN).\n")
            f.writelines(row(kc, q) for kc, q in keys.items())
    named = NEW_NAMED + t1.NEW_NAMED
    json.dump(spec, open("/tmp/tier3b_cols.json", "w"), indent=1, ensure_ascii=False)
    json.dump(named, open("/tmp/tier3b_named.json", "w"), indent=1)
    seqs = {s: {"pua": f"0x{SCRIPTS[s][4]:X}", "sequence": ", ".join(f"25CC {cp:04X}" for cp in m)} for s, m in MARKS.items() if m}
    json.dump(seqs, open("/tmp/tier3b_marks.json", "w"), indent=1)
    for s, m in MARKS.items():
        print(f"{s}: {len(m)} marks")
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(named)} new named glyphs")
