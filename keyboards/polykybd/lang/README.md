# `lang/lut/`: the language tables

The YAML files in `lut/` are the source for everything cog generates under
`keyboards/polykybd/`. `lang_table.py` reads them and gives the cog blocks the same
sheet API the old `lang_lut.xlsx` workbook had (`wb["key_lut"].cell(row=, column=)`).
Regenerate with **`dev/scripts/run_cog.sh`** (from `keyboards/polykybd/`); it needs
`cogapp` + `pyyaml`. A clean run must leave the tree **unchanged**, so any diff after
running it means the tables and the committed headers have drifted.

Tables, and what reads them:

| File | Sheet | Consumer | Generates |
|---|---|---|---|
| `lut/key_lut/NNN-<code>.yaml` (one per layout, the name in lowercase: `001-de-de.yaml`) + `lut/key_lut/_rows.yaml` (row names) | `key_lut` | `lang/lang_lut.c`, `lang/lang_lut.h`, `keycode_helper.h`, `poly_keymap.c`, `hid_com.c`, `uni.h` | the per-language keycap tables, `LANG_*`/`KCL_*` enums, the packed language list |
| `lut/named_glyphs.yaml` | `named_glyphs` | `lang/named_glyphs.h` | one `#define NAME U"\xHH"` per `[NAME, HEX]` entry |
| `lut/latin_sup_ex.yaml` | `latin_sup_ex` | `lang/lang_lut.c` | `latin_ex_map[52][10]`, the Intl-layer latin variations, upper-case then lower-case letter in pairs |

A layout file holds `cells: {row name: [base, shift, caps, altgr]}`. Row names are
the keycodes (`KC_Q`), the settings rows (`{letter.voffset}`) and `row<N>` for an
unnamed row. The file number is the layout's position, so `000-` to the last number
must have no gap. An empty cell is `null`.

## Editing the tables

Edit the YAML by hand, or use `scripts/lut_edit.py` (`set-cell`, `add-layouts`,
`insert-setting`, `add-glyphs`, `add-latin`; see [`scripts/README.md`](scripts/README.md)).
Then run `dev/scripts/run_cog.sh` and check the diff of the generated files.

To work in a spreadsheet, export, edit and import again:

```bash
python3 scripts/yaml_to_xlsx.py /tmp/lang_lut.xlsx     # tables -> workbook
# edit in Excel or LibreOffice, save as .xlsx
python3 scripts/xlsx_to_yaml.py /tmp/lang_lut.xlsx     # workbook -> tables (values only)
```

Both scripts need `openpyxl`. The import reads values only. The helper columns of the export (the decimal and
hex forms in `named_glyphs`, the hex row under each `latin_sup_ex` letter) are
formulas and are computed again from the characters on the next load.

## The `named_glyphs` table and `named_glyphs.h` must agree

`named_glyphs.h` is generated, but it has been hand-edited before, and the table
then stops matching. That is not cosmetic: regenerating **deletes** any macro the
table lacks, and those macros are used in real legends, so `dev/scripts/run_cog.sh`
breaks the build. It happened with `ICON_OS_WINDOWS`/`_LINUX`/`_ANDROID`/
`ICON_MAC_CONTROL` (0x94–0x97, added to the header only) versus
`ICON_VOL_UP`/`_VOL_DOWN`/`ICON_BONGO_CAT` (0x89/0x8A/0x93, left in the table after
their glyphs were dropped from `IconsFont`).

**Add the entry to `lut/named_glyphs.yaml`, not the macro to the header.** A name
here is only useful if `fonts/gfx_icons.h` has a glyph at that codepoint. That file
is hand-maintained, except the block `dev/tools/midi_glyphs.py` writes and the hint
block `dev/tools/hint_icons.py` removes, and it is the other half of the contract.
Keep the entries in ascending codepoint order.

## The picker binding: `Intl` + **Ctrl** + a letter, then a digit

Hold `Intl` (`MO(_ADDLANG1)`) and a letter types that letter's chosen variation;
add **Ctrl** and the number row becomes the picker for the last letter pressed.
Shift (or Caps) selects which *case* the pick applies to, and may be pressed at any
point before the digit. The binding lives in one place, `LATIN_PICKER_MOD`
(`poly_keymap.c`).

⚠️ **It was Alt, and must not go back.** The picker swallows the keys it handles
(`process_record_user` returns `false`), so the host only ever saw the modifier go
down and up again — and a bare Alt tap is how Windows activates the menu bar, which
pulled focus out of the text field in a lot of programs. That is exactly the moment
you are typing accented letters. A bare Ctrl tap does nothing in those same apps.

The same swallow is why modifiers are now explicitly let through
(`IS_MODIFIER_KEYCODE` → `return true`): the Shift *press* used to be eaten too, so
`get_mods()` never gained the bit and the upper-case row could only be reached by
holding Shift **before** opening the picker.

## `latin_sup_ex` rows are `(UPPER, lower)` pairs and the label carries the case

Each letter in `lut/latin_sup_ex.yaml` is an `[letter, [variations]]` entry, the
upper-case letter first and the same letter lower-cased next, and the cog keys its
table by that label. A mis-cased label
therefore makes one case overwrite the other and leaves the mislabelled letter's own
row empty — which shipped for ~2 years as "`Intl+i` does nothing, `Intl+Shift+I`
types the lower-case form" (the lower-case entry was labelled `I`). The cog now **fails the build** on a
duplicate label rather than emitting a quietly wrong table, so a repeat is loud.

### Adding a variation: `lut_edit.py add-latin`

```bash
./scripts/lut_edit.py add-latin --dry-run S 'Ș' s 'ș'   # report, change nothing
./scripts/lut_edit.py add-latin           S 'Ș' s 'ș'
cd .. && dev/scripts/run_cog.sh
```

It appends to the first free slot of each named letter in `lut/latin_sup_ex.yaml`.

Pass **both** cases in one go. The table is case-symmetric, and half a pair is the
shape of the bug the section above describes, so a one-case command is refused
unless you pass `--allow-asymmetric`. Naming one letter twice is fine: the
variations go into consecutive slots.

Two things it will not do for you. A letter has at most **`LATIN_EX_VARIATIONS` (36,
`lang_lut_ext.h`)** variations; the picker shows `LATIN_PICKER_SLOTS` of them at a time
(12 on split72, 10 on split42) and pages through the rest. And the glyph must exist in a **resident** font or the keycap draws
nothing without a font pack; check with `PolyKybdHost/tools/gfx_font.py` against
`fonts` before adding (Latin-1 Sup / Ext-A / Ext-B are all covered by the
`latin` category, which is `resident: true`).

## Subfolders

- [`scripts/`](scripts/): the scripts that edit `lut/`, and the generators.
- `lang_table.py`: reads `lut/` for the cog blocks and writes it for the scripts.
- `os_legends.yaml`: legends that differ by host OS, applied over `key_lut`
  ([`docs/lang/os-legends.md`](../docs/lang/os-legends.md)). cog reads it with the
  tables when it regenerates `lang_lut.c`.
- `os_layouts.yaml`, `os_typed.yaml`: the reference layout of each language per OS and what it
  types. A keycap must show that; the exceptions are in `legend_os_accept.yaml`.
- `lang_compact.h` (generated) and `lang_lookup.h`: the legend tables the firmware compiles.
- [`tests/`](tests/): the tests of the tables; CI runs them.

## The compact tables

`lang_lut.c` holds three readable tables: `lang_plane`, `os_legends` and `shift_altgr`.
Other tools parse them, but the firmware does not compile them.
`scripts/gen_compact_lang.py` writes the same legends to `lang_compact.h` without the
empty and repeated cells (398 KB to 123 KB on 2026-12-27, no RAM):

- `legend_column_of[lang]`: languages with equal columns share one.
- `legend_column[column][key]`: the number of a group of four cells (base, Shift, Caps, AltGr).
- `legend_group[group][variant]`: the number of a legend, 0 for an empty cell.
- `legend_text[]`: every legend once.
- `compact_os[]`, `compact_both[]`: `os_legends` and `shift_altgr` with 4 bytes per entry,
  sorted by key, so `lang_lookup.h` finds an entry by bisection.

⚠️ After a change to `lang_lut.c`, run `dev/scripts/run_cog.sh`, not `cog` alone: a stale
`lang_compact.h` keeps the old legends on the keycaps. CI fails on it.
`-e POLYKYBD_FULL_LANG_TABLES=yes` compiles the readable tables, for an A/B run.
