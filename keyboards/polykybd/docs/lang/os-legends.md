# Keycap legends per host OS

## The rule

**A keycap shows what the reference layout of its language types on the computer in use**
(maintainer, 2026-12-25), on Windows, Linux and macOS. The base, Shift and Caps Lock legend
of every key is what the key types. An AltGr hint is what AltGr types, and it is there only
for a character that people use (*AltGr hints* below). The German 2 key shows ² on Windows
and Linux, and “ on macOS, because Option+2 types “ there.

- The reference layout is the one that the system installs for the language, or the one that
  the host app selects on Linux. `lang/os_layouts.yaml` names it.
- A language without a layout on a system has `none` there: the host app offers to install the
  layout of the keycaps, or the keyboard types Unicode. Its legends are still compared where
  they come from a layout of another system (`same_as` in `lang/os_layouts.yaml`) or from what a
  Windows layout types while Caps Lock is on (`caps_lock`).
  Inuktitut (iu-CA) on Windows shows what Naqittaut types while Caps Lock is on.
- When versions of a system differ, the newest one decides (maintainer, 2026-12-25). A legend
  that an older version does not type does little harm. AltGr+Y types the Khmer letter ឲ on
  Windows 11, not on Windows Server 2025, and AltGr+U types the Ukrainian ґ since xkb 2.46
  (Ubuntu 26.04).
- **The key left of `1` and the key beside Shift on macOS.** macOS swaps the characters of these
  two keys when it takes a keyboard for an ISO one, and the user chooses the type. The tables
  have the type whose two keys agree better with the Windows layout of the language
  (`as_typed()` in `scripts/check_legends_os.py`): German `^` and `<`, US `` ` `` and `§`.
- An exception needs a reason with the date the maintainer agreed
  (`lang/legend_os_accept.yaml`). CI fails on any other difference.
- A character that no font has gets no legend. Today these are U+20C1 and U+0310, both
  AltGr characters. The test fails when a font gets one of them.
- An invisible character shows its sign in a dotted box, always at full size: ZWNJ, ZWJ,
  ZWSP, NBSP, NNBSP, LRM, RLM and the Mongolian FVS1 to FVS3 and MVS. The drawings are in
  [`fonts/invisible_signs.py`](../../fonts/invisible_signs.py), the names are `BOX_ZWNJ` and so
  on. FVS1 to FVS3 and MVS have no name: their cells in `mn-CN` have the character itself. An
  AltGr hint does not show one of these signs.
- The space bar shows its sign where the layout types something else than a space: Persian on
  Linux types ZWNJ with Shift. The keyboard types that sign too when it sends the characters
  itself.
- A dead key shows its accent ([`dead-keys.md`](dead-keys.md)).
- **The tables have the character that a key types, brackets included** (maintainer,
  2026-12-25). The text of a right-to-left language shows a bracket mirrored, so the keyboard
  draws it mirrored: Shift+9 of Arabic types `)`, the table has `)`, and the keycap shows
  `(`. `lang_is_rtl()` says for which languages; a custom language counts when most of its
  letter keys have a letter of such a script. `base/bidi_mirror.h` has the pairs, and
  `kdisp_set_mirror_brackets()` mirrors every glyph lookup while a legend is measured and drawn.

## Unused keys

A key that types nothing shows the US character with every other line dark. Example: Q in Ol
Chiki on Windows shows a striped `q`. The key works, and the layout has nothing on it
(maintainer, 2026-12-29).

- The legend in the tables is `U" "`, as before, and the key types nothing. `render_unused_key()`
  in `keys_com/render_key.c` draws the US character at the position it has in English (US). The
  first line of its ink is lit.
- Unused means: no character alone, with Shift, with AltGr or with both. A key that has only
  a Shift or an AltGr character shows that one, and no US character.
- A key that types something only with Caps Lock is unused while Caps Lock is off. macOS has
  seven, for example Z in Hindi.
- The picture is the same while Shift or AltGr is held.
- The bracket is not mirrored in a right-to-left language: it is the one of the US key.
- A custom language follows the same rule for a key whose legend is a space.
- PolyKybdHost draws the same in `tools/oled_preview.py` (`key_is_unused()`) and in the keycap
  tuner (`isUnused()`).

⚠️ Before you call a key unused, check that the layout has no dead key there. The key A of
Amharic on Linux looked empty, because the reader of the layouts did not know the dead vowels
([`dead-keys.md`](dead-keys.md) → *Ethiopic vowels*).

## The checks

| Check | What it finds | Runs |
|---|---|---|
| `scripts/check_legends_os.py` | a legend that is not what the layout types | every PR |
| `tests/os_layout_rules_test.py` | a missing legend, a cell in a row that is never drawn | every PR |
| `tests/typed_legends_test.py` | a legend that the keyboard types as another character | every PR |
| `scripts/check_layout_letters.py` | a reference layout that cannot type a letter of its language | every PR |
| `scripts/check_layout_log.py` | a reference layout that changed, or types something else, without a dated reason; a return to an earlier layout | every PR |
| `.github/workflows/polykybd-os-layouts.yml` | a stored layout that is not what Windows, macOS, xkb or Microsoft's list have today | every month, and on a PR that changes the stored layouts |

| File in `lang/` | What it is | Written by |
|---|---|---|
| `os_layouts.yaml` | the reference layout per language and OS | hand |
| `layout_log.yaml` | every change of a reference layout: date, tested version of the system, reason | hand |
| `os_typed.yaml` | the characters those layouts type | `scripts/snapshot_os_layouts.py` |
| `cldr_writing.yaml` | the letters, quotation marks and currency of each language | CLDR 49 |
| `legend_os_accept.yaml` | the exceptions, each under a reason | `check_legends_os.py --accept` |
| `layout_lacks.yaml` | the letters that a reference layout cannot type, each under a reason | hand |

The checks of a PR need no network and no OS library. Their input is only files in this
repository.

Before you change a legend because an OS types something else:

1. Look up the language in `os_layouts.yaml`. The Windows entry is the layout Microsoft
   installs for the language ("Default input locales for Windows language packs"); another
   one needs a `why`. The Linux entry is the layout the host app selects.
2. If the layout there is wrong, correct `os_layouts.yaml`, run `snapshot_os_layouts.py`, and
   copy the file to PolyKybdHost `tests/input/data/`, where a test compares it with what the
   host selects. Faroese had Danish, which has no ð (2026-12-25).
   Read the language in `layout_log.yaml` first, and add an entry there: the date, the version
   of the system the layout was read from, and the reason. Going back to an earlier layout
   needs a newer version of the system or a decision by the maintainer (`back`).
   When a newer version of a system types something else, add it under `versions`.
3. Let the generators write the legends, never by hand:

   ```bash
   python3 lang/scripts/gen_os_legends.py --write      # base, Shift, Caps Lock
   python3 lang/scripts/gen_altgr_hints.py > hints.txt # AltGr, for the host's tools/apply_tuner.py
   python3 lang/scripts/gen_dead_levels.py --host <PolyKybdHost>
   bash dev/scripts/run_cog.sh
   ```

   All of them print nothing when the tables are right. Then look at the changed keycaps.
4. A cell that must differ goes under a reason: `check_legends_os.py --accept <reason>
   --only <language>`, with `--why` for a new reason. Ask the maintainer first, and write the
   date in `confirmed`. `--review` lists the reasons.

- Caps Lock on Linux is confirmed by typing (`scripts/type_linux_layouts.py`). On Windows it
  is read from the layout itself on Windows 11 (PolyKybdHost
  `scripts/dump_windows_layouts.py`), because CLDR 42 has the Shift character where Caps Lock
  acts on AltGr only.
- The space bar with AltGr is not compared.
- ⚠️ ar-MA, ar-DZ and ar-TN were changed twice in two days, 21 cells back to their old
  value, because no file said that their layout is Arabic (102) AZERTY.

## How it works

`lang/lut/` has one legend set per language, for Windows. `lang/os_legends.yaml` replaces
single cells while the keyboard runs on one OS.

- `lang/os_legends.yaml` maps language → OS (`linux`, `macos`, `windows`) → keycode →
  cell (`base`, `shift`, `caps`, `altgr`). A cell value is plain text, a named glyph
  from `named_glyphs.h`, or a `U"..."` literal, as in `key_lut`. Several glyph names
  or literals separated by spaces are joined, as in `key_lut`; any other text is
  drawn as written. `""` clears the cell.
- Quote every value. YAML reads an unquoted `4` as a number and `~` as null, and cog
  fails on a value that is not a string. `&`, `[` and `*` at the start of a value are
  YAML syntax.
- An empty `caps` cell makes Caps Lock act as Shift on that key. A `base` entry on a key
  whose `key_lut` base cell is empty stops the key from taking its cells from en-US, so
  give it a `caps` entry too when Caps Lock does not type the Shift character (a digit
  or punctuation key).
- `dev/scripts/run_cog.sh` writes the `os_legends` table and its compact form
  (`lang/README.md` → *The compact tables*). `linux` covers
  `POLY_OS_LINUX`, `POLY_OS_LINUX_GNOME` and `POLY_OS_LINUX_KDE`. Android and an
  unknown OS keep the `key_lut` legends.
- The OS is `active_os`: a manual pin (`KC_OS_SET_*`), else the OS the host app sends
  (cmd 29), else QMK USB detection (`process_detected_host_os_kb()`). So the overrides
  work without the host app. USB detection reports Android as Linux, so an Android
  device gets the Linux legends unless Android is pinned. The last OS is stored in
  EEPROM and is used from boot.
- `lang_cell()` checks the table before `lang_plane`, so `translate_keycode()`, the
  Shift preview and the AltGr hint all use the override. The keycaps redraw when the
  active OS changes (`master_state_sync_tick()`).
- Where an override replaces a base or Shift legend, `translate_keycode_only_shift()`
  decides at run time whether the Shift preview is only the other case of the base
  letter. `ulang_case_pair()` decides; it covers Latin Extended Additional
  (ọ Ọ, ụ Ụ, ṅ Ṅ) for the Igbo and Yoruba overrides. `shift_preview_redundant` is built from `key_lut` and does not know the
  override.
- A key whose base legend is empty (`"base": ""`, or no base in the column and no
  `base` entry) takes its base, Shift and Caps legends from en-US. Its AltGr legend
  is still the key's own AltGr cell (an `altgr` entry here included); only a key
  with no AltGr cell takes en-US's (`translate_keycode_only_altgr()`).
- cog fails on an unknown language, OS, keycode or cell name, and on a value that looks
  like a glyph name but is not in `named_glyphs.h`. It also fails on a
  `shift` or `caps` entry for a key whose `key_lut` base cell is empty, without a `base`
  entry: `translate_keycode()` takes such a key from en-US and would never read it.
- `dev/tools/check_glyph_coverage.py` checks the override glyphs too.
- The # key left of Enter has the code of the backslash key, so its legends are in the
  `KC_BACKSLASH` row. A `KC_NONUS_HASH` cell is never drawn.
- Preview: the keycap tuner (`PolyKybdHost/tools/gen_keycap_tuner.py`) has a Linux and a
  macOS view.

## AltGr hints

- **While Shift is held the hint shows the Shift+AltGr character**, and no hint where
  Shift+AltGr types nothing (maintainer's rule, 2026-12-23). Shift+AltGr held draws the
  same character at full size, or the Shift legend. cog writes the table `shift_altgr[]`
  from `lang/shift_altgr.py`, which compares the AltGr cell with the reference layouts
  (`os_typed.yaml`). Nothing is entered by hand. The cell stays unchanged with Shift when it
  is no answer to "what does AltGr type": the kana and the Latin letters of Cherokee.
- **A key with no AltGr hint shows its Shift+AltGr character at rest with every other line
  dark** (maintainer's rule, 2026-12-25): `}` on 0 of Russian on macOS. A solid hint is typed
  with AltGr, a striped one with Shift+AltGr. While Shift is held it is solid.

  Only everyday characters: ASCII signs and digits, quotation marks, currency signs, the signs
  £ ¢ ¥ § ° • ™ – — … ± × ÷, and letters that `lang/altgr_usage.yaml` does not call rare. ॐ,
  the Sanskrit vowels and ¦ show only while Shift is held. `at_rest()` in `lang/altgr_use.py`
  decides it: 136 legends of 35 languages. `python3 lang/shift_altgr.py --rest` prints them.

  In C: the flag `SHIFT_ALTGR_AT_REST` in `shift_altgr[]`, `translate_keycode_rest_hint()`, and
  `kdisp_set_gfx_scanline()` in `keys_com/render_key.c`. These hints have no cell, so nobody can
  move one with the tuner: when one would touch the Shift preview, the code moves it to the right.
- **A keycap shows an AltGr character only when it is used** (maintainer's rule,
  2026-12-23). `lang/altgr_use.py` has the list: what the national Windows layout types with
  AltGr; an ASCII sign, a letter or a quotation mark of the language and a currency sign
  that no key types without AltGr; and on the digit and symbol keys £ ¢ ¥ § ° • ™ – — … ± × ÷.
  The other characters of xkb and macOS (ð ŋ ħ ← ⅜ ¹ ∞) have no hint. A character on two
  keys is shown once.

  `python3 lang/altgr_use.py` prints the characters per layout and OS.
  `lang/altgr_use.yaml` has the decisions by hand, with the reason. The letters, quotation
  marks and currency are in `lang/cldr_writing.yaml` (CLDR 49).
  `lang/scripts/gen_altgr_hints.py` prints the cells for `apply_tuner.py`.
- No hint repeats a legend of its key (`lang/tests/altgr_use_test.py`): the Gujarati 1 key
  shows ૧ on Linux and has no ૧ hint, although xkb types it with AltGr too.
- **The large digit is the one the key types without a modifier** (maintainer, 2026-12-24).
  The other digits are the AltGr hint, only when AltGr types them.
- **The keyboard types 1 to 0 with AltGr where the layout has no key for them** (maintainer,
  2026-12-25): *Digits that the keyboard types* below.

## Digits that the keyboard types

Some layouts have no 1 to 0 on the main keys, for example Thai on Windows and Bengali on
Linux. There AltGr and the number key type the digit, and the keycap shows it as the AltGr
hint. The keyboard sends the keypad digit, as the Num layer does, so nothing is installed.

| Bengali (India) on Linux, key 4 | before | now |
|---|---|---|
| the key | ৪ | ৪ |
| Shift | nothing | nothing |
| AltGr | ₹ | 4 |
| Shift+AltGr | nothing | ₹ |

`lang/altgr_digits.py` decides it from `os_typed.yaml`. Nothing is entered by hand:

- A digit is missing when no level of a main key types it, Caps Lock included. Cherokee on
  Linux has 1 to 3, so only 4 to 0 are added.
- The character that AltGr typed before moves to Shift+AltGr: ₹ on 4 (nine Indic layouts on
  Linux), ₽ on 8 (Bashkir on Windows), ` ~ ´ on 5 7 8 (Vietnamese on Linux).
- A layout keeps its number row when more than three characters would move, or when a key
  uses both AltGr levels: Pashto, and on Linux Tibetan, N'Ko and Khmer. The Num layer types
  the digits there.
- Windows and Linux only. The one macOS layout that fits, Persian, types ۱ to ۰ on the
  keypad too.

| OS | Languages |
|---|---|
| Windows | th-TH kk-KZ bn-IN as-IN ku-IQ ba-RU bo-CN nq-GN |
| Linux | th-TH kk-KZ bn-IN bn-BD as-IN gu-IN pa-IN kn-IN ml-IN or-IN te-IN ne-NP hy-AM vi-VN am-ET ti-ER ti-ET lo-LA ck-US |

cog writes the table `altgr_digits[]` of `lang/lang_lut.c`, and `check_legends_os.py`
compares the keycaps with the layout plus these digits. `base/altgr_digit.h` (pure,
`make test:polykybd_altgr_digit`) decides what one press sends, and
`keys_com/user_lang_type.c` sends it:

- **AltGr waits.** In these languages the computer gets AltGr with the first key that needs
  it. On a Windows layout without AltGr the right Alt key is Alt: with a keypad digit it
  types a character code, and alone it opens the menu. AltGr pressed and released alone is
  sent as a tap.
- When Num Lock is off, the keyboard turns it on for the digit and off again.
- A held key types one digit and does not repeat.
- An AltGr from a tap-hold key is already down at the computer. It is released for the
  digit and pressed again.
- The typing modes that send Unicode (`docs/features/user-languages.md`) type the digit
  from the legend, so this code is off there.
- The keypad was checked on Windows Server 2025 (217 layouts, all type 1 to 0) and with
  libxkbcommon (all 142 layouts of `os_typed.yaml`).

## Decisions for single languages

- ck-US shows the Latin letters on AltGr as orientation on every OS, also on Linux, where
  xkb `us(chr)` does not type them (maintainer, 2026-12-22). On Windows 1 2 3 type whole
  words (ᏣᎳᎩ, ᎣᏏᏲ, ᏩᏙ).
- cr-CA shows the Cree syllable of each Latin letter on AltGr as orientation. No system has a
  Cree layout, so AltGr does not type it (`syllabics-hint`, maintainer, 2026-12-24).
- he-IL and yi-IL follow Microsoft Hebrew (Standard) (`kbdhebl3.dll`), which is also xkb `il`.
  Shift types the Latin capital, and the keycap shows it only while Shift is held (`\x19`,
  `HINT_HELD`).
- bn-BD and as-IN on Linux use xkb `in(ben)`. xkb `bd` types another character than the keycap
  on 32 keys.
- ha-NG on Linux uses plain `ng`: `ng(hausa)` has no ɓ or ƙ.
- bo-CN on Linux: M is the subjoin key and types no character; its legend is the halanta on
  the dotted circle.

The reasons behind the legends (Shift previews, AltGr hints, accents, digits, which layout a
column follows) are collected for all repos in
[`polykybd-claude/docs/glyph-decisions.md`](https://github.com/thpoll83/polykybd-claude/blob/main/docs/glyph-decisions.md).
