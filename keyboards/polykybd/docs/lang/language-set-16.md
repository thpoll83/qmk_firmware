# Language set 16: Shan, Lisu, Tai Nüa, Tai Lü, Sora, Hmong, Wancho and Lule Sámi in Norway

Added 2026-12-31 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 304 → 312 languages.

| Code | Language tag | Language | Layout | Script |
|---|---|---|---|---|
| hn-MM | `shn-MM` | Shan | Linux `mm(shn)` | Myanmar script, with letters that Burmese does not have |
| lz-CN | `lis-CN` | Lisu | Windows Lisu (Basic) | Lisu (Fraser): Latin capitals, also turned ones |
| td-CN | `tdd-CN` | Tai Nüa | Windows Tai Le | Tai Le |
| tu-CN | `khb-CN` | Tai Lü | Windows New Tai Lue | New Tai Lue |
| sb-IN | `srb-IN` | Sora | Windows Sora | Sora Sompeng |
| hm-US | `hmn-Hmng-US` | Hmong | macOS Pahawh Hmong | Pahawh Hmong |
| wn-IN | `nnp-IN` | Wancho | macOS Wancho QWERTY | Wancho |
| lj-NO | `smj-NO` | Lule Sámi in Norway | Windows Norwegian with Sami, Linux `no(smi)`, macOS Julev Sámi | Latin |

Example, the K key of Tai Lü. At rest it shows three letters.

| Held | K types |
|---|---|
| nothing | ᦂ |
| Shift | ᦅ |
| AltGr | ᧅ |

Seven of the eight have a layout on one system only. The other systems show the characters of that
layout (`same_as` in [`os_layouts.yaml`](../../lang/os_layouts.yaml)), and the keyboard types them as
Unicode there. For Shan the host app also offers the Myanmar layout of Windows and macOS.

`lang/scripts/_gen_set16_cols.py` writes the columns. `lang/tests/set16_test.py` fails when a
letter is missing.

## Decisions

The maintainer chose the languages. Where a row does not name the maintainer, it is a default that nobody
has confirmed.

| Decision | Reason |
|---|---|
| Two-letter codes `hn` `lz` `td` `tu` `sb` `hm` `wn` | the languages have no ISO 639-1 code. These codes are not in the frozen table: the keyboard has no cmd 27 from protocol v59. `sh` is avoided for Shan, because ISO 639-1 had it for Serbo-Croatian |
| Windows Lisu (Basic), not Lisu (Standard) | its number row types the digits. Lisu (Standard) types letters there |
| The turned letters of Lisu (ꓯ on A, ꓭ on B, 15 keys) show only while Shift is held | *Maintainer*, 2026-12-31. The Shift letter is the letter of the key, turned. The tone marks on W, S, H, I and Y stay at rest |
| Tag `hmn-Hmng-US` for Hmong | most Hmong is written in Latin letters, so the tag names the script |
| Small Shift letters and half-size Latin letters on Shan | as on Burmese and Mon: [`burmese-mon-hints.md`](burmese-mon-hints.md) |
| Tai Lü: large letters of 26 px, small Shift and AltGr letters of 17 px | *Maintainer*, 2026-12-31, from pictures of four sizes. Most keys have three letters. At the usual size (31 px) seven letters lost pixels at the top edge while Shift or AltGr was held |
| Hmong and Wancho: small Shift letters of 20 px at rest | *Maintainer*, 2026-12-31, from pictures of four sizes: two letters at full size fill the keycap. While Shift is held, the letter has the full size |
| The keyboard types 0–9 with AltGr on Tai Nüa, Tai Lü and Sora | the Windows layouts type only the digits of the script. The rule is the one of Thai (`lang/altgr_digits.py`) |
| Q of Sora shows a letter in scanlines | the layout types nothing on Q |
| Caps Lock shows Latin letters on Hmong and Wancho | the macOS layouts type them |
| The number row of Tai Nüa and Tai Lü shows ! @ # with the narrow glyphs | the layouts type the full-width forms of the signs. The shape is the same |
| The flag of Shan State for Shan | adopted 1947-02-12: yellow, green, red, a white moon |
| The Sámi flag for Lule Sámi in Norway | the flag of all Sámi |
| A letter beside the national flag for the other six: ꓡ ᥖ ᦑ 𑃐 𖬌 𞋒 | the first letter of the name of the language, or of its people |

## Fonts

- `syllabic` pack, version 8: Noto Sans Lisu, Sora Sompeng, Pahawh Hmong and Wancho (new). The marks of
  Pahawh Hmong and Wancho are on a dotted circle, `HMNG_DC_16B30` to `WCHO_DC_1E2EF`. The small letters
  are `_HmongHint_` and `_WanchoHint_`. ⚠️ A new Shift letter needs its character there:
  `small_letters_test.py` fails when one is missing.
- `asia` pack, version 11: Noto Sans Tai Le and New Tai Lue (new, with `_NewTaiLueHint_`), and the letters and signs of Shan that
  Burmese does not have (`_Shan*_`, `MYMR_DC_1062` to `MYMR_DC_108A`).

## Limits found

- A small letter from a hint font worked up to U+FFFF only. `kdisp_gfx_small_glyph()` and the previews of the
  host app take characters up to U+1FFFF now.
- The table of the dead keys in `lang_lut.c` had a 16-bit index of language, key and level. It ends at
  303 languages. The index has 32 bits now.
- `'` of Tai Nüa: Windows types “” with AltGr. The keyboard, when it types Unicode, types “ with AltGr
  and ” with Shift+AltGr, because it reads a legend of two characters on AltGr that way.
- A layout that the host app installs has two limits here, and the app names the keys. On Linux a key
  types one character, so `ꓹꓼ` and `ꓸꓼ` of Lisu and the pairs of quotation marks are missing. On Windows
  Caps Lock does not type the Latin letters of Hmong and Wancho. The keyboard types all of them as
  Unicode.
- The `asia` and `syllabic` font slots are almost full
  ([`future-languages.md`](future-languages.md) → *Room left for languages*).

## Tested

- The keycaps of all eight languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut, also while Shift or AltGr is held.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
