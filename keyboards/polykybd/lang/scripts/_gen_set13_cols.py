#!/usr/bin/env python3
"""Append the 8 layouts of language set 13: Choctaw, Chickasaw, Mvskoke, Western Apache, Nez Perce
and Lushootseed (USA), Mi'kmaw and Wolastoqey (Canada).

    python3 lang/scripts/_gen_set13_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set13_cols.py --altgr       # after the AltGr hints

Only macOS has layouts for these languages, so the columns have the macOS layouts, and the keyboard
types the same characters as Unicode on the other systems. The AltGr cells come in the same way
as in _gen_set12_cols.py, which has the steps.

docs/lang/language-set-13.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

BLANK = gen_os_legends.BLANK
LAYOUTS = {tag: ("macos", "hw-US") for tag in
           ("cw-US", "ci-US", "mu-US", "ap-US", "np-US", "ls-US", "mc-CA", "pq-CA")}
# Shift types another letter there and no capital, so the Shift letters show at rest. The rule
# of shift_preview.py still hides a capital beside its small letter.
SHIFT_LETTERS = {"np-US", "ls-US"}
# The dead keys: what the layout types, and the glyph of the key (docs/lang/dead-keys.md). A
# glyph with one of these names is always a dead key when the keyboard types the language.
DEAD = {"´": "DK_ACUTE", "`": "DK_GRAVE", "^": "DK_CIRCUMFLEX", "~": "DK_TILDE", "˘": "DK_BREVE",
        "¯": "DK_MACRON", "˛": "DK_OGONEK", "_": "DK_LINE_BELOW", "_´": "DK_LINE_BELOW_ACUTE",
        "_^": "DK_LINE_BELOW_CIRCUMFLEX", "˛´": "DK_OGONEK_ACUTE", "˛`": "DK_OGONEK_GRAVE", "˛¯": "DK_OGONEK_MACRON"}
DEAD_KEYS = {
    "cw-US": {"KC_RBRC": "base shift"},
    "ci-US": {"KC_LBRC": "base shift", "KC_RBRC": "base shift", "KC_SEMICOLON": "base shift"},
    "mu-US": {"KC_BACKSLASH": "base shift"},
    "ap-US": {"KC_GRAVE": "base shift", "KC_LBRC": "base shift", "KC_RBRC": "base shift", "KC_SLASH": "base"},
    "mc-CA": {"KC_SEMICOLON": "base", "KC_SLASH": "base"},
}


def main():
    names, layouts = lut_edit._key_lut()
    gen = gen_os_legends.Generator()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    rows = [row for row in layouts[0][1] if row.startswith("KC_") and row not in legends.NOT_COMPARED | {"KC_SPACE"}]
    en_us = gen.drawn("en-US", "windows")
    for tag, (os_name, like) in LAYOUTS.items():
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        layout = legends.as_typed(tag, os_name, gen.typed, gen.contract)

        def cell(row, level, char):
            if not char:
                return None
            if level in (DEAD_KEYS.get(tag, {}).get(row) or "").split():
                return DEAD[legends.norm(char) if len(char) == 1 and char in "ˍˆ" else char.replace("ˍ", "_")]
            # The letter ʼ, not the quotation mark that looks the same: the keyboard types it
            text = char if char == "ʼ" else gen.cells.of(like, level, char)
            if not text:
                print(f"{tag}: no glyph for {char!r}")
            return text

        cells = {"header": [tag, None, None, None]}
        for row in rows:
            base, shift = ((layout["keys"].get(row) or []) + [None] * 2)[:2]
            caps = (layout.get("caps") or {}).get(row, base)
            # The key beside the left Shift is written out: en-US has another one on each system
            if row not in DEAD_KEYS.get(tag, {}) and row != "KC_NONUS_BACKSLASH" and (
                    [legends.norm(base), legends.norm(shift)] == [en_us[row]["base"], en_us[row]["shift"]]
                    and legends.norm(caps) == en_us[row]["caps"]):
                continue            # drawn as the key of en-US
            quad = [cell(row, "base", base) or BLANK, cell(row, "shift", shift) if shift != base else None, None, None]
            # An empty Caps cell shows the Shift legend, so another one is there twice
            if quad[1] and caps != shift:
                quad[2] = quad[0] if caps == base else cell(row, "caps", caps) or BLANK
            cells[row] = [set12.value(c) for c in quad]
        cells |= {k: list(v) for k, v in have[like].items() if k.startswith("{")}
        if tag in SHIFT_LETTERS:
            cells["{letter.hoffset}"][1] = cells["{num.hoffset}"][1]
            cells["{letter.voffset}"][1] = cells["{num.voffset}"][1]
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
    else:
        main()
