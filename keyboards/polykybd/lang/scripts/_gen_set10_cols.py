#!/usr/bin/env python3
"""Append the 11 layouts of language set 10: Uzbek, Azerbaijani and Bosnian in Cyrillic script,
Syriac, Santali (Ol Chiki), Dari, Sakha, Osage, Manipuri (Meetei Mayek), Malay in Arabic script
(Jawi) and Sesotho sa Leboa.

    python3 lang/scripts/_gen_set10_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set10_cols.py --own         # after gen_os_legends.py --write, and
                                                          # again after the AltGr hints

The base, Shift and Caps cells are what the Windows layout types (os_typed.yaml). Windows has no
layout for Meetei Mayek and Jawi: there the column has the layout that the host installs, which
types what macOS (Meetei Mayek) or Linux (Jawi) does. What the other systems type instead is
written to os_legends.yaml by gen_os_legends.py --write, and the other AltGr cells by
gen_altgr_hints.py. --own gives the marks and the characters without a shape the glyphs of
these languages there too, not a glyph of another language.

docs/lang/language-set-10.md has the decisions and the reasons.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

BLANK = gen_os_legends.BLANK      # the key types nothing without a modifier
# tag: (the system whose layout the column has, a language with the same script). The new
# language takes the positions and the legends of that one.
LAYOUTS = {
    "uc-UZ": ("windows", "ru-RU"), "sy-SY": ("windows", "ar-SA"), "ol-IN": ("windows", "hi-IN"),
    "fa-AF": ("windows", "fa-IR"), "yk-RU": ("windows", "ba-RU"), "ac-AZ": ("windows", "ru-RU"),
    "oz-US": ("windows", "ff-GN"), "mm-IN": ("macos", "hi-IN"), "mj-MY": ("linux", "ar-SA"),
    "bc-BA": ("windows", "sr-RS"), "ns-ZA": ("windows", "tn-BW"),
}
# Positions that differ from that language: {setting: [base, Shift, Caps, AltGr]}
SETTINGS = {}
# The AltGr cells of the two columns without a Windows layout. Jawi: what xkb types, without a
# character that a key types without AltGr. Meetei Mayek: 1 to 0, and the closing consonants,
# which macOS has on Option and on Shift+Option.
ALTGR = {"mm-IN": {**{f"KC_{d}": d for d in "1234567890"},
                   "KC_H": "ꯞ", "KC_K": "ꯛ", "KC_L": "ꯠ", "KC_C": "ꯝ", "KC_V": "ꯟ", "KC_N": "ꯜ",
                   "KC_U": "ꯡ", "KC_F": "ꯢ"}}
# Legends that show only while their modifier is held: (key, level 1 = Shift or 3 = AltGr).
# Sakha: the capitals of the two letter pairs, like every other capital. Meetei Mayek: a keycap
# has at most two letters at rest, so the closing consonant waits where Shift has a letter too.
HELD_ONLY = {"yk-RU": (("KC_2", 1), ("KC_3", 1)),
             "mm-IN": tuple((f"KC_{k}", 3) for k in "UFHKL")}
# Base characters that the column has and the other system has not.
# Meetei Mayek: two signs, on keys that are empty on macOS. The first joins two consonants and is
# on D, where the other Indian layouts have their joining sign. Jawi: xkb has \u06a9 on two keys and
# \u062d and \u0630 on none; here they are on the keys of Arabic (101).
EXTRA = {"mm-IN": {"KC_D": "\uabed", "KC_RBRC": "\uabec"},
         "mj-MY": {"KC_P": "\u062d", "KC_GRAVE": "\u0630"}}
# The glyph names of the scripts: a mark on a dotted circle, and a key that types two characters
PREFIX = {"sy-SY": "SYRC_", "oz-US": "OSGE_", "mm-IN": "MTEI_"}
# Shift types letters or signs of their own here, so they show at rest on every system
SHIFT_AT_REST = ("sy-SY", "ol-IN", "mm-IN")
BOXES = {"\u200b": "BOX_ZWSP", "\u200c": "BOX_ZWNJ", "\u200d": "BOX_ZWJ"}


def value(cell):
    return int(cell) if cell and re.fullmatch("[1-9]", cell) else cell


def own_glyphs(tag):
    """{text that a key types: glyph name} for the glyphs of the language itself."""
    names, joined = legends.names_to_cp(), legends.joined_glyphs()
    return dict(BOXES) | {joined.get(names[n]) or chr(names[n]): n for n in names if n.startswith(PREFIX.get(tag, "-"))}


def own_cell(own, level, char):
    """The cell with a glyph of the language itself, or None."""
    if char not in own:
        return None
    return ('U"\\x10" ' if level == "shift" and char in BOXES else "") + own[char]


def columns():
    names, layouts = lut_edit._key_lut()
    gen = gen_os_legends.Generator()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    rows = [row for row in layouts[0][1] if row.startswith("KC_") and row not in legends.NOT_COMPARED | {"KC_SPACE"}]
    for tag, (os_name, like) in LAYOUTS.items():
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        layout = legends.as_typed(tag, os_name, gen.typed, gen.contract)
        own, extra = own_glyphs(tag), EXTRA.get(tag, {})
        altgr = ALTGR.get(tag, {})
        if tag == "mj-MY":
            plain = {c for q in layout["keys"].values() for c in q[:2]}
            altgr = {r: q[2] for r, q in layout["keys"].items() if len(q) > 2 and q[2] not in plain}
            altgr["KC_SEMICOLON"] = "\u0762"     # the g of Malay; xkb has the Persian \u06af

        def cell(level, char):
            text = own_cell(own, level, char) or (gen.cells.of(like, level, char) if char else None)
            if char and not text:
                print(f"{tag}: no glyph for {char!r}")
            return text

        cells = {"header": [tag, None, None, None]}
        for row in rows:
            base, shift = ((layout["keys"].get(row) or []) + [None] * 2)[:2]
            base = extra.get(row, base)
            caps = base if row in extra else (layout.get("caps") or {}).get(row, base)
            quad = [cell("base", base) or BLANK, cell("shift", shift) if shift != base else None, None, None]
            # An empty Caps cell shows the Shift legend, so another one is there twice
            if quad[1] and caps != shift:
                quad[2] = quad[0] if caps == base else cell("base", caps) or BLANK
            quad[3] = cell("base", altgr.get(row))
            for level in [lv for r, lv in HELD_ONLY.get(tag, ()) if r == row]:
                quad[level] = f"{gen_os_legends.HELD} {gen.literal(quad[level])}"
            cells[row] = [value(c) for c in quad]
        cells |= {k: list(v) for k, v in have[like].items() if k.startswith("{")}
        cells |= SETTINGS.get(tag, {})
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))
    lut_edit._save_key_lut(names, layouts)


def own_legends():
    """os_legends.yaml: the glyphs of the language itself."""
    over, gen = legends.load("os_legends.yaml"), gen_os_legends.Generator()
    mine = {tag: over[tag] for tag in LAYOUTS if tag in over}
    for tag, systems in mine.items():
        own = own_glyphs(tag)
        for os_name, keys in systems.items():
            layout = gen.reference(tag, os_name)
            for row, levels in keys.items():
                quad = ((layout["keys"].get(row) if layout else None) or []) + [None] * 4
                on = ((layout or {}).get("caps") or {}).get(row, quad[0])
                for level, char in (("base", quad[0]), ("shift", quad[1]), ("caps", on)):
                    cell = own_cell(own, level, char)
                    if cell and levels.get(level):
                        held = "U\"\\x19\" " if "\\x19" in str(levels[level]) else ""
                        levels[level] = held + cell
        for keys in systems.values():   # the same legends wait for their modifier as in the column
            for row, level in HELD_ONLY.get(tag, ()):
                name = ("base", "shift", "caps", "altgr")[level]
                cell = keys.get(row, {}).get(name)
                if cell and "\\x19" not in cell and len(cell) == 1 and cell.isalpha():
                    keys[row][name] = f"{gen_os_legends.HELD} {gen.literal(cell)}"
        if tag in SHIFT_AT_REST:        # not only while Shift is held, as on the other systems
            for keys in systems.values():
                for row, levels in keys.items():
                    if str(levels.get("shift") or "").startswith(gen_os_legends.HELD):
                        levels["shift"] = levels["shift"].removeprefix(gen_os_legends.HELD).strip()
        if tag == "fa-AF":              # legend_os_accept.yaml, private-code
            systems["linux"].setdefault("KC_4", {})["shift"] = "ARABIC_060B"
            systems["linux"]["KC_4"].pop("caps", None)
    with open(gen_os_legends.OVERRIDES, encoding="utf-8") as f:
        text = f.read()
    with open(gen_os_legends.OVERRIDES, "w", encoding="utf-8") as f:
        f.write(gen_os_legends.merge(text, over, list(mine)))


if __name__ == "__main__":
    own_legends() if sys.argv[1:] == ["--own"] else columns()
