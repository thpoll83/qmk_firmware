#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for the 2026-12 "tier 2" batch:
7 locales whose script already has a font in the firmware.

  as-IN            Assamese, Bengali script
  ti-ER ti-ET      Tigrinya, Ethiopic script
  sd-PK ug-CN ks-IN  Sindhi, Uyghur, Kashmiri, Arabic script
  yi-IL            Yiddish, Hebrew script

Source of each column:
  * as-IN: a clone of bn-IN with the keys where CLDR Windows "Assamese - INSCRIPT"
    differs from CLDR Windows "Bengali - INSCRIPT": B types ৱ and J types ৰ.
    The number-row Shift conjuncts are not shown on bn-IN either.
  * ti-ER, ti-ET: clones of am-ET. xkb et(basic/olpc) and the Windows Ethiopic
    input are one keyboard for Amharic and Tigrinya.
  * sd-PK: xkb pk(snd). Windows ships no Sindhi layout in CLDR release-42.
  * ug-CN: CLDR Windows Uyghur (lang/layouts/ug-windows.xml).
  * ks-IN: a clone of ur-PK. No xkb or Windows layout puts the Kashmiri letters
    (ٲ ٳ ۄ ێ ؠ) on a key, so a legend for them would show a letter the OS
    does not type.
  * yi-IL: a clone of he-IL. Windows Hebrew has ײ on AltGr+H, which he-IL already
    shows. xkb il adds װ on AltGr+Y and ױ on AltGr+G: lang/os_legends.yaml has
    those as Linux rows.

Arabic, Bengali, Ethiopic and Hebrew have no letter case, so a letter key's
VAR_CAPS repeats its base (Caps Lock does not change what the key types).

All codes are ISO 639-1 / 3166-1, so the frozen iso_lang_country.py table does not
change.

Outputs: /tmp/tier2_cols.json (for lut_edit.py add-layouts),
         /tmp/tier2_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import re
import sys
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1  # noqa: E402  (helpers; its own SPEC is not used)

S, N, ROW, ISO = t1.S, t1.N, t1.ROW, t1.ISO
t1.NEW_NAMED.clear()

XKB = "/usr/share/X11/xkb/symbols"
KEYSYMDEF = "/usr/include/X11/keysymdef.h"

SCRIPT_PREFIX = ((0x0590, 0x05FF, "HEBREW"), (0x0600, 0x06FF, "ARABIC"),
                 (0x0980, 0x09FF, "BENGALI"), (0x1200, 0x139F, "ETHIOPIC"),
                 (0x2000, 0x206F, "PUNCT"))


def name_for(ch):
    cp = ord(ch)
    if cp in t1.BY_CP:
        return t1.BY_CP[cp]
    script = next((p for lo, hi, p in SCRIPT_PREFIX if lo <= cp <= hi), "LATIN")
    name = f"{script}_{cp:04X}"
    t1.BY_CP[cp] = name
    t1.NAMED[name] = ch
    t1.NEW_NAMED.append([name, f"{cp:X}"])
    return name


t1.name_for = name_for          # make_cell() looks the name up through the module

# Arabic marks drawn above the letter get the same "\v" nudge ar-SA uses.
ABOVE_MARKS = {0x064B, 0x064C, 0x064E, 0x064F, 0x0651, 0x0652, 0x0670, 0x0656,
               0x0657, 0x0610, 0x0611, 0x0612, 0x0613}


def cell(ch, base_slot):
    if ch is None:
        return None
    c = t1.make_cell(ch, base_slot)
    if len(ch) == 1 and ord(ch) in ABOVE_MARKS and c and c[0] == "str":
        return S('U"\\v" ' + c[1])
    return c


def drawable(ch):
    """A legend the keycap can draw: one character, not a zero-width or
    presentation-form ligature."""
    if not ch or len(ch) != 1:
        return False
    cp = ord(ch)
    if 0xFB50 <= cp <= 0xFDFF or unicodedata.category(ch) in ("Cf", "Zs", "Cc"):
        return False
    return True


def uncased_quad(b, s, a):
    """[VAR_SMALL, VAR_SHIFT, VAR_CAPS, VAR_ALTGR] for a script with no case:
    Caps Lock types the base, so VAR_CAPS repeats it."""
    s = s if drawable(s) and s != b else None
    a = a if drawable(a) and a not in (b, s) else None
    if a and unicodedata.category(a).startswith("M"):
        a = None                      # a lone mark on AltGr is not a typed letter
    return [cell(b, True), cell(s, False), cell(b, True), cell(a, False)]


# ── xkb ──────────────────────────────────────────────────────────────────────
def _keysyms():
    out = {}
    for line in open(KEYSYMDEF, encoding="utf-8", errors="replace"):
        m = re.match(r"#define XK_(\w+)\s+0x([0-9a-fA-F]+)\s*/\*\s*U\+([0-9A-Fa-f]+)", line)
        if m:
            out[m.group(1)] = chr(int(m.group(3), 16))
    return out


KEYSYM = _keysyms()
XKB_ISO = {"TLDE": "E00", "BKSL": "C12"}
for row, iso in (("AE", "E"), ("AD", "D"), ("AC", "C"), ("AB", "B")):
    for i in range(1, 13):
        XKB_ISO[f"{row}{i:02d}"] = f"{iso}{i:02d}"


def keysym_char(ks):
    if re.fullmatch(r"U[0-9A-Fa-f]{4,6}", ks):
        return chr(int(ks[1:], 16))
    if len(ks) == 1:
        return ks
    if ks.isdigit():
        return ks
    return KEYSYM.get(ks)


def load_xkb(file, variant):
    text = open(os.path.join(XKB, file), encoding="utf-8").read()
    m = re.search(r'xkb_symbols "%s"\s*\{(.*?)\n\};' % re.escape(variant), text, re.S)
    keys = {}
    for k, body in re.findall(r"key <(\w+)>\s*\{\s*\[([^\]]*)\]", m.group(1)):
        iso = XKB_ISO.get(k)
        if iso is None or iso not in ISO:
            continue
        syms = [keysym_char(x.strip()) for x in body.split(",")] + [None, None]
        for kc in ISO[iso]:
            keys[kc] = tuple(syms[:3])
    return keys


def uncased_column(chars, settings_from):
    col = {ROW[kc]: uncased_quad(*chs) for kc, chs in chars.items()}
    col.update(t1.raw_col(settings_from, 56, t1.LAST_ROW))
    return col


def cldr_uncased(lang):
    """(base, Shift, AltGr) per key from a CLDR Windows layout. The modifier
    names vary ("shift" or "shift+caps?"), and a layout may have no AltGr map."""
    import xml.etree.ElementTree as ET
    root = ET.parse(os.path.join(t1.LAYOUTS, f"{lang}-windows.xml")).getroot()
    maps = {}
    for km in root.iter("keyMap"):
        maps[km.get("modifiers") or "base"] = {e.get("iso"): re.sub(
            r"\\u\{([0-9A-Fa-f]+)\}", lambda m: chr(int(m.group(1), 16)),
            e.get("to")) for e in km.iter("map")}
    # A modifiers value lists alternatives separated by spaces
    # ("altR+caps? ctrl+alt+caps?"); a map matches when one alternative starts
    # with `pre` and has no ctrl (and, for AltGr, no shift).
    def pick(pre):
        for k, v in maps.items():
            for alt in k.split():
                parts = alt.split("+")
                if (parts[0] == pre and "ctrl" not in parts
                        and not (pre == "altR" and "shift" in parts)):
                    return v
        return {}
    shift, altgr = pick("shift"), pick("altR")
    # A two-letter output the keycap can draw as one presentation-form glyph.
    lig = {"\u0644\u0627": "\ufefb"}        # لا -> ARABIC_LAM_ALEF (Uyghur Shift+L)
    fix = lambda v: lig.get(v, v)
    keys = {}
    for iso, b in maps["base"].items():
        for kc in ISO.get(iso, []):
            keys[kc] = (fix(b), fix(shift.get(iso)), fix(altgr.get(iso)))
    return keys


# Positions set by the maintainer in the keycap tuner (PolyKybdHost/tools/
# gen_keycap_tuner.py, 2026-12-15). Cells: (key, variant) -> token. Offsets:
# (category, variant, axis) -> value, in the settings rows the tuner edits.
TUNED = {
    "sd-PK": {
        "cells": {
            ("KC_T", "base"): r'U"\f\f\f" ARABIC_TEH',
            ("KC_T", "shift"): r'U"\b\b\b" ARABIC_067D',
            ("KC_LBRC", "base"): r'U"\f\f\f\f" ARABIC_0687',
            ("KC_LBRC", "shift"): r'U"\f\f\f" ARABIC_0683',
            ("KC_RBRC", "base"): r'U"\f\f\f\f" ARABIC_TCHEH',
            ("KC_RBRC", "shift"): r'U"\f\f\f\f" ARABIC_0684',
            ("KC_QUOTE", "shift"): r'U"\x06\x06\x06\x06\x06" ARABIC_TATWEEL',
            ("KC_V", "base"): r'U"\f\f\f" ARABIC_0680',
        },
        "offsets": {
            ("letter", "small", "V"): 1, ("letter", "shift", "H"): 36,
            ("letter", "shift", "V"): 5, ("letter", "altgr", "H"): 63,
            ("num", "altgr", "H"): 60,
            ("sym", "shift", "H"): 33, ("sym", "altgr", "H"): 62,
        },
    },
    "ug-CN": {"offsets": {("num", "shift", "H"): 30, ("sym", "shift", "H"): 44}},
    "ks-IN": {"offsets": {("letter", "shift", "H"): 38}},
    "yi-IL": {"offsets": {("num", "altgr", "H"): 56, ("sym", "altgr", "H"): 58}},
}
VAR = {"base": 0, "small": 0, "shift": 1, "caps": 2, "altgr": 3}
SET_ROW = {("letter", "H"): 56, ("letter", "V"): 57, ("num", "H"): 58,
           ("num", "V"): 59, ("sym", "H"): 60, ("sym", "V"): 61}
HALF_ROW = {"letter": 62, "num": 63, "sym": 64}      # {<cat>.altgrhalf}, VAR_ALTGR


def tuned(lang, col):
    t = TUNED.get(lang, {})
    for (kc, var), tok in t.get("cells", {}).items():
        q = list(col.get(ROW[kc], [None] * 4))
        if var == "base" and q[2] == q[0]:
            q[2] = S(tok)            # uncased: Caps Lock draws the base letter too
        q[VAR[var]] = None if tok is None else S(tok)   # None: the tuner's drop
        col[ROW[kc]] = q
    for (cat, var, axis), v in t.get("offsets", {}).items():
        r = SET_ROW[(cat, axis)]
        q = list(col[r])
        q[VAR[var]] = N(v)
        col[r] = q
    for cat, v in t.get("altgrhalf", {}).items():   # the tuner's 0 clears the cell
        r = HALF_ROW[cat]
        q = list(col.get(r, [None] * 4))
        q[VAR["altgr"]] = N(v) if v else None
        col[r] = q
    return col


def sd_pk():
    return uncased_column(load_xkb("pk", "snd"), "ur-PK")


def as_in():
    col = t1.clone("bn-IN")
    col[ROW["KC_B"]] = uncased_quad("ৱ", None, None)      # ৱ (bn: ব)
    q = list(col[ROW["KC_J"]])                                 # ৰ (bn: র)
    q[0] = q[2] = S(name_for("ৰ"))
    col[ROW["KC_J"]] = q
    return col


SPEC = {
    "as-IN": as_in(),
    "ti-ER": t1.clone("am-ET"),
    "ti-ET": t1.clone("am-ET"),
    "sd-PK": sd_pk(),
    "ug-CN": uncased_column(cldr_uncased("ug"), "fa-IR"),
    "ks-IN": t1.clone("ur-PK"),
    "yi-IL": t1.clone("he-IL"),
}
SPEC = {lang: tuned(lang, col) for lang, col in SPEC.items()}
ORDER = list(SPEC)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    spec_json = {n: {str(r): v for r, v in SPEC[n].items()} for n in ORDER}
    json.dump(spec_json, open("/tmp/tier2_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(t1.NEW_NAMED, open("/tmp/tier2_named.json", "w"), indent=1)
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(t1.NEW_NAMED)} new named glyphs:",
          " ".join(f"{n}={chr(int(h, 16))}" for n, h in t1.NEW_NAMED))
