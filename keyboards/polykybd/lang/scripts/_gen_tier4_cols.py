#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for the 2026-12 "tier 4" batch:
20 African and Pacific locales.

Own key mapping (7):
  ak-GH  Akan / Twi        xkb gh(akan): US + ɛ on Q, ɔ on X
  ee-GH  Ewe               xkb gh(ewe):  US + ɛ ɔ ʋ ɖ ƒ ŋ, AltGr ɣ
  ff-GH  Fula (Ghana)      xkb gh(fula): US + ƴ ǧ ɗ ı ǝ ɲ ñ ç ş ü
  ki-KE  Kikuyu            xkb ke(kik):  US + ĩ on Q, ũ on X
  tn-BW  Tswana            CLDR Windows "Setswana" (US + AltGr accents)
  bm-ML  Bambara           xkb ml(basic): French AZERTY + AltGr ɛ ɔ ŋ ɲ š ž
  kb-DZ  Kabyle            xkb dz(la): French AZERTY + AltGr ẓ ṛ ṭ ɛ ṣ ḍ ǧ ḥ č ɣ

No OS layout of their own, so the country's usual layout ("fold"):
  om-ET ny-MW sn-ZW rn-BI st-LS lg-UG mh-MH   <- sw-KE (plain US)
  mg-MG ln-CD                                 <- br-FR (French AZERTY)
  tp-PG <- en-PG, bi-VU <- en-VU, ch-GU <- en-GU
  rr-CK <- mi-NZ (AltGr macron vowels)

The xkb layouts are the source where Windows has none (Akan, Ewe, Fula, Kikuyu,
Kabyle) or where Windows has only another script (Bambara: Windows ships N'Ko).
Every xkb layout above is the Linux layout the host selects for the language.

Pseudo-codes (no ISO 639-1 code; appended to PRIVATE_LANGS in iso_lang_country.py):
  kb = Kabyle (ISO 639-2/3 'kab'), tp = Tok Pisin ('tpi'),
  rr = Cook Islands Māori / Rarotongan ('rar').

Outputs: /tmp/tier4_cols.json (for lut_edit.py add-layouts),
         /tmp/tier4_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1  # noqa: E402  (sheet + helpers)

ROW = t1.ROW

GH_BASIC = {"KC_4": ("4", "\u20b5", "$")}         # Shift+4 = ₵ (cedi), AltGr+4 = $


AK_GH = {"KC_Q": ("\u025b", "\u0190", "q"),       # ɛ Ɛ, AltGr q
         "KC_X": ("\u0254", "\u0186", "x")}       # ɔ Ɔ, AltGr x
AK_GH.update(GH_BASIC)

EE_GH = {"KC_Q": ("\u025b", "\u0190", "q"),       # ɛ Ɛ
         "KC_LBRC": ("\u0254", "\u0186", "{"),    # ɔ Ɔ, AltGr {
         "KC_RBRC": ("\u028b", "\u01b2", "}"),    # ʋ Ʋ, AltGr }
         "KC_BACKSLASH": ("\u0256", "\u0189", "\\"),  # ɖ Ɖ
         "KC_NONUS_HASH": ("\u0256", "\u0189", "\\"),
         "KC_G": ("g", "G", "\u0263"),            # AltGr ɣ
         "KC_J": ("\u0192", "\u0191", "j"),       # ƒ Ƒ
         "KC_C": ("\u014b", "\u014a", "c")}       # ŋ Ŋ
EE_GH.update(GH_BASIC)

FF_GH = {"KC_W": ("\u00fc", "\u00dc", "w"),       # ü Ü
         "KC_E": ("e", "E", "\u20ac"),            # AltGr €
         "KC_LBRC": ("\u01b4", "\u01b3", "["),    # ƴ Ƴ
         "KC_RBRC": ("\u01e7", "\u01e6", "]"),    # ǧ Ǧ
         "KC_D": ("\u0257", "\u018a", "d"),       # ɗ Ɗ
         "KC_SEMICOLON": ("\u0131", "\u0130", ";"),  # ı İ
         "KC_QUOTE": ("\u01dd", "\u018e", "'"),   # ǝ Ǝ
         "KC_Z": ("\u0272", "\u019d", "z"),       # ɲ Ɲ
         "KC_M": ("\u00f1", "\u00d1", "m"),       # ñ Ñ
         "KC_DOT": ("\u00e7", "\u00c7", "."),     # ç Ç
         "KC_SLASH": ("\u015f", "\u015e", "/")}   # ş Ş
FF_GH.update(GH_BASIC)

KI_KE = {"KC_6": ("6", "^", "\u00ac"),            # AltGr ¬
         "KC_Q": ("\u0129", "\u0128", "q"),       # ĩ Ĩ
         "KC_E": ("e", "E", "\u20ac"),            # AltGr €
         "KC_J": ("j", "J", "x"),                 # AltGr x (X moved to ũ)
         "KC_X": ("\u0169", "\u0168", None)}      # ũ Ũ

# AltGr letters on French AZERTY, by physical key (xkb key name -> KC_ row).
BM_ML = {"KC_W": "\u017e",        # AD02 (z on AZERTY): ž
         "KC_E": "\u025b",        # ɛ (replaces €)
         "KC_S": "\u0161",        # š
         "KC_G": "\u0254",        # ɔ
         "KC_SEMICOLON": "\u014b",  # AC10 (m on AZERTY): ŋ
         "KC_V": "\u201c",        # “
         "KC_B": "\u201d",        # ”
         "KC_N": "\u0272"}        # ɲ

KB_DZ = {"KC_W": "\u1e93",        # AD02 (z on AZERTY): ẓ
         "KC_R": "\u1e5b",        # ṛ
         "KC_T": "\u1e6d",        # ṭ
         "KC_O": "\u025b",        # ɛ
         "KC_S": "\u1e63",        # ṣ
         "KC_D": "\u1e0d",        # ḍ
         "KC_G": "\u01e7",        # ǧ
         "KC_H": "\u1e25",        # ḥ
         "KC_C": "\u010d",        # č
         "KC_V": "\u0263"}        # ɣ


def azerty_altgr(altgr):
    """br-FR (French AZERTY with the ù fix) with these AltGr legends set."""
    col = t1.clone("br-FR")
    for kc, ch in altgr.items():
        r = ROW[kc]
        q = list(t1.effective(col, r))
        q[3] = t1.make_cell(ch, False)
        col[r] = q
    return col


SPEC = {
    "ak-GH": t1.diff_column(None, "yo-NG", AK_GH),
    "ee-GH": t1.diff_column(None, "yo-NG", EE_GH),
    "ff-GH": t1.diff_column(None, "yo-NG", FF_GH),
    "ki-KE": t1.diff_column(None, "yo-NG", KI_KE),
    "tn-BW": t1.diff_column(None, "yo-NG", t1.load_cldr("tn")),
    "bm-ML": azerty_altgr(BM_ML),
    "kb-DZ": azerty_altgr(KB_DZ),
    "om-ET": t1.clone("sw-KE"),
    "mg-MG": t1.clone("br-FR"),
    "ny-MW": t1.clone("sw-KE"),
    "sn-ZW": t1.clone("sw-KE"),
    "rn-BI": t1.clone("sw-KE"),
    "st-LS": t1.clone("sw-KE"),
    "lg-UG": t1.clone("sw-KE"),
    "ln-CD": t1.clone("br-FR"),
    "tp-PG": t1.clone("en-PG"),
    "bi-VU": t1.clone("en-VU"),
    "ch-GU": t1.clone("en-GU"),
    "mh-MH": t1.clone("sw-KE"),
    "rr-CK": t1.clone("mi-NZ"),
}
ORDER = list(SPEC)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    spec_json = {n: {str(r): v for r, v in SPEC[n].items()} for n in ORDER}
    json.dump(spec_json, open("/tmp/tier4_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(t1.NEW_NAMED, open("/tmp/tier4_named.json", "w"), indent=1)
    print("order:", ",".join(ORDER))
    print(f"{len(ORDER)} languages, {len(t1.NEW_NAMED)} new named glyphs:",
          " ".join(f"{n}={chr(int(h, 16))}" for n, h in t1.NEW_NAMED))
