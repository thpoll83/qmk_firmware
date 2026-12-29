#!/usr/bin/env python3
"""Append the 9 layouts of language set 11: Lule, Southern, Inari and Skolt Sami, Sanskrit,
Konkani, Bodo, Dogri and Maithili.

    python3 lang/scripts/_gen_set11_cols.py       # writes lang/lut/key_lut/NNN-*.yaml and the
                                                  # Linux part of lang/os_legends.yaml

On Windows and Linux these languages share a layout with a language that we have, so they get its
column and its Linux legends. Only macOS has a layout for each of them: gen_os_legends.py --write
adds what it types instead, and gen_altgr_hints.py --write the AltGr characters.
Southern Sami is different: Windows gives it the Swedish layout with the Sami letters on AltGr.

docs/lang/language-set-11.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import check_legends_os as legends  # noqa: E402
import gen_os_legends  # noqa: E402
import lut_edit  # noqa: E402

# tag: (the language whose column it gets, the one whose Linux legends it gets)
LAYOUTS = {
    "lj-SE": ("se-SE", "se-SE"), "aj-SE": ("sv-SE", None), "nj-FI": ("se-FI", "se-FI"), "tj-FI": ("se-FI", "se-FI"),
    "sa-IN": ("hi-IN", "hi-IN"), "kq-IN": ("hi-IN", "hi-IN"), "bx-IN": ("hi-IN", "hi-IN"),
    "dg-IN": ("hi-IN", "hi-IN"), "mq-IN": ("hi-IN", "hi-IN"),
}

# The Shift letter is the letter of the key with a dot below: it shows only while Shift is held
# (\\x19 in the cell), as the half letters of Nepali do. न ऩ, र ऱ and य य़ share 86 % or more of their
# pixels; the next pair, प फ, shares 65 %.
LOOKS_THE_SAME = ("KC_V", "KC_J", "KC_SLASH")


def main():
    names, layouts = lut_edit._key_lut()
    have = {cells["header"][0]: cells for _path, cells in layouts}
    over = legends.load("os_legends.yaml")
    for tag, (column, linux) in LAYOUTS.items():
        if tag in have:
            sys.exit(f"{tag} is already in key_lut; delete its file first")
        cells = {k: list(v) for k, v in have[column].items()} | {"header": [tag, None, None, None]}
        if column == "hi-IN":
            for row in LOOKS_THE_SAME:
                cells[row][1] = 'U"\\x19" ' + cells[row][1]
        layouts.append((os.path.join(lut_edit.LUT, "key_lut", f"{len(layouts):03d}-{tag.lower()}.yaml"), cells))
        if linux and "linux" in over.get(linux, {}):
            over[tag] = {"linux": over[linux]["linux"]}
    lut_edit._save_key_lut(names, layouts)
    with open(gen_os_legends.OVERRIDES, encoding="utf-8") as f:
        text = f.read()
    with open(gen_os_legends.OVERRIDES, "w", encoding="utf-8") as f:
        f.write(gen_os_legends.merge(text, over, [t for t in LAYOUTS if t in over]))


if __name__ == "__main__":
    main()
