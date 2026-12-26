"""The AltGr hint while Shift is held: what Shift+AltGr types on each key, per OS.

At rest a keycap's AltGr hint is the AltGr cell. While Shift is held the hint shows the
Shift+AltGr character instead, and no hint where Shift+AltGr types nothing. A key without
an AltGr hint shows its Shift+AltGr character too, used or not: altgr_use.py limits only
what shows at rest (rest_hints()), where the Shift preview needs the space. cog writes the
table shift_altgr[] of lang_lut.c from entries(), and altgr_held[] from held_entries(): what
AltGr types on the keys without a hint, which show it while AltGr is held.

Nothing here is edited by hand. The characters come from the reference layouts of
os_layouts.yaml: os_typed.yaml, with the digits of altgr_digits.py.

A key gets an entry only when its AltGr cell shows what AltGr types, or both characters
side by side. Every other hint stays as it is while Shift is held:

  - a named exception of legend_os_accept.yaml (the kana, the Latin letters of Cherokee)
    and a difference nobody decided yet: Shift does not change what the hint stands for;
  - a cell that already shows the Shift+AltGr character.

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


class Layouts:
    """What the reference layouts type. Reads the tables once."""

    def __init__(self):
        self.contract, self.typed = legends.load("os_layouts.yaml")["languages"], legends.typed_layouts()
        self.names, self.tabs = legends.names_to_cp(), legends.tables()
        self.overrides = legends.load("os_legends.yaml")
        self._quads = {}

    def drawn(self, tag, os_name):
        return legends.drawn(tag, os_name, self.tabs[tag], self.tabs["en-US"], self.overrides, self.names)

    def quads(self, tag, os_name):
        """{row: [base, shift, altgr, shift+altgr]} of the reference layout for every key with a
        legend, None where a level types nothing; {} without a reference."""
        if (tag, os_name) not in self._quads:
            data, out = legends.as_typed(tag, os_name, self.typed, self.contract), {}
            if data:
                out = {row: (list(data["keys"].get(row) or []) + [None] * 4)[:4] for row in self.drawn(tag, os_name)}
            self._quads[tag, os_name] = out
        return self._quads[tag, os_name]

    def levels(self, tag, os_name):
        """{row: (altgr, shift+altgr)} of the reference layout; "" is "types nothing"."""
        out = {}
        for row, (base, shift, altgr, both) in self.quads(tag, os_name).items():
            # A character the base or Shift legend already shows is none for the hint (xkb gives
            # it to a key without a fourth level).
            altgr, both = (None if c in legends.INVISIBLE else c for c in (altgr, both))     # no hint for ZWNJ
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


def _keys():
    """Yield (language tag, OS, key_lut row, legends the key draws, AltGr character,
    Shift+AltGr character, codepoints of the AltGr cell) for each key of a known layout, and
    the function that gives the glyphs of a character ([] when a font has not all)."""
    layouts = Layouts()
    overrides, names, tabs = layouts.overrides, layouts.names, layouts.tabs
    glyph = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
             if n in names}
    # A sign alone is drawn on a dotted circle, and a letter of two characters (Tibetan) as
    # one glyph: the glyphs the cells use.
    drawn_as = {_nfd(chr(names[n])): cp for n, cp in glyph.items()
                if "_DC_" in n or len(_nfd(chr(names[n]))) > 1}
    drawn_as.update({_nfd(text): cp for cp, text in legends.joined_glyphs().items()})
    fonts = cover.load_font_table()

    def glyphs(text):
        one = drawn_as.get(_nfd(text))
        cps = [one] if one else [ord(c) for c in unicodedata.normalize("NFC", text)]
        return [] if any(cover.font_for(fonts, c) is None for c in cps) else cps

    def rows():
        for tag, cells in tabs.items():
            for os_name in SYSTEMS:
                keys = layouts.levels(tag, os_name)
                mine = layouts.drawn(tag, os_name) if keys else {}
                for row, (altgr, both) in keys.items():
                    if row not in mine:
                        continue
                    own = (list(cells.get(row) or []) + [None] * 4)[3]
                    own = ((overrides.get(tag) or {}).get(os_name) or {}).get(row, {}).get("altgr", own)
                    yield tag, os_name, row, mine[row], altgr, both, resolve_cell(own, glyph) or []
    return rows(), glyphs


def entries():
    """[(language tag, OS, key_lut row, codepoints)], codepoints [] for no hint."""
    rows, glyphs = _keys()
    out = []
    for tag, os_name, row, mine, altgr, both, own in rows:
        if mine["altgr"]:
            show = hint(legends.norm(mine["altgr"]), legends.norm(altgr), legends.norm(both))
        else:
            legend = {legends.norm(mine[v]) for v in ("base", "shift") if mine[v]}
            show = None if not both or legends.norm(both) in legend else both
        if show is None:
            continue
        cps = glyphs(both) if show else []
        if not cps and not mine["altgr"]:
            continue            # no hint to replace and none to show
        ops = []
        for c in own:
            if c >= 0x20:
                break
            if c in KEEP_OPS:
                ops.append(c)
        out.append((tag, os_name, row, ops + cps if cps else []))
    return out


def held_entries():
    """[(language tag, OS, key_lut row, codepoints)]: what AltGr types on the keys without an
    AltGr cell. They have no hint, and show the character while AltGr is held."""
    rows, glyphs = _keys()
    # xkb gives a key without a third level its plain character there.
    return [(tag, os_name, row, glyphs(altgr)) for tag, os_name, row, mine, altgr, _, _ in rows
            if altgr and not mine["altgr"] and glyphs(altgr)
            and legends.norm(altgr) != legends.norm(mine["base"] or "")]


def rest_hints():
    """{(language tag, OS, key_lut row)}: the entries() that the keycap shows at rest too, with
    every other line dark. These keys have no AltGr hint."""
    import altgr_use                    # imports this module
    use = altgr_use.Use()
    shown = {(tag, os_name, row) for tag, os_name, row, cps in entries() if cps}
    return {(tag, os_name, row) for tag in use.tabs for os_name in SYSTEMS
            for row in use.at_rest(tag, os_name)
            if (tag, os_name, row) in shown and not (use.drawn(tag, os_name).get(row) or {}).get("altgr")}


def typed_levels(layouts=None):
    """{tag: {OS: {row: [altgr, shift+altgr]}}}: the characters a keycap could show, for the
    keycap tuner. "" where the level types nothing, or no character of its own.
    A layout without a reference on an OS is left out."""
    layouts, out = layouts or Layouts(), {}
    for tag in layouts.tabs:
        for os_name in SYSTEMS:
            keys = {}
            for row, (base, shift, *two) in layouts.quads(tag, os_name).items():
                pair = ["" if c in (base, shift) or c in legends.INVISIBLE else c or "" for c in two]
                if pair[0] == pair[1]:
                    pair[1] = ""
                if any(pair):
                    keys[row] = pair
            if keys:
                out.setdefault(tag, {})[os_name] = keys
    return out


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
    for tag, os_name, row, cps in held_entries() if sys.argv[1:] == ["--held"] else entries():
        table.setdefault(tag, {}).setdefault(os_name, {})[row] = cps
    json.dump(table, sys.stdout)
