#!/usr/bin/env python3
"""Check the keycap legends against what the reference OS layout types. Runs in CI.

    python3 lang/scripts/check_legends_os.py                       # every language
    python3 lang/scripts/check_legends_os.py --only cs-CZ,pt-BR
    python3 lang/scripts/check_legends_os.py --review              # the exceptions, oldest first
    python3 lang/scripts/check_legends_os.py --history             # cells that changed back
    python3 lang/scripts/check_legends_os.py --accept rtl-iso-key --only ar-SA

Inputs, all in the repository, so the result depends on nothing else:

  lang/lut/key_lut, lang/os_legends.yaml   what the keyboard draws
  lang/os_layouts.yaml                     the reference layout per language and OS
  lang/os_typed.yaml                       what those layouts type (snapshot_os_layouts.py)
  lang/altgr_digits.py                     the digits the keyboard types itself with AltGr
  lang/legend_os_accept.yaml               the known differences, each under a reason

Compared on Windows, Linux and macOS, for every key the keyboard draws a legend on: the
base and Shift legends, the legend while Caps Lock is on (the Caps cell, or the Shift cell
when that is empty), and the AltGr hint when the key has one (against AltGr or Shift+AltGr;
a character without a hint is no difference: altgr_use.py and its test decide that, and a
character without a shape gets a name on the base and Shift legends only). A
legend on a key that types nothing is a difference too. A Caps Lock difference that only
repeats a base or Shift difference is not listed. An empty base cell takes base, Shift and
Caps from en-US, as translate_keycode() does. Every language is compared unless
os_layouts.yaml says `none` (without `same_as` or `caps_lock`) or `not_compared`.

The same legend: a character without a shape is its sign (ZWNJ, see INVISIBLE); cursor
codes and the dotted circle are dropped, a combined vowel-sign
glyph counts as its sign, a DK_* glyph as its accent, a spacing accent as the combining
one, ~/˜ ^/ˆ °/˚ are equal (docs/lang/dead-keys.md), and right-to-left languages show
brackets mirrored (skill add-polykybd-language).

Exit 1 on a difference that is not listed, on a listed one that is gone or has changed,
on a language without an entry, and on a reason that the maintainer has not confirmed (no
`confirmed` date). There is no list of open cells: a cell is right, or it has a reason.
"""
import argparse
import functools
import os
import re
import subprocess
import sys
import unicodedata

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [LANG]
import altgr_digits  # noqa: E402
from shift_preview import _fold_dead_keys, resolve_cell  # noqa: E402

Loader = getattr(yaml, "CSafeLoader", yaml.SafeLoader)
LEVELS = ("base", "shift", "altgr", "caps")
CELL = {"base": 0, "shift": 1, "caps": 2, "altgr": 3}      # level -> column of a key_lut row
SYSTEMS = ("windows", "linux", "macos")
UNKNOWN = ""                    # a level that is not measured (with_caps_lock())
REF = {"windows": "klid", "linux": "xkb", "macos": "source"}
ACCEPT = os.path.join(LANG, "legend_os_accept.yaml")
# Characters that look the same on a keycap: ʼ (U+02BC) and ’ have one shape in the font.
SAME = str.maketrans({"˜": "~", "ˆ": "^", "˚": "°", "ˉ": "¯", "μ": "µ", "ʼ": "’", "‐": "-", "−": "-",
                      "․": ".", "ˍ": "_"})
# Characters without a shape: the keycap shows their sign in a box (fonts/invisible_signs.py),
# NBSP at U+237D.
INVISIBLE = {"\u200b": "ZWSP", "\u200c": "ZWNJ", "\u200d": "ZWJ", "\u200e": "LRM", "\u200f": "RLM",
             "\u00a0": "NBSP", "\u237d": "NBSP", "\u202f": "NNBSP", "\u2009": "THSP", "\ufe00": "VS1", "\u00ad": "SHY",
             "\u2060": "WJ", "\u061c": "ALM",
             "\u202a": "LRE", "\u202b": "RLE", "\u202c": "PDF", "\u202d": "LRO", "\u202e": "RLO",
             "\u2066": "LRI", "\u2067": "RLI", "\u2068": "FSI", "\u2069": "PDI"}
# Presentation forms, radicals, compatibility jamo and full-width signs are the plain letter
# drawn another way. The rest of NFKC is not used: it would make ² equal 2 and º equal o.
FORMS = re.compile("[\uFB50-\uFDFF\uFE70-\uFEFF\u2F00-\u2FDF\u3130-\u318F\uFF01-\uFF5E]")
ACCENTS = "´`¨¸¯˘˙˝˛ˇ"
SPACE = "␣"                 # a space, for the space bar of the few layouts that type a sign with it
# Rows that are no character keys, and the ISO key beside Enter: it has the key code of the
# backslash key on every OS, so the firmware draws that key's legend on it (legend_row() in
# lang_lut.c).
NOT_COMPARED = {"KC_ENTER", "KC_ESCAPE", "KC_BACKSPACE", "KC_TAB", "KC_NONUS_HASH"}


def load(name):
    with open(os.path.join(LANG, name), encoding="utf-8") as f:
        return yaml.load(f, Loader) or {}


def typed_layouts():
    """What the layouts of os_typed.yaml type with this keyboard. The space bar types a space
    where the file says nothing else."""
    typed = altgr_digits.typed(load("os_typed.yaml"))
    for layouts in typed.values():
        for data in layouts.values():
            data["keys"].setdefault("KC_SPACE", [SPACE, SPACE])
    return typed


def names_to_cp():
    """{glyph name: code point}; a combined sign (DEVA_DC_094C) or a small
    letter (CHEROKEE_SMALL_13A3) is the character itself."""
    out = {}
    for n, h in load("lut/named_glyphs.yaml")["glyphs"]:
        try:
            cp = int(str(h), 16)
        except (TypeError, ValueError):
            continue
        sign = re.search(r"_(?:DC|SMALL)_([0-9A-F]{4,5})$", n)
        out[n] = int(sign[1], 16) if sign and 0xE000 <= cp < 0xF900 else cp
    return out


def text(cell, names):
    if cell is None:
        return None
    if cell == "":
        return ""
    cps = _fold_dead_keys(resolve_cell(cell, names), names)
    if cps is None:
        # Not made of glyph names: the raw text, with the C escapes of a cell (\xb8).
        return re.sub(r"\\x([0-9a-f]{2})", lambda m: chr(int(m[1], 16)), str(cell))
    joined = joined_glyphs()
    return "".join(joined.get(c) or chr(c) for c in cps if c >= 0x20)


@functools.lru_cache(maxsize=None)
def joined_glyphs():
    """{code point of a glyph: the characters it stands for}. The name of the glyph lists them:
    DEVA_CJ_0915_094D_0937 is क्ष."""
    out = {}
    for name, h in load("lut/named_glyphs.yaml")["glyphs"]:
        m = re.search(r"_CJ_([0-9A-F]{4,5}(?:_[0-9A-F]{4,5})+)$", name)
        if m:
            out[int(str(h), 16)] = "".join(chr(int(c, 16)) for c in m[1].split("_"))
    return out


def norm(s):
    if not s:
        return None
    s = FORMS.sub(lambda m: unicodedata.normalize("NFKC", m[0]), s)
    if s in INVISIBLE:
        return INVISIBLE[s]
    if s == "\U0010000A":                   # ICON_SPACE
        return SPACE
    if s == "\U00100027":                   # 英数/かな on ja-JP: the key switches the input
        return None                         # method and types nothing
    s = s.replace("\u25CC", "").translate(SAME)
    s = s.replace("\u0631\u064a\u0627\u0644", "\u0631\u06cc\u0627\u0644")     # ريال, the word that ﷼ stands for
    if s in ACCENTS:
        s = unicodedata.normalize("NFKD", s).strip(" ")
    return unicodedata.normalize("NFC", s).strip(" ") or None      # only the space: U+1680 has a shape


def tables():
    out = {}
    d = os.path.join(LANG, "lut", "key_lut")
    for f in sorted(os.listdir(d)):
        if f[:3].isdigit():
            cells = load(os.path.join("lut", "key_lut", f))["cells"]
            out[cells["header"][0]] = cells
    return out


def right_to_left():
    """The languages written from right to left: most letter keys have a letter of such a
    script. The firmware uses the same rule for a user language (lang_is_rtl())."""
    names, out = names_to_cp(), set()
    for tag, rows in tables().items():
        shown = [text((quad or [None])[0], names) for row, quad in rows.items() if re.fullmatch("KC_[A-Z]", row)]
        rtl = [unicodedata.bidirectional(c[0]) in ("R", "AL") for c in shown if c]
        if sum(rtl) * 2 > len(rtl):
            out.add(tag)
    return out


def drawn(tag, os_name, cells, en, overrides, names):
    """{row: {level: legend}} the keyboard draws for `tag` on `os_name`."""
    def with_os(lang, table, row):
        quad = list(table.get(row) or []) + [None] * 4
        for lv, value in (((overrides.get(lang) or {}).get(os_name) or {}).get(row) or {}).items():
            quad[CELL[lv]] = value or None
        return quad

    out = {}
    for row in en:
        if not row.startswith("KC_") or row in NOT_COMPARED:
            continue
        # The OS entry replaces a cell first; an empty base then takes base and Shift
        # from en-US (lang_cell() and translate_keycode()). AltGr stays the language's.
        own = with_os(tag, cells, row)
        quad = own if own[0] not in (None, "") else with_os("en-US", en, row)
        out[row] = {"base": text(quad[0], names), "shift": text(quad[1], names),
                    "altgr": text(own[3], names),
                    "caps": text(next((c for c in (quad[2], quad[1], quad[0]) if c not in (None, "")), None),
                                 names)}
    return out


def swapped(data):
    """A macOS layout as it types on a keyboard of the other type. macOS swaps the key left
    of 1 and the ISO key beside Shift when it takes a keyboard for an ISO one."""
    def swap(table):
        table = dict(table)
        a, b = table.pop("KC_GRAVE", None), table.pop("KC_NONUS_BACKSLASH", None)
        return {**table, **{k: v for k, v in (("KC_GRAVE", b), ("KC_NONUS_BACKSLASH", a)) if v is not None}}
    return {"keys": swap(data["keys"]), "caps": swap(data.get("caps") or {})}


def with_caps_lock(data):
    """A Windows layout as it types while Caps Lock is on. The dump has no Shift level for
    that: UNKNOWN there."""
    keys = {row: (list(data["keys"].get(row) or []) + [None] * 4)[:4] for row in {**data["keys"], **data["caps"]}}
    return {"keys": {row: [data["caps"].get(row, base), UNKNOWN, altgr, both]
                     for row, (base, _, altgr, both) in keys.items()}, "caps": {}}


def as_typed(tag, os_name, typed, contract):
    """The reference layout as it types on this keyboard, None without one. On macOS that
    depends on the keyboard type chosen there (swapped()): the type whose two keys agree better
    with the Windows layout of the language. On a tie the one that does not type < on the key
    left of 1. That key is never the empty one of the two. The legends have no say in it:
    a wrong legend would confirm itself.

    Two kinds of `none` have measured characters too: `same_as`, those of the layout of another
    system, and `caps_lock`, those of a Windows layout (with_caps_lock())."""
    ref = (contract.get(tag) or {}).get(os_name) or {}
    if ref.get("same_as"):
        return as_typed(tag, ref["same_as"], typed, contract)
    if ref.get("caps_lock"):
        return with_caps_lock(typed["windows"][ref["caps_lock"]])
    data = None if ref.get("none") or ref.get("not_compared") else typed[os_name].get(ref.get(REF[os_name]))
    if os_name != "macos" or not data:
        return data
    win = contract[tag].get("windows") or {}
    windows = typed["windows"].get(win.get("klid") or win.get("caps_lock")) or {"keys": {}}

    def two(layout, row):
        return [norm(c) for c in ((layout["keys"].get(row) or []) + [None] * 2)[:2]]

    def cost(layout):
        left = two(layout, "KC_GRAVE")
        same = sum(a == b is not None for row in ("KC_GRAVE", "KC_NONUS_BACKSLASH")
                   for a, b in zip(two(layout, row), two(windows, row)))
        return not any(left), -same, left[0] == "<"
    return min({"keys": data["keys"], "caps": data.get("caps") or {}}, swapped(data), key=cost)


def differences(tag, mine, keys, caps=None):
    """{row: {level: [what the OS types, what the keyboard draws]}}. A key without a Shift
    legend keeps its base legend while Shift is held, so it is right where Shift types the
    same character or nothing."""
    out = {}
    for row in mine:
        quad = (keys.get(row) or []) + [None] * 4
        have = {lv: norm(mine[row][lv]) for lv in LEVELS}
        for lv, want in (("base", norm(quad[0])), ("shift", norm(quad[1]))):
            if lv == "shift" and (quad[1] is UNKNOWN or have[lv] is None and want == norm(quad[0])):
                continue
            if have[lv] != want:
                out.setdefault(row, {})[lv] = [want, have[lv]]
        # A hint may show both levels ("< «"): each part must be one of them.
        types = {norm(quad[2]), norm(quad[3])}
        if have["altgr"] and not {norm(p) for p in have["altgr"].split()} <= types:
            out.setdefault(row, {})["altgr"] = [norm(quad[2]), have["altgr"]]
        if caps is not None:
            on = norm(caps.get(row, (keys.get(row) or [None])[0]))
            pair = [on, have["caps"]]
            if have["caps"] != on and pair not in (out.get(row) or {}).values():
                out.setdefault(row, {})["caps"] = pair
    return out


def flat(found):
    return {(t, o, r, lv): pair for t, oss in found.items() for o, rows in oss.items()
            for r, lvs in rows.items() for lv, pair in lvs.items()}


def accepted(doc):
    """({cell: pair}, {cell: reason id}); stops on a cell listed twice."""
    pairs, why = {}, {}
    for rid, reason in doc.items():
        if not str(reason.get("why") or "").strip():
            sys.exit(f"legend_os_accept.yaml: {rid} has no `why`")
        for cell, pair in flat(reason.get("cells") or {}).items():
            if cell in pairs:
                sys.exit(f"legend_os_accept.yaml: {' '.join(cell)} is in {why[cell]} and {rid}")
            pairs[cell], why[cell] = pair, rid
    return pairs, why


def write_accept(doc):
    head = ("# Known differences between the keycap legends and the reference OS layout\n"
            "# (os_layouts.yaml): reason -> lang -> os -> key_lut row -> level -> [what the OS\n"
            "# types, what the keyboard draws]; null is no legend.\n"
            "# Every reason is a decision of the maintainer: such a cell is right as it is. Ask before\n"
            "# you add one: CI fails on a reason without `confirmed`, the date the maintainer agreed.\n"
            "# Everything else follows the OS layout. `reviewed` is the last time the reason was\n"
            "# looked at again (--review lists them). lang/scripts/check_legends_os.py checks this file.\n")
    with open(ACCEPT, "w", encoding="utf-8") as f:
        f.write(head + yaml.safe_dump(doc, allow_unicode=True, sort_keys=False, width=110,
                                      default_flow_style=None))


def nest(cells):
    out = {}
    for (t, o, r, lv), pair in sorted(cells.items()):
        out.setdefault(t, {}).setdefault(o, {}).setdefault(r, {})[lv] = pair
    return out


def compare(only=None):
    """(found cells, compared (tag, os) pairs, [not compared], [contract errors])"""
    contract, typed = load("os_layouts.yaml")["languages"], typed_layouts()
    names, tabs, overrides = names_to_cp(), tables(), load("os_legends.yaml")
    found, compared, skipped, errors = {}, set(), [], []
    errors += [f"os_layouts.yaml: {t} is no built-in language" for t in contract if t not in tabs]
    for tag, cells in tabs.items():
        if only and tag not in only:
            continue
        entry = contract.get(tag) or {}
        for os_name in SYSTEMS:
            if not entry.get(os_name):
                errors.append(f"os_layouts.yaml: {tag} has no {os_name} entry")
        for os_name in SYSTEMS:
            ref = entry.get(os_name) or {}
            reason = ref.get("none") or ref.get("not_compared")
            if reason and not (ref.get("same_as") or ref.get("caps_lock")):
                skipped.append((tag, os_name, reason))
                continue
            layout = ref.get(REF[os_name])
            data = as_typed(tag, os_name, typed, contract)
            if not data:
                errors.append(f"os_typed.yaml: no {os_name} layout {layout} ({tag}); run snapshot_os_layouts.py")
                continue
            compared.add((tag, os_name))
            mine = drawn(tag, os_name, cells, tabs["en-US"], overrides, names)
            cells_off = differences(tag, mine, data["keys"], data.get("caps") or {})
            for row, lvs in cells_off.items():
                for lv, pair in lvs.items():
                    found[(tag, os_name, row, lv)] = pair
    return found, compared, skipped, errors


def problems(found, compared, doc, only=None):
    """Lines for every difference that the accept list does not describe exactly."""
    pairs, why = accepted(doc)
    out = []
    for cell, (want, have) in sorted(found.items()):
        if pairs.get(cell) != [want, have]:
            out.append(f"DIFFERS  {' '.join(cell)}: the OS types {want!r}, the keyboard draws {have!r}"
                       + (f" (listed under {why[cell]} as {pairs[cell]})" if cell in pairs else ""))
    for cell in sorted(pairs):
        if (not only or cell[0] in only) and cell not in found:
            out.append(f"GONE     {' '.join(cell)}: delete it from {why[cell]} in legend_os_accept.yaml"
                       + ("" if cell[:2] in compared else " (no longer compared)"))
    out += [f"NOT CONFIRMED  {rid} in legend_os_accept.yaml: ask the maintainer, then add `confirmed: '<date>'`"
            for rid, reason in doc.items() if not reason.get("confirmed")]
    return out


def review(doc):
    """Print every exception with its reason, for a look at whether it still makes sense:
    the unconfirmed ones first, then the one whose last review is the longest ago."""
    def last(reason):
        return str(reason.get("reviewed") or reason.get("confirmed") or "")
    for rid, reason in sorted(doc.items(), key=lambda x: last(x[1])):
        cells = flat(reason.get("cells") or {})
        state = (f"confirmed {reason['confirmed']}" if reason.get("confirmed")
                 else "NOT CONFIRMED by the maintainer")
        if reason.get("reviewed"):
            state += f", reviewed {reason['reviewed']}"
        print(f"{rid}: {state}\n  {reason['why']}")
        for tag, os_name in sorted({c[:2] for c in cells}):
            mine = [(c, p) for c, p in sorted(cells.items()) if c[:2] == (tag, os_name)]
            sample = ", ".join(f"{c[2][3:]} {c[3]} {p[1] or 'nothing'} (types {p[0] or 'nothing'})"
                               for c, p in mine[:3])
            print(f"  {tag} {os_name}, {len(mine)} cells: {sample}")
    return 0


def history():
    """Print each key_lut cell that went back to an earlier value on the main history."""
    def git(*args):
        return subprocess.run(["git", "-C", LANG, *args], capture_output=True, text=True, check=True).stdout
    seen, cells = {}, {}
    log = git("log", "--reverse", "--first-parent", "-m", "--format=%h %ad", "--date=short", "--", "lut/key_lut")
    for commit in dict.fromkeys(log.strip().split("\n")):
        for line in git("ls-tree", "-r", commit.split()[0], "lut/key_lut").strip().split("\n"):
            blob, path = line.split("\t")[0].split()[2], line.split("\t")[1].lower()
            if not path.endswith(".yaml") or seen.get(path) == blob:
                continue
            seen[path] = blob
            table = (yaml.load(git("cat-file", "blob", blob), Loader) or {}).get("cells") or {}
            for row, quad in table.items():
                for lv, i in CELL.items():
                    if row.startswith("KC_"):
                        v = (list(quad or []) + [None] * 4)[i]
                        h = cells.setdefault((table["header"][0], row, lv), [])
                        if not h or h[-1][0] != v:
                            h.append((v, commit))
    back = {c: h for c, h in cells.items() if len({repr(v) for v, _ in h}) < len(h)}
    for c, h in sorted(back.items()):
        print(" ".join(c) + ": " + " -> ".join(f"{v!r} ({commit})" for v, commit in h))
    print(f"{len(back)} cells went back to an earlier value")
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", help="comma-separated languages (table headers, e.g. cs-CZ)")
    ap.add_argument("--accept", metavar="REASON", help="list the new differences under this reason")
    ap.add_argument("--why", help="with --accept: the text of a new reason")
    ap.add_argument("--history", action="store_true", help="list the cells that changed back")
    ap.add_argument("--review", action="store_true", help="list the exceptions, oldest review first")
    a = ap.parse_args()
    if a.history:
        return history()

    only = set(a.only.split(",")) if a.only else None
    found, compared, skipped, errors = compare(only)
    doc = load("legend_os_accept.yaml")
    if a.review:
        return review(doc)
    if a.accept:
        if a.accept not in doc and not a.why:
            sys.exit(f"{a.accept} is a new reason: give its text with --why")
        reason = doc.setdefault(a.accept, {"why": a.why, "cells": {}})
        pairs, _ = accepted(doc)
        new = {c: p for c, p in found.items() if c not in pairs}
        reason["cells"] = nest({**flat(reason.get("cells") or {}), **new})
        write_accept(doc)
        print(f"{len(new)} cells listed under {a.accept}")
        return 0

    lines = errors + problems(found, compared, doc, only)
    _, why = accepted(doc)
    for os_name in SYSTEMS:
        print(f"{os_name}: {sum(1 for _, o in compared if o == os_name)} languages compared, "
              f"{sum(1 for s in skipped if s[1] == os_name)} not (os_layouts.yaml says why)")
    for rid in doc:
        print(f"accepted, {rid}: {sum(1 for r in why.values() if r == rid)} cells")
    print("\n".join(lines) if lines else "OK: every other legend matches its layout")
    return 1 if lines else 0


if __name__ == "__main__":
    sys.exit(main())
