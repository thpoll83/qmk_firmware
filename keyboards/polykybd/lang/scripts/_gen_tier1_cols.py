#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for the 2026-12 "tier 1" batch:
17 Latin and Cyrillic locales that need no new font.

  sq-AL br-FR ro-MD nb-NO                 (Europe)
  tk-TM tt-RU ba-RU ku-TR                 (Turkic / Russian Federation / Kurmanji)
  ha-NG ig-NG zu-ZA xh-ZA so-SO wo-SN rw-RW  (Africa)
  jv-ID su-ID                             (Indonesia)

Source of each column:
  * CLDR Windows layout (lang/layouts/<lang>-windows.xml, fetched by
    scripts/dl-layouts.sh) where Windows ships one: sq tk tt ba ha ig wo.
    Windows is used, not xkb, because for Hausa and Igbo the two differ: Windows
    keeps the US letters and puts the extra letters on AltGr, xkb ng(hausa) and
    ng(igbo) replace base letters. The firmware has one legend set, and most
    users of these layouts are on Windows. For sq tk tt the two agree. ba differs
    only in the AltGr digits xkb adds, which are kept as AltGr hints (Windows
    has no digits on that layout at all, so the hint does no harm there).
  * xkb tr(ku) for Kurmanji: Windows has no Kurmanji layout.
  * clones (same OS layout as an existing column):
      ro-MD <- ro-RO   (xkb md includes ro; Windows uses Romanian Standard)
      nb-NO <- nn-NO   (one Norwegian layout for both written forms)
      br-FR <- fr-FR   (Breton is typed on French AZERTY)
  * folds (plain US QWERTY): zu-ZA xh-ZA so-SO rw-RW <- sw-KE,
      jv-ID su-ID <- id-ID.

A CLDR column is written as a DIFF against a template column: a key whose
base/Shift/AltGr text equals the template's keeps the template's cell (and with it
any \\f nudge the template was tuned with). Settings rows (56-70) always come from
the template.

All codes are ISO 639-1 / 3166-1, so the frozen iso_lang_country.py table does not
change.

Outputs: /tmp/tier1_cols.json (for lut_edit.py add-layouts),
         /tmp/tier1_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import re
import sys
import unicodedata
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import lang_table  # lang/lut/*.yaml, read like the old lang_lut.xlsx  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
LANG_DIR = os.path.dirname(HERE)
NAMED_H = os.path.join(LANG_DIR, "named_glyphs.h")
LAYOUTS = os.path.join(LANG_DIR, "layouts")

S = lambda v: ["str", v]
N = lambda v: ["num", v]

ROW = {}
for i, c in enumerate("ABCDEFGHIJKLMNOPQRSTUVWXYZ"):
    ROW["KC_" + c] = 2 + i
for i in range(1, 10):
    ROW[f"KC_{i}"] = 27 + i
ROW["KC_0"] = 37
ROW.update({"KC_MINUS": 43, "KC_EQUAL": 44, "KC_LBRC": 45, "KC_RBRC": 46,
            "KC_BACKSLASH": 47, "KC_NONUS_HASH": 48, "KC_SEMICOLON": 49,
            "KC_QUOTE": 50, "KC_GRAVE": 51, "KC_COMMA": 52, "KC_DOT": 53,
            "KC_SLASH": 54, "KC_NONUS_BACKSLASH": 55})
LAST_ROW = 70            # {sym.heldvoffset}; rows 56-70 are the settings

# CLDR ISO key positions -> key_lut rows. Windows reports the key left of Enter
# (scancode 0x2B) as C12; it is KC_BACKSLASH on ANSI and KC_NONUS_HASH on ISO.
ISO = {"E00": ["KC_GRAVE"], "E11": ["KC_MINUS"], "E12": ["KC_EQUAL"],
       "D11": ["KC_LBRC"], "D12": ["KC_RBRC"], "D13": ["KC_BACKSLASH"],
       "C10": ["KC_SEMICOLON"], "C11": ["KC_QUOTE"],
       "C12": ["KC_BACKSLASH", "KC_NONUS_HASH"],
       "B00": ["KC_NONUS_BACKSLASH"], "B08": ["KC_COMMA"], "B09": ["KC_DOT"],
       "B10": ["KC_SLASH"]}
for i, k in enumerate("1234567890"):
    ISO[f"E{i + 1:02d}"] = [f"KC_{k}"]
for i, k in enumerate("QWERTYUIOP"):
    ISO[f"D{i + 1:02d}"] = [f"KC_{k}"]
for i, k in enumerate("ASDFGHJKL"):
    ISO[f"C{i + 1:02d}"] = [f"KC_{k}"]
for i, k in enumerate("ZXCVBNM"):
    ISO[f"B{i + 1:02d}"] = [f"KC_{k}"]

# ASCII characters that need a named glyph to be a valid cell (or that the
# existing columns always write by name).
ASCII_NAME = {'"': "QUOTE", "\\": "BACKSLASH", "`": "GRAVE_ACCENT",
              ",": "COMMA", "=": "EQUALS"}


# ── named glyphs ─────────────────────────────────────────────────────────────
def c_unescape(body):
    out, i = [], 0
    while i < len(body):
        ch = body[i]
        if ch != "\\":
            out.append(ch); i += 1; continue
        nx = body[i + 1]
        if nx == "x":
            m = re.match(r"[0-9A-Fa-f]+", body[i + 2:])
            out.append(chr(int(m.group(0), 16))); i += 2 + len(m.group(0))
        else:
            out.append({"f": "\f", "b": "\b", "n": "\n", "t": "\t", "\\": "\\",
                        '"': '"'}.get(nx, nx)); i += 2
    return "".join(out)


NAMED = {}                                    # name -> text
for line in open(NAMED_H, encoding="utf-8"):
    m = re.match(r'#define\s+(\w+)\s+U"((?:[^"\\]|\\.)*)"\s*$', line)
    if m:
        NAMED[m.group(1)] = c_unescape(m.group(2))
BY_CP = {}                                    # first name defined for a char
for name, txt in NAMED.items():
    if len(txt) == 1:
        BY_CP.setdefault(ord(txt), name)

NEW_NAMED = []                                # [[name, hex], ...]


def name_for(ch):
    cp = ord(ch)
    if cp in BY_CP:
        return BY_CP[cp]
    script = ("CYRILLIC" if 0x400 <= cp <= 0x52F else
              "PUNCT" if 0x2000 <= cp <= 0x206F else "LATIN")
    name = f"{script}_{cp:04X}"
    BY_CP[cp] = name
    NAMED[name] = ch
    NEW_NAMED.append([name, f"{cp:X}"])
    return name


# ── cells ────────────────────────────────────────────────────────────────────
VISIBLE = lambda s: "".join(c for c in s if ord(c) >= 0x20)


def cell_text(cell):
    """The text a key_lut cell draws, without the \\f-style nudges."""
    if cell is None:
        return None
    kind, v = cell
    if kind == "num":
        return str(v)
    parts = re.findall(r'[uU]"((?:[^"\\]|\\.)*)"|(\S+)', v)
    if len(parts) == 1 and parts[0][1] and parts[0][1] not in NAMED:
        return v                              # a literal like "!" or "Esc"
    out = []
    for q, tok in parts:
        out.append(c_unescape(q) if q or not tok else NAMED.get(tok, tok))
    return VISIBLE("".join(out))


def make_cell(ch, base_slot):
    if ch is None:
        return None
    if base_slot and ch.isdigit():
        # cog's make_key treats a numeric 0 as empty (NULL): write zero by name.
        return S("ZERO") if ch == "0" else N(int(ch))
    if ch in ASCII_NAME:
        return S(ASCII_NAME[ch])
    if ord(ch) < 0x80:
        return S(ch)
    return S(name_for(ch))


_NO_CAPS = object()


def quad_for(b, s, a, c=_NO_CAPS):
    """[VAR_SMALL, VAR_SHIFT, VAR_CAPS, VAR_ALTGR] for one key's characters.

    `c` is what the layout types with Caps Lock on, when the source says so.
    translate_keycode() shows an empty VAR_CAPS as the Shift legend (and
    Caps+Shift as the base); a filled VAR_CAPS is shown as it is (and
    Caps+Shift as the Shift legend)."""
    if a in ("", None) or a in (b, s):
        a = None
    if c is _NO_CAPS:
        caps = None if (b and b.isalpha()) else make_cell(b, True)
    elif c in ("", None) or (c == s and c != b):
        caps = None
    else:
        caps = make_cell(c, True)
    return [make_cell(b, True), make_cell(s, False), caps, make_cell(a, False)]


# ── sheet ────────────────────────────────────────────────────────────────────
wb = lang_table.load_workbook()
sh = wb["key_lut"]
_rows = list(sh.iter_rows(min_row=1, max_row=LAST_ROW, values_only=True))
LANGS = {}
for c, v in enumerate(_rows[0]):
    if v and c >= 1 and (c - 1) % 4 == 0:
        LANGS[v] = c


def raw_col(lang, first=2, last=LAST_ROW):
    c = LANGS[lang]
    out = {}
    for r in range(first, last + 1):
        quad = []
        for v in _rows[r - 1][c:c + 4]:
            if v is None:
                quad.append(None)
            elif isinstance(v, (int, float)) and not isinstance(v, bool):
                quad.append(N(int(v)))
            else:
                quad.append(S(str(v)))
        if any(x is not None for x in quad):
            out[r] = quad
    return out


EN_US = raw_col("en-US")


def effective(col, r):
    """The row the firmware draws: a NULL base falls back to en-US entirely."""
    q = col.get(r)
    if q is None or q[0] is None:
        return EN_US.get(r, [None] * 4)
    return q


def load_cldr(lang):
    root = ET.parse(os.path.join(LAYOUTS, f"{lang}-windows.xml")).getroot()
    maps = {}
    for km in root.iter("keyMap"):
        mods = km.get("modifiers") or "base"
        maps[mods] = {e.get("iso"): re.sub(
            r"\\u\{([0-9A-Fa-f]+)\}", lambda m: chr(int(m.group(1), 16)),
            e.get("to")) for e in km.iter("map")}
    shift = maps["shift"]
    caps = maps.get("caps", {})
    altgr = next(v for k, v in maps.items()
                 if k.startswith("altR") and "shift" not in k)
    keys = {}
    for iso, b in maps["base"].items():
        if iso not in ISO:
            continue
        a = altgr.get(iso)
        if a and (len(a) != 1 or unicodedata.category(a).startswith("M")):
            a = None                          # combining sequences: not drawable
        for kc in ISO[iso]:
            keys[kc] = (b, shift.get(iso), a, caps.get(iso, b))
    return keys


def diff_column(keys_from, settings_from, chars):
    """keys_from's keys, re-written where `chars` (kc -> (b, s, a[, caps]))
    differ."""
    tmpl = raw_col(keys_from, 2, 55) if keys_from else {}
    out = dict(tmpl)
    for kc, chs in chars.items():
        r = ROW[kc]
        old = effective(tmpl, r)
        new = quad_for(*chs)
        if [cell_text(x) for x in new] == [cell_text(x) for x in old]:
            continue
        # keep the template's cell (and its nudges) wherever the text matches
        out[r] = [o if cell_text(o) == cell_text(n) else n
                  for o, n in zip(old, new)]
    out.update(raw_col(settings_from, 56, LAST_ROW))
    return out


def clone(src):
    return raw_col(src)


# xkb tr(ku): Kurmanji on the Turkish Q layout (base, Shift, AltGr).
KU_TR = {"KC_I": ("i", "I", "\u0131"),            # i I, AltGr ı
         "KC_LBRC": ("x", "X", "\u011f"),         # x X, AltGr ğ
         "KC_RBRC": ("\u00fb", "\u00db", "~"),    # û Û
         "KC_QUOTE": ("\u00ee", "\u00ce", "'"),   # î Î
         "KC_COMMA": ("\u00ea", "\u00ca", "\u00f6")}  # ê Ê, AltGr ö

# Bashkir digits: AltGr on the number row in xkb ru(bak) (Windows has none).
BA_DIGITS = {f"KC_{d}": d for d in "1234567890"}


def bashkir():
    keys = load_cldr("ba")
    for kc, d in BA_DIGITS.items():
        b, s, a, c = keys[kc]
        keys[kc] = (b, s, a or d, c)          # keep Windows' AltGr+8 = ₽
    return keys


def clone_fixed(src, fixes):
    """A clone of `src` with some rows replaced: kc -> (b, s, altgr[, caps]).

    The fixes correct legends the source column has wrong against the CLDR
    Windows layout. Only the new column is changed here; the source column is
    an existing language and is left as it is."""
    col = clone(src)
    for kc, chs in fixes.items():
        col[ROW[kc]] = chs if isinstance(chs, list) else quad_for(*chs)
    return col


# ro-RO writes s and t with a cedilla, and its VAR_CAPS holds letters (ă in
# lowercase), so Caps Lock shows the wrong case. Windows Romanian (Standard)
# and xkb ro use the comma-below letters ș ț.
RO_COMMA_BELOW = {"LATIN_015F": "\u0219", "LATIN_015E": "\u0218",
                  "LATIN_0163": "\u021b", "LATIN_0162": "\u021a"}


def ro_md():
    col = clone("ro-RO")
    for kc in ("KC_LBRC", "KC_RBRC", "KC_BACKSLASH", "KC_SEMICOLON", "KC_QUOTE"):
        q = list(col[ROW[kc]])
        q = [S(name_for(RO_COMMA_BELOW[x[1]])) if x and x[1] in RO_COMMA_BELOW
             else x for x in q]
        q[2] = None                           # letters: Caps inverts Shift
        col[ROW[kc]] = q
    return col


def br_fr():
    """fr-FR shows Ù (U_WITH_GRAVE) on the base of the ù key."""
    col = clone("fr-FR")
    q = list(col[ROW["KC_QUOTE"]])
    q[0] = S('U"\\f" U_WITH_GRAVE_SMALL')
    col[ROW["KC_QUOTE"]] = q
    return col


# nn-NO has the base and Shift letters of O-slash and AE swapped, the C12
# legends on B00, and lowercase å in VAR_CAPS.
NB_NO_FIXES = {
    "KC_LBRC": ("\u00e5", "\u00c5", None, None),
    "KC_SEMICOLON": ("\u00f8", "\u00d8", None, None),
    "KC_QUOTE": ("\u00e6", "\u00c6", None, None),
    "KC_NONUS_BACKSLASH": ("<", ">", None),
    "KC_NONUS_HASH": ("'", "*", None),
}


SPEC = {
    "sq-AL": diff_column("de-DE", "de-DE", load_cldr("sq")),
    "br-FR": br_fr(),
    "ro-MD": ro_md(),
    "nb-NO": clone_fixed("nn-NO", NB_NO_FIXES),
    "tk-TM": diff_column(None, "yo-NG", load_cldr("tk")),
    "tt-RU": diff_column("ru-RU", "ru-RU", load_cldr("tt")),
    "ba-RU": diff_column("ru-RU", "ru-RU", bashkir()),
    "ku-TR": diff_column("tr-TR", "tr-TR", KU_TR),
    "ha-NG": diff_column(None, "yo-NG", load_cldr("ha")),
    "ig-NG": diff_column(None, "yo-NG", load_cldr("ig")),
    "zu-ZA": clone("sw-KE"),
    "xh-ZA": clone("sw-KE"),
    "so-SO": clone("sw-KE"),
    "wo-SN": diff_column("fr-FR", "fr-FR", load_cldr("wo")),
    "rw-RW": clone("sw-KE"),
    "jv-ID": clone("id-ID"),
    "su-ID": clone("id-ID"),
}
ORDER = list(SPEC)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    spec_json = {n: {str(r): v for r, v in SPEC[n].items()} for n in ORDER}
    json.dump(spec_json, open("/tmp/tier1_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(NEW_NAMED, open("/tmp/tier1_named.json", "w"), indent=1)
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(NEW_NAMED)} new named glyphs:",
          " ".join(f"{n}={chr(int(h, 16))}" for n, h in NEW_NAMED))
