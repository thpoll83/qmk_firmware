#!/usr/bin/env python3
"""Check that each reference layout can type the letters of its language.

    python3 lang/scripts/check_layout_letters.py
    python3 lang/scripts/check_layout_letters.py --windows all.json --macos <dir>

The keycaps show what the layouts of os_layouts.yaml type. This check asks whether that is
the right layout: Windows installs Danish for Faroese, and Danish has no ð. It compares the
letters that CLDR lists for the language (cldr_writing.yaml) with os_typed.yaml. A letter
counts as typed when

  - a key has it, or its capital, at any level;
  - a dead key or a mark and the letter without accent are there (á from ´ and a);
  - all its parts are there (ch, dž).

A letter that no key types must be in layout_lacks.yaml with a reason, else the check
fails. An entry there that is no longer true fails too.

With the dumps of the two systems (snapshot_os_layouts.py says how to make them) it also
names the layouts that can type more of the letters.
"""
import argparse
import collections
import json
import os
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [HERE, LANG]
import check_legends_os as legends  # noqa: E402

# The spacing accent of a dead key -> the mark it adds to a letter
MARK = {"´": "\u0301", "`": "\u0300", "^": "\u0302", "~": "\u0303", "¨": "\u0308", "¯": "\u0304",
        "˘": "\u0306", "˙": "\u0307", "°": "\u030A", "˝": "\u030B", "ˇ": "\u030C", "¸": "\u0327",
        "˛": "\u0328"}
APOSTROPHES = str.maketrans({"ʼ": "'", "ʻ": "'", "’": "'", "‘": "'"})


def typable(texts):
    """The characters, marks and parts that these key texts give."""
    out = set()
    for text in filter(None, texts):
        text = text.removeprefix("DEAD:").translate(APOSTROPHES)
        out |= {text, *text, *unicodedata.normalize("NFD", text)}
    return out | {MARK[c] for c in out if c in MARK}


def lacking(letters, chars):
    def parts(form):
        return all(c in chars or c.upper() in chars for c in form)
    return [w for w in letters
            if not any(x in chars for x in (w.translate(APOSTROPHES), w.upper()))
            and not parts(w.translate(APOSTROPHES)) and not parts(unicodedata.normalize("NFD", w))]


def find():
    """{tag: {os: [letters no key of the reference layout types]}}"""
    contract, typed = legends.load("os_layouts.yaml")["languages"], legends.typed_layouts()
    out = collections.defaultdict(dict)
    for tag, writing in legends.load("cldr_writing.yaml").items():
        letters = (writing.get("letters") or "").split()
        for os_name in legends.SYSTEMS if letters else ():
            ref = (contract.get(tag) or {}).get(os_name) or {}
            layout = typed[os_name].get(ref.get(legends.REF[os_name]))
            if layout is None or ref.get("none") or ref.get("not_compared"):
                continue
            missing = lacking(letters, typable(c for quad in layout["keys"].values() for c in quad))
            if missing:
                out[tag][os_name] = missing
    return dict(out)


def known():
    """{(tag, os): {letter}} of layout_lacks.yaml. Stops on an entry without a reason."""
    out = collections.defaultdict(set)
    for name, reason in legends.load("layout_lacks.yaml").items():
        if not str(reason.get("why") or "").strip():
            sys.exit(f"layout_lacks.yaml: {name} has no `why`")
        for tag, per_os in reason["lacks"].items():
            for os_names, letters in per_os.items():
                for os_name in legends.SYSTEMS if os_names == "all" else os_names.split():
                    out[tag, os_name] |= set(letters.split())
    return out


def problems(found, listed):
    out = []
    for tag, per_os in found.items():
        for os_name, letters in per_os.items():
            new = [w for w in letters if w not in listed.get((tag, os_name), ())]
            if new:
                out.append((tag, os_name, "cannot type", new))
    for (tag, os_name), letters in listed.items():
        gone = sorted(letters - set((found.get(tag) or {}).get(os_name) or ()))
        if gone:
            out.append((tag, os_name, "can type now (remove from layout_lacks.yaml)", gone))
    return out


def others(tag, letters, layouts, missing):
    """The layouts of a dump that type more of the letters, best first."""
    rest = {name: lacking(letters, chars) for name, chars in layouts.items()}
    return sorted((len(r), name) for name, r in rest.items() if len(r) < len(missing))[:4]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--windows", help="all.json of PolyKybdHost scripts/dump_windows_layouts.py")
    ap.add_argument("--macos", help="directory or file of dump_macos_layout.py")
    ap.add_argument("--all", action="store_true", help="also list the known gaps")
    a = ap.parse_args()
    dumps = {}
    if a.windows:
        with open(a.windows, encoding="utf-8") as f:
            dumps["windows"] = {f"{k} {v['name']}": typable(t for lv in v["keys"].values() for t in lv.values())
                                for k, v in json.load(f).items()}
    if a.macos:
        import snapshot_os_layouts as snap
        dumps["macos"] = {name: typable(t for key in keys.values() for lv, t in key.items() if lv not in ("iso", "us"))
                          for name, keys in snap.read_macos(a.macos).items()}
    writing, found = legends.load("cldr_writing.yaml"), find()
    lines = problems(found, {} if a.all else known())
    for tag, os_name, what, letters in lines:
        print(f"{tag} {os_name}: the reference layout {what} {' '.join(letters)}")
        if "cannot" in what:
            best = others(tag, writing[tag]["letters"].split(), dumps.get(os_name, {}), letters)
            print("".join(f"    {name} lacks only {n}\n" for n, name in best), end="")
    if lines and not a.all:
        print("Choose the layout in os_layouts.yaml that types the letters, or give the reason in layout_lacks.yaml.")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
