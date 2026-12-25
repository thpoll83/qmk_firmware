# Keycap legends per host OS

`lang/lut/` has one legend set per language. Some layouts type different
characters on Windows, macOS and Linux, so one set cannot be right everywhere.
`lang/os_legends.yaml` replaces single cells while the keyboard runs on one OS.

## How it works

- `lang/os_legends.yaml` maps language → OS (`linux`, `macos`, `windows`) → keycode →
  cell (`base`, `shift`, `caps`, `altgr`). A cell value is plain text, a named glyph
  from `named_glyphs.h`, or a `U"..."` literal, as in `key_lut`. Several glyph names
  or literals separated by spaces are joined, as in `key_lut`; any other text is
  drawn as written. `""` clears the cell. The reason for each OS block is a comment
  above it.
- Quote every value. YAML reads an unquoted `4` as a number and `~` as null, and cog
  fails on a value that is not a string. `&`, `[` and `*` at the start of a value are
  YAML syntax.
- An empty `caps` cell makes Caps Lock act as Shift on that key. A `base` entry on a key
  whose `key_lut` base cell is empty stops the key from taking its cells from en-US, so
  give it a `caps` entry too when Caps Lock does not type the Shift character (a digit
  or punctuation key).
- `cog -r lang/lang_lut.c` writes the `os_legends` table. `linux` covers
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
- Preview: `PolyKybdHost/tools/oled_preview.py` does not read the table yet. The
  keycap tuner (`PolyKybdHost/tools/gen_keycap_tuner.py`) does: its Linux and macOS
  views draw the overrides.
- A key has one AltGr legend, and many layouts type a second character with
  Shift+AltGr. `lang/altgr_levels.yaml` lists both characters per OS
  (`lang/scripts/gen_altgr_levels.py`). The keycap tuner offers them as a choice per
  key and OS: one of them, or both side by side. For Linux and macOS its export sets
  the key's `altgr` entry here.
- **While Shift is held the hint shows the Shift+AltGr character**, and no hint where
  Shift+AltGr types nothing (maintainer's rule, 2026-12-23). Shift+AltGr held draws the
  same character at full size, or the Shift legend. cog writes the table `shift_altgr[]`
  from `lang/shift_altgr.py`, which compares the AltGr cell with the reference layouts
  (`os_typed.yaml`; `altgr_levels.yaml` for macOS). Nothing is entered by hand. The cell
  stays unchanged with Shift when it is no answer to "what does AltGr type": the kana, the
  Latin letters of Cherokee, an undecided difference, a cell that has the Shift+AltGr
  character already, and a macOS key without data.
- **A key with no AltGr hint shows its Shift+AltGr character at rest with every other line
  dark** (maintainer's rule, 2026-12-25): `}` on 0 of Russian on macOS. A solid hint is typed
  with AltGr, a striped one with Shift+AltGr. While Shift is held it is solid.

  Only everyday characters: ASCII signs and digits, quotation marks, currency signs, the signs
  £ ¢ ¥ § ° • ™ – — … ± × ÷, and letters that `lang/altgr_usage.yaml` does not call rare. ॐ,
  the Sanskrit vowels and ¦ show only while Shift is held. `at_rest()` in `lang/altgr_use.py`
  decides it: 72 keys of 21 languages. `python3 lang/shift_altgr.py --rest` prints them.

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
| Shift | $ | $ |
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
| Windows | th-TH kk-KZ bn-IN as-IN ku-IQ ba-RU bo-CN |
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

## Current entries

The macOS data is from `lang/scripts/dump_macos_layout.py` on a macOS 26.7.3 runner
(`lang/layouts/{ha,ig,yo}-osx.json`). Windows is CLDR release-42. Linux is the xkb
layout the host selects (`polyhost/input/xkb_variants.py`).

| Language | OS | Change |
|---|---|---|
| ig-NG | Linux | xkb `ng(igbo)`: ị ṅ ụ ọ on the base of Q X ; [, the replaced characters on AltGr; no AltGr letters on I U O N; Shift+4 ₦, AltGr+4 $ |
| ig-NG | macOS | Shift+6 types &, Caps Lock+6 types I (Apple's table) |
| ha-NG | Linux | the host selects plain `ng` (`ng(hausa)` has no ɓ or ƙ): no AltGr letters; Shift+4 ₦, AltGr+4 $ |
| bn-BD | Linux | the host selects xkb `in(ben)`, as for bn-IN: the digits ১ to ০, also with Shift; the keyboard types 1 to 0 with AltGr; ঋ and য় on the base of = and /, the sign । on Shift+. (Windows Bangla `00000445`: 1 to 0, with ১ to ০ on AltGr). xkb `bd` types another character than the keycap on 32 keys |
| bn-BD | macOS | Apple Bangla (measured on macOS 15.8): the digits ১ to ০, 1 to 0 with Caps Lock, { } on Option+9 and 0 |
| hi-IN te-IN gu-IN pa-IN kn-IN ml-IN or-IN | Linux | xkb `in` types the digits of the script; hi-IN has 1 to 0 on AltGr, for the others the keyboard types them. The column follows Windows: 1 to 0, with the digits of the script on AltGr |
| hi-IN te-IN gu-IN pa-IN kn-IN ml-IN or-IN | macOS | the Apple layouts type the digits of the script, and 1 to 0 with Caps Lock (measured on macOS 15.8) |
| ta-IN | Linux, macOS | xkb `in(tam)` and Apple Tamil 99 type 1 to 0 and have no key for the Tamil digits. Windows Tamil (`00000449`) has them on AltGr |
| mn-MN | Linux | xkb `mn`: the digits, and № - " ₮ : . _ , % ? with Shift. Windows and Apple Mongolian Cyrillic have the reverse |
| mn-MN | macOS | Caps Lock types the digits |
| am-ET ti-ER ti-ET | Linux | xkb `et`: the Ethiopic numbers ፩ to ፱ and ፻, with Shift ፲ to ፺ and ፼; the keyboard types 1 to 0 with AltGr |
| ar-SA and the 14 other Arabic (101) layouts | macOS | Apple Arabic: ١ to ٠, and 1 to 0 with Caps Lock (measured on macOS 15.8) |
| ur-PK sd-PK | macOS | Apple Urdu and Sindhi: ۱ to ۰; no key types 1 to 0 (measured on macOS 15.8) |
| kk-KZ | macOS | Apple Kazakh: 1 to 0 on Option. Windows and xkb `kz` have no digits on the main keys; the keyboard types them with AltGr |
| ba-RU | Linux | xkb `ru(bak)`: 1 to 0 on AltGr. Windows Bashkir has no digits on the main keys; the keyboard types them with AltGr, and ₽ with Shift+AltGr+8 |
| fa-IR | Linux | xkb `ir`: the digits ۱ to ۰, with ٬ ٫ ﷼ ٪ × ، on Shift+2 to 7 @ # $ % ^ & • on AltGr+2 to 8 and 1 to 0 on Shift+AltGr (Windows Persian: 1 to 0, nothing on AltGr); ۀ on AltGr+G (Windows: Shift+G) |
| fa-IR | macOS | Apple Persian: the digits ۱ to ۰, ❊ on Shift+2, ٪ on Shift+5, no AltGr hint on the digits (Option types the same digit) |
| ku-IQ | Linux | xkb `iq(ku_ara)`: the Latin digit on AltGr, % on Shift+5 (Windows Central Kurdish: no Latin digits, the keyboard types them with AltGr; ٪ on Shift+5) |
| ku-IQ | macOS | Apple Kurdish-Sorani: Caps Lock types the Latin digits, Option types them on 1 to 7; % on Shift+5 |
| vi-VN | Linux | xkb `vn` has no digits; the keyboard types them with AltGr, and ` ~ ´ with Shift+AltGr+5 7 8 |
| ur-PK sd-PK | Linux | xkb `pk` types & * (ur-PK) and ۽ * (sd-PK) on Shift+7 8; Windows types ۖ ٭ |
| pa-IN | Linux | xkb `in(guru)`: ☬ on Shift+5 |
| mr-IN | Linux | xkb `in(marathi)`: the headstroke ꣻ on Shift+B |
| ha-NG | macOS | the ' key types ʼ (U+02BC), also with Caps Lock; no font has it, so the legend is ’ |
| yo-NG | Windows | the column follows xkb `ng(yoruba)`. Windows Yoruba is US QWERTY: q x v on Q X V, $ on Shift+4; ẹ ọ ṣ come from the `\` dead key |
| yo-NG | macOS | US QWERTY with ẹ ọ ṣ on Option+E O S; [ and ] are the acute and grave tone dead keys, and type [ ] with Caps Lock; Shift+6 types &, Caps Lock+6 types I |
| ha-NG ig-NG | macOS | no AltGr hint on 5 9 0 ; ': Option types Apple's symbols there, not € ‘ ’ ¶ |
| as-IN | Linux | xkb has no Assamese InScript layout and the host selects `in(ben)`: র on J and ব on B, not ৰ and ৱ; ঢ় on Shift+J |
| ug-CN | Linux | xkb `cn(ug)`: no لا on Shift+L, no » « on Shift+[ ], and — › ‹ on Shift+- , . instead of _ > < |
| kn-IN | Linux | xkb `in(kan)`: visarga ಃ on the base of -, @ on Shift+/, no candrabindu on Shift+X and no AltGr marks |
| ml-IN | Linux | xkb `in(mal)`: no chillu letters on Shift+V X . 6 8, ASCII Shift legends on 1 2 6 8 /, nothing on AltGr+Q |
| or-IN | Linux | xkb `in(ori)`: ଵ on B, nothing on Z, ଯ @ on /, visarga ଃ on the base of -, no AltGr legends |
| si-LK | Linux | xkb has no Wijesekara layout; the host selects `lk(sin_phonetic)`, phonetic: 44 keys get their own Linux legends (letters on their Latin sound keys, US digits and punctuation). The generator writes the block |
| si-LK | Windows | the column is Sinhala - Wij 9 (`0001045b`), not the default Sinhala layout (`0000045b`). The host selects Wij 9 when it is installed |
| hr-HR bs-BA | Linux | xkb `hr` `ba`: ` ~ on the key left of 1 (Windows Croatian: the dead keys ¸ ¨) |
| mk-MK | macOS | Apple Macedonian has other Shift characters on 2 3 6 8 9 0 - = (" # & ( ) = ? *); the column follows Windows Macedonian - Standard and xkb `mk` |
| ky-KG | Linux | xkb `kg`: ө ң ү on - = \, which are plain signs on Windows |
| lb-LU | Windows | Luxembourgish types è é à on the base and ü ö ä on Shift; the host selects xkb `ch`, the reverse |
| he-IL | macOS | Apple Hebrew: Shift types a pointed letter on a few keys and no Latin capital; Option has the points on the digit row |
| ck-US | Windows | Cherokee Nation (`kbdcher.dll`) types a whole word on 1 2 3 (ᏣᎳᎩ, ᎣᏏᏲ, ᏩᏙ); AltGr types the digit |
| ck-US | Linux | xkb `us(chr)`: Caps Lock types the Shift syllable |
| th-TH | Windows | Thai Kedmanee: Caps Lock types the Shift character; ฃ ฅ on the key beside the left Shift |
| fr-BE nl-BE | Windows | Caps Lock types the Shift character on the digits and the punctuation |
| km-KH lo-LA my-MM bo-CN dz-BT dv-MV | Linux | xkb `kh` `la` `mm` `cn(tib)` `bt` `mv` differ from the Windows layouts on 41, 21, 6, 48, 2 and 7 keys; the generator writes those keys with all four legends |
| bo-CN | Linux | M is the subjoin key (no character); its legend is the halanta on the dotted circle, ྅ on AltGr |
| gd-GB | Linux | xkb `gb(gla)`: à è ì ò ù on AltGr (Windows: á é í ó ú), nothing on AltGr+Y, the UK grave key |
| ar-SA and the other ar-* | Linux | xkb `ara`: the Arabic-Indic digits on AltGr+1..0 چ گ ژ ڤ پ ٱ on AltGr+[ ; . T F H, and ٪ ٭ ⟨ ⟩ on AltGr+` / \ ' (the brackets drawn mirrored). The column follows Windows Arabic (101), which has no AltGr characters |
| ar-DZ ar-MA ar-TN | Linux | The column follows Windows Arabic (102) AZERTY, the Windows default for the three countries. xkb `dz(ar)`, `ma` and `ara(azerty)` have the same number row, but the vowel signs and brackets of Arabic (101) on Shift+A S C V [ ], and ذ on the key left of 1 |
| ar-DZ ar-MA ar-TN | macOS | Apple Arabic - AZERTY: the brackets on 5 and - are the other way round than on Windows; Shift+A S C V [ ] as on Linux. ⚠️ From a third-party layout list, not yet checked with `dump_macos_layout.py` |
| sm-WS to-TO | Linux | xkb has no layout for them; the host selects `us(haw)`: ʻ on the ' key, ' on AltGr+' |
| sm-WS to-TO | macOS | Apple Samoan has ʻ on the ' key, Apple Tongan on the key left of 1. ⚠️ Same source as the Arabic row above |
| uk-UA | Linux | xkb `ua`: ' and ʼ on the key left of 1 (Windows Ukrainian (Enhanced): ' ₴); the Shift legend is ’, as no font has U+02BC; ґ on \, / \| on the ISO key |
| se-SE se-FI | Linux | xkb `se(smi)`, `fi(smi)`: ± on AltGr+-, \| § on the key left of 1, no AltGr legend on å and ŋ |
| pl-PL | Linux | xkb `pl`: € on AltGr+5 (Windows Polish (Programmers): AltGr+U, where xkb types ↓) |
| pl-PL | macOS | Apple Polish Pro: € on Option+3; Option+U is a dead ¨ |
| pz-PL | Linux | xkb `pl(qwertz)`: € on AltGr+E and \| on AltGr+W (Windows Polish (214): € on AltGr+U, ¦ on AltGr+W); Shift+4 types $, not ¤ |
| rl-RS tf-TR bp-BG gp-GR | Linux, macOS | the second layouts of Serbian, Turkish, Bulgarian and Greek; the comment above each block in `os_legends.yaml` lists the keys. Greek polytonic has its accents on other keys on each OS |
| sk-SK | Linux | xkb `sk`: \\ \| on the ISO key left of Y (Windows Slovak: & *) |
| sk-SK | Windows | Caps Lock leaves the number row lower case (ľ š č ť ž ý á í é); xkb `sk` and macOS Slovak type the capitals, which the table shows |
| pt-BR | Linux | xkb `br`: © on AltGr+C (Windows Portuguese (Brazil ABNT): ₢, the table) |

### AltGr hints per system (2026-12)

The column has the AltGr hints of Windows, the `linux` and `macos` blocks the differences.
ck-US is the only layout with AltGr entries in a `windows` block: its 1 2 3 keys type words
on Windows. The characters come from the rule above.

Not covered: en-IE, bm-ML and ka-GE, where CLDR has no file for the default
Windows layout or the default is unclear. Which form a dead-key glyph takes
(`~` not `˜`, `°` not `˚`) is the rule in [`dead-keys.md`](dead-keys.md).

## Audit of the other languages (2026-12)

Each `key_lut` layout was compared with the xkb layout the host selects (libxkbcommon),
the CLDR release-42 Windows layout and the macOS layout dump. Only base and Shift
legends were counted; the ISO keys left of 1 and left of Z were left out on macOS
(Apple swaps them by keyboard type).

These need a per-language decision on which OS layout the column follows, before
entries are added:

- macOS has a different layout than Windows and Linux: nl-NL (Apple Dutch is US-like,
  22 keys), fr-FR (Apple French, 10 keys; French-PC matches), pt-PT (8), sl-SI (12),
  be-BY and ru-RU (Apple Russian; RussianWin matches), ar-* (Apple Arabic, 27–48 keys),
  fa-IR, hy-AM, ta-IN, bn-IN, ur-PK, am-ET, vi-VN.
- macOS has no layout: tt-RU, ba-RU (the host falls back to Russian), wo-SN (French).
- Linux differs: ro-RO (xkb `ro` standard), uk-UA (ґ on `\`),
  hr-HR (ž on `\`), sr-RS (ж on Z), lt-LT („ “ on 9 0).
- macOS Option: the AltGr hints come from Windows and xkb. On macOS the Option layer
  types typographic symbols on almost every Latin layout (CLDR check, 2026-06: de 8 of 11 hint
  keys, fr 18 of 20), so the AltGr hints are wrong on macOS for most languages.

These are `key_lut` errors on every OS. They are not OS cases:

- it-IT: the 5 key shows 4.
- da-DK and nn-NO: the base legends of ø and æ are capitals. (The swapped ø and æ of
  da-DK were fixed in firmware 1.19.0.)
- de-DE, sv-SE, fi-FI (the key right of 0 or ß) and nl-NL (the key right of ;): base
  ` and Shift ´ are swapped.
- hu-HU: the Shift legends of the number row are the US ones.
- hr-HR, et-EE, sr-RS: the base cells of , . / are empty, so the keys show the US
  legends instead of `, ;` `. :` `- _`.

## Checking the tables

Every language has one reference layout per OS, named in `lang/os_layouts.yaml`. The
keycaps must match it. `lang/scripts/check_legends_os.py` compares them, and CI runs it.

| File in `lang/` | What it is | Written by |
|---|---|---|
| `os_layouts.yaml` | the reference layout per language and OS | hand |
| `os_typed.yaml` | the characters those layouts type | `scripts/snapshot_os_layouts.py` |
| `legend_os_accept.yaml` | the known differences, each under a reason | `check_legends_os.py --accept` |

```bash
python3 lang/scripts/check_legends_os.py             # exit 0, or one line per wrong cell
python3 lang/scripts/check_legends_os.py --history   # cells that went back to an older value
```

The check needs no network and no OS library. Its input is only files in this repository.

Before you change a legend because an OS types something else:

1. Look up the language in `os_layouts.yaml`. The Windows entry is the layout Microsoft
   installs for the language ("Default input locales for Windows language packs"); another
   one needs a `why`. The Linux entry is the layout the host app selects.
2. If the layout there is right, correct the cell in `key_lut` or `os_legends.yaml`.
3. If the layout is wrong, correct `os_layouts.yaml`, run `snapshot_os_layouts.py`, and copy
   the file to PolyKybdHost `tests/input/data/`, where a test compares it with what the host
   selects.
4. A cell that must differ goes under a reason: `--accept <reason> --only <language>`, with
   `--why` for a new reason.

- `unreviewed` is the state of 2026-12-22 (2,205 cells). ⚠️ It is not a list of errors.
  Many entries are one pattern over all keys of a language, for example Latin letters as
  AltGr hints, and such a pattern is probably a decision. Ask the
  maintainer before you change it, then record the answer as a reason. The script refuses
  to add to the group.
- Caps Lock on Linux is confirmed by typing (`scripts/type_linux_layouts.py`). On Windows it
  is read from Microsoft's layout DLLs through kbdlayout.info, because CLDR 42 has the Shift
  character where Caps Lock acts on AltGr only.
- `caps-unreviewed` is the same for the legends with Caps Lock on, which the check has
  compared since 2026-12-22. The 37 cells left are in languages whose keycaps show another
  layout than the reference (hy-AM, iu-CA, se-*, ro-*, en-CA, cr-CA).
- The other groups are exceptions. `confirmed` is the date the maintainer agreed; without it
  the reason is an assumption. `check_legends_os.py --review` lists them, unconfirmed ones
  first, then the longest unreviewed. When an exception still makes sense, write the date
  in `reviewed`; when it does not, correct the cells and delete the group.
- The he-IL and yi-IL columns follow Microsoft Hebrew (Standard) (`kbdhebl3.dll`), which is
  also xkb `il`. Shift types the Latin capital, and the keycap shows it only while Shift is
  held (`\x19`, `HINT_HELD`). AltGr+6 types the accent U+05AB; the fonts do not have it, so
  the hint is empty.
- ck-US shows the Latin letters on AltGr as orientation on every OS, also on Linux, where
  xkb `us(chr)` does not type them (maintainer, 2026-12-22).
- cr-CA shows the Cree syllable of each Latin letter on AltGr as orientation. No system has a
  Cree layout, so AltGr does not type it (`syllabics-hint`, maintainer, 2026-12-24).
- ⚠️ ar-MA, ar-DZ and ar-TN were changed twice in two days, 21 cells back to their old
  value, because no file said that their layout is Arabic (102) AZERTY.
- ⚠️ Not compared: macOS (no snapshot; `os_layouts.yaml` names the source), and the entries
  with `none` or `not_compared`. Before you change a column, look up these layouts too
  (CLDR 42 `keyboards/osx`, `kbdlayout.info/<KLID>/download/klc`): the check passed for
  hr-HR, mk-MK and bn-IN while the new cell was wrong on Windows or macOS.
- Right-to-left languages show brackets mirrored; the check mirrors the reference.

The reasons behind the legends (Shift previews, AltGr hints, accents, digits, which layout a
column follows) are collected for all repos in
[`polykybd-claude/docs/glyph-decisions.md`](https://github.com/thpoll83/polykybd-claude/blob/main/docs/glyph-decisions.md).

