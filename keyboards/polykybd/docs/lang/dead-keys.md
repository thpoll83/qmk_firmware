# Dead-key legends

A dead key types nothing when it is pressed. It adds its accent to the next key (`´`
then `e` types `é`). PolyKybd normally only draws the keycap: the OS layout decides what the
key types. This page is the rule for what a dead key's keycap shows.

## The rule

1. **A dead key shows the spacing form of its accent**, as one character.
2. **Choose the form in this order:**
   1. ASCII, if the accent has an ASCII form: `^` `~` `` ` ``.
   2. Latin-1: `´` `¨` `°` `¸` `¯`.
   3. A spacing modifier letter (U+02B0–U+02FF): `ˇ` `˘` `˝` `˛` `˙`.

   So the tilde is `~`, not `˜`; the circumflex is `^`, not `ˆ`. The ring above is `°`,
   not `˚`: it is the form the Windows layouts type and the printed keycaps show.
3. **No combining marks** (U+0300–U+036F) and no dotted circle `◌` in a legend.
4. **Size.** The base and Caps cells of a dead key name the larger accent glyph
   (`DK_ACUTE`, `DK_CIRCUMFLEX`, …, 14 px; `docs/display/legend-rendering.md` →
   *Dead-key accents*). The Shift and AltGr cells keep the 27 px accent, because they are
   also drawn as small previews beside the base legend.
5. **No mark for "dead".** A dead `^` and a key that types `^` look the same.

| xkb dead keysym | Glyph | Accent drawn |
|---|---|---|
| `dead_acute` | `DK_ACUTE` | `´` |
| `dead_grave` | `DK_GRAVE` | `` ` `` |
| `dead_diaeresis` | `DK_DIAERESIS` | `¨` |
| `dead_circumflex` | `DK_CIRCUMFLEX` | `^` |
| `dead_tilde` | `DK_TILDE` | `~` |
| `dead_abovering` | `DK_RING` | `°` |
| `dead_caron` | `DK_CARON` | `ˇ` |
| `dead_breve` | `DK_BREVE` | `˘` |
| `dead_doubleacute` | `DK_DOUBLE_ACUTE` | `˝` |
| `dead_ogonek` | `DK_OGONEK` | `˛` |
| `dead_cedilla` | `DK_CEDILLA` | `¸` |
| `dead_abovedot` | `DK_DOT_ABOVE` | `˙` |
| `dead_macron` | `DK_MACRON` | `¯` |

Greek polytonic (gp-GR) has 12 more: `DK_PERISPOMENI`, `DK_YPOGEGRAMMENI`, `DK_PSILI`,
`DK_DASIA`, their combinations with varia, oxia and perispomeni, and `DK_DIALYTIKA_TONOS`
and `DK_DIALYTIKA_VARIA`. Its Shift cells use them too: at 27 px the two breathings are
3 px wide and cannot be told apart. On Linux gp-GR has three of them on other keys: `ͺ` on `]`,
`᾿` on Shift+`;` and `῾` on Shift+`'`. The two breathings show only while Shift is held.

### The line below and two accents

Six more glyphs are for languages of North America, whose layouts only macOS has (set 13).

| Glyph | Drawn | On |
|---|---|---|
| `DK_LINE_BELOW` | a line on the baseline, `_` | cw-US, ci-US |
| `DK_LINE_BELOW_ACUTE`, `DK_LINE_BELOW_CIRCUMFLEX` | the accent above the line | ci-US |
| `DK_OGONEK_ACUTE`, `DK_OGONEK_GRAVE`, `DK_OGONEK_MACRON` | the accent above the ogonek | ap-US |

- The two accents stand above each other, as they do on the letter.
- Their Shift cells use `DK_*` glyphs too. `lang/dead_levels.yaml` reads the dead keys from xkb,
  which has no layout for these languages, so the glyph is what tells the firmware that the key
  is dead.
- `os_typed.yaml` writes the line below as `_`, or `ˍ` where macOS has the combining mark.

### Ethiopic vowels

The Linux layout of am-ET, ti-ER and ti-ET has the vowels as dead keys, before the consonant:
`ኣ` then `ለ` types `ላ`. The keycap shows the vowel's own letter (maintainer, 2026-12-29).

| Key | Alone | With Shift |
|---|---|---|
| A | `ኣ` | `ኳ` |
| E | `ኤ` | `ኴ` |
| I | `ኢ` | `ኲ` |
| O | `ኦ` | `ኰ` |
| U | `ኡ` | `ኵ` |
| C | `ቸ` (not dead) | `እ` |

They are dead only there. The same letter on Windows or macOS is a character the key types.

## Which keys are dead keys

A key counts as a dead key when its **base level** is a dead key in the xkb layout the
host picks for the language. `lang/scripts/dead_key_cells.py --host <PolyKybdHost>`
lists those cells, and with `--apply` it writes the `DK_*` glyph into the base and Caps
cells. Run `dev/scripts/run_cog.sh` after it.

- ⚠️ A key that is a dead key only on Windows or macOS is not found, and keeps the
  27 px accent. Use the CLDR release-42 Windows file (`lang/scripts/dl-layouts.sh`) to
  check such a key by hand.
- A key that types the plain character (`^` and `~` on en-US) keeps the 27 px legend.
- Not every spacing accent is a dead key: zh-TW `ˋ` is a Bopomofo tone mark.

The keyboard also types the characters itself in some cases, and then it composes the
accents ([`user-languages.md`](../features/user-languages.md) → *Dead keys*). For that it
must know every dead key, not only the ones on the base level. `lang/dead_levels.yaml` lists
the Shift, AltGr and Shift+AltGr legends that are dead keys, from xkb, and under `linux` the
Ethiopic vowels, base legend included (`lang/scripts/gen_dead_levels.py --host <PolyKybdHost>`). Run it again after a change to an
accent legend, then `dev/scripts/run_cog.sh`.

## Importing a layout from CLDR

CLDR Keyboard 3.0 files mark a dead key with a marker (`output="\m{acute}"`), which has
no visible form. Its keycap comes from:

1. the file's `display` element for that marker, if there is one;
2. otherwise the accent its transforms add (`from="\m{acute}($[vowels])"`,
   `to="$1\u{0301}"`): the spacing form of that combining mark, by the rule above;
3. otherwise nothing: leave the cell empty and report it.

## Checks

- All `key_lut` cells follow this rule (checked 2026-12-21): no cell draws `˜`, `ˆ`, `˚`,
  `◌` or a combining mark.
- The Shift-preview rule (`lang/shift_preview.py`) treats a `DK_*` glyph as its accent, so
  a dead key with the same accent on Shift draws no duplicate preview.
