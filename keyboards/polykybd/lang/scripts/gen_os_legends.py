#!/usr/bin/env python3
"""Set the base, Shift and Caps Lock legends to what the reference OS layouts type.

    python3 lang/scripts/gen_os_legends.py                    # what would change
    python3 lang/scripts/gen_os_legends.py --write
    python3 lang/scripts/gen_os_legends.py --write --only nl-NL,fy-NL
    python3 lang/scripts/gen_os_legends.py --missing          # characters without a glyph

Run it after a change of os_layouts.yaml or os_typed.yaml, then dev/scripts/run_cog.sh.
check_legends_os.py finds the same differences in CI; this script corrects them, and
tests/os_layout_rules_test.py fails while it has something to change:

  - a legend that is right stays as it is, with its nudges, and so does every cell with a
    reason in legend_os_accept.yaml;
  - the Windows legend goes into the key_lut column, a difference on Linux or macOS into
    os_legends.yaml;
  - a new cell is the text the same language uses for the character at that level, else the
    most common one of all languages, else the glyph name, else the character;
  - a level that types nothing is blank: a space for the base legend, because an empty base
    takes the whole key from en-US;
  - a Shift legend the key did not have is drawn at rest only for a letter of the language
    that no other key shows; the others show while Shift is held (HINT_HELD, \\x19);
  - a Caps cell is written only where Caps Lock does not type the Shift character.

A character that no font has leaves its cell blank. AltGr hints: gen_altgr_hints.py.
"""
import argparse
import collections
import os
import re
import sys
import unicodedata

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [LANG, HERE, os.path.join(os.path.dirname(LANG), "dev", "tools")]
import check_glyph_coverage as cover  # noqa: E402
import check_legends_os as legends  # noqa: E402
import lut_edit  # noqa: E402

LEVELS = ("base", "shift", "caps")
BLANK = 'U" "'
HELD = 'U"\\x19"'
SCALED = re.compile(r"\\x1[0-9a-cA-C]")          # cells with a size or a rule of their own
OVERRIDES = os.path.join(LANG, "os_legends.yaml")


def quad(cells):
    return [None if c in (None, "") else str(c) for c in (list(cells or []) + [None] * 4)[:4]]


class Cells:
    """The text of a cell for a character."""

    def __init__(self, tabs, over, names):
        self.names, self.fonts = names, cover.load_font_table()
        self.own, self.all = collections.defaultdict(collections.Counter), collections.defaultdict(collections.Counter)
        for tag, cells in tabs.items():
            for row, q in cells.items():
                if row.startswith("KC_"):
                    self._count(tag, row, dict(zip(LEVELS, quad(q))))
            for os_name in legends.SYSTEMS:
                for row, levels in ((over.get(tag) or {}).get(os_name) or {}).items():
                    self._count(tag, row, levels)
        self.glyph = {}
        for name, hexa in legends.load("lut/named_glyphs.yaml")["glyphs"]:
            try:
                cp = int(str(hexa), 16)
            except (TypeError, ValueError):
                continue
            if cover.font_for(self.fonts, cp) is None:
                continue
            for key in {legends.norm(legends.text(name, names)), chr(cp) if cp < 0xE000 or cp >= 0xF900 else None}:
                if key and (key not in self.glyph or "_DC_" in name):
                    self.glyph[key] = name

    def _count(self, tag, row, levels):
        for level in LEVELS:
            cell = levels.get(level)
            if cell in (None, "") or SCALED.search(str(cell)):
                continue
            char = legends.norm(legends.text(cell, self.names))
            if char:
                kind = "shift" if level == "shift" else "base"
                self.own[tag, kind, char][str(cell)] += 1
                self.all[kind, char][str(cell)] += 1

    def of(self, tag, level, char):
        """The cell, or None when no font has the character."""
        char, kind = legends.norm(char), "shift" if level == "shift" else "base"
        if char in legends.INVISIBLE.values():
            return f'U"{char}"' if level == "shift" else f'U"\\x10" U"{char}"'
        other = "base" if kind == "shift" else "shift"
        for seen in (self.own[tag, kind, char], self.all[kind, char]):
            if seen:
                return seen.most_common(1)[0][0]
        if char in self.glyph:
            return self.glyph[char]
        if self.all[other, char]:
            return re.sub(r'^U"(\\[bf]|\\x0[56])+" ', "", self.all[other, char].most_common(1)[0][0])
        if len(char) == 1:
            return char if cover.font_for(self.fonts, ord(char)) is not None else None
        # Signs that stand beside each other (˛´): one glyph per sign. Marks and joined letters
        # need a glyph of their own (fonts.yaml, *Joined_).
        if len(char) == 2 and all(c in self.glyph and unicodedata.category(c)[0] in "LPS" for c in char) \
                and (len(set(char)) == 1 or not any(unicodedata.bidirectional(c) in ("R", "AL") for c in char)):
            return " ".join(self.glyph[c] for c in char)
        return None


class Generator:
    def __init__(self):
        self.contract = legends.load("os_layouts.yaml")["languages"]
        self.typed, self.names = legends.typed_layouts(), legends.names_to_cp()
        self.tabs = legends.tables()
        self.over = {tag: per_os or {} for tag, per_os in legends.load("os_legends.yaml").items()}
        self.writing = legends.load("cldr_writing.yaml")
        self.cells = Cells(self.tabs, self.over, self.names)
        doc = legends.load("legend_os_accept.yaml")
        self.decided, _ = legends.accepted(doc)
        self.missing = []

    def reference(self, tag, os_name):
        ref = (self.contract.get(tag) or {}).get(os_name) or {}
        if ref.get("none") or ref.get("not_compared"):
            return None
        return self.typed[os_name].get(ref.get(legends.REF[os_name]))

    def own(self, tag, os_name, row):
        """The four cells of the language itself on this OS."""
        q = quad(self.tabs[tag].get(row))
        for level, value in (((self.over.get(tag) or {}).get(os_name) or {}).get(row) or {}).items():
            q[legends.CELL[level]] = value or None
        return q

    def drawn(self, tag, os_name):
        return legends.drawn(tag, os_name, self.tabs[tag], self.tabs["en-US"], self.over, self.names)

    def wanted(self, tag, os_name):
        """{row: (base, shift, caps) cells}; None instead of the three when en-US's key is right."""
        data = self.reference(tag, os_name)
        if data is None:
            return None
        mine = self.drawn(tag, os_name)
        data = legends.as_typed(tag, mine, os_name, data)
        off = legends.differences(tag, mine, data["keys"], data.get("caps") or {})
        rtl = tag[:2] in legends.RTL or tag in legends.RTL_TAGS
        letters = set((self.writing.get(tag, {}).get("letters") or "").split())
        shown = {legends.norm(v["base"]) for v in mine.values()}
        out = {}
        for row, levels in off.items():
            levels = {lv for lv, pair in levels.items() if lv != "altgr" and self.decided.get((tag, os_name, row, lv)) != pair}
            if not levels:
                continue
            now = self.own(tag, os_name, row)
            if now[0] is None:                  # drawn as the en-US key: write the whole key
                now = self.own("en-US", os_name, row)
            keys = (list(data["keys"].get(row) or []) + [None] * 2)[:2]
            base, shift = (legends.norm(c.translate(legends.MIRROR) if c and rtl else c) for c in keys)
            on = (data.get("caps") or {}).get(row, keys[0])
            on = [legends.norm(c.translate(legends.MIRROR) if c and rtl else c)
                  for c in (on if isinstance(on, list) else [on])]
            new = list(now[:3])
            if "base" in levels:
                new[0] = self.cell(tag, os_name, row, "base", base) or BLANK
            if "shift" in levels:
                had = legends.norm(mine[row]["shift"])
                new[1] = None if shift in (None, base) else self.cell(tag, os_name, row, "shift", shift)
                if new[1] and had is None and not (shift in letters and shift not in shown):
                    new[1] = f"{HELD} {self.literal(new[1])}"
            # Caps Lock draws the Caps cell, else the Shift legend, else the base legend
            falls = [legends.norm(legends.text(c, self.names)) for c in (new[1], new[0]) if c]
            have = legends.norm(legends.text(now[2], self.names)) if now[2] else None
            if (falls or [None])[0] in on:
                new[2] = None
            elif now[2] is None or have not in on:
                same = next((c for c in (new[0], new[1]) if c and "\\x19" not in c
                             and legends.norm(legends.text(c, self.names)) in on), None)
                new[2] = same or (self.cell(tag, os_name, row, "caps", on[0]) if on[0] else None) or BLANK
            if new != now[:3]:
                out[row] = new
        return out

    def literal(self, cell):
        """A cell as it is written beside another part: a glyph name, or a U"..." literal."""
        if cell in self.names or cell.startswith(('U"', 'u"')) or len(cell.split()) > 1:
            return cell
        return 'U"' + cell + '"'

    def cell(self, tag, os_name, row, level, char):
        if char is None:
            return None
        cell = self.cells.of(tag, level, char)
        if cell is None:
            self.missing.append((tag, os_name, row, level, char))
        return cell

    def language(self, tag):
        """Set the cells of one language. Returns the number of changed rows per OS."""
        count = collections.Counter()
        before = {o: {r: self.own(tag, o, r) for r in self.tabs["en-US"] if r.startswith("KC_")}
                  for o in legends.SYSTEMS}
        want = {o: self.wanted(tag, o) for o in legends.SYSTEMS}
        for row, new in (want["windows"] or {}).items():
            old = quad(self.tabs[tag].get(row))
            win = ((self.over.get(tag) or {}).get("windows") or {}).get(row) or {}
            for level in [lv for lv in win if lv in LEVELS]:
                del win[level]
            self.tabs[tag][row] = [*new, old[3]]
            count["windows"] += 1
        for os_name in ("linux", "macos"):
            for row in before[os_name]:
                column = quad(self.tabs[tag].get(row))
                have = ((self.over.get(tag) or {}).get(os_name) or {}).get(row) or {}
                if want[os_name] is None:       # no reference layout: the column, and what is there
                    target = [have.get(lv, c) or None for lv, c in zip(LEVELS, column)]
                else:
                    target = want[os_name].get(row, before[os_name][row][:3])
                levels = {lv: v or "" for lv, v, c in zip(LEVELS, target, column) if v != c}
                block = self.over.setdefault(tag, {}).setdefault(os_name, {})
                entry = dict(block.get(row) or {})
                fresh = {**levels, **({"altgr": entry["altgr"]} if "altgr" in entry else {})}
                if fresh != entry:
                    count[os_name] += 1
                    if fresh:
                        block[row] = fresh
                    else:
                        block.pop(row, None)
        return count


def write(gen, tags):
    """The changed columns into key_lut, the changed entries into os_legends.yaml. The
    comments of os_legends.yaml stay."""
    names, layouts = lut_edit._key_lut()
    for _, cells in layouts:
        tag = cells["header"][0]
        if tag not in tags:
            continue
        for row, value in gen.tabs[tag].items():
            if row.startswith("KC_") and quad(cells.get(row)) != quad(value):
                old = (list(cells.get(row) or []) + [None] * 4)[:4]
                cells[row] = [o if str(o) == v else int(v) if v and re.fullmatch(r"[1-9]", v) else v
                              for o, v in zip(old, quad(value))]
    lut_edit._save_key_lut(names, layouts)
    with open(OVERRIDES, encoding="utf-8") as f:
        text = f.read()
    text = merge(text, gen.over, tags)
    with open(OVERRIDES, "w", encoding="utf-8") as f:
        f.write(text)


def quoted(v):
    v = str(v)
    return "'" + v.replace("'", "''") + "'" if '"' in v or "\\" in v else '"' + v + '"'


def merge(text, over, tags):
    """`text` of os_legends.yaml with the entries of `over` for these languages."""
    head, blocks = [], []                      # [[tag, [lines]]]
    for line in text.rstrip("\n").split("\n"):
        m = re.match(r"([a-z]{2}-[A-Z]{2}):\s*$", line)
        if m:
            blocks.append([m[1], []])
        (blocks[-1][1] if blocks else head).append(line)
    done = {tag for tag, _ in blocks}
    blocks += [[tag, [f"{tag}:"]] for tag in over if tag in tags and tag not in done]
    out = list(head)
    for tag, lines in blocks:
        out += lines if tag not in tags else language_lines(lines, over.get(tag) or {})
    return re.sub(r"\n{3,}", "\n\n", "\n".join(out)).rstrip("\n") + "\n"


def language_lines(lines, want):
    want = {o: dict(rows) for o, rows in want.items() if rows}
    if not want:
        return []
    out, os_name, left = [], None, {}
    level = {k: i for i, k in enumerate(("base", "shift", "caps", "altgr"))}

    def entry(row, fields):
        return f"    {row}: {{" + ", ".join(f"{k}: {quoted(fields[k])}" for k in sorted(fields, key=level.get)) + "}"

    def flush():
        # New keys go after the last line of the block, before the blank line that ends it
        at = len(out)
        while at and not out[at - 1].strip():
            at -= 1
        out[at:at] = [entry(r, f) for r, f in left.items()]
        left.clear()

    for line in lines:
        m = re.match(r"  (windows|linux|macos):\s*$", line)
        if m:
            flush()
            os_name = m[1]
            left.update(want.pop(os_name, {}))
            out.append(line)
            continue
        m = re.match(r"    (KC_\w+):\s*(\{.*\})\s*(#.*)?$", line)
        if m:
            fields = left.pop(m[1], None)
            if fields is None:
                continue
            old = {k: "" if v is None else str(v) for k, v in (yaml.safe_load(m[2]) or {}).items()}
            line = line if old == fields else entry(m[1], fields) + (f"  {m[3]}" if m[3] else "")
        out.append(line)
    flush()
    at = len(out)
    while at and not out[at - 1].strip():
        at -= 1
    for os_name, rows in want.items():
        new = [f"  {os_name}:", *(entry(r, f) for r, f in rows.items())]
        out[at:at] = new
        at += len(new)
    if out and out[-1].strip():
        out.append("")
    # An OS without entries left: its line goes too
    return [line for line, below in zip(out, out[1:] + [""])
            if not (re.match(r"  (windows|linux|macos):\s*$", line) and not below.startswith("    "))]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--only", help="comma-separated languages")
    ap.add_argument("--write", action="store_true", help="change the tables")
    ap.add_argument("--missing", action="store_true", help="list the characters without a glyph")
    a = ap.parse_args()
    gen = Generator()
    tags = [t for t in gen.tabs if not a.only or t in a.only.split(",")]
    for tag in tags:                            # en-US is the first one: the others inherit it
        count = gen.language(tag)
        if count and not a.missing:
            print(tag, ", ".join(f"{o} {n} keys" for o, n in sorted(count.items())))
    if a.missing:
        by = collections.defaultdict(list)
        for tag, os_name, row, level, char in gen.missing:
            by[char].append(f"{tag} {os_name} {row[3:]} {level}")
        for char, where in sorted(by.items(), key=lambda x: (-len(x[1]), x[0])):
            print(char, " ".join(f"U+{ord(c):04X}" for c in char), len(where), "; ".join(where[:3]))
        return 0
    if a.write:
        write(gen, set(tags))
    return 0


if __name__ == "__main__":
    sys.exit(main())
