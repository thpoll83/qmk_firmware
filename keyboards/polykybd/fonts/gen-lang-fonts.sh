#!/usr/bin/env bash
# Generate the two standalone font headers used by the language-selection layer
# (_LL):
#
#   fonts/flag_fonts.h        country flags (NotoColorEmoji, 28 px)
#   (the tiny language-code label font moved to fonts/gen-status-fonts.sh)
#
# Both are used via dedicated single-font arrays in the keymap (see
# render_lang_flag_key in split72/keymaps/default/keymap.c); they are NOT part of
# fonts.yaml / ALL_FONTS — like the status-OLED fonts they are standalone
# committed headers.  Re-run this only when the language list or the look changes.
#
# Each flag is a two-codepoint regional-indicator pair (e.g. US = U+1F1FA U+1F1F8)
# shaped by HarfBuzz into a single glyph, then mapped to a Private-Use codepoint
# (FLAG_CP_BASE + LANG_* enum index) via fontconvert's -F option, so the firmware
# can address it as one char.
#
# Requirements:
#   * NotoColorEmoji   at fonts/Noto_CEmoji/NotoColorEmoji-Regular.ttf
#   * NotoSans         at fonts/noto-sans/NotoSans-Regular.ttf
#       (both fetched by fonts/dl-fonts.sh)
#   * a fontconvert with -F (sequence base codepoint) support — see AdafruitGFX.
#     For byte-reproducible output use the PINNED build (FreeType 2.13.3 /
#     HarfBuzz 2.6.7); the distro fast-path build differs by ~1px on a few glyphs.
#     Override the binary with $FONTCONVERT.
#
# IMPORTANT: the country list below MUST stay in the same order as
# enum lang_layer in lang/lang_lut.h (LANG_ENUS = 0, LANG_DEDE = 1, ...), so that
# flag codepoint == FLAG_CP_BASE + LANG_* and local_state->lang indexes it.
set -euo pipefail
cd "$(dirname "$0")/.."                       # -> the keyboard directory

FONTCONVERT="${FONTCONVERT:-fontconvert}"
EMOJI="fonts/Noto_CEmoji/NotoColorEmoji-Regular.ttf"
SANS="fonts/noto-sans/NotoSans-Regular.ttf"
FLAG_OUT="fonts/flag_fonts.h"
FLAG_BASE="0xE000"                            # keep in sync with FLAG_CP_BASE in the keymap

# ISO 3166-1 alpha-2 country code per language, in enum lang_layer order.
# DERIVED from the single source of truth, the layout tables in lang/lut/: the
# "YY" part of each "xx-YY" layout code, in layout (= enum) order. Never
# hand-edit this list - add the layout (lang/scripts/lut_edit.py) and re-run.
# Capture the extractor's stdout AND exit status first, so a partial dump
# followed by a Python error fails the whole script instead of silently
# truncating COUNTRIES (which would shift every LANG_* flag off its enum index).
countries="$("${PYTHON:-python3}" - lang <<'PY'
import sys
sys.path.insert(0, sys.argv[1])
import lang_table
sheet = lang_table.load_workbook()["key_lut"]
# A language whose "YY" names its OS keyboard layout rather than a place is filed
# under its home language's country: ja-US (Japanese on a US layout) draws Japan's
# flag, not the US one. Mirrored by LANG_HOME_COUNTRY on the host.
FLAG_ALIAS = {"ja-US": "ja-JP"}
# A language whose flag is no country's flag draws a flag from fonts/custom_flags.py.
# Printed as "*<id>"; the id must be a key of FLAGS there. Mirrored by the host.
CUSTOM_FLAG = {"yi-IL": "yi", "zg-MA": "amazigh", "eo-XW": "esperanto",
               "ut-SY": "ugaritic", "op-IR": "old-persian",
               "fk-SE": "futhark", "gt-UA": "gothic", "og-IE": "ogham",
               "cu-RU": "church-slavonic", "cl-BG": "glagolitic", "cp-EG": "coptic", "ot-TR": "ottoman",
               "ae-IR": "avestan", "ok-MN": "old-turkic", "rv-HU": "old-hungarian", "ec-IT": "old-italic",
               "gk-GE": "khutsuri", "pg-CN": "phags-pa", "mv-IN": "modi", "vq-AL": "vithkuqi"}
i = 0
while True:
    name = sheet.cell(row=1, column=2 + i * 4).value
    if not name:
        break
    if name in CUSTOM_FLAG:
        print("*" + CUSTOM_FLAG[name])
    else:
        print(FLAG_ALIAS.get(name, name).split("-")[1].upper())   # es-MX -> MX, ...
    i += 1
PY
)" || {
    echo "ERROR: could not read the language list from lang/lut/" \
         "(need ${PYTHON:-python3} with PyYAML)." >&2
    exit 1
}
if [ -z "$countries" ]; then
    echo "ERROR: empty language list from lang/lut/" \
         "(need ${PYTHON:-python3} with PyYAML)." >&2
    exit 1
fi
mapfile -t COUNTRIES <<<"$countries"

# Regional-indicator codepoint (hex) for an ASCII A-Z letter.
ri() { printf '%X' "$(( 0x1F1E6 + $(printf '%d' "'$1") - 65 ))"; }

# One glyph per COUNTRY, not per language: 160 languages share 130 flags (six
# Indian, four US, ...), and each glyph is ~400 B of the flags font-pack bundle.
# GLYPH_OF maps every language (enum order) to its glyph index.
#
# ⚠️ The glyph order is APPEND-ONLY, per language set (lang/lang_sets.json): the
# glyphs of set N come after every glyph of sets 1..N-1, so a newer flags bundle
# keeps every glyph an older firmware's LANG_FLAG_GLYPH table points at. Within a
# set: the new countries in first-seen order, then its new drawn flags ("*<id>").
# A drawn flag is rendered as its base country's emoji flag (FLAGS in
# fonts/custom_flags.py) and then overwritten in place by custom_flags.py replace.
# Before set 2 the drawn flags followed ALL emoji flags; for set 1 that is the
# same order, which is why sets 1's glyphs are unchanged.
# The regional flags of lang/regional_flags.yaml come after the drawn flags of the
# set they name. fonts/gen_regional.py does the ordering and applies the "defaults"
# there to GLYPH_OF.
order="$("${PYTHON:-python3}" fonts/gen_regional.py order lang "${COUNTRIES[@]}")" || { echo "ERROR: could not order the flag glyphs" >&2; exit 1; }
read -r -a ENTRIES <<<"$(sed -n 1p <<<"$order")"
read -r -a GLYPH_OF <<<"$(sed -n 2p <<<"$order")"
UNIQUE=()          # every glyph, emoji or drawn, in glyph order
CUSTOM=()          # "<glyph index>:<id>" for each drawn flag
seq=""
for i in "${!ENTRIES[@]}"; do
    e="${ENTRIES[$i]}"
    cc="$e"
    if [[ "$e" == \** ]]; then
        id="${e%%=*}"
        CUSTOM+=("$i:${id#\*}")
        cc="${e##*=}"
    fi
    UNIQUE+=("$cc")
    pair="$(ri "${cc:0:1}") $(ri "${cc:1:1}")"
    seq="${seq:+$seq, }$pair"
done

# ── flags ────────────────────────────────────────────────────────────────────
{
    echo "// Copyright 2025 thpoll83"
    echo "// SPDX-License-Identifier: GPL-2.0-or-later"
    echo "#pragma once"
    echo "// GENERATED by fonts/gen-lang-fonts.sh — do not hand-edit."
    echo "// Language-layer country flags: NotoColorEmoji, rendered at 54 px (taller"
    echo "// than the 40 px keycap) so the keymap can vertically centre + clip them and"
    echo "// have the flag content fill the height.  1 px inner border, Floyd-Steinberg"
    echo "// dither.  One glyph per country: codepoint = ${FLAG_BASE} + glyph index,"
    echo "// and lang_flag_glyph.h maps each LANG_* to its glyph index."
    "$FONTCONVERT" -f"$EMOJI" -s20 -g -r54 -W72 -O1 -Dfs -e-0.10 \
                   -F"$FLAG_BASE" -v_LangFlags_ -S "$seq"
} > "$FLAG_OUT"
if (( ${#CUSTOM[@]} )); then
    "${PYTHON:-python3}" fonts/custom_flags.py replace "$FLAG_OUT" "${CUSTOM[@]}"
fi
echo "wrote $FLAG_OUT ($(grep -c '// seq\[' "$FLAG_OUT") emoji flags, ${#CUSTOM[@]} drawn)"

# Which glyph each language draws, in enum lang_layer order. poly_keymap.c asserts
# the table has NUM_LANG entries, so a language list that moved without a re-run
# fails to compile instead of drawing a neighbour's flag.
INDEX_OUT="fonts/generated/lang_flag_glyph.h"
{
    echo "// Copyright 2026 thpoll83"
    echo "// SPDX-License-Identifier: GPL-2.0-or-later"
    echo "#pragma once"
    echo "// GENERATED by fonts/gen-lang-fonts.sh — do not hand-edit."
    echo "// LANG_* enum index -> flag glyph index in flag_fonts.h (${#UNIQUE[@]} flags"
    echo "// for ${#COUNTRIES[@]} languages, ${#CUSTOM[@]} of them drawn by fonts/custom_flags.py)."
    echo "// Codepoint = ${FLAG_BASE} + this value."
    echo "#include <stdint.h>"
    echo "static const uint16_t LANG_FLAG_GLYPH[${#COUNTRIES[@]}] = {"
    line="   "
    for i in "${!GLYPH_OF[@]}"; do
        line="$line $(printf '%3d' "${GLYPH_OF[$i]}"),"
        if (( (i + 1) % 16 == 0 )); then echo "$line"; line="   "; fi
    done
    [[ "$line" != "   " ]] && echo "$line"
    echo "};"
} > "$INDEX_OUT"
echo "wrote $INDEX_OUT"

# Flag render-settings sidecar for the host font-pack editor: the flag font is
# NOT in fonts.yaml, so generate_fonts.py emits no render record for it.  Without
# this the host can't rebuild a flag (sequence mode + the per-flag regional-
# indicator pair).  Mirrors the fontconvert flags above + the seq.  ⚠ Mirrored
# byte-identically in PolyKybdHost/polyhost/res/fontpack/lang_flags.json (cmp).
FLAGS_JSON="fonts/generated/lang_flags.json"
SEQ="$seq" FLAG_BASE="$FLAG_BASE" CUSTOM="${CUSTOM[*]}" "${PYTHON:-python3}" - "$FLAGS_JSON" <<'PY'
import json, os, sys
seq = os.environ["SEQ"]
rec = {
  "_comment": "Render settings for the language-layer country flag font (fonts/flag_fonts.h, gen-lang-fonts.sh). Mirrored byte-identically in PolyKybdHost/polyhost/res/fontpack/lang_flags.json — keep both in sync (cmp). Lets the host font-pack editor rebuild a single flag: sequence-mode, source NotoColorEmoji, group = cp - seq_first.",
  "seq_first": int(os.environ["FLAG_BASE"], 16),
  "count": len([g for g in seq.split(",") if g.strip()]),
  "source": "Noto_CEmoji/NotoColorEmoji-Regular.ttf",
  "source_file": "NotoColorEmoji-Regular.ttf",
  "size": 20, "grayscale": True, "render_height": 54, "max_width": 72,
  "outline": 1, "dither": "fs", "exposure": -0.1, "composite": False,
  "sequence": seq,
}
custom = [c.split(":", 1) for c in os.environ["CUSTOM"].split()]
if custom:
    # Drawn flags sit INSIDE the sequence, at the glyphs listed here: the sequence
    # holds their base country's flag, which custom_flags.py replaces. The host
    # editor cannot rebuild them from the emoji font.
    rec["custom"] = {"source": "fonts/custom_flags.py", "ids": [i for _g, i in custom],
                     "glyphs": [int(g) for g, _i in custom]}
with open(sys.argv[1], "w") as f:
    f.write(json.dumps(rec, indent=2, ensure_ascii=False) + "\n")
PY
"${PYTHON:-python3}" fonts/gen_regional.py emit "$FLAG_OUT" fonts/generated/lang_regional.h "$FLAGS_JSON"
echo "wrote $FLAGS_JSON and fonts/generated/lang_regional.h"

# ── the ASCII label fonts moved out ──────────────────────────────────────────
# lang_label_font.h (_Tiny_) and util_font.h (_Mid_) used to be generated here.
# They are plain printable-ASCII UI text fonts with nothing language-specific
# about them, and they share their grid-fitting flags with the two status-OLED
# Base fonts, so all four now live together in fonts/gen-status-fonts.sh.
# Re-run THAT script when a UI text font changes; this one only owns the flags.
