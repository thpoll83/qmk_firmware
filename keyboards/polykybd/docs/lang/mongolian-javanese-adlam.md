# Mongolian script (mn-CN), Javanese script (jw-ID) and Adlam (ff-GN)

Added 2026-12-28 on request of the maintainer. Windows has a layout for each script, so no key
had to be invented.

Example, the K key:

| Language | Key | Shift | AltGr |
|---|---|---|---|
| mn-CN | ᠺ | ᠻ | none |
| jw-ID | ꦏ | ꦑ, small | ꦐ, only while AltGr is held |
| ff-GN | 𞤳 | the capital 𞤑, only while Shift is held | 𞤿 |

`lang/scripts/_gen_mong_java_adlam_cols.py` writes the three columns from the measured Windows
layouts. `lang/tests/mong_java_adlam_test.py` types every legend through `base/legend_typing.h`
and fails when a letter is on no key.

## Decisions

All are *Default*, chosen without a decision of the maintainer, unless a row says *Maintainer*.

| Decision | Reason |
|---|---|
| Tags `mn-Mong-CN`, `jv-Java-ID` and `ff-Adlm-GN` | CLDR writes these languages in two scripts, and mn-MN, jv-ID and ff-GH are the other one |
| Private code `jw` for Javanese in its own script, key label `jvj-ID` | `jv-ID` is taken by the Latin layout |
| Adlam with the country Guinea | the script was made there |
| Language set 9, 254 languages | the sets are append-only |
| Windows: *Traditional Mongolian (Standard)* (00010850), *Javanese* (00110C00) and *ADLaM* (00140C00) | they are part of Windows. The first two are the default layout of their language |
| Linux: `cn(mon_trad)` and `id(javanese)`; no layout for Adlam | xkb-data up to 2.48 has none. Without a layout the host installs the layout of the keycaps, or the keyboard types Unicode |
| macOS: Apple's Adlam layout, none for the other two | not in the 249 layouts of the CI dump |

### Mongolian

| Decision | Reason |
|---|---|
| The letters stand upright, as in a column of text | the Noto font has them lying on the side, because a program turns the whole line. `fontconvert -R` turns each glyph by 90 degrees |
| Letters in the form they have alone | each key types a letter, and the program joins the letters |
| FVS1, FVS2, FVS3, MVS and the narrow no-break space show a sign in a dotted box: 1, 2, 3, the hook that Noto Sans Mongolian draws for MVS, and a narrow `⍽` | *Maintainer*, 2026-12-29. The characters have no shape. FVS1 to FVS3 choose between forms of the letter before them, MVS and the space separate a suffix |
| ᠣ and ᠤ look the same, and so do ᠥ and ᠦ in most fonts | they are different characters with the same form alone. The Windows layout has the same problem |
| 14 pt for the letters, not 16 | ᠦ is 45 px high at 16 pt, and the display has 40 px |
| ︔ ︕ ︖ ︱ from Noto Sans TC | the Mongolian font has no punctuation for columns |

### Javanese

| Decision | Reason |
|---|---|
| Shift letters are small at rest and full size while Shift is held | *Maintainer*, 2026-12-28: two letters at full size fill the keycap. The small ones are the hint fonts `_JavaneseHint_` and `_JavaneseHintMatra_` |
| At most two letters at rest. The AltGr letter of a key that also has a Shift letter shows only while AltGr is held (A, E, I, J, K, Q, R, S, X) | *Maintainer*, 2026-12-28, that the keys looked crowded; which legend goes is *Default*. These are letters for Sanskrit and Sasak words and long vowels |
| The ornaments ꧃ ꧄ ꧅ come from the hint font, 35 px wide, at the right edge | *Maintainer*, 2026-12-28. At full size they are 50 px wide. Halved, the strokes run together. At 14 px instead of 17 the shape is too far from the original |
| 12 pt and the regular weight | 13 pt at weight 500 looked crowded |
| The digits 0 to 9 on AltGr are half size, at the right edge | *Maintainer* for the position, 2026-12-28. The number keys have the Javanese digits |
| Signs that follow a letter are drawn with a dotted circle | the rule for all scripts with such signs |

### Adlam

| Decision | Reason |
|---|---|
| Capitals only while Shift is held | as for Latin letters: the Shift letter says nothing new |
| Brackets are mirrored, also ⸨ ⸩ | Adlam is written from right to left. `base/bidi_mirror.h` has the pair and the letters |
| 0 to 9 on AltGr. What AltGr types on 1, 9 and 0 moves to Shift+AltGr | the rule of [`altgr_digits.py`](../../lang/altgr_digits.py) |

### All three

| Decision | Reason |
|---|---|
| The characters that cannot be seen are signs in a dotted box, drawn in [`fonts/invisible_signs.py`](../../fonts/invisible_signs.py), in all languages | *Maintainer*, 2026-12-29. A sign is easier to read than a short name of 5 pixels per letter |
| Fonts: Mongolian and Javanese in the `asia` font pack, Adlam in `mideast` (with the scripts of Africa) | the bundles of the neighbouring scripts |

## Tested

- The keycaps of all three languages on Windows, Linux and macOS in `oled_preview.py`: at rest,
  with Shift, Caps Lock, AltGr and Shift+AltGr. No legend is cut and none overlaps.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of the three scripts has checked the keycaps.
- ⚠️ A computer without a font for the script shows boxes, although the characters are right.
