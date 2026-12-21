#!/usr/bin/env python3
"""Regional flags and script badges (lang/regional_flags.yaml) for gen-lang-fonts.sh.

    gen_regional.py order LANG_DIR CC [CC ...]
        Print the flag glyph order (line 1: "CC" or "*id=BASE" per glyph) and each
        language's default glyph index (line 2), and write the plan of the regional
        glyphs to fonts/generated/.regional_plan.json for the next step.
    gen_regional.py emit FLAG_FONTS_H LANG_REGIONAL_H FLAGS_JSON
        Write fonts/generated/lang_regional.h and add the "regional" record to
        lang_flags.json. Runs after flag_fonts.h is written: a badge's flag edge is
        read from the glyph.

The CC arguments are the flag of each language in enum order, as gen-lang-fonts.sh
derives them ("*id" for a drawn flag).
"""
import json
import os
import sys

import yaml

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import custom_flags as cf  # noqa: E402

PLAN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "generated", ".regional_plan.json")
MASK_BITS = 64            # cmd 54 and poly_eeconf_t.regional_mask: 8 bytes
BADGE_CROP = {"from": 0, "to": 24, "edge": True}   # a country not in badge_crop
BADGE_MAX_SHOWN = 28      # columns a badge flag may show (2..29 with from 0)
BADGE_TEXT_MAX = 3        # codepoints of a badge letter (base, vowel sign, mark)


def lang_names(lang_dir):
    sys.path.insert(0, lang_dir)
    import lang_table
    sheet = lang_table.load_workbook()["key_lut"]
    names, i = [], 0
    while True:
        name = sheet.cell(row=1, column=2 + i * 4).value
        if not name:
            return names
        names.append(name)
        i += 1


def load(lang_dir):
    with open(os.path.join(lang_dir, "regional_flags.yaml"), encoding="utf-8") as f:
        return yaml.safe_load(f)


def order(lang_dir, countries):
    names = lang_names(lang_dir)
    if len(names) != len(countries):
        sys.exit(f"gen_regional.py: {len(names)} languages, {len(countries)} flags")
    lang_of = {n: i for i, n in enumerate(names)}
    reg = load(lang_dir)
    with open(os.path.join(lang_dir, "lang_sets.json"), encoding="utf-8") as f:
        ends = [s["count"] for s in json.load(f)["sets"]]
    if ends[-1] != len(countries):
        sys.exit(f"lang_sets.json ends at {ends[-1]} languages, the tables have {len(countries)}")

    flags = reg.get("flags") or []
    bits, ids = set(), set()
    for fl in flags:
        fid, bit = fl["id"], fl["bit"]
        if fid in ids or bit in bits:
            sys.exit(f"regional_flags.yaml: id {fid} or bit {bit} is used twice")
        if not 0 <= bit < MASK_BITS:
            sys.exit(f"regional_flags.yaml: bit {bit} of {fid} is outside 0..{MASK_BITS - 1}")
        if ("glyph" in fl) == ("set" in fl):
            sys.exit(f"regional_flags.yaml: {fid} needs either glyph: or set:")
        if "set" in fl and not 1 <= fl["set"] <= len(ends):
            sys.exit(f"regional_flags.yaml: {fid} names set {fl['set']}; there are {len(ends)}")
        if "set" in fl and fid not in cf.FLAGS:
            sys.exit(f"regional_flags.yaml: {fid} has no drawing in fonts/regional_flags.py")
        for lang in fl["langs"]:
            if lang not in lang_of:
                sys.exit(f"regional_flags.yaml: {fid} names {lang}, which is no language")
        ids.add(fid)
        bits.add(bit)

    # The glyph order of gen-lang-fonts.sh, append-only per language set: the new
    # countries of a set, its drawn flags, then the regional flags drawn for it.
    entries, index = [], {}

    def add(key):
        if key not in index:
            index[key] = len(entries)
            entries.append(key)

    start = 0
    for n, end in enumerate(ends, 1):
        chunk = countries[start:end]
        for want_custom in (False, True):
            for cc in chunk:
                if cc.startswith("*") == want_custom:
                    add(cc)
        for fl in flags:
            if fl.get("set") == n:
                add("*" + fl["id"])
        start = end

    def glyph(key, what):
        if key not in index:
            sys.exit(f"regional_flags.yaml: {what} names flag {key}, which no language has")
        return index[key]

    glyph_of = [index[cc] for cc in countries]
    for lang, cc in (reg.get("defaults") or {}).items():
        if lang not in lang_of:
            sys.exit(f"regional_flags.yaml: defaults names {lang}, which is no language")
        glyph_of[lang_of[lang]] = glyph(cc, f"defaults: {lang}")

    regional = []
    for fl in flags:
        g = glyph(fl["glyph"], fl["id"]) if "glyph" in fl else index["*" + fl["id"]]
        for lang in fl["langs"]:
            regional.append({"lang": lang_of[lang], "code": lang, "glyph": g, "bit": fl["bit"]})
    regional.sort(key=lambda r: r["lang"])
    if len({r["lang"] for r in regional}) != len(regional):
        sys.exit("regional_flags.yaml: a language has two regional flags")

    badges = []
    for lang, b in (reg.get("badges") or {}).items():
        if lang not in lang_of:
            sys.exit(f"regional_flags.yaml: badge for {lang}, which is no language")
        text = [ord(c) for c in b["text"]]
        if not 1 <= len(text) <= BADGE_TEXT_MAX:
            sys.exit(f"regional_flags.yaml: the badge of {lang} has {len(text)} codepoints")
        listed = (reg.get("badge_crop") or {}).get(lang.split("-")[1])
        crop = dict(BADGE_CROP) if listed is None else {
            "from": listed["from"], "to": listed["to"], "edge": bool(listed.get("edge", False))}
        shown = crop["to"] - max(crop["from"], 2) + 1
        if not 0 <= crop["from"] < crop["to"] < cf.W or shown > BADGE_MAX_SHOWN:
            sys.exit(f"regional_flags.yaml: badge_crop of {lang}: columns "
                     f"{crop['from']}..{crop['to']} ({shown} shown, at most {BADGE_MAX_SHOWN})")
        badges.append({"lang": lang_of[lang], "code": lang, "text": text,
                       "flag": bool(b.get("flag", True)), "crop": crop,
                       "glyph": glyph_of[lang_of[lang]]})
    badges.sort(key=lambda b: b["lang"])

    os.makedirs(os.path.dirname(PLAN), exist_ok=True)
    with open(PLAN, "w", encoding="utf-8") as f:
        json.dump({"flags": flags, "defaults": reg.get("defaults") or {},
                   "regional": regional, "badges": badges}, f)
    print(" ".join(f"{e}={cf.FLAGS[e[1:]][0]}" if e.startswith("*") else e for e in entries))
    print(" ".join(str(g) for g in glyph_of))


def emit(flag_fonts_h, out_h, flags_json):
    with open(PLAN, encoding="utf-8") as f:
        plan = json.load(f)
    os.remove(PLAN)
    header = open(flag_fonts_h, encoding="utf-8").read()
    lines = [
        "// Copyright 2026 thpoll83",
        "// SPDX-License-Identifier: GPL-2.0-or-later",
        "#pragma once",
        "// GENERATED by fonts/gen-lang-fonts.sh from lang/regional_flags.yaml — do not hand-edit.",
        "// Regional flags: a language draws the glyph of its LANG_REGIONAL entry instead of its",
        "// LANG_FLAG_GLYPH entry while bit `bit` of the regional mask (cmd 54) is set.",
        "// Script badges: the flag's columns flag_from..flag_to and a letter (docs/lang/regional-flags.md).",
        "#include <stdint.h>",
        f"#define LANG_REGIONAL_MASK_BITS {MASK_BITS}",
        f"#define LANG_BADGE_TEXT_MAX {BADGE_TEXT_MAX}",
        "typedef struct { uint16_t lang; uint16_t glyph; uint8_t bit; } lang_regional_t;",
        "// flag_to 0: no flag. edge_top..edge_bottom: the glyph rows of the cloth in",
        "// column flag_to, drawn as the cut edge; edge_bottom 0: no edge.",
        "typedef struct { uint16_t lang; uint8_t flag_from, flag_to, edge_top, edge_bottom; "
        f"uint32_t text[LANG_BADGE_TEXT_MAX + 1]; }} lang_badge_t;",
        "// Sorted by lang.",
        f"static const lang_regional_t LANG_REGIONAL[{len(plan['regional'])}] = {{",
    ]
    for r in plan["regional"]:
        lines.append(f"    {{ {r['lang']:3d}, {r['glyph']:3d}, {r['bit']:2d} }},   // {r['code']}")
    lines.append("};")
    lines.append("// Sorted by lang.")
    lines.append(f"static const lang_badge_t LANG_BADGE[{len(plan['badges'])}] = {{")
    for b in plan["badges"]:
        first = last = top = bot = 0
        if b["flag"]:
            first, last = b["crop"]["from"], b["crop"]["to"]
            if b["crop"]["edge"]:
                px = cf.flag_bits(header, b["glyph"])
                edge = cf._cloth(px, last)
                if edge is None:
                    sys.exit(f"gen_regional.py: the flag of {b['code']} has no cloth in column {last}")
                top, bot = edge
        text = ", ".join(f"0x{c:04X}" for c in b["text"])
        lines.append(f"    {{ {b['lang']:3d}, {first:2d}, {last:2d}, {top:2d}, {bot:2d}, {{ {text}, 0 }} }},   "
                     f"// {b['code']}")
    lines.append("};")
    with open(out_h, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    with open(flags_json, encoding="utf-8") as f:
        rec = json.load(f)
    rec["regional"] = {
        "_comment": "lang/regional_flags.yaml with the glyph of each flag. The host sets "
                    "a flag's bit (cmd 54) only where its block list allows it.",
        "mask_bits": MASK_BITS,
        "flags": [{"id": fl["id"], "bit": fl["bit"],
                   "glyph": next(r["glyph"] for r in plan["regional"] if r["code"] == fl["langs"][0]),
                   "langs": fl["langs"], "block": fl.get("block") or []}
                  for fl in plan["flags"]],
        "defaults": plan["defaults"],
        "badges": {b["code"]: {"text": "".join(chr(c) for c in b["text"]), "flag": b["flag"]}
                   for b in plan["badges"]},
    }
    with open(flags_json, "w", encoding="utf-8") as f:
        f.write(json.dumps(rec, indent=2, ensure_ascii=False) + "\n")


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "order":
        order(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) == 5 and sys.argv[1] == "emit":
        emit(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit(__doc__)
