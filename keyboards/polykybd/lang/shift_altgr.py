"""The AltGr hint while Shift is held: what Shift+AltGr types on each key, per OS.

At rest a keycap's AltGr hint is the AltGr cell. While Shift is held the hint shows the
Shift+AltGr character instead, and no hint where Shift+AltGr types nothing. A key with a
character on Shift+AltGr only has no hint at rest and shows it with Shift, where
altgr_use.py says the layout shows such a character. cog writes the
table shift_altgr[] of lang_lut.c from entries(); translate_keycode_shift_altgr() reads it.

Nothing here is edited by hand. The characters come from the reference layouts of
os_layouts.yaml: os_typed.yaml for Windows and Linux, with the digits of altgr_digits.py,
and altgr_levels.yaml for macOS.

A key gets an entry only when its AltGr cell shows what AltGr types, or both characters
side by side. Every other hint stays as it is while Shift is held:

  - a named exception of legend_os_accept.yaml (the kana, the Latin letters of Cherokee)
    and a difference nobody decided yet: Shift does not change what the hint stands for;
  - a cell that already shows the Shift+AltGr character;
  - macOS keys that altgr_levels.yaml does not list: nobody knows what they type.

A character no font has gives no hint, like a key that types nothing.
"""
import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "scripts"), os.path.join(os.path.dirname(HERE), "dev", "tools")]
import check_glyph_coverage as cover  # noqa: E402
import check_legends_os as legends  # noqa: E402
from shift_preview import resolve_cell  # noqa: E402

SYSTEMS = ("windows", "linux", "macos")
# The ops of a cell that choose its size or its anchor. The Shift character takes them over
# from the AltGr cell; the nudges of that cell belong to its own glyph.
KEEP_OPS = (0x10, 0x16, 0x17, 0x1A, 0x1B, 0x1C)


def _nfd(text):
    return unicodedata.normalize("NFD", text)


def _quads(contract, typed, tag, os_name):
    """{row: [base, shift, altgr, shift+altgr]} of the reference layout on Windows or Linux."""
    ref = (contract.get(tag) or {}).get(os_name) or {}
    if ref.get("none") or ref.get("not_compared"):
        return {}
    keys = (typed[os_name].get(ref.get("klid") or ref.get("xkb")) or {}).get("keys") or {}
    return {row: (list(quad) + [None] * 4)[:4] for row, quad in keys.items()}


def _typed(contract, typed, levels, tag, os_name):
    """{row: (altgr, shift+altgr)} of the reference layout; "" is "types nothing"."""
    if os_name == "macos":
        return {row: (v.get("altgr") or "", v.get("shift_altgr") or "")
                for row, v in ((levels.get(tag) or {}).get("macos") or {}).items() if row.startswith("KC_")}
    out = {}
    for row, (base, shift, altgr, both) in _quads(contract, typed, tag, os_name).items():
        # A character the base or Shift legend already shows is none for the hint (xkb gives
        # it to a key without a fourth level).
        out[row] = (altgr or "", "" if both in (base, shift) and both != altgr else both or "")
    return out


def hint(drawn, altgr, both):
    """What the hint shows while Shift is held: a character, "" for no hint, or None to
    keep the AltGr cell. All three arguments are normalized (check_legends_os.norm)."""
    if not drawn:
        return None
    if altgr and both and altgr != both and "".join(drawn.split()) == altgr + both:
        return both
    if drawn != altgr or both == altgr:
        return None
    return both or ""


def entries():
    """[(language tag, OS, key_lut row, codepoints)], codepoints [] for no hint."""
    contract, typed = legends.load("os_layouts.yaml")["languages"], legends.typed_layouts()
    levels, overrides = legends.load("altgr_levels.yaml"), legends.load("os_legends.yaml")
    names, tabs = legends.names_to_cp(), legends.tables()
    glyph = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
             if n in names}
    # A sign alone is drawn on a dotted circle, and a letter of two characters (Tibetan) as
    # one glyph: the glyphs the cells use.
    drawn_as = {_nfd(chr(names[n])): cp for n, cp in glyph.items()
                if "_DC_" in n or len(_nfd(chr(names[n]))) > 1}
    fonts = cover.load_font_table()
    import altgr_use                    # imports this module
    use = altgr_use.Use()
    out = []
    for tag, cells in tabs.items():
        rtl = tag[:2] in legends.RTL or tag in legends.RTL_TAGS
        for os_name in SYSTEMS:
            keys = _typed(contract, typed, levels, tag, os_name)
            mine = legends.drawn(tag, os_name, cells, tabs["en-US"], overrides, names) if keys else {}
            wanted = (use.wanted(tag, os_name) if keys else None) or {}
            for row, pair in keys.items():
                if row not in mine:
                    continue
                altgr, both = (p.translate(legends.MIRROR) if rtl else p for p in pair)
                show = hint(legends.norm(mine[row]["altgr"]), legends.norm(altgr), legends.norm(both))
                if not mine[row]["altgr"] and wanted.get(row, ("x",))[0] == "":
                    show = both = wanted[row][1]
                if show is None:
                    continue
                own = (list(cells.get(row) or []) + [None] * 4)[3]
                own = ((overrides.get(tag) or {}).get(os_name) or {}).get(row, {}).get("altgr", own)
                text = both if show else ""
                one = drawn_as.get(_nfd(text))
                cps = [one] if one else [ord(c) for c in unicodedata.normalize("NFC", text)]
                if any(cover.font_for(fonts, c) is None for c in cps):
                    cps = []
                ops = []
                for c in resolve_cell(own, glyph) or []:
                    if c >= 0x20:
                        break
                    if c in KEEP_OPS:
                        ops.append(c)
                out.append((tag, os_name, row, ops + cps if cps else []))
    return out


def rest_hints():
    """{(language tag, OS, key_lut row)}: the entries() that the keycap shows at rest too, with
    every other line dark. These keys have no AltGr hint."""
    import altgr_use                    # imports this module
    use = altgr_use.Use()
    shown = {(tag, os_name, row) for tag, os_name, row, cps in entries() if cps}
    return {(tag, os_name, row) for tag in use.tabs for os_name in SYSTEMS
            for row in use.at_rest(tag, os_name)
            if (tag, os_name, row) in shown and not (use.drawn(tag, os_name).get(row) or {}).get("altgr")}


def typed_levels():
    """{tag: {OS: {row: [altgr, shift+altgr]}}}: the characters a keycap could show, for the
    keycap tuner. "" where the level types nothing, or no character of its own.
    Brackets of a right-to-left layout are mirrored, as on the keycaps. A layout without a
    reference on Windows or Linux is left out."""
    contract, typed = legends.load("os_layouts.yaml")["languages"], legends.typed_layouts()
    levels, out = legends.load("altgr_levels.yaml"), {}
    for tag in legends.tables():
        rtl = tag[:2] in legends.RTL or tag in legends.RTL_TAGS
        for os_name in SYSTEMS:
            pairs = {}
            if os_name == "macos":
                pairs = {row: (a, "" if s == a else s)
                         for row, (a, s) in _typed(contract, typed, levels, tag, os_name).items()}
            else:
                for row, (base, shift, *two) in _quads(contract, typed, tag, os_name).items():
                    pairs[row] = tuple("" if c in (base, shift) else c or "" for c in two)
                    if pairs[row][0] == pairs[row][1]:
                        pairs[row] = (pairs[row][0], "")
                # Linux gives the ISO # key the key code of the backslash key
                if os_name == "linux" and "KC_BACKSLASH" in pairs:
                    pairs.setdefault("KC_NONUS_HASH", pairs["KC_BACKSLASH"])
            keys = {row: [c.translate(legends.MIRROR) if rtl else c for c in pair]
                    for row, pair in pairs.items() if any(pair)}
            if keys:
                out.setdefault(tag, {})[os_name] = keys
    return out


def known_rows(tag, os_name, _data={}):
    """The rows of a layout whose AltGr characters are known, also those that type nothing."""
    if not _data:
        _data.update(contract=legends.load("os_layouts.yaml")["languages"], typed=legends.typed_layouts(),
                     levels=legends.load("altgr_levels.yaml"))
    rows = set(_typed(_data["contract"], _data["typed"], _data["levels"], tag, os_name))
    return rows | ({"KC_NONUS_HASH"} if os_name == "linux" and "KC_BACKSLASH" in rows else set())


if __name__ == "__main__":
    import json
    if sys.argv[1:] == ["--typed"]:
        json.dump(typed_levels(), sys.stdout)
        sys.exit()
    if sys.argv[1:] == ["--rest"]:      # {tag: {OS: [row]}}
        rest = {}
        for tag, os_name, row in sorted(rest_hints()):
            rest.setdefault(tag, {}).setdefault(os_name, []).append(row)
        json.dump(rest, sys.stdout)
        sys.exit()
    # {tag: {OS: {row: codepoints}}}, for PolyKybdHost/tools/oled_preview.py
    table = {}
    for tag, os_name, row, cps in entries():
        table.setdefault(tag, {}).setdefault(os_name, {})[row] = cps
    json.dump(table, sys.stdout)
