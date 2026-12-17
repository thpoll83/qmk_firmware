#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for gu-IN (Gujarati) and
pa-IN (Punjabi, Gurmukhi script), both on the InScript layout.

Source of each column, the same method as bn-IN, te-IN and ta-IN:
  * hi-IN's key cells with every Devanagari codepoint moved into the target
    block (Gujarati +0x180, Gurmukhi +0x100). InScript puts the same letter on
    the same key in every Indic script.
  * A codepoint that is unassigned in the target block is dropped (the cell
    becomes empty). For a base cell this means the key shows en-US.
  * The danda U+0964/U+0965 is shared by all Indic scripts and is not moved.
  * hi-IN's AltGr nukta hints (U+093C on H I K P X LBRC) are dropped: neither
    the Windows Gujarati nor the Windows Punjabi layout has them.
  * Per-language overrides from the CLDR Windows layout
    (lang/layouts/{gu,pa}-windows.xml) where it puts a different single letter
    on a key. Gujarati needs none. Punjabi has tippi, addak, iri/ura and two
    nukta letters on AltGr.
  * Settings rows 56-70 come from bn-IN (the Indic clone settings, with
    letter.altgrhalf = 1).

Combining marks are drawn on a dotted circle from the _GujaratiMatra_ and
_GurmukhiMatra_ fonts at PUA 0xE1C0 and 0xE1E0, addressed by the GUJR_DC_* and
GURU_DC_* named glyphs. The PUA value is the mark's index in the font's
`sequence` in fonts.yaml, so MATRA below must keep that order.

Outputs: /tmp/indic_cols.json (for lut_edit.py add-layouts),
         /tmp/indic_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import re
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1                      # noqa: E402  (sheet + helpers)

S = t1.S

# lang -> (letter prefix, mark prefix, block offset from Devanagari, PUA base,
#          marks in fonts.yaml sequence order)
SCRIPTS = {
    "gu-IN": ("GUJARATI", "GUJR_DC", 0x180, 0xE1C0,
              [0xA81, 0xA82, 0xA83, 0xABC, 0xABE, 0xABF, 0xAC0, 0xAC1, 0xAC2,
               0xAC3, 0xAC4, 0xAC5, 0xAC7, 0xAC8, 0xAC9, 0xACB, 0xACC, 0xACD,
               0xAE2, 0xAE3]),
    "pa-IN": ("GURMUKHI", "GURU_DC", 0x100, 0xE1E0,
              [0xA01, 0xA02, 0xA03, 0xA3C, 0xA3E, 0xA3F, 0xA40, 0xA41, 0xA42,
               0xA47, 0xA48, 0xA4B, 0xA4C, 0xA4D, 0xA51, 0xA70, 0xA71, 0xA75]),
}

# CLDR Windows Punjabi keys that differ from the moved hi-IN cell:
# kc -> {slot: codepoint or None}; slots 0 base, 1 Shift, 3 AltGr.
OVERRIDES = {
    "gu-IN": {},
    "pa-IN": {
        "KC_X": {0: 0xA70, 1: 0xA02},       # tippi, bindi (B02)
        "KC_B": {1: 0xA72, 3: 0xA73},       # iri, ura (B05)
        "KC_J": {1: 0xA5C},                 # rra (C07)
        "KC_4": {1: 0xA71},                 # addak (E04)
        "KC_H": {3: 0xA5E},                 # fa (C06)
        "KC_K": {3: 0xA59},                 # khha (C08)
    },
}

NEW_NAMED = []


def is_mark(cp):
    return unicodedata.category(chr(cp)).startswith("M")


def assigned(cp):
    return unicodedata.category(chr(cp)) != "Cn"


def glyph_name(lang, cp):
    letter, mark, _, pua, marks = SCRIPTS[lang]
    if cp in (0x964, 0x965):
        return f"DEVANAGARI_{cp:04X}"
    if is_mark(cp):
        if cp not in marks:
            sys.exit(f"{lang}: mark U+{cp:04X} has no {mark} glyph in fonts.yaml")
        name, value = f"{mark}_{cp:04X}", pua + marks.index(cp)
    else:
        name, value = f"{letter}_{cp:04X}", cp
    if name not in t1.NAMED:
        t1.NAMED[name] = chr(value)
        NEW_NAMED.append([name, f"{value:X}"])
    return name


def move(lang, cell):
    """hi-IN cell -> target-script cell, or None when unassigned there."""
    if cell is None or cell[0] == "num":
        return cell
    tok = cell[1]
    m = re.fullmatch(r"(DEVANAGARI|DEVA_DC)_(09[0-9A-F]{2})", tok)
    if not m:
        return cell                           # ASCII literal or shared name
    cp = int(m.group(2), 16)
    if m.group(1) == "DEVANAGARI" and cp in (0x964, 0x965):
        return cell
    cp += SCRIPTS[lang][2]
    if not assigned(cp):
        return None
    return S(glyph_name(lang, cp))


def column(lang):
    hi = t1.raw_col("hi-IN", 2, 55)
    out = {}
    for r, quad in hi.items():
        b, s, _caps, _a = quad
        out[r] = [move(lang, b), move(lang, s), None, None]
    for kc, slots in OVERRIDES[lang].items():
        r = t1.ROW[kc]
        q = out.setdefault(r, [None] * 4)
        for slot, cp in slots.items():
            q[slot] = None if cp is None else S(glyph_name(lang, cp))
    for r, q in list(out.items()):
        q[2] = q[0]                           # Caps shows the base, as in hi-IN
        if q[3] is not None and t1.cell_text(q[3]) in (t1.cell_text(q[0]),
                                                       t1.cell_text(q[1])):
            q[3] = None
        if not any(q):
            del out[r]
        elif q[0] is None:
            sys.exit(f"{lang} row {r}: Shift/AltGr cell with an empty base "
                     "(the key would show en-US)")
    out.update(t1.raw_col("bn-IN", 56, t1.LAST_ROW))
    return out


ORDER = list(SCRIPTS)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    spec = {n: {str(r): v for r, v in column(n).items()} for n in ORDER}
    json.dump(spec, open("/tmp/indic_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(NEW_NAMED, open("/tmp/indic_named.json", "w"), indent=1)
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(NEW_NAMED)} new named glyphs")
