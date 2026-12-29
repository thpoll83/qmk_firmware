# Language set 10: 11 layouts that Windows, Linux or macOS have and we had not

Added 2026-12-29 on request of the maintainer: a comparison of our languages with the layouts of
the three systems, without layouts that only move keys. 254 → 265 languages.

| Code | Language | Windows | Linux (xkb) | macOS |
|---|---|---|---|---|
| uc-UZ | Uzbek in Cyrillic script | 00000843 | `uz` | Uzbek-Cyrillic |
| sy-SY | Syriac | 0000045a | `sy(syc)` | Syriac-Arabic |
| ol-IN | Santali in Ol Chiki | 000d0c00 | `in(sat)` | Santali-OlChiki |
| fa-AF | Dari | 00050429 | `af` | AfghanDari |
| yk-RU | Sakha (Yakut) | 00000485 | `ru(sah)` | none |
| ac-AZ | Azerbaijani in Cyrillic script | 0000082c | `az(cyrillic)` | none |
| oz-US | Osage | 00150c00 | none | Osage-QWERTY |
| mm-IN | Manipuri in Meetei Mayek | none | `in(mni)` | Manipuri-MeeteiMayek |
| mj-MY | Malay in Arabic script (Jawi) | none | `my` | Jawi-QWERTY |
| bc-BA | Bosnian in Cyrillic script | 0000201a | `rs` | Serbian |
| ns-ZA | Sesotho sa Leboa | 0000046c | `za` | US |

Example, the K key of Meetei Mayek:

| System | Key | Shift | AltGr |
|---|---|---|---|
| Windows (our layout) and macOS | ꯀ | ꯈ | ꯛ, only while AltGr is held |
| Linux | ꯀ | ꯛ | none |

`lang/scripts/_gen_set10_cols.py` writes the columns from the measured layouts.
`lang/tests/set10_test.py` fails when a letter is on no key. It types the base, Shift and
AltGr legends through `base/legend_typing.h`, and takes the characters of Shift+AltGr from the
table of the keycaps. `lang/tests/typed_legends_test.py` types those. The letters that a system's
layout does not have are named in the test, for example U+070B of Syriac on macOS.

## Decisions

All are *Default*, chosen without a decision of the maintainer.

| Decision | Reason |
|---|---|
| Two-letter codes `uc` `sy` `ol` `yk` `ac` `oz` `mm` `mj` `bc` `ns` | the languages have no ISO 639-1 code, or the code has our layout in another script (uz-UZ, az-AZ, bs-BA, ms-MY) |
| Key labels uzc-UZ, azc-AZ, bsc-BA and msj-MY for the second scripts, else the language tag | as `jvj-ID` for Javanese: the tag has the script in the middle and is too long for the key |
| Capitals show only while Shift is held | the rule for Latin and Cyrillic, also for Osage |
| Marks that follow a letter are drawn with a dotted circle | the rule for all scripts with such marks |
| A key that types nothing shows the US character with every other line dark | the rule for all layouts ([`os-legends.md`](os-legends.md) → *Unused keys*), for example Q, W, R and T of the Windows layout of Ol Chiki |
| `"ᱥ"` and `"ꯃ"` on the flag of India | the other Indian languages have a letter there too |

### Layouts that we chose or changed

| Decision | Reason |
|---|---|
| mm-IN on Windows has Apple's layout | Windows has none, and Apple's has the letters where the other Indian layouts of Windows have them |
| mm-IN: ꯭ on D and ꯬ on `]` | Apple's layout has neither sign, and these keys are empty there. D has the joining sign on the other Indian layouts |
| mm-IN: the closing consonants of U and F are on AltGr | Apple has them on Shift+Option, with nothing on Option |
| mj-MY on Windows has the xkb layout `my` | its keys are those of Arabic (101), the Windows layout that the host offers for it |
| mj-MY on Windows: ح on P, ذ on `` ` ``, ݢ on AltGr+`;` | xkb has ک on P and on `;`, and no key for ح and ذ. For the g of Malay it has the Persian گ. Linux keycaps show what Linux types |

### Legends

| Decision | Reason |
|---|---|
| At most two Meetei Mayek letters at rest (F, H, K, L, U) | the maintainer's decision for Javanese, 2026-12-28 |
| нь and дь of Sakha are one key each, with the capital only while Shift is held | the Windows layout types two characters there. Both pairs do not fit on one keycap |
| All letters of AltGr show for mm-IN and mj-MY (`altgr_use.yaml`) | CLDR has no alphabet of these languages in this script |
| ؋ on Shift+4 of Dari on Linux | xkb types U+E60B, as for Pashto (`legend_os_accept.yaml`, private-code) |

## What the layouts cannot type

- й of the CLDR alphabet of Azerbaijani: the Cyrillic alphabet of 1958 has ј instead.
- ܭ ܮ ܯ of Syriac: letters for Persian, on no layout.
- ࡠ to ࡪ (Syriac letters for Malayalam) are on Shift+Option of Apple's Syriac layout and have
  no legend: only the bitmap font Unifont has them.
- The letters of Sakha and of Azerbaijani on macOS, which has no layout for them. There the host
  installs the layout of the keycaps, or the keyboard types Unicode.

## Fonts

| Font | Bundle | Size of the bundle before → after |
|---|---|---|
| Noto Sans Syriac, and ڠ ڨ ڬ ڽ ۏ ݢ for Jawi | `mideast` | 66,084 → 73,916 B of 81,920 |
| Noto Sans Osage | `syllabic` | 68,692 → 73,904 B of 98,304 |
| Noto Sans Ol Chiki, Noto Sans Meetei Mayek | `asia` | 223,280 → 231,568 B of 262,144 |

ҋ ӄ ӈ of the Linux layout of Sakha are in the resident Cyrillic font.

## Tested

- The keycaps of all 11 languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut and none overlaps.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
