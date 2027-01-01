#!/usr/bin/env python3
"""Write lang/os_typed.yaml: what each OS layout named in lang/os_layouts.yaml types.

    python3 lang/scripts/snapshot_os_layouts.py --windows windows.json --macos macos.json \\
        --microsoft <dir with default.html and values.html> --host <PolyKybdHost> [--check]

lang/os_layouts.yaml (written by hand) names the reference layout of every language on
every OS. This script reads those layouts from the systems themselves and stores the
characters, so lang/scripts/check_legends_os.py needs no download and runs in CI:

  windows  windows.json: PolyKybdHost scripts/dump_windows_layouts.py, run on Windows
           (it writes all.json with every layout that Windows has);
  macos    the directory with the <name>.json files of dump_macos_layout.py
           com.apple.keylayout, run on a Mac, or one file {name: <name>.json};
  linux    xkb through libxkbcommon, read here.

A dead key counts as its accent. The space bar is stored only where it types something else
than a space without or with Shift; ␣ is the space.

--check writes nothing. It lists what differs from os_typed.yaml and exits 1 then. The
workflow polykybd-os-layouts.yml makes the dumps every month and runs it, so a new version
of a layout does not go unnoticed.

It also checks the contract itself, and stops when it is wrong:

  - a Windows KLID that is not the one Microsoft installs for the language needs a `why`
    (learn.microsoft.com, "Default input locales for Windows language packs");
  - a macOS layout with a PC variant (Hebrew, Hebrew-PC) needs a `why`;
  - the Linux layout must be the one the host app selects;
  - every layout named there, also as `offer`, must exist on that system.

The two Microsoft pages (save them with `curl -L`):
  default.html  .../windows-hardware/manufacture/desktop/default-input-locales-for-windows-language-packs
  values.html   .../windows-hardware/manufacture/desktop/windows-language-pack-default-values
"""
import argparse
import html
import json
import os
import re
import sys
import unicodedata

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [HERE, LANG]
import gen_altgr_levels as gal  # noqa: E402
import lang_sets  # noqa: E402
import check_legends_os as legends  # noqa: E402

CONTRACT = os.path.join(LANG, "os_layouts.yaml")
TYPED = os.path.join(LANG, "os_typed.yaml")
SCRIPTS = ("Latn", "Cyrl", "Arab", "Cans", "Cher")
# Microsoft lists Serbian under both scripts; sr-RS is the Cyrillic table here.
CULTURE = {"sr-RS": "sr-Cyrl-RS", "iu-CA": "iu-Cans-CA", "il-CA": "iu-Cans-CA"}

def table(path):
    s = open(path, encoding="utf-8").read()
    for row in re.findall(r"<tr[^>]*>(.*?)</tr>", s, re.S):
        yield [re.sub(r"\s+", " ", html.unescape(re.sub(r"<[^>]+>", " ", c))).strip()
               for c in re.findall(r"<td[^>]*>(.*?)</td>", row, re.S)]


def microsoft(d):
    """({culture: default KLID}, {KLID: layout name})."""
    names, defaults = {}, {}
    for r in table(os.path.join(d, "values.html")):
        k = next((c for c in r if re.fullmatch(r"(0x)?[0-9A-Fa-f]{8}", c)), None)
        if k and len(r) >= 2:
            names[k[-8:].lower()] = r[0]
    for r in table(os.path.join(d, "default.html")):
        m = len(r) > 1 and re.match(r"([A-Za-z-]+): .*? keyboard \(\w{4}:(\w{8})\)", r[1])
        if m:
            defaults.setdefault(m[1], m[2].lower())
    return defaults, names


def language_tags():
    """{table header "ck-US": language tag "chr-US"} for every built-in language."""
    sets = lang_sets.load()
    codes = lang_sets.codes_of(sets, sets[-1][0])
    return {f"{c[:2]}-{c[2:]}": t for c, t in zip(codes, lang_sets.tags_of())}


def default_klid(head, tag, defaults):
    """The KLID Microsoft installs for a language, or None when it lists none."""
    lang, country = tag.split("-")[0], tag.split("-")[-1]
    for c in [CULTURE.get(head), tag, f"{lang}-{country}"] + [f"{lang}-{s}-{country}" for s in SCRIPTS]:
        if c in defaults:
            return defaults[c]
    return None


# The spacing form of an accent (docs/lang/dead-keys.md), for a dead key that a system
# reports as a combining mark, and the stand-ins of Windows for ˙ and of Greek for ´
SPACING = {"\u0300": "`", "\u0301": "´", "\u0302": "^", "\u0303": "~", "\u0304": "¯", "\u0306": "˘",
           "\u0307": "˙", "\u0308": "¨", "\u030c": "ˇ", "\u0327": "¸", "\u0331": "ˍ", "·": "˙", "΄": "´"}
# Dead keys of Chickasaw that add a line below and an accent above: _´ and _^
TWO_MARKS = ("\u0331\u0301", "\u0331\u0302")


def one_key_compose():
    """{character: text} for the keys that Compose turns into other text: xkb gives the Khmer
    vowel pairs (ុំ) and lam-alef a code point of their own."""
    out = {}
    with open(gal.COMPOSE, encoding="utf-8") as f:
        for line in f:
            m = re.match(r'<U([0-9A-Fa-f]{4,6})>\s*:\s*"([^"]+)"', line)
            if m:
                out[chr(int(m[1], 16))] = m[2]
    return out


# Two Windows layouts type characters as private code points, which only Microsoft's own font
# draws: the keycap shows the character that Unicode has for them. U+EF44 of ADLaM is U+1E944,
# U+EFE0 of Osage is U+104E0. Osage has two more on the J key (U+EEDB, U+EEB3) that no source
# explains: they are left out. {KLID: (first, last, character of the first)}
PRIVATE = {"00140c00": (0xEF00, 0xEF5F, 0x1E900), "00150c00": (0xEFB0, 0xEFFB, 0x104B0)}


def unicode_of(klid, value):
    """The text of a level of a Windows layout, without private code points (PRIVATE)."""
    if klid not in PRIVATE or not value:
        return value
    first, last, start = PRIVATE[klid]
    value = "".join(chr(start + ord(c) - first) if first <= ord(c) <= last else c for c in value)
    return None if any("\ue000" <= c <= "\uf8ff" for c in value) else value


# The Avestan layout of xkb is by Ernst Tremel, and so is the font Ahuramazda, which has four joined
# letters at private code points (https://fontlibrary.org/font/ahuramazda): ah, sha, shc and sht
XKB_PRIVATE = {"\ue100": "\U00010b00\U00010b35", "\ue101": "\U00010b31\U00010b00",
               "\ue102": "\U00010b31\U00010b17", "\ue103": "\U00010b31\U00010b19",
               # af, af(ps), af(uz): 06xx as E6xx. The Afghan locale document has U+E659 for zwarakay
               # (https://www.evertype.com/standards/af/af-locales.pdf), and U+E60B is the afghani on Shift+4
               "\ue60b": "\u060b", "\ue656": "\u0656", "\ue659": "\u0659",
               # in(kan): the place of LLLA in the blocks of Tamil and Malayalam. Kannada has it at U+0CDE
               "\u0cb4": "\u0cde"}
# Characters that Python's tables do not have: U+20C1 is newer, and gj, rr, xh and zh of Vithkuqi are
# only in the proposal of the script (Unicode L2/20-187R2, 6.1 to 6.4). Both have a shape
NAMED = "\u20c1" + "\U0001057b\U0001058b\U00010593\U00010596\U000105a2\U000105b2\U000105ba\U000105bd"


def assigned(value):
    """None for a code point that is no character: xkb has a few private and unassigned ones
    (U+E656, U+0CB4) besides those of XKB_PRIVATE and NAMED."""
    value = XKB_PRIVATE.get(value, value)
    return None if value and value not in NAMED and unicodedata.category(value[0]) in ("Co", "Cn") else value


def typed_text(value):
    """What a level types, or None for nothing: a control character or only spaces. A character
    without a shape (ZWNJ) counts: the keycap has a sign for it (check_legends_os.INVISIBLE)."""
    if not value or not value.strip(" ") or any(unicodedata.category(c) == "Cc" for c in value):
        return None
    return value


def clean(value):
    """The character of a level in a dump; a dead key counts as its accent. A dead key is
    dumped with the space (or the Tibetan tsheg, or a joiner) that made it appear."""
    dead = (value or "").startswith("DEAD:")
    value = typed_text((value or "").removeprefix("DEAD:"))
    if value is None or "\uf8ff" in value:              # Apple's logo
        return None
    if dead:
        value = value.strip("\u00a0\u0f0b\u200d ")
        if unicodedata.category(value[-1:] or " ") != "Mn" or value[0] in "._˛" or value in SPACING or value in TWO_MARKS:
            value = "".join(SPACING.get(c, c) for c in value)
    return gal.nfc(value.strip(" ")) or None


def from_dump(entry, levels):
    """({iso: {level: character}}, {iso: character with Caps Lock}) of one dumped layout.
    `entry` is {iso: {level of the dump: text}}, `levels` its names for gal.LEVELS."""
    layout = {iso: {lv: clean(row.get(name)) for lv, name in zip(gal.LEVELS, levels)}
              for iso, row in entry.items()}
    return layout, {iso: clean(row.get("caps")) for iso, row in entry.items()}


def quads(layout):
    """{key_lut row: [base, shift, altgr, shift+altgr]}, without trailing nulls."""
    out = {}
    for iso, row in gal.ISO_KC.items():
        lv = layout.get(iso) or layout.get("C12" if iso == "BKSL" else iso) or {}
        q = [typed_text(lv.get(x)) for x in gal.LEVELS]
        while q and q[-1] is None:
            q.pop()
        if q:
            out[row] = q
    if space(layout):
        out["KC_SPACE"] = space(layout)
    return out


def space(layout):
    """[base, shift] of the space bar, or None when both type a space."""
    out = [typed_text((layout.get("A03") or {}).get(lv)) or legends.SPACE for lv in ("base", "shift")]
    return None if out == [legends.SPACE] * 2 else out


def caps(layout, locked):
    """{key_lut row: character while Caps Lock is on}, only the keys it changes."""
    out = {}
    for iso, row in gal.ISO_KC.items():
        iso = iso if iso in layout else "C12" if iso == "BKSL" else iso
        if iso in locked:
            on = typed_text(locked[iso])
            if on != typed_text((layout.get(iso) or {}).get("base")):
                out[row] = on
    return out


def read_macos(path):
    """{layout: {iso: {level: text}}} of a file or a directory of dumps."""
    if os.path.isdir(path):
        dumps = {}
        for name in sorted(os.listdir(path)):
            if name.endswith(".json"):
                with open(os.path.join(path, name), encoding="utf-8") as f:
                    dumps[name[:-5]] = json.load(f)
    else:
        with open(path, encoding="utf-8") as f:
            dumps = json.load(f)
    return {name: {key["iso"]: key for key in entry["keys"]} for name, entry in dumps.items()}


def pc_variant(source, macos):
    """The PC variant that Apple has of a layout (Hebrew -> Hebrew-PC, Arabic -> ArabicPC)."""
    return next((n for n in (f"{source}-PC", f"{source}PC") if n in macos), None)


def differences(old, new):
    """A line for every key that types something else in `new` than in `old`."""
    out = []
    for os_name in legends.SYSTEMS:
        a, b = old.get(os_name) or {}, new.get(os_name) or {}
        for lay in sorted(set(a) | set(b)):
            if lay not in a or lay not in b:
                out.append(f"{os_name} {lay}: {'not in os_typed.yaml' if lay not in a else 'no longer there'}")
                continue
            for part in ("keys", "caps"):
                was, now = a[lay].get(part) or {}, b[lay].get(part) or {}
                out += [f"{os_name} {lay} {row}{' caps' if part == 'caps' else ''}: {was.get(row)} -> {now.get(row)}"
                        for row in sorted(set(was) | set(now)) if was.get(row) != now.get(row)]
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--windows", required=True)
    ap.add_argument("--macos", required=True)
    ap.add_argument("--microsoft", help="without it the default layouts are not compared")
    ap.add_argument("--host", required=True)
    ap.add_argument("--check", action="store_true", help="only compare with os_typed.yaml")
    a = ap.parse_args()

    contract = yaml.safe_load(open(CONTRACT, encoding="utf-8"))
    defaults, names = microsoft(a.microsoft) if a.microsoft else ({}, {})
    pick, xkb = gal.linux_picker(a.host), gal.Xkb()
    with open(a.windows, encoding="utf-8") as f:
        windows = json.load(f)
    macos = read_macos(a.macos)
    compose = one_key_compose()
    errors, typed = [], {"windows": {}, "linux": {}, "macos": {}}
    for head, tag in language_tags().items():
        entry = contract["languages"].get(head) or {}
        win = entry.get("windows") or {}
        want = default_klid(head, tag, defaults)
        klid = win.get("klid")
        if want and klid != want and not (win.get("why") or win.get("none")):
            errors.append(f"{head}: Microsoft installs {want} ({names.get(want)}), the contract says "
                          f"{klid} without a `why`")
        if klid in windows:
            entry_keys = windows[klid]["keys"]
            entry_keys = {iso: {lv: unicode_of(klid, c) for lv, c in row.items()} for iso, row in entry_keys.items()}
            lay, on = from_dump(entry_keys, gal.LEVELS)
            typed["windows"][klid] = {"name": windows[klid]["name"], "keys": quads(lay), "caps": caps(lay, on)}
        mac = entry.get("macos") or {}
        source = mac.get("source")
        if source in macos:
            lay, on = from_dump(macos[source], ("base", "shift", "option", "shift+option"))
            typed["macos"][source] = {"keys": quads(lay), "caps": caps(lay, on)}
        for os_name, have, named in (("windows", windows, (klid, win.get("offer"))),
                                     ("macos", macos, (source, mac.get("offer")))):
            errors += [f"{head}: {os_name} has no layout {n}" for n in named if n and n not in have]
        if source and pc_variant(source, macos) and not mac.get("why"):
            errors.append(f"{head}: Apple has the PC variant {pc_variant(source, macos)} of {source}")
        lin = entry.get("linux") or {}
        picked = pick(head)
        picked = picked and f"{picked[0]}({picked[1]})" if picked and picked[1] else (picked and picked[0])
        if "none" in lin:
            picked = None                  # the host offers to install a layout or types itself
        if lin.get("xkb") != picked:
            errors.append(f"{head}: the host selects xkb {picked}, the contract says {lin.get('xkb')}")
        if picked and picked not in typed["linux"]:
            name = re.fullmatch(r"(\w+)(?:\((.*)\))?", picked).groups()
            lay = {iso: {lv: assigned(compose.get(c, c)) for lv, c in levels.items()}
                   for iso, levels in xkb.layout(*name).items()}
            # libxkbcommon 1.6 makes a key code without a character of µ and Caps Lock
            locked = {iso: compose.get(c, c) for iso, c in xkb.caps(*name).items()}
            on = {row: c for row, c in caps(lay, locked).items() if c}
            typed["linux"][picked] = {"keys": quads(lay), "caps": on}
    if errors:
        sys.exit("\n".join(errors))
    if a.check:
        with open(TYPED, encoding="utf-8") as f:
            lines = differences(yaml.load(f, legends.Loader), typed)
        print("\n".join(lines) or "every layout types what os_typed.yaml says")
        return 1 if lines else 0
    with open(TYPED, "w", encoding="utf-8") as f:
        f.write("# What the OS layouts named in os_layouts.yaml type: key_lut row ->\n"
                "# [base, shift, altgr, shift+altgr], trailing empty levels left out;\n"
                "# caps: the character while Caps Lock is on, only for the keys it changes.\n"
                "# Written by lang/scripts/snapshot_os_layouts.py; do not edit by hand.\n")
        for os_name in typed:
            f.write(f"{os_name}:\n")
            for lay, d in sorted(typed[os_name].items()):
                f.write(f"  {lay!r}:\n".replace("'", '"'))
                if d.get("name"):
                    f.write(f"    name: {yaml_str(d['name'])}\n")
                f.write("    keys:\n")
                for row, q in d["keys"].items():
                    f.write(f"      {row}: [{', '.join('null' if c is None else yaml_str(c) for c in q)}]\n")
                if d["caps"]:
                    f.write("    caps: {" + ", ".join(
                        f"{r}: {'null' if c is None else yaml_str(c)}" for r, c in d["caps"].items()) + "}\n")
    print(f"wrote {TYPED}: " + ", ".join(f"{len(d)} {os_name}" for os_name, d in typed.items()) + " layouts")
    return 0


def yaml_str(s):
    s = s.replace("\\", "\\\\").replace('"', '\\"')
    return '"' + "".join(f"\\u{ord(c):04X}" if c in legends.INVISIBLE else c for c in s) + '"'


if __name__ == "__main__":
    sys.exit(main())
