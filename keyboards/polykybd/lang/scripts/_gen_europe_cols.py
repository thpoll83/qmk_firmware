#!/usr/bin/env python3
"""Generate key_lut columns + named-glyph additions for the 2026-12 European batch:
17 regional and minority languages (language set 3).

Own key mapping, from the Linux (xkb) layout the language has:
  cg-ME  Montenegrin      me(basic):        hr-HR + AltGr ś ź
  oc-FR  Occitan          fr(oci):          French AZERTY + AltGr vowels
  ds-DE  Lower Sorbian    de(dsb_qwertz):   German QWERTZ + AltGr ě ŕ ź ó ś š ć č ń ž
  cb-PL  Kashubian        pl(csb):          QWERTY + AltGr ą é ë ù ò ó ô ã ł ż ń
  sz-PL  Silesian         pl(szl):          QWERTY + AltGr ŏ ã ō ô õ ś ż ź ć ń
  at-ES  Asturian         es(ast):          es-ES + AltGr ḥ ḷ
  fu-IT  Friulian         it(fur):          it-IT + AltGr â ê î ô û
  sx-IT  Sicilian         it(scn):          it-IT + AltGr ə ê ë û î ô â š ḍ đ χ ç
  ct-UA  Crimean Tatar    ua(crh):          Turkish Q + x, ñ, AltGr í ĭ
  cv-RU  Chuvash          ru(cv):           ru-RU + AltGr ӳ ӗ ӑ ҫ
  os-RU  Ossetian         ru(os_winkeys):   ru-RU + э on `, ӕ on ', AltGr ё

No layout of their own, so the country's usual layout ("fold"):
  fy-NL <- nl-NL, co-FR <- br-FR (French AZERTY), sc-IT <- it-IT,
  wa-BE <- fr-BE, kw-GB <- en-GB, gv-IM <- en-GB

Windows has no layout with these letters on AltGr: its Sorbian layout types them
with dead keys, and the others have no Windows layout at all. Upper Sorbian (hsb)
has no layout of its own on any system; Lower Sorbian has the xkb one above.

The AltGr legends are the letters (and €) the variant types with AltGr. Symbols,
dead keys and modifier letters (ᵗ ᶜ ⁿ) get no legend, and a template legend on a
key the variant changes to one of those is removed.

Pseudo-codes (no ISO 639-1 code; appended to PRIVATE_LANGS in iso_lang_country.py):
  cg = Montenegrin ('cnr'), ds = Lower Sorbian ('dsb'), cb = Kashubian ('csb'),
  sz = Silesian ('szl'), at = Asturian ('ast'), fu = Friulian ('fur'),
  sx = Sicilian ('scn'), ct = Crimean Tatar ('crh').

Outputs: /tmp/europe_cols.json (for lut_edit.py add-layouts),
         /tmp/europe_named.json (for lut_edit.py add-glyphs)
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import unicodedata

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _gen_tier1_cols as t1  # noqa: E402  (sheet + helpers)
_name_for = t1.name_for
import _gen_tier2_cols as t2  # noqa: E402  (xkb keysym helpers; replaces t1.name_for)

t1.name_for = _name_for       # tier 1's names: CYRILLIC_xxxx for Cyrillic, else LATIN_xxxx
ROW = t1.ROW
t1.NEW_NAMED.clear()

XKB_DIR = "/usr/share/X11/xkb"


def compile_xkb(layout, variant):
    """Every key of an xkb layout with its includes resolved: xkb key -> 4 levels.
    A dead key reads "~name"."""
    src = ('xkb_keymap { xkb_keycodes { include "evdev+aliases(qwerty)" };'
           ' xkb_types { include "complete" }; xkb_compat { include "complete" };'
           f' xkb_symbols {{ include "pc+{layout}({variant})" }}; }};')
    with tempfile.TemporaryDirectory() as d:
        inp, out = os.path.join(d, "in.xkb"), os.path.join(d, "out.xkb")
        open(inp, "w").write(src)
        subprocess.run(["xkbcomp", "-w0", f"-I{XKB_DIR}", "-xkb", inp, out], check=True)
        text = open(out).read()
    keys = {}
    for k, body in re.findall(r"key <(\w+)>\s*\{(.*?)\};", text, re.S):
        m = re.search(r"symbols\[[Gg]roup1\]\s*=\s*\[([^\]]*)\]", body) or \
            re.search(r"\[([^\]]*)\]", body)
        if not m:
            continue
        syms = []
        for s in m.group(1).split(",")[:4]:
            s = s.strip()
            syms.append(None if s in ("NoSymbol", "VoidSymbol") else
                        "~" + s[5:] if s.startswith("dead_") else t2.keysym_char(s))
        keys[k] = tuple(syms + [None] * (4 - len(syms)))
    return keys


def explicit_xkb(layout, variant):
    """Only the keys the variant itself defines (not its includes)."""
    text = open(os.path.join(XKB_DIR, "symbols", layout), encoding="utf-8").read()
    m = re.search(r'xkb_symbols "%s"\s*\{(.*?)\n\};' % re.escape(variant), text, re.S)
    keys = {}
    for k, body in re.findall(r"key <(\w+)>\s*\{\s*\[([^\]]*)\]", m.group(1)):
        syms = [t2.keysym_char(x.strip()) for x in body.split(",")] + [None] * 4
        keys[k] = tuple(syms[:4])
    return keys


def legend(ch):
    """An AltGr legend worth drawing: a letter (not a modifier letter) or €."""
    if not ch or len(ch) != 1 or ch.startswith("~"):
        return False
    return unicodedata.category(ch) in ("Ll", "Lu", "Lo") or ch == "\u20ac"


def kcs(xkb_key):
    iso = t2.XKB_ISO.get(xkb_key, "B00" if xkb_key == "LSGT" else None)
    return t1.ISO.get(iso, [])


def apply_changes(template, changes, base=None):
    """template's column with the keys in `changes` (xkb key -> 4 levels) re-written.
    `base` (xkb key -> 4 levels) is the layout the template draws: a level the
    variant leaves as it is keeps the template's cell."""
    col = t1.clone(template)
    for k, (b, s, a, _s3) in changes.items():
        old_b, old_s, old_a, _ = (base or {}).get(k, (None,) * 4)
        for kc in kcs(k):
            r = ROW[kc]
            q = list(col.get(r) or [None] * 4)
            # A Base/Shift change is taken when a letter is involved (crh x and ñ,
            # os э and ӕ); a symbol swap such as oci's Shift+² = ³ is not.
            letters = [c for c in (b, s, old_b, old_s) if c and len(c) == 1 and c.isalpha()]
            if (b, s) != (old_b, old_s) and b and s and not b.startswith("~") and letters:
                nb, ns, nc, _ = t1.quad_for(b, s, None)
                q[0], q[1], q[2] = nb, ns, nc
            if a != old_a or base is None:
                q[3] = t1.make_cell(a, False) if legend(a) and a not in (b, s) else None
            col[r] = q
    return col


def with_settings(col, settings_from):
    """col with the settings rows (offsets) of another layout: en-US has no AltGr
    legends, so its offsets would draw them over the base letter."""
    col = {r: q for r, q in col.items() if r < 56}
    col.update(t1.raw_col(settings_from, 56, t1.LAST_ROW))
    return col


def diff(variant, base):
    return {k: v for k, v in variant.items() if base.get(k) != v}


def from_xkb(template, layout, variant, base_layout, base_variant):
    v, b = compile_xkb(layout, variant), compile_xkb(base_layout, base_variant)
    return apply_changes(template, diff(v, b), b)


SPEC = {
    # me(basic) is rs(latin) + ś ź; rs(latin) also swaps AltGr and Shift+AltGr on
    # four number keys against hr(basic), so only the two letters are taken.
    "cg-ME": apply_changes("hr-HR", explicit_xkb("me", "basic")),
    "oc-FR": from_xkb("br-FR", "fr", "oci", "fr", "basic"),
    "ds-DE": from_xkb("de-DE", "de", "dsb_qwertz", "de", "basic"),
    "cb-PL": with_settings(apply_changes("en-US", explicit_xkb("pl", "csb")), "pl-PL"),
    "sz-PL": with_settings(apply_changes("en-US", explicit_xkb("pl", "szl")), "pl-PL"),
    "at-ES": from_xkb("es-ES", "es", "ast", "es", "basic"),
    "fu-IT": from_xkb("it-IT", "it", "fur", "it", "basic"),
    "sx-IT": from_xkb("it-IT", "it", "scn", "it", "basic"),
    "ct-UA": from_xkb("tr-TR", "ua", "crh", "tr", "basic"),
    "cv-RU": from_xkb("ru-RU", "ru", "cv", "ru", "winkeys"),
    "os-RU": from_xkb("ru-RU", "ru", "os_winkeys", "ru", "winkeys"),
    "fy-NL": t1.clone("nl-NL"),
    "co-FR": t1.clone("br-FR"),
    "sc-IT": t1.clone("it-IT"),
    "wa-BE": t1.clone("fr-BE"),
    "kw-GB": t1.clone("en-GB"),
    "gv-IM": t1.clone("en-GB"),
}
ORDER = list(SPEC)

if __name__ == "__main__":
    taken = [n for n in ORDER if n in t1.LANGS]
    if taken:
        sys.exit(f"already in the sheet: {taken} (start from the committed lang/lut/)")
    spec_json = {n: {str(r): v for r, v in SPEC[n].items()} for n in ORDER}
    json.dump(spec_json, open("/tmp/europe_cols.json", "w"), indent=1,
              ensure_ascii=False)
    json.dump(t1.NEW_NAMED, open("/tmp/europe_named.json", "w"), indent=1)
    # A readable summary of what changed against each template.
    for n in ORDER:
        print(n, len(SPEC[n]))
