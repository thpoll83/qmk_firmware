#!/usr/bin/env python3
"""Append the 8 layouts of language set 14: Santali, Kashmiri and Sindhi in Devanagari script,
Manipuri in Bengali script, Gagauz, Pannonian Rusyn, Samogitian and Esperanto.

    python3 lang/scripts/_gen_set14_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set14_cols.py --altgr       # after the AltGr hints

Santali shares the Hindi layout of Windows and Linux, so it gets the column and the Linux legends
of hi-IN, and gen_os_legends.py --write adds what macOS types. Each of the others has a layout on
one system only, macOS for the Indian languages and Linux for the European ones and Esperanto. The
column has that one, and the keyboard types the same characters as Unicode on the other systems.
The AltGr cells come in the same way as in _gen_set12_cols.py, which has the steps.

The marks for the small Shift and AltGr letters of the four Indian layouts came in afterwards, in
the YAML files (docs/lang/indic-hints.md). A new run of this script removes them.

docs/lang/language-set-14.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

BLANK = gen_os_legends.BLANK      # the key types nothing without a modifier
SHARED = {"jh-IN": "hi-IN"}
# tag: (the system whose layout the column has, a language with the same script)
LAYOUTS = {
    "jk-IN": ("macos", "hi-IN"), "sd-IN": ("macos", "hi-IN"), "mb-IN": ("macos", "bn-IN"),
    "gz-MD": ("linux", "tr-TR"), "ry-RS": ("linux", "sr-RS"), "zm-LT": ("linux", "lt-LT"),
    "eo-XW": ("linux", "hw-US"),
}
LATIN = {"gz-MD", "zm-LT", "eo-XW"}
# Shift types the same letter with a dot below there: shown only while Shift is held, as न ऩ of
# hi-IN (maintainer, 2026-12-29)
HELD = {("mb-IN", "KC_SLASH")}
# The macron of Samogitian comes after its letter, so it is no dead key: drawn on a dotted circle
AFTER = {("zm-LT", "KC_GRAVE"): "OSGE_DC_0304"}


def main():
    names, layouts = lut_edit._key_lut()
    gen = gen_os_legends.Generator()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    rows = [row for row in layouts[0][1] if row.startswith("KC_") and row not in legends.NOT_COMPARED | {"KC_SPACE"}]
    en_us = gen.drawn("en-US", "windows")
    over = legends.load("os_legends.yaml")

    def add(tag, cells):
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))

    for tag, like in SHARED.items():
        add(tag, {k: list(v) for k, v in have[like].items()} | {"header": [tag, None, None, None]})
        over.setdefault(tag, {})["linux"] = over[like]["linux"]
    for tag, (os_name, like) in LAYOUTS.items():
        layout = legends.as_typed(tag, os_name, gen.typed, gen.contract)

        def cell(level, char):
            text = gen.cells.of(like, level, char) if char else None
            if char and not text:
                print(f"{tag}: no glyph for {char!r}")
            return text

        def held(row, shift):
            """True when the language with the same script shows this Shift legend only while held."""
            seen = [(have[like].get(row) or [None] * 4)[1]] + [
                keys.get(row, {}).get("shift") for keys in (over.get(like) or {}).values()]
            return (tag, row) in HELD or any(
                c and "\\x19" in str(c) and legends.norm(legends.text(c, gen.names)) == legends.norm(shift) for c in seen)

        cells = {"header": [tag, None, None, None]}
        for row in rows:
            base, shift = ((layout["keys"].get(row) or []) + [None] * 2)[:2]
            caps = (layout.get("caps") or {}).get(row, base)
            # The key beside the left Shift is written out: en-US has another one on each system
            if tag in LATIN and row != "KC_NONUS_BACKSLASH" and (
                    [legends.norm(base), legends.norm(shift)] == [en_us[row]["base"], en_us[row]["shift"]]
                    and legends.norm(caps) == en_us[row]["caps"]):
                continue            # drawn as the key of en-US
            quad = [cell("base", base) or BLANK, cell("shift", shift) if shift != base else None, None, None]
            quad[0] = AFTER.get((tag, row), quad[0])
            if quad[1] and tag not in LATIN and held(row, shift):
                quad[1] = f"{gen_os_legends.HELD} {gen.literal(quad[1])}"
            # An empty Caps cell shows the Shift legend, so another one is there twice
            if quad[1] and caps != shift:
                quad[2] = quad[0] if caps == base else cell("base", caps) or BLANK
            cells[row] = [set12.value(c) for c in quad]
        cells |= {k: list(v) for k, v in have[like].items() if k.startswith("{")}
        add(tag, cells)
    lut_edit._save_key_lut(names, layouts)
    with open(gen_os_legends.OVERRIDES, encoding="utf-8") as f:
        text = f.read()
    with open(gen_os_legends.OVERRIDES, "w", encoding="utf-8") as f:
        f.write(gen_os_legends.merge(text, over, list(SHARED)))


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
    else:
        main()
