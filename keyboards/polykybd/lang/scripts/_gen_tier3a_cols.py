#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for tier 3a:
kn-IN (Kannada), ml-IN (Malayalam), or-IN (Odia) and si-LK (Sinhala).

kn-IN, ml-IN, or-IN: InScript, the same method as gu-IN and pa-IN
(_gen_indic_cols.py). hi-IN's key cells move into the target block, then the
CLDR Windows layout (lang/layouts/{kn,ml,or}-windows.xml) overrides the keys
where it puts a different single letter. The Windows layouts type the native
digits on AltGr, which the base layer already shows, so those AltGr cells are
dropped as duplicates.

si-LK: Sinhala has no InScript layout. The column is the Windows Sinhala layout
(Wijesekara, lang/layouts/si-windows.xml) as it is: base, Shift and AltGr.
xkb has only a phonetic Sinhala layout (lk(sin_phonetic)). A legend of more
than one codepoint (the yansaya and rakaransaya conjuncts, ළු) or a zero-width
joiner is not drawn.

Combining marks are drawn on a dotted circle from the _KannadaMatra_,
_MalayalamMatra_, _OriyaMatra_ and _SinhalaMatra_ fonts at PUA 0xE200, 0xE220,
0xE240 and 0xE260. Each font holds every mark of its block in block order, so
the PUA value is the mark's index in the block's mark list.

Settings rows 56-70 come from bn-IN (the Indic clone settings, with
letter.altgrhalf = 1).

Outputs: /tmp/tier3a_cols.json (for lut_edit.py add-layouts),
         /tmp/tier3a_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1                      # noqa: E402
import _gen_tier2_cols as t2                      # noqa: E402
import _gen_indic_cols as ind                     # noqa: E402

S = t1.S


def block_marks(lo, hi):
    return [cp for cp in range(lo, hi + 1)
            if unicodedata.category(chr(cp)).startswith("M")]


# lang -> (letter prefix, mark prefix, block offset from Devanagari, PUA base,
#          marks in fonts.yaml sequence order). Sinhala's offset is unused.
NEW_SCRIPTS = {
    "kn-IN": ("KANNADA", "KNDA_DC", 0x380, 0xE200, block_marks(0xC80, 0xCFF)),
    "ml-IN": ("MALAYALAM", "MLYM_DC", 0x400, 0xE220, block_marks(0xD00, 0xD7F)),
    "or-IN": ("ORIYA", "ORYA_DC", 0x200, 0xE240, block_marks(0xB00, 0xB7F)),
    "si-LK": ("SINHALA", "SINH_DC", None, 0xE260, block_marks(0xD80, 0xDFF)),
}
ind.SCRIPTS.update(NEW_SCRIPTS)

# CLDR Windows keys that differ from the moved hi-IN cell:
# kc -> {slot: codepoint or None}; slots 0 base, 1 Shift, 3 AltGr.
ind.OVERRIDES.update({
    "kn-IN": {
        "KC_EQUAL": {3: 0xCC4},             # vocalic rr sign (E12)
        "KC_W": {3: 0xCD6},                 # ai length mark (D02)
        "KC_S": {3: 0xCD5},                 # length mark (C02)
    },
    "ml-IN": {
        "KC_RBRC": {0: 0xD7C},              # chillu rr (D12)
        "KC_V": {1: 0xD7B},                 # chillu n (B04)
        "KC_X": {1: 0xD7A},                 # chillu nn (B02)
        "KC_DOT": {1: 0xD7D},               # chillu l (B09)
        "KC_6": {1: 0xD7F},                 # chillu k (E06)
        "KC_8": {1: 0xD7E},                 # chillu ll (E08)
        "KC_Q": {3: 0xD57},                 # au length mark (D01)
    },
    "or-IN": {
        "KC_B": {0: 0xB71, 3: 0xB35},       # wa; va on AltGr (B05)
        "KC_Z": {0: 0xB5F, 1: 0xB71},       # yya, wa (B01)
        "KC_SLASH": {0: 0xB5F, 1: 0xB2F},   # yya, ya (B10)
        "KC_EQUAL": {3: 0xB44},             # vocalic rr sign (E12)
        "KC_R": {3: 0xB63},                 # vocalic ll sign (D04)
        "KC_F": {3: 0xB62},                 # vocalic l sign (C04)
        "KC_LBRC": {3: 0xB5C},              # rra (D11)
        "KC_X": {3: 0xB70},                 # isshar (B02)
        "KC_DOT": {3: 0x965},               # double danda (B09)
    },
})
# The double danda has no glyph name yet (glyph_name() returns the Devanagari
# name for U+0964/U+0965 without defining it); the Devanagari font draws it.
if "DEVANAGARI_0965" not in t1.NAMED:
    t1.NAMED["DEVANAGARI_0965"] = "\u0965"
    t1.NEW_NAMED.append(["DEVANAGARI_0965", "965"])
# Keys whose Windows legend is ASCII, not a letter of the script:
# lang -> {kc: {slot: character}}.
ASCII = {"kn-IN": {"KC_DOT": {1: "|"}}}         # Windows Kannada Shift+. (B09)


def si_cell(ch):
    """One Sinhala-layout legend as a cell, or None when it is not drawable."""
    if not ch or len(ch) != 1:
        return None
    cp = ord(ch)
    if unicodedata.category(ch) in ("Cf", "Zs", "Cc"):
        return None
    if 0xD80 <= cp <= 0xDFF:
        return S(ind.glyph_name("si-LK", cp))
    return t2.cell(ch, False)


def si_column():
    out = {}
    caps = si_caps()
    for kc, (b, s, a) in t2.cldr_uncased("si").items():
        bc, sc, ac = si_cell(b), si_cell(s), si_cell(a)
        if sc is not None and t1.cell_text(sc) == t1.cell_text(bc):
            sc = None
        if ac is not None and t1.cell_text(ac) in (t1.cell_text(bc),
                                                   t1.cell_text(sc)):
            ac = None
        if bc is None:
            # The key shows en-US. Only ` (grave, AltGr) is lost: the base
            # and Shift there are rakaransaya and repaya conjuncts.
            continue
        # Windows Sinhala types Latin with Caps Lock on (the "caps" map), so
        # VAR_CAPS shows that letter. Caps+Shift has no cell of its own.
        cc = si_cell(caps.get(kc)) if caps.get(kc) else bc
        out[t1.ROW[kc]] = [bc, sc, cc, ac]
    out.update(t1.raw_col("bn-IN", 56, t1.LAST_ROW))
    return out


def si_caps():
    """kc -> the character Windows Sinhala types with Caps Lock on."""
    import xml.etree.ElementTree as ET
    root = ET.parse(os.path.join(t1.LAYOUTS, "si-windows.xml")).getroot()
    for km in root.iter("keyMap"):
        if km.get("modifiers") == "caps":
            out = {}
            for e in km.iter("map"):
                for kc in t2.ISO.get(e.get("iso"), []):
                    out[kc] = e.get("to")
            return out
    return {}


# US QWERTY (base, Shift) for the keys xkb lk(sin_phonetic) takes from "us".
US = {**{f"KC_{c}": (c.lower(), c) for c in "ABCDEFGHIJKLMNOPQRSTUVWXYZ"},
      **{f"KC_{d}": (d, sh) for d, sh in zip("1234567890", "!@#$%^&*()")},
      "KC_MINUS": ("-", "_"), "KC_EQUAL": ("=", "+"), "KC_LBRC": ("[", "{"),
      "KC_RBRC": ("]", "}"), "KC_BACKSLASH": ("\\", "|"),
      "KC_NONUS_HASH": ("\\", "|"), "KC_SEMICOLON": (";", ":"),
      "KC_QUOTE": ("'", '"'), "KC_GRAVE": ("`", "~"), "KC_COMMA": (",", "<"),
      "KC_DOT": (".", ">"), "KC_SLASH": ("/", "?")}
# Keys whose base and Shift are "any" in lk(sin_phonetic): they keep the US ones.
XKB_ANY = ("KC_COMMA", "KC_DOT", "KC_SLASH")


def si_linux(win):
    """The Linux legends of si-LK as os_legends.yaml entries: xkb
    lk(sin_phonetic), the layout the host selects there. Every key whose legends
    differ from the Windows column `win` gets all four cells."""
    xkb = t2.load_xkb("lk", "sin_phonetic")
    text = lambda c: t1.cell_text(c) if c else ""
    out = {}
    for kc, (ub, us) in US.items():
        r = t1.ROW.get(kc)
        if r is None:
            continue
        b, s, a = xkb.get(kc, (None, None, None))
        if kc in XKB_ANY or kc not in xkb:
            b, s = ub, us
        bc, sc, ac = si_cell(b), si_cell(s), si_cell(a)
        if sc is not None and text(sc) == text(bc):
            sc = None
        if ac is not None and text(ac) in (text(bc), text(sc)):
            ac = None
        quad = [bc, sc, bc, ac]
        have = win.get(r, [None] * 4)
        if have[0] is None:                  # the key shows en-US
            have = [S(ub), S(us), S(ub), None]
        if [text(c) for c in quad] != [text(c) for c in have]:
            # The cell token: a glyph name (marks are PUA glyphs) or the text.
            out[kc] = dict(zip(("base", "shift", "caps", "altgr"),
                               [c[1] if c else "" for c in quad]))
    return out


# Positions set by the maintainer in the keycap tuner (2026-12-15), in the format
# of _gen_tier2_cols.TUNED: "cells" (key, variant) -> token (None drops the
# cell), "offsets" (category, variant, axis) -> value, "altgrhalf" category -> 0|1.
TUNED = {
    "kn-IN": {
        "cells": {
            ("KC_W", "shift"): r'U"\b\b\b\b\b\b\b" KANNADA_0C90',
            ("KC_W", "altgr"): r'U"\x06\x06\x06" KNDA_DC_0CD6',
            ("KC_T", "shift"): r'U"\x05\x05\x05\x05\x05" KANNADA_0C8A',
            ("KC_A", "base"): r'U"\b" KNDA_DC_0CCB',
            ("KC_A", "shift"): r'U"\x05\x05\x05\x05\x05\x05" KANNADA_0C93',
            ("KC_S", "shift"): r'U"\b\b\b\b\b" KANNADA_0C8F',
            ("KC_S", "altgr"): r'U"\x05\x05\x06\x06" KNDA_DC_0CD5',
        },
        "offsets": {("letter", "shift", "H"): 47, ("num", "shift", "H"): 47,
                    ("sym", "shift", "H"): 47},
        "altgrhalf": {"sym": 1},
    },
    "ml-IN": {
        "cells": {
            ("KC_Q", "base"): r'U"\f" MLYM_DC_0D4C',
            ("KC_Q", "shift"): r'U"\x05\x05\x05\x05" MALAYALAM_0D14',
            ("KC_Q", "altgr"): None,
            ("KC_W", "base"): r'U"\f" MLYM_DC_0D48',
            ("KC_W", "shift"): r'U"\x05\x05\x05" MALAYALAM_0D10',
            ("KC_R", "shift"): r'U"\x05\x05\x05\x05\x05" MALAYALAM_0D08',
            ("KC_T", "base"): r'U"\f\f" MLYM_DC_0D42',
            ("KC_T", "shift"): r'U"\x05\x05\x05\x05\x05" MALAYALAM_0D0A',
            ("KC_Z", "base"): r'U"\f\f\f" MLYM_DC_0D46',
            ("KC_Z", "shift"): r'U"\x05\x05\x05\x05\x05" MALAYALAM_0D0E',
        },
        "offsets": {("letter", "shift", "H"): 45, ("num", "shift", "H"): 45,
                    ("sym", "shift", "H"): 45},
    },
    "or-IN": {
        "cells": {
            ("KC_EQUAL", "base"): r'U"\b\b" ORYA_DC_0B43',
            # ½ size (\x10): the full-size AU did not fit beside the base
            ("KC_Q", "shift"): r'U"\x10\x05\x05\x05\x05\x05\x05\x05\x06\x06\x06\x06\x06\x06\x06\x06" ORIYA_0B14',
        },
        "offsets": {("letter", "altgr", "H"): 58},
    },
    "si-LK": {
        "cells": {
            ("KC_W", "shift"): r'U"\b\b" SINHALA_0D8B',
            ("KC_R", "shift"): r'U"\b\b\b" SINHALA_0D8D',
            ("KC_I", "shift"): r'U"\x06" SINHALA_0DC2',
            ("KC_O", "shift"): r'U"\b\b\b" SINHALA_0DB0',
            ("KC_A", "shift"): r'U"\b\b\b" SINH_DC_0DDF',
            ("KC_F", "shift"): r'U"\x06\x06\x06\x06" SINHALA_0DC6',
            ("KC_X", "shift"): r'U"\x06" SINH_DC_0D83',
        },
        "offsets": {("letter", "shift", "H"): 33, ("letter", "altgr", "H"): 57,
                    ("letter", "altgr", "V"): 18, ("num", "altgr", "H"): 60,
                    ("num", "altgr", "V"): 16, ("sym", "shift", "H"): 22,
                    ("sym", "altgr", "H"): 55, ("sym", "altgr", "V"): 16},
        "altgrhalf": {"sym": 1},
    },
}


ORDER = list(NEW_SCRIPTS)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    cols = {n: ind.column(n) for n in ORDER if n != "si-LK"}
    for lang, keys in ASCII.items():
        for kc, slots in keys.items():
            for slot, ch in slots.items():
                cols[lang][t1.ROW[kc]][slot] = t1.make_cell(ch, False)
    cols["si-LK"] = si_column()
    t2.TUNED.update(TUNED)
    cols = {n: t2.tuned(n, c) for n, c in cols.items()}
    spec = {n: {str(r): v for r, v in cols[n].items()} for n in ORDER}
    linux = si_linux(cols["si-LK"])
    with open("/tmp/tier3a_si_linux.yaml", "w") as f:
        for kc, q in linux.items():
            cells = ", ".join(f"{k}: {json.dumps(v, ensure_ascii=False)}"
                              for k, v in q.items())
            f.write(f"    {kc}: {{{cells}}}\n")
    print(f"si-LK Linux: {len(linux)} keys differ from Windows")
    named = ind.NEW_NAMED + t1.NEW_NAMED
    json.dump(spec, open("/tmp/tier3a_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(named, open("/tmp/tier3a_named.json", "w"), indent=1)
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(named)} new named glyphs")
