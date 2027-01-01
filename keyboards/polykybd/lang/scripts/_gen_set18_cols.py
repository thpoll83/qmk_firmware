#!/usr/bin/env python3
"""Append the 18 layouts of language set 18: Inuktitut of Nattilik and Nunavik, Kutenai,
Secwepemctsín, Coeur d'Alene, Atsina, Chochenyo, Wixárika, Ladin, Elfdalian, Montenegrin in
Cyrillic, Crimean Tatar of Dobruja, two for the languages of Taiwan, Chuvash and Belarusian in
Latin script, Indonesian in Arabic script and Irish in the Gaelic type.

    python3 lang/scripts/_gen_set18_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set18_cols.py --altgr       # after the AltGr hints

Montenegrin in Cyrillic has the Serbian layout on all three systems, so it gets the column and the
Linux legends of sr-RS. Nattilik has a layout on Windows and on macOS, and gen_os_legends.py --write
adds what macOS types. Each of the others has a layout on one system only: the column has that one,
and the keyboard types the same characters as Unicode on the other systems. The AltGr cells come in
as in _gen_set12_cols.py, which has the steps.

The \\x19 (HINT_HELD) of the two Inuktitut layouts was put in by hand afterwards, on the letters that
differ from the base letter only by a dot, a line or the small ng sign (docs/lang/language-set-18.md).

The \\x10\\x1C of their Shift cells (hints at half size) was put in by hand too, there and in iu-CA.

docs/lang/language-set-18.md has the decisions and the reasons.
"""
import glob
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402

SHARED = {"me-ME": "sr-RS"}
# tag: (the system whose layout the column has, a language with the same script)
LAYOUTS = {
    "nt-CA": ("windows", "iu-CA"), "nk-CA": ("macos", "iu-CA"),
    "kt-CA": ("linux", "hw-US"), "sp-CA": ("linux", "hw-US"), "cd-US": ("linux", "hw-US"),
    "ax-US": ("linux", "hw-US"), "oh-US": ("macos", "hw-US"), "wx-MX": ("macos", "nh-MX"),
    "ld-IT": ("linux", "it-IT"), "ov-SE": ("linux", "sv-SE"), "ct-RO": ("linux", "ct-UA"),
    "fx-TW": ("linux", "hw-US"), "xs-TW": ("linux", "hw-US"), "cx-RU": ("linux", "hw-US"),
    "bl-BY": ("linux", "pl-PL"), "pe-ID": ("linux", "mj-MY"), "gc-IE": ("linux", "ga-IE"),
}
LATIN = set(LAYOUTS) - {"nt-CA", "nk-CA", "pe-ID"}
# The ogonek of Elfdalian comes after its letter, so it is no dead key: drawn on a dotted circle
# ʼ is a letter there. The key of hw-US has ’, which looks the same and types another character.
# Windows Nattilik has − (U+2212) in place of the hyphen; macOS has the hyphen (os_legends.yaml).
AFTER = {("ov-SE", "KC_RBRC"): "LATN_DC_0328", ("fx-TW", "KC_QUOTE"): "ʼ", ("xs-TW", "KC_QUOTE"): "ʼ",
         ("nt-CA", "KC_MINUS"): r'U"\f\f\f\f−"'}
# A syllable on AltGr of a number or symbol key is as wide as the Shift legend beside it
HALF = ("nt-CA", "nk-CA")


def main():
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = SHARED, LAYOUTS, set(), LATIN, AFTER
    set14.main()
    for tag in HALF:
        path = glob.glob(os.path.join(os.path.dirname(HERE), "lut", "key_lut", f"*-{tag.lower()}.yaml"))[0]
        with open(path, encoding="utf-8") as f:
            text = f.read()
        row = "  '{letter.altgrhalf}': [null, null, null, 1]\n"
        assert text.count(row) == 1, tag
        with open(path, "w", encoding="utf-8") as f:
            f.write(text.replace(row, row + "".join(row.replace("letter", c) for c in ("num", "sym"))))


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
    else:
        main()
