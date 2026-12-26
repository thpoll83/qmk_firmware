"""The language tables in lang/lut/ (YAML), read like the old lang_lut.xlsx.

The cog generators (lang_lut.c/.h, named_glyphs.h, uni.h, keycode_helper.h,
poly_keymap.c, hid_com.c, lang_lut_ext.h) and the tools address the tables by
sheet and cell, as they did through openpyxl:

    wb = lang_table.load_workbook()          # lang/lut/ next to this file
    sheet = wb["key_lut"]
    sheet["B1"].value, sheet.cell(row=2, column=5).value, sheet.max_row

Three sheets:

  key_lut       one file per layout, lang/lut/key_lut/NNN-<code>.yaml (lowercase), NNN being
                the layout's index (its 4-column group). Column A, the row names,
                is lang/lut/key_lut/_rows.yaml. A layout file maps each row name to
                its 4 cells [base, shift, caps, altgr]. Row 1 (layout code, Windows
                LCID) is "header", a row without a name is row<N>, and empty
                rows are left out.
  named_glyphs  lang/lut/named_glyphs.yaml: [NAME, HEX] per row. Columns C
                (decimal) and D (8-digit hex) are computed here, as the workbook's
                formulas did. Its columns E (the character) and F (a distance
                helper) were for people and are not kept.
  latin_sup_ex  lang/lut/latin_sup_ex.yaml: [letter, [variations]] per letter, in
                sheet order. The sheet had two rows per letter: the label and the
                characters, then their hex code points (a formula). Both rows are
                rebuilt here; the per-row Min/Max helper columns are not kept.

Values are the workbook's cached values: str, int or None. To edit in a
spreadsheet, export with scripts/yaml_to_xlsx.py and import the result back with
scripts/xlsx_to_yaml.py.
"""
from __future__ import annotations

import os
import re
import shutil

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LUT_DIR = os.path.join(HERE, "lut")
GROUP = 4          # cells per layout in key_lut: base, shift, caps, altgr

_COORD = re.compile(r"^([A-Z]+)([0-9]+)$")


def col_letter(col: int) -> str:
    s = ""
    while col:
        col, rem = divmod(col - 1, 26)
        s = chr(65 + rem) + s
    return s


def col_index(letters: str) -> int:
    n = 0
    for ch in letters:
        n = n * 26 + (ord(ch) - 64)
    return n


class Cell:
    __slots__ = ("value",)

    def __init__(self, value):
        self.value = value


class Sheet:
    """A read-only grid addressed like an openpyxl worksheet (1-based)."""

    def __init__(self, title: str, cells: dict, max_row: int, max_column: int):
        self.title = title
        self._cells = cells            # {(row, col): value}, no None values
        self.max_row = max_row
        self.max_column = max_column

    def cell(self, row: int, column: int) -> Cell:
        return Cell(self._cells.get((row, column)))

    def __getitem__(self, coord: str) -> Cell:
        m = _COORD.match(coord)
        if not m:
            raise KeyError(coord)
        return self.cell(int(m.group(2)), col_index(m.group(1)))

    def iter_rows(self, min_row=1, max_row=None, min_col=1, max_col=None, values_only=False):
        for r in range(min_row, (max_row or self.max_row) + 1):
            row = [self._cells.get((r, c)) for c in range(min_col, (max_col or self.max_column) + 1)]
            yield tuple(row) if values_only else tuple(Cell(v) for v in row)


class Workbook:
    def __init__(self, sheets: dict):
        self._sheets = sheets
        self.sheetnames = list(sheets)

    def __getitem__(self, name: str) -> Sheet:
        return self._sheets[name]


#: The same data from PyYAML's C reader, 5 times faster; an installation can lack it.
_Loader = getattr(yaml, "CSafeLoader", yaml.SafeLoader)


def _read(path):
    with open(path, encoding="utf-8") as f:
        return yaml.load(f, Loader=_Loader)


def _dump(data, header=None, flow=None) -> str:
    text = yaml.safe_dump(data, allow_unicode=True, sort_keys=False, width=1000, default_flow_style=flow)
    return (header or "") + text


def _write_text(path, text):
    """Write `text` to a temporary file beside `path`, then replace `path` with it,
    so an interrupted write leaves the old file in place."""
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.replace(tmp, path)


def _write(path, data, header=None, flow=None):
    _write_text(path, _dump(data, header, flow))


def layout_files(lut_dir: str = LUT_DIR) -> list:
    d = os.path.join(lut_dir, "key_lut")
    files = sorted(n for n in os.listdir(d) if re.match(r"^[0-9]{3}-.+\.yaml$", n))
    for i, n in enumerate(files):
        if int(n[:3]) != i:
            raise ValueError(f"key_lut layout files must be numbered 000.. without gaps: {n} at index {i}")
    return [os.path.join(d, n) for n in files]


def _row_key(r, name):
    """A layout file's name for row r: "header" for row 1 (the layout code and
    the Windows LCID), column A's name, or row<N> for an unnamed row."""
    if r == 1:
        return "header"
    return name if name is not None else f"row{r}"


def _load_key_lut(lut_dir):
    rows = _read(os.path.join(lut_dir, "key_lut", "_rows.yaml"))
    names = rows["rows"]                    # column A, row 1..max_row (None = no name)
    index = {_row_key(r, name): r for r, name in enumerate(names, start=1)}
    cells = {}
    for r, name in enumerate(names, start=1):
        if name is not None:
            cells[(r, 1)] = name
    files = layout_files(lut_dir)
    for g, path in enumerate(files):
        doc = _read(path)
        col0 = 2 + g * GROUP
        for key, vals in (doc.get("cells") or {}).items():
            if key not in index:
                raise ValueError(f"{os.path.basename(path)}: unknown row {key!r} (not in _rows.yaml)")
            r = index[key]
            for i, v in enumerate(vals):
                if v is not None:
                    cells[(r, col0 + i)] = v
    return Sheet("key_lut", cells, len(names), 1 + GROUP * len(files))


def _load_named_glyphs(lut_dir):
    doc = _read(os.path.join(lut_dir, "named_glyphs.yaml"))
    cells = {}
    for c, v in enumerate(doc["header"], start=1):
        if v is not None:
            cells[(1, c)] = v
    rows = doc["glyphs"]
    decs = []
    for r, (name, hexv) in enumerate(rows, start=2):
        cells[(r, 1)] = name
        cells[(r, 2)] = hexv
        dec = int(str(hexv), 16)
        decs.append(dec)
        cells[(r, 3)] = dec
        cells[(r, 4)] = f"{dec:08X}"
    return Sheet("named_glyphs", cells, len(rows) + 1, len(doc["header"]))


def _load_latin(lut_dir):
    doc = _read(os.path.join(lut_dir, "latin_sup_ex.yaml"))
    cells = {}
    width = 1
    for i, (letter, chars) in enumerate(doc["letters"]):
        r = 1 + 2 * i
        cells[(r, 1)] = letter
        for j, ch in enumerate(chars):
            cells[(r, 2 + j)] = ch
            cells[(r + 1, 2 + j)] = format(ord(str(ch)[0]), "X")     # =DEC2HEX(UNICODE(ch))
        width = max(width, 1 + len(chars))
    return Sheet("latin_sup_ex", cells, 2 * len(doc["letters"]), width)


def load_workbook(lut_dir: str = LUT_DIR) -> Workbook:
    """The three sheets from lang/lut/ (or `lut_dir`)."""
    return Workbook({
        "named_glyphs": _load_named_glyphs(lut_dir),
        "key_lut": _load_key_lut(lut_dir),
        "latin_sup_ex": _load_latin(lut_dir),
    })


# ── writing (xlsx_to_yaml.py, and scripts that change the tables) ────────────

def _slug(code) -> str:
    # File names are lowercase (repo rule); the layout code itself is in the file.
    return re.sub(r"[^a-z0-9_-]+", "_", str(code).lower())


_LAYOUT_HEADER = ("# Keycap legends of one layout: row -> [base, shift, caps, altgr].\n"
                  "# Rows are named in _rows.yaml. lang/lang_table.py documents the format.\n")


def write_key_lut(lut_dir, names, layouts):
    """names: column A for rows 1..N (None for none). layouts: list of 4-column
    groups, each {row number: [4 values]}; row 1 holds the layout code.

    Every file is serialised first and written to key_lut.new/; only then is
    key_lut/ swapped for it. A failure before the swap leaves key_lut/ as it was."""
    files = {"_rows.yaml": _dump(
        {"rows": list(names)},
        "# key_lut column A: one name per row, row 1 first. A layout file names its rows\n"
        "# with these; a row without a name is row<N>. cog reads the settings rows\n"
        "# ({category.name}) until the first row of another kind.\n", flow=False)}
    for g, grid in enumerate(layouts):
        code = (grid.get(1) or [None])[0]
        out = {}
        for r in sorted(grid):
            # "" and an empty cell mean the same to every generator, and a
            # spreadsheet drops "" on save: store both as null.
            vals = [None if v == "" else v for v in grid[r]]
            if all(v is None for v in vals):
                continue
            out[_row_key(r, names[r - 1])] = vals
        files[f"{g:03d}-{_slug(code)}.yaml"] = _dump({"cells": out}, _LAYOUT_HEADER)

    d = os.path.join(lut_dir, "key_lut")
    new, old = d + ".new", d + ".old"
    for stale in (new, old):
        if os.path.isdir(stale):
            shutil.rmtree(stale)
    os.makedirs(new)
    for name, text in files.items():
        with open(os.path.join(new, name), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    if os.path.isdir(d):
        os.rename(d, old)
    os.rename(new, d)
    if os.path.isdir(old):
        shutil.rmtree(old)


def write_named_glyphs(lut_dir, header, glyphs):
    _write(os.path.join(lut_dir, "named_glyphs.yaml"), {"header": list(header), "glyphs": [list(g) for g in glyphs]},
           "# named_glyphs: [NAME, HEX] per glyph. Columns C and D of the old sheet are computed\n"
           "# by lang/lang_table.py.\n")


def write_latin(lut_dir, letters):
    """letters: [(letter, [variation characters]), ...] in sheet order."""
    _write(os.path.join(lut_dir, "latin_sup_ex.yaml"), {"letters": [[l, list(c)] for l, c in letters]},
           "# latin_sup_ex: the accented variations the Intl key cycles through, per letter.\n"
           "# lang/lang_table.py rebuilds the two-row sheet (characters, hex) from this.\n")
