#!/usr/bin/env python3
"""Regenerate the REGION_OFFSET / REGION_LANGS tables in lang_layer.c from the
single source of truth (the layout order in lang/lut/key_lut/) + the host region map
(PolyKybdHost/polyhost/services/lang_regions.py). Mirrors the host's stable
grouping: region order = LANG_REGION_ORDER; within a region, sort by country
code then enum (= GET_LANG_LIST) order.

    _gen_region_tables.py            print the C block
    _gen_region_tables.py --write    replace the block in keys_com/lang_layer.c
    _gen_region_tables.py --check    exit 1 when lang_layer.c differs, write nothing

Needs the PolyKybdHost checkout beside this repo, or POLYKYBD_HOST_DIR.
"""
import sys, os
from collections import defaultdict
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import lang_table  # lang/lut/*.yaml, read like the old lang_lut.xlsx  # noqa: E402

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # lang/
# The PolyKybdHost checkout: POLYKYBD_HOST_DIR, else the directory next to this repo.
HOST_DIR = os.environ.get("POLYKYBD_HOST_DIR") or os.path.join(HERE, "..", "..", "..", "..", "PolyKybdHost")
# lang_regions imports polyhost.i18n, so the host root goes on the path as well.
sys.path.insert(0, os.path.abspath(HOST_DIR))
sys.path.insert(0, os.path.join(os.path.abspath(HOST_DIR), "polyhost", "services"))
from lang_regions import LANG_REGION, LANG_REGION_ORDER, LANG_REGION_OVERRIDE, home_country

sh = lang_table.load_workbook()["key_lut"]
langs, i = [], 0
while True:
    v = sh.cell(row=1, column=2 + i * 4).value
    if not v:
        break
    langs.append(v)
    i += 1

def region_of(code):
    if code.replace("-", "") in LANG_REGION_OVERRIDE:
        return LANG_REGION_OVERRIDE[code.replace("-", "")]
    return LANG_REGION.get(home_country(code.replace("-", "")), "Other")

buckets = defaultdict(list)
for idx, code in enumerate(langs):
    buckets[region_of(code)].append((home_country(code.replace("-", "")), idx, code))

SHORT = {"Americas": "Americas", "Europe": "Europe",
         "Middle East & Caucasus": "Middle East & Caucasus", "Africa": "Africa",
         "Asia": "Asia", "Oceania": "Oceania"}

order, offsets, comments = [], [0], []
for region in LANG_REGION_ORDER:
    items = sorted(buckets[region], key=lambda t: (t[0], t[1]))
    codes = [t[2] for t in items]
    idxs = [t[1] for t in items]
    order += idxs
    offsets.append(len(order))
    # wrap the code list as comment lines
    head = f"    // {SHORT[region]} ({len(items)}): "
    pad = "    //" + " " * (len(head) - len("    //"))
    line, lines = head, []
    for j, c in enumerate(codes):
        tok = c + (" " if j < len(codes) - 1 else "")
        if len(line) + len(tok) > 96:
            lines.append(line.rstrip())
            line = pad + tok
        else:
            line += tok
    lines.append(line.rstrip())
    comments.append("\n".join(lines))

# emit C
out = [f"static const uint16_t REGION_OFFSET[NUM_LANG_REGIONS + 1] = {{",
       "    " + ", ".join(str(o) for o in offsets) + ",",
       "};",
       "",
       "static const uint16_t REGION_LANGS[NUM_LANG] = {"]
for r, region in enumerate(LANG_REGION_ORDER):
    out.append(comments[r])
    seg = order[offsets[r]:offsets[r + 1]]
    line = "    "
    for v in seg:
        tok = f"{v:>3}, "
        if len(line) + len(tok) > 84:
            out.append(line.rstrip())
            line = "    "
        line += tok
    out.append(line.rstrip())
out.append("};")
block = "\n".join(out) + "\n"

LAYER_C = os.path.join(HERE, "..", "keys_com", "lang_layer.c")
mode = sys.argv[1] if len(sys.argv) > 1 else ""
if mode in ("--write", "--check"):
    src = open(LAYER_C, encoding="utf-8").read()
    a = src.index("static const uint16_t REGION_OFFSET[")
    b = src.index("};", src.index("static const uint16_t REGION_LANGS[")) + 3
    if mode == "--check":
        if src[a:b] != block:
            sys.exit("keys_com/lang_layer.c: the region tables are out of date; "
                     "run lang/scripts/_gen_region_tables.py --write")
        print("keys_com/lang_layer.c: region tables current")
    else:
        with open(LAYER_C, "w", encoding="utf-8") as fh:
            fh.write(src[:a] + block + src[b:])
        print(f"wrote keys_com/lang_layer.c ({len(order)} languages, offsets {offsets})")
elif mode:
    sys.exit(f"unknown option {mode!r}: use --write or --check")
else:
    sys.stdout.write(block)
    print(f"// total = {len(order)} (NUM_LANG)", file=sys.stderr)
    print(f"// offsets = {offsets}", file=sys.stderr)
