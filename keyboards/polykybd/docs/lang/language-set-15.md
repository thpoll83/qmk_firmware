# Language set 15: three Sámi languages, Uzbek in Arabic script, Mon and Rohingya

Added 2026-12-30 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 298 → 304 languages.

| Code | Language tag | Language | Layout | What the related language does not have |
|---|---|---|---|---|
| pj-SE | `sje-SE` | Pite Sámi | Windows Sami Extended, Linux `se(smi)`, macOS Pite Sámi | on macOS đ and ŧ are with Option on D and T |
| uj-SE | `sju-SE` | Ume Sámi | Windows Sami Extended, Linux `se(smi)`, macOS Ume Sámi | on macOS ü on W, ŧ on Z, ï on X, đ on `\` |
| dj-RU | `sjd-RU` | Kildin Sámi | macOS | the long vowels а̄ я̄ ӯ ю̄ е̄ о̄ ӣ э̄, and ӭ ӓ ҍ ӈ, on the number row |
| uz-AF | `uz-Arab-AF` | Uzbek in Arabic script | Windows Pashto (Afghanistan), Linux `af(uz)`, macOS Afghan Uzbek | ۇ and ۉ on Shift+X and Shift+Z on Linux and macOS, on AltGr on Windows |
| mw-MM | `mnw-MM` | Mon | Linux `mm(mnw)` | ၚ ၛ ၜ ၝ, and the signs ဳ ဴ ဵ ၞ ၟ ၠ |
| rh-MM | `rhg-MM` | Rohingya in the Hanifi script | macOS | a script of its own, written from right to left |

Example, the 1 key of Kildin Sámi. It shows а̄ and 1.

| Active layout | 1 types | Option or AltGr + 1 types |
|---|---|---|
| macOS, Kildin Sámi | а̄ | 1 |
| Windows or Linux, Russian | 1, or а̄ when the keyboard types Unicode | nothing, or 1 when the keyboard types Unicode |

A system without a layout shows the characters of the one that exists (`same_as` in
[`os_layouts.yaml`](../../lang/os_layouts.yaml)). The host app offers Russian for Kildin Sámi and
Myanmar for Mon there, or the keyboard types Unicode. For Rohingya it offers no layout, because
none has a letter of the script.

`lang/scripts/_gen_set15_cols.py` writes the columns. `lang/tests/set15_test.py` fails when a
letter is missing.

## Decisions

Where the table does not name the maintainer, the row is a default that nobody has confirmed.

| Decision | Reason |
|---|---|
| Two-letter codes `pj` `uj` `dj` `mw` `rh` | the languages have no ISO 639-1 code. They are the last five free private codes (see *Limits found*) |
| Windows Sami Extended for Pite and Ume Sámi | not on Microsoft's list. It is the Windows layout with the Sámi letters, as for Lule Sámi |
| Windows Pashto for Uzbek | Microsoft installs it for Uzbek in Arabic script |
| A capital on a number key waits for Shift (Kildin Sámi) | as in Kalmyk and Udmurt. The digit on Option is the hint |
| Latin hints on Mon | as on my-MM: they show which Latin letter AltGr types |
| The tone marks of Rohingya on a dotted circle, 4 px lower | they type a combining mark. At the usual height they touch the upper edge of the keycap |
| Small AltGr letters at rest on all ten Sámi layouts (`se-NO` `se-SE` `se-FI` `lj-SE` `aj-SE` `nj-FI` `tj-FI` and the three new ones), from a font of 17 px | *Maintainer*, 2026-12-30. Cut to half, õ looked like ð and ǩ like k with a bar. ø, æ and ǯ on the symbol keys follow. The signs `$` `%` `&` `*` `@` `^` of dj-RU are cut to half |
| Small Shift letters and half-size AltGr letters on Mon | *Maintainer*, 2026-12-30, with Burmese: [`burmese-mon-hints.md`](burmese-mon-hints.md) |
| AltGr letters of Uzbek on `[` `]` `'` `,` at the small size | the other AltGr letters are half size, and ځ at full size touches the bracket |
| The Sámi flag for Pite, Ume and Kildin Sámi | the flag of all Sámi |
| The flag of Mon State for Mon | adopted 2018-06-08: red, a standing golden hamsa that looks to the hoist |
| Badge ۉ beside the flag of Afghanistan, 𐴌 beside the flag of Myanmar | ۉ is a letter that Dari and Pashto do not have. 𐴌 is the first letter of the name of the language |

## Fonts

- `rohingya_fonts.h` (Noto Sans Hanifi Rohingya, new) in the `syllabic` pack, version 7: letters,
  digits and four marks, `ROHG_DC_10D24` to `ROHG_DC_10D27`.
- `_MonMatra_` in the `asia` pack, version 10: six signs, `MYMR_DC_1033` to `MYMR_DC_1060`.
- `_CyrillicJoined_`, also in the `asia` pack: the 12 long vowels that Unicode writes as a letter and a
  macron, `CYRL_CJ_0430_0304` to `CYRL_CJ_042D_0304`. `_Cyrillic_`, in the
  firmware, has ҍ ҏ ӆ ӊ ӎ now.

## Limits found

- ⚠️ No private two-letter code is free after this set. The packed language list (cmd 27) has one
  byte for the language code, and 256 codes are in use. A new language with an ISO 639-1 code, or
  with a code that is in the list, is still possible
  ([`future-languages.md`](future-languages.md) → *Room left for languages*).
- The Pashto layout of Windows has no ۋ and ڭ. Apple's Afghan Uzbek layout has them on Option.
- Linux types the Afghani sign as U+E60B, a private code of old fonts. The keycap shows ؋
  (`lang/legend_os_accept.yaml`).
- The Sámi layout of Windows types ü of Ume Sámi with the dead key ¨ only.

## Tested

- The keycaps of all six languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
