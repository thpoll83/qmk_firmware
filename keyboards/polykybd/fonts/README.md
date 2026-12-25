# Pixel-font generation

The per-keycap OLED fonts are generated from **`fonts.yaml`** — the single
source of truth — by **`generate_fonts.py`**, which drives the `fontconvert`
tool (from the AdafruitGFX repo) and writes the headers the firmware compiles.

This replaces the old `dev/scripts/create_fonts.sh` (now a thin wrapper that just calls the
generator).

```
fonts.yaml ──► generate_fonts.py ──► fonts/generated/<category>_fonts.h
                    │ (runs fontconvert N times)        fonts/gfx_used_fonts.h
                    ▼
              fontconvert
```

## One-time setup

1. **Build `fontconvert`** — see `../../../../Adafruit-GFX-Library/fontconvert/README.md`.
   For byte-reproducible output use the **pinned** CMake build (FreeType 2.13.3 /
   HarfBuzz 2.6.7). The distro fast-path build renders a handful of glyphs ~1px
   differently; the committed headers are built with the pinned toolchain.
2. `pip install pyyaml`
3. Download the Noto source fonts: `./dl-fonts.sh`

## Generate

```bash
# fontconvert on PATH:
python3 generate_fonts.py
# or point at a specific binary:
FONTCONVERT=/path/to/fontconvert python3 generate_fonts.py
# CI / sanity: regenerate in memory and fail if the committed headers are stale:
python3 generate_fonts.py --check
```

Outputs (overwritten in place):

| File | Contents |
|------|----------|
| `fonts/generated/<cat>_fonts.h` | one header per category, holding that category's `GFXfont` definitions |
| `fonts/gfx_used_fonts.h` | `#include`s the category headers + builds the `ALL_FONTS[]` lookup table |
| `fonts/generated/fontpack.manifest.json` | structural manifest of the external-flash font pack (committed; the pack ABI contract — see below) |

The generator deletes any stale `generated/*.h` that the config no longer
produces, so the directory always reflects `fonts.yaml`.

### Why every font is a C header, including the ones the firmware never links

Every font, resident or packed, is generated as a C header, and
`gfx_used_fonts.h` `#include`s all of them. Only the fonts listed in
`RESIDENT_FONTS[]` reach the firmware image. The arrays of every packed font
(emoji, CJK, the glyph scripts, …) are compiled into `poly_keymap.o` and then
dropped by the linker's `--gc-sections`, because nothing references them. The link
map lists them under "Discarded input sections". A packed font costs compile time,
never flash. The header is the format on purpose, for three reasons:

1. **One format whichever side a font lives on.** Moving a font between the image
   and the pack is a `fonts.yaml` flag (`resident: true` on a category, or an
   `index.resident_fonts` entry). It changes only `RESIDENT_FONTS[]`, never the
   font data or any `#include`.
2. **The committed headers are the pack's source of truth.** `fontpack.py` builds
   every `.plyf` by parsing them, so a reship needs no `fontconvert`, no pinned
   FreeType/HarfBuzz and none of the ~75 MB of source fonts. That is what makes a
   reship possible in a container without the toolchain, keeps the bundles
   byte-reproducible, and turns a glyph change into a reviewable text diff.
3. **The host tools read the same bytes.** `PolyKybdHost/tools/gfx_font.py`,
   `oled_preview.py` and the skills' preview scripts parse these headers. The
   firmware, the pack and every preview render from one copy of each glyph.

To check whether a font is in the image, look it up in the link map
(`.build/<kb>.map`) or run `arm-none-eabi-nm` on the ELF. Do not grep the
`#include`s, which list every header.

## Font pack (external-flash `PlyF`)

Most of the glyph data — emoji, symbols, CJK, Indic, Arabic, … (~400 KB, the
bulk of the firmware image) — does **not** need to live in the firmware. It can
be split into a **font pack** stored in the external-flash resource region and
updated independently over HID, so the firmware itself shrinks (~812 KB → ~352 KB
measured) and most updates ship a much smaller image. A "functional minimum" set
stays compiled in so the keyboard works with **no pack present**: `IconsFont`
(`index.prepend_fonts`) plus every category tagged `resident: true` (currently
`latin` — ASCII + Latin-extended + Cyrillic + Greek) plus the status-OLED fonts,
plus any UI-chrome fonts listed in `index.resident_fonts` (the NotoSansSymbols2
Arrows font — Tab / Enter / Undo / Redo / nav arrow-stops — even though its
`symbols` category is otherwise packed).

Each bundle is **built for its flash slot** (ABI 3): its font records hold
absolute XIP addresses, so the firmware uses them as `GFXfont`s in flash and keeps
no copies in RAM. A bundle flashed to another address is rejected. The
on-flash format is defined once in [`base/fontpack.h`](../base/fontpack.h) (the C
contract) and produced/validated by [`fontpack.py`](fontpack.py) (the build-side
tool). It is built straight from the committed headers — no `fontconvert` or TTFs
needed.

The single pack below holds every pack font in one file, for size checks and the
offline validator. It is built for no flash slot (`load_addr` 0), so the keyboard
rejects it. What the keyboard loads are the per-slot bundles (`--emit-bundles`, or
the `reship-fontpack-bundle` skill).

```bash
# Build the single pack + (re)write the committed manifest:
python3 generate_fonts.py --emit-pack /tmp/fontpack.bin --content-version 3
# Or, standalone (no fontconvert), straight from the committed headers:
python3 fontpack.py build --out /tmp/fontpack.bin --content-version 3

# Offline validator (magic / ABI / CRC / bounds, + manifest cross-check):
python3 fontpack.py validate /tmp/fontpack.bin \
    --manifest generated/fontpack.manifest.json
python3 fontpack.py dump /tmp/fontpack.bin      # list fonts + ranges
python3 fontpack.py selftest                    # round-trip self test (no inputs)
```

`generate_fonts.py --check` also verifies the committed manifest is consistent
with the headers (it is regenerated from the same in-memory font data). Mark a
category `resident: true` in `fonts.yaml` to keep it compiled into the firmware
instead of the pack. The firmware loader (`base/fontpack.c`, called from
`keyboard_pre_init_user`) validates the pack at boot (magic + `abi_version` +
CRC32 + bounds) and assembles `g_all_fonts = RESIDENT_FONTS ++ pack`; a missing,
erased, corrupt or ABI-mismatched pack falls back to resident-only fonts. The
full font priority order (resident + pack) is committed in
`generated/all_fonts_order.json` for the build tooling, since the firmware index
(`gfx_used_fonts.h`) now compiles only `RESIDENT_FONTS[]`.

## Editing `fonts.yaml`

- **`sources:`** — named font files (paths relative to this keyboard dir),
  referenced by each entry's `source:`.
- **`categories:`** — each maps to one generated header and carries `defaults:`
  (e.g. `source`, `size`, `weight`, `render_height`) inherited by its fonts.
- **`index:`** — the composed header: `extra_includes` (headers pulled in besides
  the category ones) and `prepend_fonts` (added to the front of `ALL_FONTS[]`,
  e.g. `IconsFont`).
- **`fonts:`** — the **ordered** list of fonts. Each entry picks a `category`
  (which supplies defaults), a `variant` (the `_Xxx_` token embedded in the C
  symbol), and either `ranges` (list of `[first, last]` codepoint pairs) or a
  HarfBuzz `sequence`. Any category default can be overridden per entry.
  `bits: 32` marks SMP ranges (codepoints > U+FFFF) so the real codepoint is
  written into the struct.

### ⚠️ Order is load-bearing

The `fonts:` list order **is** the `ALL_FONTS[]` priority. Glyph lookup scans
`ALL_FONTS` front-to-back, so when two entries' codepoint ranges overlap the
**first one wins**. Several overlapping ranges are split deliberately so a more
specific glyph shadows a broader one (see the `note:` fields). Categories only
decide which header a font's data lands in — they do **not** affect priority.
When adding or moving an entry, place it at the right position in the list, not
just under a convenient category.

### Adding a font

1. If it uses a new font file, add it under `sources:`.
2. Add an entry to `fonts:` at the correct priority position, with `category`,
   `variant`, `ranges`/`sequence`, and any overrides.
3. `python3 generate_fonts.py` and rebuild the firmware.

### Drawing a few glyphs from a different font or size

To give some codepoints another size without moving any other font's index (the
emoji picker's tall symbols, 2026-11-04: `_MathTall_` at size 18 and `_MathTaller_`
at size 17 for √ ∛ ∫ ↕ ↨ ⇕ ⇶):

1. Take the codepoints out of the existing font's `ranges` (split the range around
   them). Inside that font's first..last span they become empty gap glyphs (0x0,
   advance 0), and the lookup skips those (`disp_array.c`, `font_lookup.c`,
   `oled_preview.py`), so a later font draws them.
2. Append the new font at the very END of `fonts.yaml` (see the `_Mayan_` note). A
   pack font appended there takes the highest index and moves no other font. Use
   `bits: 32` for codepoints above U+FFFF.
3. Run the FULL `generate_fonts.py`. `--only <category>` does not rewrite
   `all_fonts_order.json` or `fontpack_render_settings.json`, so `oled_preview.py`
   and the host find no glyph for the new font. Then `git checkout` the files the full
   run changed without reason (`devanagari_fonts.h`, `emoji_fig_fonts.h`,
   `lang_flag_glyph.h`, `fontpack_bundles.manifest.json`), rebuild the pack manifest
   with `fontpack.py build`, and reship the bundle (`reship-fontpack-bundle`). Copy
   `fontpack_render_settings.json` to the host; it is a mirrored file.
4. Run the generator with `/usr/bin/python3` or the host venv. The qmk venv
   (`/root/.qmk_venv`, first on `PATH` after the build setup) has no PyYAML, and the
   script stops with "PyYAML is required".

## Font generation

Fonts for the per-keycap OLEDs are generated using the `fontconvert` tool from the [`AdafruitGFX/`](../../../../Adafruit-GFX-Library/CLAUDE.md) repo. Generation is **config-driven** via `keyboards/polykybd/fonts/` — full docs in [`fonts/README.md`](README.md).

- **`fonts/fonts.yaml`** — single source of truth: an ordered list of font entries (font file, size, variant, codepoint ranges, weight, bits, …) grouped into categories with shared defaults. The list order **is** the `ALL_FONTS[]` priority (front-to-back lookup; first match wins on overlapping ranges) — categories only decide which header a font lands in.
- **`fonts/generate_fonts.py`** — reads the YAML, runs `fontconvert` per entry, writes one header per category to `fonts/generated/`, and composes `fonts/gfx_used_fonts.h` (the `ALL_FONTS[]` table, with `IconsFont` prepended). `--check` flags stale headers for CI. Needs PyYAML + `fontconvert` on PATH (or `$FONTCONVERT`). It also emits **`fonts/generated/fontpack_render_settings.json`** — a `global ALL_FONTS index → fonts.yaml render options` map (the `RENDER_SETTINGS` output, via `render_settings()`; sequence-mode entries also get `composite` + `seq_first` derived from their `-C`/`-F` extra_args, so the host editor can rebuild matra/combining-mark glyphs without guessing). This is mirrored byte-identically in the host at `PolyKybdHost/polyhost/res/fontpack/fontpack_render_settings.json`, where the font-pack **edit** dialog reads it to pre-fill the controls a glyph was generated with (the `.plyf` itself carries no render options). Keep both in sync (`cmp`); `--check` enforces it stays consistent with the headers.
- **`fonts/dl-fonts.sh`** — downloads the Noto source fonts first. The font list
  (url + dest) lives in **`fonts/noto-fonts.yaml`** (single source of truth); the
  script just parses it (PyYAML) and fetches each entry. ⚠️ `noto-fonts.yaml` is
  mirrored **byte-identically** in the host repo at
  `PolyKybdHost/polyhost/res/fonts/noto-fonts.yaml` (its "Download Noto…" button in
  the font-pack extend dialog reads the same catalog) — keep both in sync (`cmp`).
- `dev/scripts/create_fonts.sh` is now a thin deprecated wrapper that forwards to `generate_fonts.py`.
- **`fonts/gen-lang-fonts.sh`** — generates `fonts/flag_fonts.h` for the language-selection layer (`_LL`): country flags from NotoColorEmoji, one per `LANG_*` at codepoint `0xE000 + enum index`, via fontconvert's `-F`; the country list is derived from `lang/lut/` automatically. (The `_Tiny_` lang-code label font moved to `fonts/gen-status-fonts.sh` — see "Standalone UI text fonts" below.) These are **not** in `fonts.yaml`/`ALL_FONTS` — like the status-OLED fonts they're used via dedicated single-font arrays. `render_lang_flag_key()` in `keys_com/key_render_helpers.c` draws the flag (top 28 px) + the `xx-YY` code (bottom 12 px) per key, with a frame on the selected language. Re-run only when the language list changes. It also emits **`fonts/generated/lang_flags.json`** — the flag font's render record (source NotoColorEmoji, the `-s20 -g -r54 -W72 -O1 -Dfs -e-0.10` options, `seq_first` 0xE000, and the per-flag regional-indicator `sequence`). The flag font isn't in `fonts.yaml`, so `generate_fonts.py` emits no render record for it; this sidecar lets the host font-pack **editor** rebuild a single flag (sequence mode). ⚠️ Mirrored **byte-identically** in `PolyKybdHost/polyhost/res/fontpack/lang_flags.json` — keep both in sync (`cmp`).
- **The keycap `latin` category is built grid-fitted (`hinting: auto` in
  `fonts.yaml` → `fontconvert -Hauto`).** Same reason as the status fonts: NotoSans
  ships no hinting bytecode, so without it the ASCII/Cyrillic/Greek keycap legends
  render ungridfitted. `latin` is `resident: true`, so this changes only the
  compiled-in font — **every font-pack bundle stays byte-identical, so there is NO
  `.plyf` reship and no `content_version` bump**. The gain is real but modest at
  27 px (the `_Base_` size): measured mirror-asymmetry improves 12.4% → 7.1%,
  versus 14.9% → 4.4% at the 15 px status size.
- **Everything is grid-fitted EXCEPT emoji.** `hinting: auto` is set on every
  category — `latin`, `latinbig`, `hebrew`, `jp`, `kr`, `arabic`, `devanagari`,
  `bengali`, `telugu`, `tamil`, `thai`, `georgian`, `armenian`, `bopomofo`,
  `vietnamese`, `ethiopic`, `canadian`, `cherokee`, `tengwar`, `gscript` and
  `symbols`. Only **`emoji` / `emoji_fig`** (and the `flags` `pack_extra`) stay
  on `native`.
  - **It is NOT decorative at the bigger keycap sizes — measured, not assumed.**
    The intuition that grid-fitting only matters for small text is wrong here:
    counting stems that come out unequal WITHIN one glyph (the tell that a stem's
    two edges rounded independently), `latinbig` improves 26.1% → 21.4% at the
    33 px tier and **59.2% → 19.0%** at 39 px. The large tier is the bigger win,
    not the smaller one. Also note `latinbig` is sized with **`-p` (pixels)**, not
    `-s`: points-at-141-DPI can only land on even ppem, so 33/35/37/39 are simply
    not expressible in points — and those odd sizes are exactly what the 40 px
    ink ceiling forces.
  - ⚠️ **Do not "finish the job" by setting it on emoji — it is a measured no-op.**
    The autohinter assigns each glyph to a script by codepoint range and applies
    that script's blue zones (stems, x-/cap-height, baselines). Emoji codepoints
    match none of its ranges, so they get the no-script style with no zones:
    **0 of 1156 emoji glyphs and 0 of 51 emoji_fig glyphs change**. Setting it
    there only rewrites the provenance comment in the header (the flag is echoed
    into it) — the bitmaps are byte-identical. `symbols` by contrast is line art
    read as glyphs (arrows, modifier symbols, util icons) and 134 of 1060 do change.
  - **Reship cost so far**: `mideast` 1→2, `syllabic` 1→2, `asia` 1→2, `fantasy`
    3→4 (the text scripts), then `symbol` 6→7 (119 glyphs). `flags` and `emoji`
    stayed byte-identical throughout. Use the `reship-fontpack-bundle` skill — its
    `--check` is what tells you which bundles actually moved.
- Two committed generated artifacts were stale before this work: `fontpack.manifest.json`'s
  `total_size` (the manifest was built without the dedupe; fixed, see below) and
  `fontpack_render_settings.json`, which was missing all 12 `latin` records.
  Regenerating corrected both.
- **Byte-reproducible output requires the pinned `fontconvert` build (FreeType 2.13.3 / HarfBuzz 2.6.7, the CMake ExternalProject)** — the distro fast-path build renders ~1px differently on some glyphs. The committed headers are built with the pinned toolchain.
- ⚠️ **`generate_fonts.py --check` no longer passes on a clean checkout** (it did on
  2026-08-11). On 2026-10-30 an unmodified `PolyKybd` reported `DRIFT` for
  `devanagari_fonts.h` and `emoji_fig_fonts.h` (their source fonts changed upstream),
  `DRIFT` for `fontpack.manifest.json` (its `total_size` and the LangFlags `last` were
  already stale), and `STALE` for `lang_flag_glyph.h`, which `gen-lang-fonts.sh` writes
  and the stale sweep of a full run DELETES. So a DRIFT is not proof of your change: run
  `--check` on the unmodified tree first, and after a full regen `git checkout` every
  file you did not mean to change. `--only <category>` regenerates one header and
  touches nothing else, but writes no manifest, so a pack font's new range still needs
  the full run. After restoring the unrelated headers, rebuild the manifest from the
  headers you will commit: `python3 fontpack.py build --out /tmp/fontpack.bin
  --manifest generated/fontpack.manifest.json`. It prunes shadowed
  glyphs like the generator (before 2026-11-04 it did not, and wrote a `total_size`
  about 14 KB too large). Its `total_size` covers the whole pack, so a value taken
  from the full run would include the unrelated drift.
  `fontpack_bundles.manifest.json` is rebuilt by `reship_bundles.py --apply`.
  The history: it had failed on every header for a long
  time, which was a **formatting** drift, not a rendering one: the committed headers
  were emitted during the column-native (PolyColGfx) work by a fontconvert built from
  a work-in-progress tree, so the current emitter wrote the same bytes differently
  (`Bitmaps[]PROGMEM` vs `[] PROGMEM`, 16 vs 12 bytes per line, glyph column widths,
  and `0` vs the running length in a **gap** record's dead `bitmapOffset`). The tree
  has now been regenerated with the pinned toolchain, so the committed headers are
  the emitter's native output and the interim `normalize_header_format.py` is gone.
  Verified across **156 fonts / 6714 glyphs** that the reformat changed no data.
  - **Two real bugs were hiding behind the permanent drift**, both fixed:
    `manifest_from_texts()` built `fontpack.manifest.json` **without** the dedupe the
    bundle path applies, so its `total_size` could never match the committed
    (post-dedupe) value; and `--only <cat> --check` reported every *other* committed
    header as `STALE`, because only the write path skipped the stale sweep under
    `--only`.
  - ⚠️ **`parse_gfx_header()` CANONICALISES every glyph's `bitmapOffset` to the
    running cumulative length**, so a purely cosmetic header change cannot reach the
    `.plyf` bytes. Without it, reformatting the tree changed **4 shipped bundles**
    (same size, ~535 single-byte diffs, all in dead gap offsets) and would have forced
    a reship + `content_version` bump for zero visual change. With it, all 7 bundles
    stay byte-identical to the shipped host copies. Don't "simplify" it away.
  - Regenerating needs **all** source fonts (`fonts/dl-fonts.sh`, ~75 MB, 21 entries)
    plus the pinned fontconvert at `/tmp/fontconvert_pinned` (the path is echoed into
    each header's provenance comment).
    ⚠️ **`dl-fonts.sh` stops at the first failed download** (`set -e`), so one dead
    URL skips every font after it. NotoColorEmoji did exactly that from 2026-09-24,
    when noto-emoji moved `fonts/` to `2D/fonts/`. The URL is now pinned to the
    release tag. ⚠️ Do not swap in the `google/fonts` copy of NotoColorEmoji: it is
    COLRv1 + SVG with no bitmap tables, and a regen from it rewrote ~1,100 lines of
    `emoji_fig_fonts.h`. The CBDT build from the tag leaves `emoji_fonts.h`
    byte-identical and changes 45 lines of `emoji_fig_fonts.h` (redrawn emoji), so a
    full regen still drifts the emoji headers: revert them unless you mean to reship.
    ⚠️ **The provenance comment also records the ABSOLUTE path of the source font**, so
    a regeneration from any other checkout (a `git worktree`, say) rewrites every
    header comment while the glyph data is byte-identical, and `--check` reports
    DRIFT. Rewrite the path back to `/home/user/qmk_firmware/` before comparing or
    committing.
  - **In a fresh cloud container, build the pinned fontconvert yourself.** The
    `Adafruit-GFX-Library` repo is public: clone it to `/home/user/Adafruit-GFX-Library`,
    stay on `master`, build per `fontconvert/README.md` (`cmake -DCMAKE_BUILD_TYPE=Release ..` then
    `cmake --build .`; it fetches FreeType and HarfBuzz itself), and copy the binary to
    `/tmp/fontconvert_pinned`. ⚠️ Do not build a commit older than Adafruit-GFX-Library#21
    (2026-12-20), such as `3659f73203cb`, which this text named before. It wraps glyph
    offsets at 65536, and `gen-lang-fonts.sh` then stops in `regional_flags.py` `paint()`
    with `ValueError: min() iterable argument is empty`. The tool source of `master` at
    `19fe005` reproduced `flag_fonts.h`, `latin_fonts.h`, `arabic_fonts.h` and
    `hebrew_fonts.h` byte for byte (2026-12-25, with the paths in the provenance comments
    matched). Before changing a font, prove
    the build: `--only latin --check` printed "match", and re-running one font's
    provenance command and comparing its block with the committed header showed it
    identical (2026-10-30, `_CurrencySigns_` and `_MathHints_`).
- **Adding codepoints to an existing `latin` font is the cheap case, and the cheapest
  sub-case is filling a GAP.** `latin` is `resident: true` and in no bundle, so the
  change is confined to the firmware image: **no `.plyf` reship, no `content_version`
  bump** — provided no *pack* font covers the new codepoints (check before assuming;
  a new resident glyph that a pack font draws identically would be pruned by
  `prune_shadowed_glyphs` on the next regen and change that bundle). A font emits one
  **contiguous** `first..last` table with gap records for unassigned slots, so a
  codepoint **inside** the existing span costs only its bitmap — the record already
  exists. `_LatinExtAdd_` spans `0x1E62..0x1EF9` with 144 gaps, which is why the Welsh
  `Ẁẁ Ẃẃ Ẅẅ Ỳỳ` + `Ẽ Ỹ` addition (2026-08-11) grew the table by **zero** entries.

See [`Adafruit-GFX-Library/CLAUDE.md`](../../../../Adafruit-GFX-Library/CLAUDE.md) for `fontconvert` build and usage details.

- **The font pack — the resident set, the eight `PlyF` bundles, the slot layout,
  the HID flash transport and the reship procedure — is
  [`keyboards/polykybd/docs/display/font-pack.md`](../docs/display/font-pack.md).**
  `fontpack_assemble()` builds `g_all_fonts = resident ++ pack` at boot; with no
  pack, only the resident set is present, so the keyboard always renders ASCII.
  Five rules that reach outside that file:
  - ⚠️ **`g_all_fonts` is scanned FRONT TO BACK and resident is always in front.**
    A resident font therefore WINS over an overlapping pack copy — which is how a
    single UI glyph is made resident (a tiny dedicated font covering just that
    codepoint), and why a second face at native codepoints can never be reached, so
    the bigger legend tiers are RELOCATED into private PUA instead.
  - ⚠️ **Adding a whole new resident FONT shifts every pack font's gidx and forces a
    full-pack reship.** For one or two glyphs, extend the resident `IconsFont`
    instead (`fonts/gfx_icons.h`) — that shifts nothing and ships with the
    firmware. Better still, use a pack glyph or a base-font character.
  - ⚠️ **Never do heavy work in a split-transaction handler.** The slave's font-pack
    COMMIT runs inside a ~20 ms RPC callback; re-CRCing the whole ~459 KB pack there
    (~50 ms) made the master time out and report a perfect flash as a CRC failure.
    `fw_staging_finalize_defer_reload()` ACKs on the O(1) transport CRC and defers
    the reload to housekeeping.
  - ⚠️ **Because FONTPACK writes IN PLACE, a slot is a valid current bundle as soon
    as the last chunk lands — COMMIT is not what makes it so.** A complete stream
    whose COMMIT ack was lost reads back at the shipped `content_version`, so the
    version comparison alone must never decide a re-flash. The host consequences are
    in `polykybd-claude/docs/repos/PolyKybdHost.md`.
  - **Reshipping needs no `fontconvert`** — bundles derive deterministically from the
    committed category headers. The `reship-fontpack-bundle` skill wraps it; its
    `--check` reports which bundles actually moved.


## Font generation

_Moved verbatim from `CLAUDE.md` on 2026-10-10. CLAUDE.md keeps a short pointer._


Fonts for the per-keycap OLEDs are generated by `fontconvert` from the
[`AdafruitGFX/`](../../../../Adafruit-GFX-Library/CLAUDE.md) repo, config-driven from
`keyboards/polykybd/fonts/fonts.yaml` — whose **list order IS the `ALL_FONTS[]`
priority** (front-to-back, first match wins). `generate_fonts.py` writes one header per
category and composes `gfx_used_fonts.h`; `--check` flags stale headers. Full docs:
[`keyboards/polykybd/fonts/README.md`](README.md).

- ⚠️ **Several artifacts are mirrored BYTE-IDENTICALLY into the host repo** —
  `fonts/noto-fonts.yaml`, `fonts/generated/fontpack_render_settings.json` and
  `lang_flags.json`. Keep them in sync (`cmp`); the host editor silently pre-fills the
  wrong controls otherwise.
- **Byte-reproducible output requires the pinned `fontconvert` build** (FreeType 2.13.3 /
  HarfBuzz 2.6.7); the distro fast-path build renders ~1 px differently on some glyphs.
- ⚠️ **Every font is a C header and `gfx_used_fonts.h` includes them all, but only
  `RESIDENT_FONTS[]` reaches the image** — `--gc-sections` drops the packed fonts'
  arrays. The headers are the pack's source of truth (`fontpack.py` parses them), so
  "is it `#include`d?" says nothing about flash: check the link map or `nm`. The reasons
  are in [`fonts/README.md`](README.md) → *Why every font is a
  C header*.
- ⚠️ **`parse_gfx_header()` CANONICALISES every glyph's `bitmapOffset`**, so a purely
  cosmetic header change cannot reach the `.plyf` bytes. Without it, reformatting the
  tree changed four shipped bundles and would have forced a reship for zero visual
  change. Don't "simplify" it away.
- **Everything is grid-fitted EXCEPT emoji**, and ⚠️ setting `hinting: auto` on emoji is a
  measured **no-op** — those codepoints match no autohinter script, so 0 of 1156 glyphs
  change and only the provenance comment moves.
- **Adding codepoints to an existing `latin` font is the cheap case** (resident, in no
  bundle: no reship, no `content_version` bump) — and a codepoint **inside** an existing
  span costs only its bitmap, since the record already exists.
- ⚠️ **Every codepoint a legend draws must be in a font, and
  `dev/tools/check_glyph_coverage.py` is what says so** — it walks all four LUT columns of
  all 160 layouts, skipping display-list ops the way `bbox_walk()` does, and exits 1 on
  a gap. CI runs it through `dev/tools/tests` (`RealTreeTest`). A gap used to HardFault the
  master: the missing-glyph fallback read `'!'` from `g_all_fonts[0]`, which is
  `IconsFont` at U+100000, and the glyph index underflowed (hy-AM's U+2014 Shift legend,
  2026-10-01, twice in demo mode; #329). It now draws `'!'` from the font that has one,
  which is still a visible defect — so a gap fails the PR rather than shipping.

The font pack itself — the eight `PlyF` bundles, the slot layout and the HID transport —
is [`keyboards/polykybd/docs/display/font-pack.md`](../docs/display/font-pack.md). ⚠️ **`g_all_fonts`
is scanned FRONT TO BACK and resident is always in front**, so adding a whole new
resident FONT shifts every pack font's gidx and forces a full-pack reship; extend the
resident `IconsFont` instead. It lives in plane-16 PUA (U+100000..), where no icon can
shadow a real character; it left the C1 band after that filled up (`docs/display/font-pack.md`).
`fonts.yaml` `append_fonts` orders a resident font LAST so no pack font moves. ⚠️ **Never do heavy work in a split-transaction handler** —
re-CRCing the whole pack inside a ~20 ms RPC callback made the master report a perfect
flash as a CRC failure. ⚠️ **Because FONTPACK writes IN PLACE, a slot is valid as soon as
the last chunk lands — COMMIT is not what makes it so.** The `reship-fontpack-bundle`
skill handles a reship; it needs no `fontconvert`.

## Subfolders

- [`generated/`](generated/): the generated font headers; regenerate them, never edit them.

## Third-party logos in `gfx_icons.h`

The OS key shows a desktop's logo where its license allows a redrawn 1-bit icon. Each
icon names its source in its bitmap comment. Each one is drawn on the 1-bit pixel grid
(one stroke width in whole pixels, edges on pixel boundaries), not scaled down from a large
render: `polykybd-claude/docs/display-artwork.md`.

| Glyph | Source | License |
|---|---|---|
| `ICON_OS_GNOME` (U+10001D) | the foot of Adwaita's `start-here-symbolic.svg`, at 23x28 | LGPL-3 or CC BY-SA 3.0 (adwaita-icon-theme `COPYING`, credit: GNOME Project). The foot is a registered trademark of the GNOME Foundation |
| `ICON_OS_XFCE` (U+10004A) | the X and the mouse of the official Xfce logo SVG, recombined at 48x40 | LGPL ("Copying of the Xfce logo is subject to the LGPL", xfce.org/download, Artwork) |
| `ICON_OS_CINNAMON` (U+10004B) | the Cinnamon logo, `cinnamon-symbolic.svg`, at 34x34 | LGPL-2.1 or later (Wikimedia Commons, File:Cinnamon-logo.svg) |
| `ICON_OS_MATE` (U+10004C) | the MATE symbol, `start-here-symbolic.svg` of mate-icon-theme, at 28x28 | public domain (Wikimedia Commons, File:Mate-logo.svg); the MATE website is CC BY-SA 3.0 |
| `ICON_OS_COSMIC` (U+10004D) | the COSMIC™ logo in one color, at 71x9 (the orange bar is white, the ™ is left out) | System76 gave written permission for this monochrome version (December 2026). The other rules of the [COSMIC trademark policy](https://github.com/pop-os/cosmic-epoch/blob/master/TRADEMARK.md) still apply |

A logo is a trademark as well: the icon only says which desktop the computer runs, and
must not suggest that the desktop project endorses PolyKybd. PolyKybd is not affiliated
with, or endorsed by, the GNOME Foundation, System76 or the other desktop projects.
COSMIC™ is a trademark of System76. Do not change `ICON_OS_COSMIC` beyond the version
System76 approved: a new drawing needs their permission again.
