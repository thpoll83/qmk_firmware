#!/usr/bin/env python3
"""Print the AltGr cells that lang/altgr_use.py asks for and the tables do not have, as an
export for PolyKybdHost/tools/apply_tuner.py:

    python3 gen_altgr_hints.py > hints.txt
    python3 <host>/tools/apply_tuner.py hints.txt --qmk <qmk_firmware>

A cell that already shows the right character stays as it is, with its nudges. The `keep`
languages are left out, and the cells with a reason in legend_os_accept.yaml. The Windows
legend goes into the column, a difference on Linux or macOS into os_legends.yaml. On an OS
without a reference layout the column counts, and the entries that are there stay. A character no font has
gets no hint; --missing lists these.

The cells are a start: look at the keycaps with the tuner afterwards and move what
overlaps. tests/os_layout_rules_test.py fails while this script still has something to print.
"""
import argparse
import collections
import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [LANG, HERE, os.path.join(os.path.dirname(LANG), "dev", "tools")]
import altgr_use  # noqa: E402
import check_glyph_coverage as cover  # noqa: E402
import check_legends_os as legends  # noqa: E402

DEFAULT_OFFSET = (50, 12)         # horizontal, vertical: the tuner's position for a new hint
CATEGORIES = {"letter": altgr_use.is_letter_key, "num": lambda r: len(r) == 4 and r[3].isdigit()}


def category(row):
    return next((c for c, test in CATEGORIES.items() if test(row)), "sym")


class Cells:
    """The text of a new cell for a character."""

    def __init__(self, use):
        named = [(n, int(str(h), 16)) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"] if n in use.names]
        self.fonts = cover.load_font_table()
        # The cell most columns have for the character, else its named glyph
        seen = collections.defaultdict(collections.Counter)
        for cells in use.tabs.values():
            for row, quad in cells.items():
                cell = (list(quad or []) + [None] * 4)[3]
                if row.startswith("KC_") and cell and "\\x19" not in str(cell):
                    seen[legends.norm(legends.text(cell, use.names))][str(cell)] += 1
        self.known = {c: n.most_common(1)[0][0] for c, n in seen.items() if c}
        self.glyph, joined = {}, legends.joined_glyphs()
        for name, cp in named:
            char = joined.get(cp) or chr(use.names[name])
            for key in {unicodedata.normalize("NFD", char), char}:
                if key not in self.glyph or "_DC_" in name:
                    self.glyph[key] = (name, cp)

    def of(self, char):
        """The cell, or None when no font has the character."""
        if legends.norm(char) in self.known:
            return self.known[legends.norm(char)]
        name, cp = self.glyph.get(char) or self.glyph.get(unicodedata.normalize("NFD", char)) or (None, None)
        cps = [cp] if name else [ord(c) for c in unicodedata.normalize("NFC", char)]
        if any(cover.font_for(self.fonts, c) is None for c in cps):
            return None
        return name or char


def plan():
    """({(tag, os or None): {row: cell or None}}, [(tag, os, row, character without a glyph)])"""
    use = altgr_use.Use()
    cells, new, missing = Cells(use), collections.defaultdict(dict), []
    pairs, _ = legends.accepted(legends.load("legend_os_accept.yaml"))
    decided = {c[:3]: p for c, p in pairs.items() if c[3] == "altgr"}
    for tag, column in use.tabs.items():
        hidden = [row for row, v in ((use.over.get(tag) or {}).get("windows") or {}).items() if "altgr" in v]
        if hidden and not use.keep(tag, "windows"):     # it covers the column, where the Windows legend goes
            sys.exit(f"{tag}: move the windows altgr entries of {', '.join(hidden)} in os_legends.yaml to the column")
        targets = {}
        for os_name in altgr_use.SYSTEMS:
            wanted, known = use.wanted(tag, os_name), use.layouts.quads(tag, os_name)
            mine, own = use.drawn(tag, os_name), (use.over.get(tag) or {}).get(os_name) or {}
            if wanted is None and os_name == "windows":
                own = {}
            for row in mine:
                now = own[row]["altgr"] if "altgr" in own.get(row, {}) else (list(column.get(row) or []) + [None] * 4)[3]
                now = now or None
                target = now
                if os_name != "windows" and not known and "altgr" not in own.get(row, {}):
                    target = targets[row]["windows"]        # no reference layout: the column
                if wanted is not None and row in known:
                    want = wanted.get(row, ("", ""))[0]
                    shown = legends.norm(mine[row]["altgr"])
                    if shown and decided.get((tag, os_name, row), [None, None])[1] == mine[row]["altgr"]:
                        pass
                    elif shown and shown in {legends.norm(c) for c in (mine[row]["base"], mine[row]["shift"]) if c}:
                        target = None       # it repeats the legend above it
                    elif not want:
                        target = None
                    elif shown != legends.norm(want):
                        target = cells.of(want)
                        if target is None:
                            missing.append((tag, os_name, row, want))
                targets.setdefault(row, {})[os_name] = target
        for row, per_os in targets.items():
            old = (list(column.get(row) or []) + [None] * 4)[3] or None
            if per_os["windows"] != old:
                new[tag, None][row] = per_os["windows"]
            for os_name in ("linux", "macos"):
                own = ((use.over.get(tag) or {}).get(os_name) or {}).get(row, {})
                now = (own["altgr"] or None) if "altgr" in own else per_os["windows"]
                if per_os[os_name] != now:
                    new[tag, os_name][row] = per_os[os_name]
    return new, missing


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--missing", action="store_true", help="list the characters no font has")
    a = ap.parse_args()
    new, missing = plan()
    if a.missing:
        by = collections.defaultdict(set)
        for tag, os_name, row, char in missing:
            by[char].add(f"{tag} {os_name}")
        for char, where in sorted(by.items(), key=lambda x: -len(x[1])):
            print(char, " ".join(f"U+{ord(c):04X}" for c in char), len(where), ", ".join(sorted(where)[:4]))
        return
    tabs = legends.tables()
    for tag in tabs:
        lines, cats = [], set()
        for os_name in (None, "linux", "macos"):
            for row, cell in new.get((tag, os_name), {}).items():
                lines.append((f"[os {os_name}] " if os_name else "") + f"{row} altgr: {cell or '<drop / empty>'}")
                if cell:
                    cats.add(category(row))
        for cat in sorted(cats):
            at = [(list(tabs[tag].get("{%s.%s}" % (cat, k)) or []) + [None] * 4)[3] for k in ("hoffset", "voffset")]
            if at == [None, None]:
                lines += [f"[offset] {cat} altgr {ax} = {v}" for ax, v in zip("HV", DEFAULT_OFFSET)]
        if lines:
            print(f"=== {tag} ===\n" + "\n".join(lines))


if __name__ == "__main__":
    main()
