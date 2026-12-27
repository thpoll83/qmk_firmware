#!/usr/bin/env python3
# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Write lang/lang_compact.h: the three legend tables of lang_lut.c without the repeats.

    python3 lang/scripts/gen_compact_lang.py            # write it
    python3 lang/scripts/gen_compact_lang.py --check    # fail when it is out of date

Run it after `cog -r lang/lang_lut.c`. The readable tables stay in lang_lut.c, where the
other tools read them; the firmware compiles the compact ones (lang/README.md).
"""
import os
import re
import sys

LANG = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
SRC = os.path.join(LANG, "lang_lut.c")
OUT = os.path.join(LANG, "lang_compact.h")
VARIANT = {"VAR_SMALL": 0, "VAR_SHIFT": 1, "VAR_CAPS": 2, "VAR_ALTGR": 3}


def cells(line):
    """The comma-separated C expressions of a line; a comma in a string does not split."""
    line = re.sub(r"^\s*/\*.*?\*/", "", line)
    out, cur, i, quoted = [], "", 0, False
    while i < len(line):
        c = line[i]
        if quoted:
            if c == "\\":
                cur += line[i:i + 2]
                i += 2
                continue
            quoted = c != '"'
        elif c == '"':
            quoted = True
        elif line.startswith("/*", i):
            break
        elif c == ",":
            out.append(cur.strip())
            cur, i = "", i + 1
            continue
        cur += c
        i += 1
    if cur.strip():
        out.append(cur.strip())
    return out


def entries(src, declaration):
    """The {...} rows of a generated table, as lists of C expressions."""
    start = src.rindex(declaration)
    rows = []
    for line in src[start:src.index("\n};", start)].split("\n")[1:]:
        text = line.strip()
        assert text.startswith("{"), text
        body = text[1:text.rindex("},")]
        rows.append(cells(body))
    return rows


def plane(src):
    start = src.index("]]]*/", src.index("lang_plane [ALPHA"))
    rows = []
    for line in src[start:src.index("//[[[end]]]", start)].split("\n")[1:]:
        text = line.strip()
        if text.startswith("{/*"):
            rows.append([])
        elif text.startswith("/*"):
            four = cells(text)
            assert len(four) == 4, line
            rows[-1].append(tuple(four))
    assert len({len(r) for r in rows}) == 1
    return rows


def starts(rows, langs):
    count = [0] * (len(langs) + 1)
    for r in rows:
        count[langs[r[0]] + 1] += 1
    for i in range(1, len(count)):
        count[i] += count[i - 1]
    return count


def numbers(name, ctype, dim, values):
    out = [f"static const {ctype} {name}{dim} = {{"]
    for i in range(0, len(values), 16):
        out.append("    " + ", ".join(map(str, values[i:i + 16])) + ",")
    return out + ["};", ""]


def generate(src):
    rows = plane(src)
    tags = []
    for line in src[src.index("{/* KC_A: */"):].split("\n")[1:len(rows[0]) + 1]:
        tags.append("LANG_" + re.match(r"\s*/\*\s*(\S+)", line).group(1).replace("-", "").upper())
    langs = {t: i for i, t in enumerate(tags)}
    text = {"NULL": 0}
    group, column, of_lang = {}, {}, []

    def number(cell):
        return text.setdefault(cell, len(text))

    for lang in range(len(tags)):
        col = tuple(group.setdefault(tuple(number(c) for c in r[lang]), len(group)) for r in rows)
        of_lang.append(column.setdefault(col, len(column)))

    os_rows = entries(src, "static const os_legend_t os_legends[] = {")
    hints = entries(src, "static const shift_altgr_t shift_altgr[] = {")
    packed, last = [], (-1, -1)
    for tag, mask, row, var, cell in os_rows:
        key = int(row) << 2 | VARIANT[var]
        assert (langs[tag], key) >= last, "os_legends is not sorted"
        last = (langs[tag], key)
        packed.append(f"    {{{key}, {mask}, {number(cell)}}},")
    both, last = [], (-1, -1)
    for tag, mask, row, cell in hints:
        key = int(row.split("|")[0])
        assert (langs[tag], key) >= last, "shift_altgr is not sorted"
        last = (langs[tag], key)
        both.append(f"    {{{row}, {mask}, {number(cell)}}},")
    assert len(column) <= 256 and len(group) < 65536 and len(text) < 65536 and len(rows) <= 64

    out = ["// Copyright 2026 thpoll83", "// SPDX-License-Identifier: GPL-2.0-or-later",
           "// clang-format off",
           "// Generated from lang_lut.c by lang/scripts/gen_compact_lang.py. Do not edit.",
           "// Included by lang_lut.c only.", "#pragma once", "",
           f"_Static_assert(NUM_LANG == {len(tags)}, \"run lang/scripts/gen_compact_lang.py\");",
           f"_Static_assert(ALPHA + NUM + ADDITIONAL == {len(rows)}, \"run lang/scripts/gen_compact_lang.py\");", "",
           "// Every legend once; the tables below hold the number. 0 is an empty cell.",
           "static const uint32_t* const legend_text[] = {"]
    out += [f"    {c}," for c in text] + ["};", ""]
    out += ["// The four cells (enum variation_index) of a key; equal keys share one entry.",
            "static const uint16_t legend_group[][4] = {"]
    out += ["    {" + ", ".join(map(str, g)) + "}," for g in group] + ["};", ""]
    out += ["// The group of every key; languages with equal columns share one.",
            "static const uint16_t legend_column[][ALPHA + NUM + ADDITIONAL] = {"]
    out += ["    {" + ", ".join(map(str, c)) + "}," for c in column] + ["};", ""]
    out += numbers("legend_column_of", "uint8_t", "[NUM_LANG]", of_lang)
    out += ["typedef struct {", "    uint8_t  key; // sorted within a language", "    uint8_t  os_mask;",
            "    uint16_t text;", "} compact_legend_t;",
            "_Static_assert(sizeof(compact_legend_t) == 4, \"padding\");", "",
            "// os_legends[]; key = row << 2 | variant.",
            "static const compact_legend_t compact_os[] = {"] + packed + ["};", ""]
    out += numbers("compact_os_start", "uint16_t", "[NUM_LANG + 1]", starts(os_rows, langs))
    out += ["// shift_altgr[]; key = row, | SHIFT_ALTGR_AT_REST.",
            "static const compact_legend_t compact_both[] = {"] + both + ["};", ""]
    out += numbers("compact_both_start", "uint16_t", "[NUM_LANG + 1]", starts(hints, langs))
    return "\n".join(out).rstrip("\n") + "\n"


def main():
    with open(SRC, encoding="utf-8") as f:
        new = generate(f.read())
    if "--check" in sys.argv[1:]:
        with open(OUT, encoding="utf-8") as f:
            if f.read() != new:
                sys.exit("lang/lang_compact.h is out of date: run lang/scripts/gen_compact_lang.py")
        return
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(new)
    print(f"{OUT}: {len(new)} bytes")


if __name__ == "__main__":
    main()
