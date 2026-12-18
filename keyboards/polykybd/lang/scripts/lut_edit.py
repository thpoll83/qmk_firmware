#!/usr/bin/env python3
"""Edit the language tables in lang/lut/ (YAML).

    lut_edit.py add-layouts <spec.json> <code,code,...>
        Append layouts after the last one, from the column generators' JSON
        spec: { code: { row number: [c0, c1, c2, c3] } }, a cell being
        null | ["num", n] | ["str", s]. Row numbers are key_lut rows (_rows.yaml,
        row 1 first). Writes the layout code to the header and, for the codes in
        LCID below, the Windows locale id.
    lut_edit.py set-cell <code|index> <row name|number> <0-3> <value> [num|str]
        Set one cell of one layout: 0 base, 1 shift, 2 caps, 3 altgr. An empty
        value clears the cell.
    lut_edit.py insert-setting <{category.name}> <0-3> <code,code,...> [value]
        Add a settings row at the end of the settings block (the rows named
        {...}; cog reads them until the first other row) and set <value>
        (default 1) in sub-column <0-3> of the listed layouts.
    lut_edit.py add-glyphs <glyphs.json>
        Append [[NAME, HEX], ...] to named_glyphs after the last filled row.
    lut_edit.py add-latin [--dry-run] [--allow-asymmetric] <letter> <char> [...]
        Append Intl-key variations to latin_sup_ex. The table is case-symmetric:
        pass both cases, or --allow-asymmetric.

Every command reads lang/lut/, changes it and writes it back. Then run
dev/scripts/run_cog.sh and check the generated files.
"""
import json
import os
import re
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import lang_table  # noqa: E402

LUT = lang_table.LUT_DIR
LCID = {"en-GB": 2057, "es-MX": 2058, "de-CH": 2055, "fr-BE": 2060, "fr-CA": 3084,
        "th-TH": 1054, "bn-IN": 1093, "te-IN": 1098, "ta-IN": 1097, "zh-HK": 3076}
# LATIN_PICK_MAX in state.h: the picker stores its pick in a 6-bit field.
LATIN_MAX_SLOTS = 64


def die(msg):
    sys.exit(f"lut_edit.py: {msg}")


# ── key_lut as editable data ────────────────────────────────────────────────

def _key_lut():
    """(row names, [(path, {row key: [4 values]})]) of key_lut."""
    names = lang_table._read(os.path.join(LUT, "key_lut", "_rows.yaml"))["rows"]
    layouts = []
    for path in lang_table.layout_files(LUT):
        doc = lang_table._read(path) or {}
        layouts.append((path, dict(doc.get("cells") or {})))
    return names, layouts


def _save_key_lut(names, layouts):
    grids = []
    keys = [lang_table._row_key(r, n) for r, n in enumerate(names, start=1)]
    for _path, cells in layouts:
        unknown = set(cells) - set(keys)
        if unknown:
            die(f"rows not in _rows.yaml: {sorted(unknown)}")
        grids.append({r: list(cells[k]) for r, k in enumerate(keys, start=1) if k in cells})
    lang_table.write_key_lut(LUT, names, grids)


def _layout_index(layouts, ref):
    if re.fullmatch(r"[0-9]+", ref):
        i = int(ref)
        if i >= len(layouts):
            die(f"layout index {i} out of range (0..{len(layouts) - 1})")
        return i
    for i, (_p, cells) in enumerate(layouts):
        if (cells.get("header") or [None])[0] == ref:
            return i
    die(f"no layout {ref!r}")


def _row_key(names, ref):
    if re.fullmatch(r"[0-9]+", ref):
        r = int(ref)
        if not 1 <= r <= len(names):
            die(f"row {r} out of range (1..{len(names)})")
        return lang_table._row_key(r, names[r - 1])
    if ref not in names and ref != "header":
        die(f"no row named {ref!r} in _rows.yaml")
    return ref


def _value(raw, kind):
    if raw == "":
        return None
    if kind == "num":
        try:
            return int(raw)
        except ValueError:
            die(f"not an integer: {raw!r} (pass 'str' as the last argument for text)")
    return raw


def cmd_add_layouts(args):
    if len(args) != 2:
        die("usage: add-layouts <spec.json> <code,code,...>")
    spec = json.load(open(args[0], encoding="utf-8"))
    order = [c for c in args[1].split(",") if c]
    names, layouts = _key_lut()
    have = {(c.get("header") or [None])[0] for _p, c in layouts}
    for code in order:
        if code in have:
            die(f"layout {code} already exists")
        if code not in spec:
            die(f"layout {code} is not in {args[0]}")
        cells = {"header": [code, None, None, LCID.get(code)]}
        for rs, quad in spec[code].items():
            r = int(rs)
            key = lang_table._row_key(r, names[r - 1])
            vals = [None if c is None else (int(c[1]) if c[0] == "num" else c[1]) for c in quad]
            if r == 1:
                vals = [code] + vals[1:]
            cells[key] = vals
        layouts.append((None, cells))
        print(f"{code}: layout {len(layouts) - 1}")
    _save_key_lut(names, layouts)


def cmd_set_cell(args):
    if len(args) not in (4, 5):
        die("usage: set-cell <code|index> <row name|number> <0-3> <value> [num|str]")
    names, layouts = _key_lut()
    i = _layout_index(layouts, args[0])
    key = _row_key(names, args[1])
    sub = int(args[2])
    if not 0 <= sub < lang_table.GROUP:
        die("the sub-column is 0 base, 1 shift, 2 caps or 3 altgr")
    kind = args[4] if len(args) == 5 else "str"
    cells = layouts[i][1]
    quad = list(cells.get(key) or [None] * lang_table.GROUP)
    quad[sub] = _value(args[3], kind)
    if any(v is not None for v in quad):
        cells[key] = quad
    else:
        cells.pop(key, None)
    _save_key_lut(names, layouts)
    print(f"{(cells.get('header') or ['?'])[0]} {key}[{sub}] = {quad[sub]!r}")


def cmd_insert_setting(args):
    if len(args) not in (3, 4):
        die("usage: insert-setting <{category.name}> <0-3> <code,code,...> [value]")
    key, sub = args[0], int(args[1])
    if not re.fullmatch(r"\{[a-z]+\.[a-z0-9_]+\}", key):
        die(f"a settings row is named {{category.name}}, e.g. {{letter.altgrhalf}}: {key!r}")
    names, layouts = _key_lut()
    if key in names:
        die(f"{key} already exists")
    first = next(r for r, n in enumerate(names) if isinstance(n, str) and n.startswith("{"))
    end = first
    while end < len(names) and isinstance(names[end], str) and names[end].startswith("{"):
        end += 1
    # Unnamed rows below are named by number (row<N>): renumber their keys.
    renames = {}
    for r in range(end + 1, len(names) + 1):
        if names[r - 1] is None:
            renames[f"row{r}"] = f"row{r + 1}"
    names.insert(end, key)
    for _p, cells in layouts:
        for old in sorted(renames, key=lambda k: -int(k[3:])):
            if old in cells:
                cells[renames[old]] = cells.pop(old)
    value = _value(args[3] if len(args) == 4 else "1", "num")
    for code in [c for c in args[2].split(",") if c]:
        cells = layouts[_layout_index(layouts, code)][1]
        quad = [None] * lang_table.GROUP
        quad[sub] = value
        cells[key] = quad
    _save_key_lut(names, layouts)
    print(f"{key}: row {end + 1}")


def cmd_add_glyphs(args):
    if len(args) != 1:
        die("usage: add-glyphs <glyphs.json>")
    add = json.load(open(args[0], encoding="utf-8"))
    path = os.path.join(LUT, "named_glyphs.yaml")
    doc = lang_table._read(path)
    glyphs = doc["glyphs"]
    # cog reads until the first blank name: append after the last filled row.
    end = 0
    while end < len(glyphs) and glyphs[end][0] not in (None, "") and glyphs[end][1] not in (None, ""):
        end += 1
    known = {g[0] for g in glyphs[:end]}
    for name, hexv in add:
        if name in known:
            die(f"{name} is already a named glyph")
        int(str(hexv), 16)
        known.add(name)
    glyphs = glyphs[:end] + [[n, str(h)] for n, h in add]
    lang_table.write_named_glyphs(LUT, doc["header"], glyphs)
    print(f"named_glyphs: {len(add)} added, {len(glyphs)} in all")


def cmd_add_latin(args):
    dry = asym = False
    while args and args[0].startswith("--"):
        flag = args.pop(0)
        if flag == "--dry-run":
            dry = True
        elif flag == "--allow-asymmetric":
            asym = True
        else:
            die(f"unknown option {flag}")
    if not args or len(args) % 2:
        die("usage: add-latin [--dry-run] [--allow-asymmetric] <letter> <char> [<letter> <char> ...]")
    pairs = list(zip(args[0::2], args[1::2]))
    path = os.path.join(LUT, "latin_sup_ex.yaml")
    letters = [[l, list(c)] for l, c in lang_table._read(path)["letters"]]
    index = {l: i for i, (l, _c) in enumerate(letters)}
    for letter, ch in pairs:
        if len(ch) != 1:
            die(f"{letter!r}: expected a single character, got {ch!r}")
        if len(letter) != 1 or not letter.isascii() or not letter.isalpha():
            die(f"{letter!r}: expected a single ASCII letter")
        if letter not in index:
            index[letter] = len(letters)
            letters.append([letter, []])
            print(f"{letter}: new row (the letter had no variations before)")
        chars = letters[index[letter]][1]
        if ch in chars:
            die(f"{letter}: {ch!r} is already slot {chars.index(ch)}")
        if len(chars) >= LATIN_MAX_SLOTS:
            die(f"{letter}: row is full, {LATIN_MAX_SLOTS} variations is the ceiling "
                f"(the picker stores its pick in a 6-bit field)")
        chars.append(ch)
        print(f"{letter}: append {ch!r} U+{ord(ch):04X} ({unicodedata.name(ch, '?')}) -> slot {len(chars) - 1}")
    lonely = sorted({l for l, _ in pairs if l.swapcase() not in [x for x, _ in pairs]})
    if lonely and not asym:
        die(f"one-case addition for {', '.join(lonely)}: the table is case-symmetric, "
            f"so pass both cases (or --allow-asymmetric if deliberate)")
    if dry:
        return
    lang_table.write_latin(LUT, letters)


COMMANDS = {"add-layouts": cmd_add_layouts, "set-cell": cmd_set_cell, "insert-setting": cmd_insert_setting,
            "add-glyphs": cmd_add_glyphs, "add-latin": cmd_add_latin}


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if not argv or argv[0] not in COMMANDS:
        sys.exit(__doc__)
    COMMANDS[argv[0]](argv[1:])


if __name__ == "__main__":
    main()
