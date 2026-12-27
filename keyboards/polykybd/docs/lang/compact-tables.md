# The compact legend tables

The legend of every key in every language is in flash. This page describes the format
the firmware compiles (`lang/lang_compact.h`), how a lookup works, and how to change it.
Numbers are from 2026-12-27: 246 languages, 54 keys, split72.

## Why

The readable tables in `lang/lang_lut.c` hold one 4-byte pointer per cell:

| table | content | size |
|---|---|---:|
| `lang_plane[key][lang * 4 + variant]` | the four cells of a key: base, Shift, Caps, AltGr | 212,544 B |
| `os_legends[]` | cells that differ on one OS, 12 B per entry | 132,120 B |
| `shift_altgr[]` | the Shift+AltGr hint, 8 B per entry | 53,200 B |

Most of that repeats. In `lang_plane`, 63 % of the cells are `NULL`, 97 of the 246
language columns are copies of another one (40 languages share one column, among them
en-AU, en-NZ and id-ID), and 19,532 filled cells point to only 3,028 legends. The entries
of the other two tables stored their language, which their position already gives.

## The tables

All are `static const`, so they stay in flash. Nothing is unpacked into RAM.

| table | element | count | size |
|---|---|---:|---:|
| `legend_column_of[lang]` | `uint8_t`, a column | 246 | 246 B |
| `legend_column[column][key]` | `uint16_t`, a group | 150 × 54 | 16,200 B |
| `legend_group[group][variant]` | `uint16_t`, a legend number | 2,665 × 4 | 21,320 B |
| `legend_text[number]` | pointer to the legend | 3,961 | 15,844 B |
| `compact_os[]` | 4 B entry | 11,010 | 44,040 B |
| `compact_both[]` | 4 B entry | 6,650 | 26,600 B |
| `compact_os_start[]`, `compact_both_start[]` | `uint16_t` | 247 each | 988 B |

Together 125 KB in place of 399 KB. The strings themselves are the same in both forms.

- **A legend number** replaces a pointer everywhere. `legend_text[0]` is `NULL`, so the
  number 0 is an empty cell. All three kinds of table share the list.
- **A group** is the four cells of one key in the order of `enum variation_index`. Two
  keys with the same four cells share a group, in any language. The empty group (four
  zeros) alone covers 6,542 of the 13,284 language-key pairs.
- **A column** is the 54 groups of one language. Languages with equal columns share one.

An entry of `compact_os` and `compact_both`:

```c
typedef struct {
    uint8_t  key;      // sorted within a language
    uint8_t  os_mask;  // OS_LEGEND_WINDOWS, _MACOS, _LINUX
    uint16_t text;     // a legend number
} compact_legend_t;
```

- `compact_os`: `key` = `row << 2 | variant`.
- `compact_both`: `key` = `row`, plus `SHIFT_ALTGR_AT_REST` (0x80) when the keycap shows
  the character at rest too.
- The entries of a language are `start[lang]` to `start[lang + 1] - 1`.

⚠️ **An entry with number 0 is not the same as no entry.** The entry clears the cell on
that OS. Without an entry the cell of the column stays.

## A lookup

`lang_cell(lang, row, variant)` in `lang_lut.c`:

1. **The OS entry.** `compact_os_legend()` searches the entries of the language for the key by
   bisection, then takes the first one whose `os_mask` has the bit of the active OS. When there is
   one, its legend is the answer, also when it is empty.
2. **The column.** Otherwise `compact_plane_cell()` reads four tables, with no search:

```c
legend_text[legend_group[legend_column[legend_column_of[lang]][row]][variant]]
```

The callers fill an empty base cell from en-US, as before. The three user language
slots do not use these tables (`user_lang.h`).

### Example: Q on a German keyboard

de-DE is language 1, `KC_Q` is row 16.

| step | read | result |
|---|---|---|
| column | `legend_column_of[1]` | 1 |
| group | `legend_column[1][16]` | 55 |
| cells | `legend_group[55]` | `{0, 0, 0, 102}` |
| AltGr | `legend_text[102]` | `@` |

- Base, Shift and Caps are 0, so the key takes `q` and `Q` from en-US.
- On macOS, `@` is on AltGr+L. `compact_os` has an entry for Q with `key` 67 (16 × 4 + 3)
  and the number 0: the AltGr cell is cleared. The entry with `key` 47 (row 11, `KC_L`)
  has the number of `@`.
- On Linux, `compact_both` has an entry with `key` 16 and the number of `Ω`: the hint
  while Shift is held.

The numbers change when a table is generated again. Only the structure is fixed.

## Changing a legend or adding a language

Edit the YAML in `lang/` as before and run `dev/scripts/run_cog.sh`. It writes
`lang_lut.c` with cog, then `lang_compact.h` with `lang/scripts/gen_compact_lang.py`,
which parses the readable tables of `lang_lut.c`. Commit both files.

⚠️ `cog -r lang/lang_lut.c` alone leaves `lang_compact.h` stale, and the keycaps keep the
old legends. CI fails on it.

The readable tables stay because `check_glyph_coverage.py`, `emoji_dict.py` and the tests
parse them. `-e POLYKYBD_FULL_LANG_TABLES=yes` compiles them in place of the compact ones,
for an A/B run.

### Limits

The generator stops when a limit is reached:

| limit | now | reason |
|---|---:|---|
| 256 columns | 150 | `legend_column_of` is `uint8_t`; make it `uint16_t` (+246 B) |
| 64 keys | 54 | `row << 2 \| variant` is `uint8_t` |
| 65,535 groups, legends | 2,665 and 3,961 | `uint16_t` |

## Checks

`lang/tests/compact_lang_test.py` compiles `lang_lookup.h` on the host next to the readable tables
and compares every language, key, variant and OS. It also breaks one entry on purpose
and expects a mismatch.

Measured on the rig (split72, 6475867051 against c0c455c202): the image went from 946 KB
to 673 KB, RAM is the same, and every performance metric stayed inside the usual spread.
The perf suite draws mostly overlays, so it says little about the time of a language
switch.
