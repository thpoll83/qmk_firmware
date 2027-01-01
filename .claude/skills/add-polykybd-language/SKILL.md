---
name: add-polykybd-language
description: Add one or more keyboard-language layouts to the PolyKybd firmware (a new `xx-YY` entry in the per-keycap display LUT) end to end — pick fold/clone/new-mapping, build the key column from xkb, handle fonts & named glyphs, re-cog the generated files, rebuild the region tables + flags, wire the host (folds, frozen index table), build, and verify the keycaps with oled_preview.py. Use when asked to "add a language / layout" (e.g. Pashto, Cherokee, Basque), "support xx-YY", implement a FUTURE_LANGUAGES candidate, or extend the language picker.
---

# Add a PolyKybd language layout

PolyKybd **relabels keycaps** for the selected layout; the **OS generates the
characters**. So a layout = (1) a per-key codepoint map shown on the OLEDs, (2) a
font that can render those codepoints, (3) a host hint that switches the OS input
source. The firmware never composes characters and needs no IME.

Repos (siblings): `qmk_firmware/` (firmware + LUT), `PolyKybdHost/` (host +
`tools/oled_preview.py`), `polykybd-ctnd/` (HIL rig). All PolyKybd lang files live
under `qmk_firmware/keyboards/polykybd/` (called **PK/** below).
Authoritative deep-dive: `PK/docs/lang/future-languages.md` (read it first).

## 0. Toolchain (once per container)

```bash
python3 -m venv /tmp/pkvenv && /tmp/pkvenv/bin/pip -q install cogapp pyyaml qmk fonttools pillow
sudo apt-get install -y gcc-arm-none-eabi binutils-arm-none-eabi
# submodules for a build: make git-submodule  (need lib/{chibios,chibios-contrib,pico-sdk,printf,lufa};
#   note lib/printf header is at lib/printf/src/printf/printf.h)
# pinned fontconvert (only if a NEW font/flag is involved): build Adafruit-GFX-Library/fontconvert
#   (FreeType 2.13.3 / HarfBuzz 2.6.7) -> /tmp/fontconvert_pinned. Byte-repro requires it.
```

## 1. Classify each language (this decides the work)

| Kind | When | Cost |
|---|---|---|
| **fold** | OS layout is plain US-QWERTY (Indonesian, phonetic-IME langs) | empty key column → en-US fallback; host fold `xx=us` |
| **clone** | distinct layout identical to one already present (Basque↔es-ES, latam variants) | `clone_col()` of the source column; inherits AltGr legends |
| **clone + override** | a base layout + a few extra AltGr letters (Welsh, Irish, Maltese) | clone + per-key overrides |
| **new mapping** | genuinely different keymap / new script (Sami, Pashto, Inuktitut) | transcribe from xkb; maybe a new font |

Rule of thumb: **identical keymap → fold; different keymap → its own column.**

## 2. Get the layout data (be authoritative)

- **xkb is ground truth**: `/usr/share/X11/xkb/symbols/<file>`, variant via
  `awk '/xkb_symbols "<variant>"/{f=1} f{print} /^};/{if(f)exit}' <file>`.
  Examples used: `af(ps)` Pashto, `ca(ike)` Inuktitut, `no(smi)` Sami,
  `ir(ku_ara)` Sorani, `mt`/`ie`/`gb`/`ch`/`latam`.
- **⚠️ Platform caveat — xkb = Linux, matches Windows, but NOT macOS at AltGr.**
  Verified 2026-06-11 (de/fr/es vs CLDR): xkb **level-3 ≡ Windows AltGr exactly**
  (0 diffs), so AltGr legends from xkb are right on Linux *and* Windows. **macOS
  Option diverges almost completely** (de 8/11, fr 18/20, es 7/7 keys differ — it
  yields typographic/math glyphs ∞ … ‹ ¶ ª, a different layer). Base/Shift are
  platform-consistent; only the AltGr **hint** is macOS-wrong, and the firmware
  carries one legend set (no per-platform switch) — so treat AltGr as
  **Linux/Windows-canonical**. To check a locale cross-platform, diff against CLDR
  `keyboards/{windows,osx}/<loc>-t-k0-{windows,osx}.xml` (release-42; the `altR`
  keyMap and the bare-`opt` keyMap).
  ⚠️ **A CLDR `-windows` file is not always the layout Windows installs.** `pl` is
  Polish (214), KLID 00010415; Windows installs Polish (Programmers), 00000415, which
  is also xkb `pl` and Apple Polish Pro. The audit of 2026-12 trusted CLDR and kept
  pl-PL on 214 until the maintainer asked why the keycaps did not match. Check the
  locale's default input profile (the host's native path uses KLID `f"{lcid:08x}"`)
  before you take a CLDR file as the Windows truth.
- Resolve named keysyms with `/usr/include/X11/keysymdef.h` (`Arabic_dad` →
  `/* U+0636 */`). `0x100xxxx` literals = `U+xxxx`. `Uxxxx` keysyms = `U+xxxx`.
  ⚠️ **Deprecated keysyms have NO `U+` comment — resolve by keysym *value*, not
  name.** `Arabic_heh` is `0x05e7 /* deprecated */`; the `U+0647` comment lives on
  its alias `Arabic_ha` (same `0x05e7`). A name-only resolver returns None and
  *silently drops the key* (this is why ps-AF key I showed the en-US `i` instead of
  ه). Build `ks→cp` from the commented entries, then look the name's value up there.
  Re-audit any Arabic-script layout that places ه via `Arabic_heh` (ar-*, fa-IR, ku-IQ).
- **No xkb layout** (Cherokee, Cree): use the script's standard syllabary
  arrangement and say so — the user verifies on hardware.
- **Protocol codes are fixed 2+2 chars.** ISO-639-2/3 languages need a 2-char
  **pseudo-code** stored verbatim (Hawaiian `hw`, Nahuatl `nh`, Cherokee `ck`,
  Sorani `ku-IQ`). Country = ISO 3166-1 alpha-2.
  About 400 letter pairs are free (`PK/docs/lang/future-languages.md` → *Room left for
  languages*). The country must be in `COUNTRY_CODES` of `lang/iso_lang_country.py`: a host drops
  the whole list when it does not know one country.

## 3. Write the column generator

Add `PK/lang/_gen_<batch>_cols.py` modelled on the existing ones
(`lang/scripts/_gen_euam_cols.py`, `lang/scripts/_gen_world_cols.py`). Each language = `{row: [VAR_SMALL,
VAR_SHIFT, VAR_CAPS, VAR_ALTGR]}`; rows 2–55 = keys (`KC_A`=2 … `KC_Z`=27,
`KC_1..0`=28..37, plus the punctuation rows), rows 56–64 = settings
(letter/num/sym h/v offsets, then `{letter|num|sym.altgrhalf}` at rows **62–64**). Cell =
`None | ["num",n] | ["str",token]`. Helpers:
`clone_col(sheet, langs, src)` copies a source column incl. settings; overlay a
dict of per-key overrides on top.

Output `/tmp/<batch>_cols.json` (the column spec) and `/tmp/<batch>_named.json`
(new named glyphs `[[NAME, HEXCP], …]`).

⚠️ **`{letter|num|sym.altgrhalf}` (rows 62–64) is a per-layout, per-category opt-in,
and blank is the right default.** Put `1` in the **VAR_ALTGR** sub-column when the
script's glyphs fill the keycap — every Arabic-script and Indic layout does, for
`letter` — and that category's AltGr hint is then drawn at half size so it reads as
subordinate. Only the `letter` row is set today. A blank cell
means full size, so a new language is safe either way. It is a *layout* judgement,
not a glyph measurement: AltGr ink height is the same on Latin and Arabic (median
21 vs 20 px), which is exactly why this is data and not a threshold in the C.
`lang/scripts/lut_edit.py insert-setting` is what adds a settings row in the first place —
they must stay contiguous from 56, so a new one is INSERTED, not appended.

### Cell semantics (cog `make_key`)
A cell becomes a C token: starts with `u"` **or** is a name in the `named_glyphs`
table **or** has multiple space-separated tokens → emitted verbatim (`u"`→`U"`);
else wrapped `U"<cell>"`; empty → `NULL`.

### Two traps that cost real iterations
- **NULL-base fallback**: a key with a NULL `VAR_SMALL` draws en-US's base, Shift
  and Caps legends (`translate_keycode()` switches the whole lookup to en-US). Any
  key with its own Shift or Caps legend **must** also set a base. The AltGr cell is
  the exception: `translate_keycode_only_altgr()` shows the language's AltGr cell
  whatever the base, so an AltGr-only row (`KC_1: [null, null, null,
  SUPER_SCRIPT_1]`) is fine and common.
- **AltGr letter voffset / descenders**: the `_SupAndExtA_`/`_LatinExtB_`/
  `_LatinExtAdd_` fonts have `yAdvance` 44 vs the base 40, so AltGr previews draw
  ~4 px low (oled_preview models this as `gy += yAdvance - base_yAdvance`). On the
  40 px panel: pure accent vowels (á à) clear it at **voffset 9**, but
  **descenders/ogoneks (ŷ ỹ ą ę į ǫ, q, y) bottom at y≈42–43**. **Always measure
  with oled_preview `--overshoot` (§9).** Never raise `VAR_SMALL` to make room —
  it clips the active glyph.
- **`\f` per-glyph nudge — the preferred clip fix.** A form-feed (`0x0C`) in a
  cell moves the cursor **up 2 px**, so `u"\f\f" MICRO_SIGN` lifts µ 4 px while
  leaving the rest of the category untouched — how de-DE (µ ¶) and he-IL (the
  Hebrew points) keep tall AltGr glyphs on-panel. Prefer this per-glyph fix over a
  category voffset drop when only one or two glyphs spill (µ ¶ ç, Arabic چ پ ژ,
  archaic Georgian, accented descenders). It composes with a named glyph (a
  multi-token cell). The **standard AltGr V-offset is 12** (13 lands the baseline
  of the 44 px-`yAdvance` fonts exactly on the 40 px edge → a 1 px clip); a few
  letter categories sit at 9. Reserve a category-wide drop for when *most* of the
  column clips.
  ⚠️ A fast analytical (bbox) clip-scan does **not** model `\f` cursor lifts, so it
  over-reports already-nudged cells — only a real pixel render (`--overshoot`) is truth.
- **`HINT_3Q` (`\x1B`) for a glyph too tall for any nudge**: it draws the following
  text glyphs at 3/4 size (bo-CN, dz-BT, he-IL and yi-IL use it). Put it after the nudges, right
  before the glyph.
- **Full 2px nudge set: `\f` up / `\x05` down / `\b` left / `\x06` right** (firmware
  `disp_array.c` draw+bounds, mirrored in `oled_preview`). For non-trivial per-key
  placement (Arabic/Indic, where base+Shift+AltGr crowd a 72px keycap), don't
  hand-count escapes — use the **interactive keycap tuner**:
  `PolyKybdHost/tools/gen_keycap_tuner.py --lang xx-YY` emits an offline HTML that
  renders firmware-identically, nudges each glyph, flags clip/overlap live, and
  exports the cells + offsets (see `PolyKybdHost/tools/KEYCAP_TUNER.md`).

## 4. Fonts & named glyphs

- **Glyph already renderable?** Check the `fonts.yaml` ranges + `named_glyphs.h`.
  Latin-1 + Latin Ext-A (`_SupAndExtA_` 0xA1–0x17E) and Ext-B (`_LatinExtB_`
  0x180–0x24F) are present → most European Latin needs **0 new font work**, just a
  named-glyph row if the name is missing.
- **Extending an existing script** (Pashto→Arabic, Sorani): add a small font
  *entry* to that category in `fonts.yaml` covering only the missing codepoints
  (model: `_Sorani_`, `_PerArab_`), then `generate_fonts.py --only arabic`.
- **New script** (Cherokee, Inuktitut/Cree): download the Noto source
  (`fonts/dl-fonts.sh` pattern, `google/fonts/main/ofl/...`), verify coverage with
  `fonttools` `getBestCmap()`, add a `sources:` entry + a new `categories:` block
  + a font entry. **A new category must appear in the ALL_FONTS index
  (`gfx_used_fonts.h`)** — `--only` skips the index, so either do a full
  `generate_fonts.py` run (needs all source fonts) or add the `#include` +
  `&Font` pointer to `gfx_used_fonts.h` by hand.
  ⚠️ **Symptom of forgetting: a whole script renders blank.** The font is generated
  but unreachable, and the lookup instead matches an *earlier* font whose contiguous
  range spans those codepoints as empty `0x0` gap-glyphs (every Pashto letter hid
  behind `_PerArab_`'s `0x679..0x6f9` span). `kdisp_write_gfx_char` now *skips* an
  empty gap-glyph (`w=0,h=0,xAdvance=0`) so a later real font wins — but the entry
  must still be in the index, or there's no later font to find.
- **Byte-repro**: regenerate with `/tmp/fontconvert_pinned` and the canonical
  source font; the diff on an existing header should be **only** your new block.
- ⚠️ **Run `python3 keyboards/polykybd/dev/tools/check_glyph_coverage.py` after the
  re-cog.** It checks every codepoint of every LUT column against the fonts and exits 1
  on a gap. A gap draws `'!'` on the keycap (before #329 it HardFaulted the master), and
  CI fails the PR on it. A `latin` gap is the cheap fix: add the codepoint to a resident
  `latin` entry in `fonts.yaml`, which needs no `.plyf` reship.
  Many small glyph names → auto-generate them (`[[f"CHEROKEE_{cp:04X}",
  f"{cp:04X}"] for cp in …]`, like the Ethiopic set).

## 5. Apply to the tables in `lang/lut/`

The layouts are YAML files, one per layout (`lang/lut/key_lut/NNN-<code>.yaml`);
`lang/lang_table.py` reads them for cog. Append the batch with `lut_edit.py`:

```bash
cd PK/lang
/tmp/pkvenv/bin/python scripts/_gen_<batch>_cols.py        # -> /tmp/<batch>_{cols,named}.json
/tmp/pkvenv/bin/python scripts/lut_edit.py add-glyphs  /tmp/<batch>_named.json
/tmp/pkvenv/bin/python scripts/lut_edit.py add-layouts /tmp/<batch>_cols.json <comma,sep,order>
```
To *modify* an appended layout, edit its YAML file or use `lut_edit.py set-cell`.
To re-run a generator from scratch, delete the batch's layout files first
(`git checkout -- lut/` restores the committed state; `git clean -n lut/` lists the
new files). `git diff lut/` shows every changed cell.

## 5b. What each system types, AltGr hints, dead keys

A keycap shows what the reference layout of its language types on Windows, Linux and macOS. The
column in `key_lut` is only the default; the data files below hold the rest. Sets 10 to 15
(2026-12, 53 languages) used this order. Run everything from `PK/`:

1. **`lang/cldr_writing.yaml`**: the letters, quotation marks and currency of the language. Add
   the entry before you run cog. `gen_cldr_writing.py` writes it when CLDR has the language.
2. **`lang/os_layouts.yaml`**: the reference layout per system (Windows KLID, xkb layout, Apple
   source). A system without one gets `none: <reason>`, and when the characters of another system
   are to be shown there, `same_as: <system>`. Then run `snapshot_os_layouts.py` for `os_typed.yaml`.
3. `gen_os_legends.py --missing` lists the characters without a glyph: add the fonts and named
   glyphs first (§4). Then `gen_os_legends.py --write` writes `os_legends.yaml`.
4. **AltGr hints**: `gen_altgr_hints.py > /tmp/hints.txt`, then
   `<host>/.venv/bin/python <host>/tools/apply_tuner.py /tmp/hints.txt --qmk <this repo>`. Repeat
   until `gen_altgr_hints.py` prints nothing. An exception goes in `altgr_use.yaml` with its reason.
5. **Dead keys**: `gen_dead_levels.py --host <host>` writes `dead_levels.yaml`.
6. `dev/scripts/run_cog.sh`, also after a change of a legend or a named glyph: it writes
   `lang_compact.h`, the tables that the firmware compiles.
7. **`lang/scripts/check_all.sh <host>`** runs the nine checks in about 15 seconds. All must be ok.
   A legend that differs on purpose: `check_legends_os.py --accept <reason> --only <language>
   --why "<text>"`, after the maintainer agreed.
8. Render all keys on the three systems, at rest, with Shift and with AltGr held, and **show the
   pictures to the maintainer before the pull requests**. The maintainer corrected crowded keycaps
   in sets 14 and 15. The rules that came out of it (two letters at rest at most, small second
   letters, when a Shift letter is shown) are in `polykybd-claude/docs/glyph-decisions.md`. Follow
   a pattern that other layouts already have, and ask before you change one.

A key that types nothing has the legend `U" "`, not an empty cell: an empty one shows the US key.

## 6. Re-cog the generated files

`lang/lut/` feeds the cog files below — re-cog **all** or the language is
half-wired ("not selectable" = stale `_LL`/`KCL_`/HID list). The keymap language
tables now live in the **shared** `poly_keymap.c` (compiled for both split72 and
split42), so there is a single keymap cog target — not one per variant:

```bash
for f in lang/lang_lut.h lang/lang_lut.c lang/named_glyphs.h keycode_helper.h \
         hid_com.c poly_keymap.c; do
  /tmp/pkvenv/bin/python -m cogapp -r "$f"; done
# (or just: bash dev/scripts/run_cog.sh)
```
⚠️ **Add the new languages as a new set in `lang/lang_sets.json`** (append-only, set N
is sets 1..N; HID cmd 53, protocol v46), with the `count` and `crc32` pins cog's error
message prints. Cog stops on `hid_com.c` until the sets match `key_lut`. Copy the file to
`PolyKybdHost/polyhost/res/lang_sets.json` in the host PR, and release the host first.

Each code in a new set also needs its language tag in `"tags"` (`xx-YY`; the ISO 639-3
code for a private 2-letter stand-in, e.g. `haw-US` for `hwUS`) and the set's
`"tag_crc32"` pin (protocol v47, cmd 53 ops 2 and 3).

The `KCL_` language keycodes are `0xA000 + enum lang` (protocol v47), generated by cog
in `keycode_helper.h`; `poly_keymap.c` asserts the order and the length. A new language
needs no keycode work. Bump the language count in
`dev/tools/tests/check_glyph_coverage_test.py`.

⚠️ **Name the reference layouts in `lang/os_layouts.yaml`** (Windows KLID, xkb layout, Apple
source), run `lang/scripts/snapshot_os_layouts.py`, then `lang/scripts/check_legends_os.py`.
CI fails while a language has no entry or a legend differs without a reason. Never start
from a copy of a neighbour's column without this check: ar-MA, ar-DZ and ar-TN were copies
of ar-SA and wrong for months. Copy the file to `PolyKybdHost/tests/input/data/`.

If only cell *values* changed (not the language list/order), `keycode_helper.h`,
`hid_com.c`, the keymaps and `lang_layer.c` won't change — a good scope check.

## 7. Region tables, flags, host, frozen table

- **Region tabs** (`lang_layer.c` `REGION_LANGS`/`REGION_OFFSET`):
  `python3 lang/scripts/_gen_region_tables.py --write` (mirrors the host
  `lang_regions.py` country→continent map; sort country-asc, enum-tie; needs the
  PolyKybdHost checkout beside this repo). Geographic outliers (Hawaiian→Oceania) need
  a `LANG_REGION_OVERRIDE` entry. `dev/tools/tests/lang_layer_tables_test.py` fails
  when a language is in no tab.
- **Flags** (`fonts/flag_fonts.h`): `FONTCONVERT=/tmp/fontconvert_pinned
  PYTHON=/tmp/pkvenv/bin/python bash fonts/gen-lang-fonts.sh`. Existing flags stay
  byte-identical; new ones append. (`lang_label_font.h` shouldn't change — revert
  if only its path comment did.) ⚠️ Run it for every new language, also one that
  reuses a flag: it writes `lang_flag_glyph.h`, one entry per language, and the build
  stops on a static assert when that is stale.
- **A drawn flag** (`fonts/custom_flags.py`, for a language without a country, such as the ancient
  scripts) also needs its language in `CUSTOM_FLAG` of the host's `services/lang_regions.py`, then the
  host's `scripts/build_flag_icons.py`. Without it the tray shows the flag of the country
  (PolyKybdHost#1428, 12 languages). `lang_regions_test.py` of the host checks it.
- **A second layout of a language that is already built in** (pz-PL, Polish 214, next
  to pl-PL): a tag has only language, script and country, with no field for a variant,
  and tags must be unique (`lang_sets.check`). Give it a private 2-letter code and the
  ISO 639-2/3 tag (`pz` → `pol-PL`; `PRIVATE_TAG_LANGS`). The
  keycap label shows the tag (`pol-PL`). The host needs a `pz-pl=` line in all three
  `forced_country_match_*.txt`, an `XKB_VARIANTS` entry, and on Windows a KLID in
  `win_helper._KLID_OVERRIDE`, because the LCID gives the default layout.
- **Host** `PolyKybdHost/polyhost/res/forced_country_match.txt`: add `xx=...`
  only when the country has no native xkb layout (e.g. `lu=ch`); most resolve via
  the country code or existing folds. `lang_regions.py` already maps every ISO
  country.
- **Private 2-letter code** (a language ISO 639-1 does not have): add it to
  `PRIVATE_TAG_LANGS` in `lang/lang_sets.py`. Take a pair that is not in ISO 639-1 and not
  `qa`..`qp`. `iso_lang_country.py` is frozen since protocol v59 and gets no new code.

- **Host data files.** After the font packs, copy or build these in the host checkout, and commit
  them in the host PR:
  1. Changed font packs: the `reship-fontpack-bundle` skill. A version increases once per
     PUBLISHED host release, not per set.
  2. Copies: `lang_sets.json`, `os_layouts.yaml`, `noto-fonts.yaml`,
     `fontpack_render_settings.json`, `lang_flags.json`, `regional_flags.py`. Where each one goes:
     the table in `polykybd-claude/CLAUDE.md`; `check_mirrors.sh` compares them.
  3. `scripts/build_language_names.py`, `scripts/gen_os_layouts.py --qmk <qmk>`,
     `scripts/build_flag_icons.py`, `scripts/gen_layout_letters.py` (needs the measured Windows and
     macOS layouts and the CLDR files, see its docstring), and last
     `scripts/export_preview_data.py --firmware <PK>`.
- **Order of the pull requests**: rig, then host, then firmware, then rules. The HIL run of the
  firmware PR uses the rig's `main`, and fails while the rig does not know a new private code.

## 8. Build

```bash
export QMK_HOME=$PWD/../../../..    # the qmk_firmware root
PATH=/tmp/pkvenv/bin:$PATH qmk compile -kb polykybd/split72 -km default
PATH=/tmp/pkvenv/bin:$PATH qmk compile -kb polykybd/split42 -km default
```
Budget: firmware runs in a **2 MB flash partition** (`FW_STAGING_OFFSET`); a build
>2 MB fails to link (intended). Currently ~0.76 MB. A `.bin` for HID-flashing:
`arm-none-eabi-objcopy -O binary .build/<target>.elf out.bin`.

## 9. Verify the keycaps WITHOUT hardware (do this every time)

Use the existing tool — **do not write another renderer**:
```bash
cd PolyKybdHost/tools
/tmp/pkvenv/bin/python oled_preview.py --lang xx-YY                 # contact sheet of all keys
/tmp/pkvenv/bin/python oled_preview.py --lang xx-YY --key KC_Q --cell-scale 5   # one key, big
/tmp/pkvenv/bin/python oled_preview.py --lang xx-YY --key KC_Q --overshoot 8 --cell-scale 8  # measure clip
/tmp/pkvenv/bin/python oled_preview.py --lang xx-YY --channels     # overlap check
```
It reads `lang/lut/` + `named_glyphs.h` + the generated fonts and reproduces
the firmware draw exactly (incl. the `yAdvance` shift). **The render keeps up to
`--overshoot` px (default 2) outside the 72×40 viewport on a red margin with any
clipped pixels in yellow** — so **bottom clipping** (the descender trap, §3) is
visible instead of silently dropped; raise `--overshoot` to see how far a glyph
spills, fix with a `\f` nudge (§3), re-render. **`--channels`** colours base=green,
Shift=blue, AltGr=red, so any **overlap** between the three shows as a mixed colour
(cyan/yellow/magenta/white). Also catch **missing glyphs** (a blank preview = font
range doesn't cover the codepoint → widen it, §4) and **redundant AltGr** (a legend
that renders the same glyph as the key's inherited Shift/Base — drop the cell, it
just draws the character twice). `--check-bounds` audits a whole lang (or `ALL`) for
out-of-bounds/overlap, and a single-key render now prints those warnings too.

`oled_preview` (and the keycap tuner, §3) reproduce `keymap.c render_key` +
`disp_array.c` **exactly** — so they're only trustworthy if kept in lockstep with the
firmware. The one parity trap found the hard way: `bounds` returns the **rightMOST
pixel** (`x + xOffset + width - 1`, with a `width>0` guard), *not* one-past — that
value drives the Shift clearance / right-edge clamp, so an off-by-one shifts
clamp-driven placement 1px vs the device. Mirror any render change in all three.

Also bump the host fixture: `PolyKybdHost/tests/device/poly_kybd_mock_test.py`
(`_ALL_FIRMWARE_LANGS` + count) — the new codes append after the last one, in
GET_LANG_LIST packets of 15 (a full packet means the next code opens a new
`# packet N` group); run the host test suite.

## 10. Commit (per-repo branch rules)

Commit firmware (qmk), host (PolyKybdHost), and rig (polykybd-ctnd) separately on
their branches. Document the batch in its own page, `PK/docs/lang/language-set-<N>.md` (the
languages, the decisions with their reason, fonts, what was tested and what was not), link it in
`PK/docs/README.md`, and update the numbers in `PK/docs/lang/future-languages.md`. Add
`lang/tests/set<N>_test.py`, which fails when a letter is missing. Don't push unless asked.

## Pitfalls (all hit this session)
- ⚠️ **Right-to-left layouts show the on-screen bracket, not the typed one.** Arabic,
  Hebrew, Persian, Urdu, Thaana and N'Ko text mirrors ( ) [ ] { } < > « » ‹ › on screen
  (Unicode bidi rule L4), and the keycap draws no bidi. So a key that types `)` shows
  `(`. Mirror every bracket a CLDR or xkb source gives, in the column and in
  `os_legends.yaml` (maintainer's rule, 2026-12-21).
- NULL `VAR_SMALL` → whole key falls back to en-US (§3).
- AltGr descenders clip → prefer a per-glyph `\f` nudge over a category voffset
  drop (standard V-offset is 12); measure with `oled_preview --overshoot` (§3/§9).
- Redundant AltGr (renders the same glyph as the inherited Shift/Base) draws the
  character twice — drop the cell. `--channels` spots overlaps (§9).
- A blank AltGr preview = the font's range doesn't include the codepoint, even if
  the named glyph exists — widen the `fonts.yaml` range and regen (§4).
- `--only` doesn't rewrite the ALL_FONTS index — new categories need the index
  updated (§4).
- A layout file number is its `LANG_*` index: `000-` onward with no gap (§5).
- Re-cog **all 6** files (§6); the frozen table must stay identical in 3 repos (§7).
- Pseudo-code only for non-ISO-639-1 languages; standard codes touch nothing in
  the frozen table.
