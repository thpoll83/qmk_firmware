#!/usr/bin/env python3
"""Import a lang_lut workbook into the YAML tables in lang/lut/.

    python lang/scripts/xlsx_to_yaml.py lang_lut.xlsx [--lut-dir lang/lut]

The workbook is the one yaml_to_xlsx.py exports (or the former lang_lut.xlsx).
Values are imported, not formulas; the formula columns (named_glyphs C/D,
the hex row of latin_sup_ex) are not read, since lang_table.py computes them. The three
sheets key_lut, named_glyphs and latin_sup_ex replace the files in lang/lut/.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import lang_table  # noqa: E402


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("xlsx")
    ap.add_argument("--lut-dir", default=lang_table.LUT_DIR)
    a = ap.parse_args(argv)
    from openpyxl import load_workbook
    wb = load_workbook(a.xlsx, data_only=True)

    k = wb["key_lut"]
    names = [k.cell(row=r, column=1).value for r in range(1, k.max_row + 1)]
    if (k.max_column - 1) % lang_table.GROUP:
        sys.exit(f"key_lut has {k.max_column} columns: not 1 + {lang_table.GROUP} per layout")
    layouts = []
    for g in range((k.max_column - 1) // lang_table.GROUP):
        c0 = 2 + g * lang_table.GROUP
        layouts.append({r: [k.cell(row=r, column=c0 + i).value for i in range(lang_table.GROUP)]
                        for r in range(1, k.max_row + 1)})
    lang_table.write_key_lut(a.lut_dir, names, layouts)

    n = wb["named_glyphs"]
    header = [n.cell(row=1, column=c).value for c in range(1, n.max_column + 1)]
    while header and header[-1] is None:
        header.pop()
    glyphs = [[n.cell(row=r, column=1).value, n.cell(row=r, column=2).value] for r in range(2, n.max_row + 1)]
    while glyphs and glyphs[-1] == [None, None]:
        glyphs.pop()
    lang_table.write_named_glyphs(a.lut_dir, header, glyphs)

    s = wb["latin_sup_ex"]
    letters = []
    r = 1
    while s.cell(row=r, column=1).value is not None:      # the walk cog does
        chars, c = [], 2
        # Only the characters: the hex row below is a formula, which has no value
        # until a spreadsheet app recalculates the file.
        while s.cell(row=r, column=c).value is not None:
            chars.append(s.cell(row=r, column=c).value)
            c += 1
        letters.append((s.cell(row=r, column=1).value, chars))
        r += 2
    lang_table.write_latin(a.lut_dir, letters)
    print(f"{a.lut_dir}: {len(layouts)} layouts, {len(glyphs)} named glyphs, {len(letters)} latin_sup_ex letters")


if __name__ == "__main__":
    main()
