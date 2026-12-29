# Language set 12: eight languages with a layout on one system

Added 2026-12-29 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 274 → 282 languages.

| Code | Language tag | Language | Windows | Linux (xkb) | macOS |
|---|---|---|---|---|---|
| kv-RU | `kv-RU` | Komi | none (Russian) | `ru(kom)` | none (Russian - PC) |
| ma-RU | `chm-RU` | Mari | none (Russian) | `ru(chm)` | none (Russian - PC) |
| xl-RU | `xal-RU` | Kalmyk | none (Russian) | `ru(xal)` | none (Russian - PC) |
| um-RU | `udm-RU` | Udmurt | none (Russian) | `ru(udm)` | none (Russian - PC) |
| ih-RU | `inh-RU` | Ingush | none (Russian) | none (`ru`) | Ingush |
| ab-GE | `ab-GE` | Abkhaz | none (Russian) | `ru(ab)` | none (Russian - PC) |
| az-IR | `az-Arab-IR` | Azerbaijani in Arabic script | none (Persian) | `ir(azb)` | none (Persian) |
| ht-HT | `ht-HT` | Haitian Creole | none (US) | none (`us`) | Haitian Creole |

The layout in brackets is the closest one of that system, which the host app offers.

Example, the 6 key of Kalmyk at rest:

| Active layout | The keycap shows | The key types |
|---|---|---|
| Linux `ru(xal)` | ң, and 6 for AltGr | ң |
| Windows, Russian | the same | 6, or ң when the keyboard types Unicode |

Every system shows the characters of the one layout that exists. Where a system has none, the
host app offers to install the layout of the keycaps, or the keyboard types Unicode.
`same_as` in `lang/os_layouts.yaml` names the system the characters come from. The Shift+AltGr
letters come from there too: the Ҵ of Abkhaz, for example.

`lang/scripts/_gen_set12_cols.py` writes the columns. `lang/tests/set12_test.py` fails when a
letter of a language is on no key. For Haitian Creole it checks ò è q x: the keys that differ from US.

## Decisions

*Maintainer*: the maintainer decided it. *Default*: chosen without a decision of the maintainer.

| Decision | Who | Reason |
|---|---|---|
| The eight languages | *Maintainer*, 2026-12-29 | |
| Two-letter codes `ma` `xl` `um` `ih` | *Default* | the languages have no ISO 639-1 code. The key shows the language tag (chm-RU, xal-RU) |
| `ab-GE` with the flag of Georgia and the letter Ҩ | *Default* | ISO 3166 has no code for Abkhazia. No other language has the letter |
| `az-IR` with the flag of Iran and the letter آ | *Default* | as for the other languages without a flag of their own |
| Flags of Komi, Mari El, Kalmykia, Udmurtia and Ingushetia | *Default* | as for Bashkortostan and Tatarstan. The signs on them are solid black: the dot patterns for red and blue made them unreadable |
| The Shift letters of Azerbaijani that only other languages use (أ إ ة) and the vowel signs show while Shift is held | *Default* | the rule for crowded Arabic keys. ۇ ۆ ؽ ئ آ ژ show at rest |
| The capitals on the number keys of Kalmyk and Udmurt show while Shift is held | *Default* | capitals do not show at rest on any key |
| A system without a layout has the AltGr hints of the other system | *Default* | the keyboard types these characters there. The rule "what the Windows layout types with AltGr is printed on keyboards" does not count for `same_as` |

## Fonts

New letters in the resident font `_Cyrillic_`: Ҽҽ Ҿҿ Ԥԥ Ӷӷ Ӹӹ Ӵӵ and Ӏӏ. The large sizes
(`latinbig`) do not have them. The five flags are in the `flags` pack, version 11.

The ™ of all languages is drawn pixel by pixel in `fonts/drawn_glyphs.py` (maintainer,
2026-12-29). The rendered one had a T with 1 px strokes and an M with 2 px, and as AltGr hint it
stood directly beside the @ or % of 16 legends. Now both letters have 2 px, and the glyph is 2 px
further right and 1 px lower.

## Tested

- The keycaps of all eight languages on Windows, Linux and macOS in `oled_preview.py`. No legend
  is cut.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
