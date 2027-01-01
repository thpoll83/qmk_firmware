# Language set 17: Buginese, Rejang, Baybayin, Mandaic, Osmanya, Manchu, Xibe and Oirat

Added 2026-12-31 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 312 → 320 languages.

| Code | Language tag | Language | Layout | Script |
|---|---|---|---|---|
| bu-ID | `bug-ID` | Buginese | Windows Buginese (000b0c00) | Lontara |
| rj-ID | `rej-ID` | Rejang | macOS Rejang QWERTY | Rejang |
| fb-PH | `fil-Tglg-PH` | Filipino | Linux `ph(qwerty-bay)` | Baybayin |
| md-IQ | `mid-IQ` | Mandaic | macOS Mandaic Arabic | Mandaic, from right to left |
| oy-SO | `so-Osma-SO` | Somali | Windows Osmanya (000e0c00) | Osmanya |
| mz-CN | `mnc-CN` | Manchu | Linux `cn(mon_trad_manchu)` | Mongolian, with the letters of Manchu |
| xb-CN | `sjo-CN` | Xibe | Linux `cn(mon_trad_xibe)` | Mongolian, with the letters of Xibe |
| oi-CN | `xal-Mong-CN` | Oirat | Linux `cn(mon_trad_todo)` | Mongolian, with the letters of Todo |

Example, the N key of Filipino in Baybayin: ᜈ (na), and with Shift ᜅ (nga). The N key of Manchu has ᠨ
and ᡢ.

Each has a layout on one system only. The other systems show the characters of that layout
(`same_as` in [`os_layouts.yaml`](../../lang/os_layouts.yaml)), and the keyboard types them as Unicode there.

`lang/scripts/_gen_set17_cols.py` writes the columns. `lang/tests/set17_test.py` fails when a
letter is missing.

## Decisions

The maintainer chose the languages. Every row is a default that nobody has confirmed.

| Decision | Reason |
|---|---|
| Two-letter codes `bu` `rj` `md` `mz` `xb` for the five languages without an ISO 639-1 code | `mc`, `mq` and `mj` are taken, so Manchu is `mz` |
| Codes `fb`, `oy`, `oi` with the script in the tag | Filipino, Somali and Oirat (Kalmyk) are also there in another script. The key shows `som-SO` for Osmanya, because `so-SO` is the Latin layout |
| Mandaic Arabic, not Mandaic QWERTY | the letters are where the Arabic keyboards of Iraq and Iran have the letter of the same sound |
| Mandaic with the country Iraq | the country that CLDR gives for the language |
| Letters of Manchu, Xibe and Todo: upright, 14 pt, in the form they have alone, and signs in a dotted box for the characters without a shape | as on mn-CN: [`mongolian-javanese-adlam.md`](mongolian-javanese-adlam.md) |
| Shift+A of Buginese has 3/4 of the size | the key types ᨕ (36 px wide), and with Shift four characters that make one letter as wide as that |
| 0–9 with AltGr on Osmanya and Baybayin | the Windows layout types only the digits of the script, and the Linux layout types nothing on the number row. The rule is the one of Thai (`lang/altgr_digits.py`) |
| Keys that type nothing show a letter in scanlines | the general rule: 15 keys of Baybayin, P and V of Osmanya, Q of Rejang, C of Mandaic |
| Caps Lock shows Latin letters on Rejang | the macOS layout types them |
| A letter beside the national flag: ᨕ ꤽ ᜉ ࡌ 𐒈 ᠮ ᠰ ᡆ | the first letter of the name of the language |

## Fonts

- `asia` pack: Noto Sans Buginese, Rejang and Tagalog (new), and `_MongolianExt_` with the letters U+1843
  to U+1877.
- `mideast` pack: Noto Sans Mandaic and Osmanya (new). The pack has the scripts of Africa too.
- The signs that belong to a letter are on a dotted circle: `BUGI_DC_1A17` to `MAND_DC_085B`.
  `BUGI_CJ_1A15_1A17_200D_1A10` is the letter on Shift+A of Buginese.

## Limits found

- The macOS layout for Rejang has no key for ꤻ (nya) and none for the virama U+A953, so no keycap shows them.
- ‘ and ’ differ by 4 pixels on a keycap, and “ and ” by 4 pixels per stroke. Noto Sans draws both as a
  wedge that leans to the right. Shift+2 and Shift+3 of Xibe look the same for that reason. The glyphs
  are the ones of all languages.

## Tested

- The keycaps of all eight languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut, also while Shift or AltGr is held.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
