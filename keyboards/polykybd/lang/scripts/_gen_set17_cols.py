#!/usr/bin/env python3
"""Append the 8 layouts of language set 17: Buginese, Rejang, Filipino in Baybayin, Mandaic,
Somali in Osmanya script, Manchu, Xibe and Oirat in the Todo script.

    python3 lang/scripts/_gen_set17_cols.py               # writes lang/lut/key_lut/NNN-*.yaml
    python3 lang/scripts/_gen_set17_cols.py --altgr       # after the AltGr hints

Each has a layout on one system only: Windows for Buginese and Osmanya, macOS for Rejang and
Mandaic, Linux for the other four. The column has that one, and the keyboard types the same
characters as Unicode on the other systems. The AltGr cells come in as in _gen_set12_cols.py,
which has the steps.

docs/lang/language-set-17.md has the decisions and the reasons.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import _gen_set12_cols as set12  # noqa: E402
import _gen_set14_cols as set14  # noqa: E402
import lut_edit  # noqa: E402

# tag: (the system whose layout the column has, a language with the same script or a similar one)
LAYOUTS = {"bu-ID": ("windows", "ol-IN"), "rj-ID": ("macos", "ol-IN"), "fb-PH": ("linux", "ol-IN"),
           "md-IQ": ("macos", "sy-SY"), "oy-SO": ("windows", "ol-IN"), "mz-CN": ("linux", "mn-CN"),
           "xb-CN": ("linux", "mn-CN"), "oi-CN": ("linux", "mn-CN")}


def main():
    set14.SHARED, set14.LAYOUTS, set14.HELD, set14.LATIN, set14.AFTER = {}, LAYOUTS, set(), set(), {}
    set14.main()
    names, layouts = lut_edit._key_lut()
    for _path, cells in layouts:
        if cells["header"][0] == "bu-ID":   # beside the wide letter only 3/4 of the size has room
            cells["KC_A"][1] = r'U"\x1B" ' + cells["KC_A"][1]
    lut_edit._save_key_lut(names, layouts)


if __name__ == "__main__":
    if sys.argv[1:] == ["--altgr"]:
        set12.LAYOUTS = LAYOUTS
        set12.altgr()
    else:
        main()
