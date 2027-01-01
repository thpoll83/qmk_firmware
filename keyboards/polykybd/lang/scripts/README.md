# lang/scripts/

Scripts that edit the language tables in `lang/lut/`, generate data for them, or
download layout sources. The tables are the input of every cog block
(`dev/scripts/run_cog.sh`).
Developers run these by hand, mostly while adding languages (the
`add-polykybd-language` skill). No build and no CI job calls them.

## Files

### Table editors

- `lut_edit.py`: edits `lang/lut/` through `lang/lang_table.py`. Subcommands:
  - `add-layouts <spec.json> <code,code,...>`: appends one layout file per code. The
    spec is `{code: {row: [c0, c1, c2, c3]}}`, as the column generators write it.
  - `set-cell <code|index> <row name|number> <0-3> <value> [num|str]`: sets one
    cell (0 base, 1 shift, 2 caps, 3 altgr). An empty value clears it.
  - `insert-setting <{category.name}> <0-3> <code,code,...> [value]`: adds a
    settings row at the end of the settings block and sets it in the listed layouts.
  - `add-glyphs <glyphs.json>`: appends `[name, hexcode]` entries to `named_glyphs`.
  - `add-latin [--dry-run] [--allow-asymmetric] <letter> <char> [...]`: appends
    Intl-key variations to `latin_sup_ex`. `--allow-asymmetric` accepts one case only.
- `yaml_to_xlsx.py <out.xlsx>` and `xlsx_to_yaml.py <in.xlsx>`: export the tables
  to a workbook for editing in a spreadsheet, and import it again (values only).
  Both need `openpyxl`.

### Generators

- `_gen_euam_cols.py`: the 2026-06 "Europe + Americas" batch (eu-ES, gl-ES, rm-CH,
  cy-GB, ga-IE, mt-MT, lb-LU, se-NO, gn-PY, qu-PE, ay-BO, nv-US, nh-MX). Reads
  `lang/lut/` and writes `/tmp/euam_cols.json` and `/tmp/euam_named.json` for
  `lut_edit.py add-layouts` and `add-glyphs`.
- `_gen_set12_cols.py`: the 8 layouts of language set 12, from the characters of the one system that
  has the layout. `--altgr` moves the AltGr hints from `os_legends.yaml` to the columns.
- `_gen_set17_cols.py`: the 8 layouts of language set 17, from the one system that has the layout.
  `--altgr` as in `_gen_set12_cols.py`.
- `_gen_set18_cols.py`: the 18 layouts of language set 18, as set 17. me-ME is a copy of sr-RS.
- `_gen_set19_cols.py`: the 12 layouts of language set 19, scripts of the past, as set 17. It also makes the
  Shift and AltGr letters of five crowded scripts small.
- `_gen_set20_cols.py`: the 7 layouts of language set 20, Africa, as set 14. It also puts the tone marks on the
  dotted circle of the Latin fonts.
- `_gen_set16_cols.py`: the 8 layouts of language set 16, from the one system that has the layout, and
  Lule Sámi in Norway from Northern Sámi. `--altgr` as in `_gen_set12_cols.py`.
- `_gen_set15_cols.py`: the 6 layouts of language set 15, from the reference layout of each. `--altgr`
  as in `_gen_set12_cols.py`.
- `_gen_set14_cols.py`: the 8 layouts of language set 14, from the one system that has the layout, or
  the column of Hindi for Santali. `--altgr` as in `_gen_set12_cols.py`.
- `_gen_set13_cols.py`: the 8 layouts of language set 13, from the macOS layouts, dead keys included.
- `_gen_set11_cols.py`: the 9 layouts of language set 11, from the columns of Hindi, Swedish and
  Northern Sámi.
- `_gen_set10_cols.py`: the 11 layouts of language set 10. Writes the files in `lang/lut/key_lut/`
  itself, and with `--own` corrects their cells in `os_legends.yaml`.
- `_gen_world_cols.py`: the 2026-06 "world" batch (en-AU, mi-NZ, af-ZA, am-ET, ku-IQ
  and others). Same flow; writes `/tmp/world_cols.json` and `/tmp/world_named.json`.
- `_gen_tier1_cols.py`: the 2026-12 "tier 1" batch (sq-AL, br-FR, ro-MD, nb-NO, tk-TM,
  tt-RU, ba-RU, ku-TR, ha-NG, ig-NG, zu-ZA, xh-ZA, so-SO, wo-SN, rw-RW, jv-ID, su-ID).
  Reads the CLDR Windows layouts in `lang/layouts/` and writes each one as a diff
  against a template column, so a key whose text is unchanged keeps the template's
  cell and its nudges. Reads `lang/lut/`; writes
  `/tmp/tier1_cols.json` and `/tmp/tier1_named.json`.
- `_gen_indic_cols.py`: gu-IN and pa-IN (2026-12). Moves hi-IN's InScript cells into
  the Gujarati and Gurmukhi blocks, drops codepoints the target block does not have,
  and applies the Punjabi CLDR Windows overrides. Imports `_gen_tier1_cols.py` for
  the sheet helpers; writes `/tmp/indic_cols.json` and `/tmp/indic_named.json`.
- `_gen_tier4_cols.py`: the 2026-12 "tier 4" batch, 20 African and Pacific layouts
  (ak-GH, ee-GH, ff-GH, ki-KE, tn-BW, bm-ML, kb-DZ and 13 folds). xkb is the source
  where Windows has no layout; Tswana reads `lang/layouts/tn-windows.xml`. Imports
  `_gen_tier1_cols.py` for the sheet helpers; writes `/tmp/tier4_cols.json` and
  `/tmp/tier4_named.json`.
- `gen_compact_lang.py`: writes `../lang_compact.h`, the legend tables the firmware compiles,
  from `../lang_lut.c`. `dev/scripts/run_cog.sh` runs it; `--check` fails when it is out of date.
- `gen_altgr_hints.py`: prints the AltGr cells that `lang/altgr_use.py` asks for, as an
  export for `PolyKybdHost/tools/apply_tuner.py`. `--missing` lists the characters no font has.
- `gen_cldr_writing.py`: writes `lang/cldr_writing.yaml` (alphabet, quotation marks and
  currency per language) from the CLDR npm packages.
- `gen_altgr_levels.py`: writes `lang/altgr_levels.yaml`, what AltGr and Shift+AltGr
  type on each key per OS, for every key with a Shift+AltGr character, and how often
  everyday writing needs those characters (`usage`, from the hand-written
  `lang/altgr_usage.yaml`; the script stops when a layout whose Shift+AltGr types
  letters of the language has no answer there). A character that a dead key also
  types counts as on another layer (macOS dump and CLDR results, xkb Compose). The keycap
  tuner (`PolyKybdHost/tools/gen_keycap_tuner.py`) offers these two characters as the
  AltGr legend choice; the firmware does not read the file. Sources: CLDR release-42
  Windows XML (`--cldr`), xkb through libxkbcommon with the layout the host picks
  (`--host`), and `dump_macos_layout.py` JSON files (`--mac-dump`). Runs on Linux; an
  OS whose source is not given is left out.
- `check_legends_os.py`: compares the base, Shift, Caps Lock and AltGr legend of every key with
  the reference layout of the language on Windows, Linux and macOS (`os_layouts.yaml`,
  `os_typed.yaml`). Runs in CI. Exceptions are in `legend_os_accept.yaml`. Steps:
  `docs/lang/os-legends.md`.
- `gen_os_legends.py`: lists the base, Shift and Caps Lock legends that are missing or not what
  the reference layout types, and writes them with `--write`. `--missing` lists the characters
  without a glyph.
- `gen_altgr_hints.py`: prints the AltGr hints that are missing or wrong, for PolyKybdHost
  `tools/apply_tuner.py`.
- `check_layout_letters.py`: checks that each reference layout can type the letters of its
  language (`cldr_writing.yaml`). Runs in CI. Known gaps are in `layout_lacks.yaml`. With
  `--windows` and `--macos` dumps it names the layouts that have more of the letters.
- `snapshot_os_layouts.py`: writes `os_typed.yaml` from the dumps of Windows and macOS and from
  xkb, and checks `os_layouts.yaml` against Microsoft's list of default layouts and the host
  app. `--check` compares only. `.github/workflows/polykybd-os-layouts.yml` makes the dumps
  and runs it every month.
- `type_linux_layouts.py`: types every key of the 143 xkb layouts in `os_typed.yaml` on a real
  X server (Xvfb, xterm), without and with Caps Lock, and compares. Run it after
  `snapshot_os_layouts.py`; it takes about 1 minute and needs python-xlib.
- `dead_key_cells.py`: lists, or with `--apply` rewrites, the `key_lut` cells of dead
  keys that show only their accent: the base and Caps cells of a key whose base level is
  a dead key in the xkb layout the host picks (`--host`, through `gen_altgr_levels.py`).
  Such a cell becomes the larger accent glyph `DK_ACUTE`, `DK_CIRCUMFLEX`, … from
  `dev/tools/accent_glyphs.py`. Shift and AltGr cells are left alone, because they are
  also drawn as small previews. A key that is a dead key only on Windows or macOS keeps
  its small legend. Run `dev/scripts/run_cog.sh` after `--apply`.
- `gen_dead_levels.py`: writes `lang/dead_levels.yaml`, the Shift, AltGr and Shift+AltGr
  legends that are dead keys in the xkb layout the host picks (`--host`). `lang_lut.c` generates
  `lang_dead_level()` from it, which the keyboard uses when it types the characters itself.
  `--check` compares only.
- `_gen_region_tables.py`: prints the `REGION_OFFSET` / `REGION_LANGS` C block for
  `keys_com/lang_layer.c`, from the `key_lut` language order and the host's
  `lang_regions.py`. Paste the output into `lang_layer.c`.

### Checks

- `check_all.sh [PolyKybdHost checkout]`: runs all nine checks of the language tables at the same
  time (about 15 seconds), prints one line per check, and the output of the ones that fail. Needs
  PyYAML, and libxkbcommon with the xkb files for the dead levels.

### Downloads

- `dl-layouts.sh`: downloads CLDR release-42 keyboard XML files into `lang/layouts/`
  (today `chr-windows`, `chr-osx`, `iu-osx`). Add a layout as a
  `<locale>:<platform>` entry in `LAYOUTS`.
- `dump_macos_layout.py`: runs on macOS and writes what each key of an installed
  layout types (base, Shift, Option, Shift+Option, Caps, dead keys) as JSON. Use it
  for a macOS layout that CLDR does not have. Run it on a GitHub `macos-latest`
  runner when no Mac is at hand. `lang/layouts/{ha,ig,yo}-osx.json` come from it.

## Core concepts

- Flow for a batch of languages: a generator writes the JSON specs,
  `lut_edit.py add-glyphs` and `add-layouts` write them into `lang/lut/`, then
  `dev/scripts/run_cog.sh` regenerates the C sources.
- Language codes are limited to 2+2 characters by the protocol. A code with no
  ISO-639-1 entry goes into `PRIVATE_TAG_LANGS` or `PRIVATE_TAG_VARIANTS` in
  `lang/lang_sets.py`, with its ISO 639-3 language.

## Important

- ⚠️ `lut_edit.py add-latin` allows `LATIN_MAX_SLOTS` (64) variations per row, the
  `LATIN_PICK_MAX` of the 6-bit pick field in `lib/system/state.h`. Keep both
  together. `LATIN_EX_VARIATIONS` in `lang/lang_lut_ext.h` (now 36) must match the
  widest row; the cog emits a `_Static_assert` for it.
- ⚠️ The `named_glyphs` entries must stay contiguous. The cog loop stops at the
  first empty entry, so an entry after it is not read.
- ⚠️ `_gen_region_tables.py` imports the host module from the fixed path
  `polyhost/services` of the PolyKybdHost checkout: `POLYKYBD_HOST_DIR`, or the
  `PolyKybdHost` directory next to this repo when that is not set.
- ⚠️ `iso_lang_country.py` is frozen, with byte-identical copies in the host and the rig.
  A new language does not change it.

## Related

- [`../README.md`](../README.md)
- [`../../docs/lang/future-languages.md`](../../docs/lang/future-languages.md)
- [`../../docs/features/intl-layer.md`](../../docs/features/intl-layer.md)
- [`../../docs/display/legend-layout.md`](../../docs/display/legend-layout.md)
