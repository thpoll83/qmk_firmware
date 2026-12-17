#!/usr/bin/env python3
"""Export the YAML tables in lang/lut/ to a workbook, for editing in a spreadsheet.

    python lang/scripts/yaml_to_xlsx.py /tmp/lang_lut.xlsx
    ... edit in Excel or LibreOffice, save ...
    python lang/scripts/xlsx_to_yaml.py /tmp/lang_lut.xlsx
    git diff lang/lut          # review the change layout by layout

The workbook has the three sheets the tables had before they moved to YAML:
key_lut (column A the row names, then 4 columns per layout), named_glyphs
(NAME, HEX, and the DEC/HEX formulas) and latin_sup_ex (a row of characters per
letter and, below it, their hex code points as formulas). The workbook is not
committed: lang/lut/ is the source.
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
    from openpyxl import Workbook
    src = lang_table.load_workbook(a.lut_dir)
    wb = Workbook()
    wb.remove(wb.active)

    ng = wb.create_sheet("named_glyphs")
    s = src["named_glyphs"]
    for c in range(1, s.max_column + 1):
        ng.cell(row=1, column=c, value=s.cell(row=1, column=c).value)
    for r in range(2, s.max_row + 1):
        ng.cell(row=r, column=1, value=s.cell(row=r, column=1).value)
        ng.cell(row=r, column=2, value=s.cell(row=r, column=2).value)
        if s.cell(row=r, column=2).value is not None:
            ng.cell(row=r, column=3, value=f"=HEX2DEC(B{r})")
            ng.cell(row=r, column=4, value=f"=DEC2HEX(C{r},8)")

    k = wb.create_sheet("key_lut")
    s = src["key_lut"]
    for r in range(1, s.max_row + 1):
        for c in range(1, s.max_column + 1):
            v = s.cell(row=r, column=c).value
            if v is not None:
                # A cell holding just "=" (the equals key) must stay text.
                k.cell(row=r, column=c, value=v).data_type = "s" if isinstance(v, str) else k.cell(row=r, column=c).data_type

    lx = wb.create_sheet("latin_sup_ex")
    s = src["latin_sup_ex"]
    for r in range(1, s.max_row + 1, 2):
        lx.cell(row=r, column=1, value=s.cell(row=r, column=1).value)
        for c in range(2, s.max_column + 1):
            v = s.cell(row=r, column=c).value
            if v is not None:
                lx.cell(row=r, column=c, value=v)
                lx.cell(row=r + 1, column=c, value=f"=DEC2HEX(UNICODE({lang_table.col_letter(c)}{r}))")
    wb.save(a.xlsx)
    print(f"wrote {a.xlsx}")


if __name__ == "__main__":
    main()
