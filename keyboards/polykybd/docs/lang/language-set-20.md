# Language set 20: 7 layouts of Africa

Added 2027-01-01 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 350 → 357 languages. Linux (xkb) has a layout for each of them.

| Code | Language tag | Key | Language | Layout |
|---|---|---|---|---|
| fr-TG | `fr-TG` | fr-TG | French of Togo | Linux `tg` |
| tz-DZ | `tzm-Latn-DZ` | tzm-DZ | Central Atlas Tamazight in Latin script | Linux `dz`, macOS Kabyle-AZERTY |
| gh-GH | `gaa-GH` | gaa-GH | Ga | Linux `gh(ga)` |
| vn-GH | `avn-GH` | avn-GH | Avatime | Linux `gh(avn)` |
| rf-MA | `rif-MA` | rif-MA | Tarifit | Linux `ma(rif)` |
| mx-CM | `bai-CM` | bai-CM | Mmuock, a Bamileke language | Linux `cm(mmuock)` |
| ag-CM | `mul-CM` | mul-CM | all languages of Cameroon (AGLC alphabet) | Linux `cm(qwerty)` |

Example, the A key of ag-CM: a at rest, with the small ɛ of AltGr beside it. Shift shows A and Ɛ,
AltGr shows ɛ large.

The last five have only a Linux layout. On Windows and macOS they show the characters of the Linux layout
(`same_as` in [`os_layouts.yaml`](../../lang/os_layouts.yaml)). The Windows column of tz-DZ has no
`same_as`: it shows the keys of Kabyle (kb-DZ), because the Windows layout for the language, `0000085f`,
types none of ɛ ɣ ḍ ḥ ṛ ṣ ṭ ẓ.

Where the system has no layout, the keyboard types these characters as Unicode. That needs typing mode 3
or 4 and a working Unicode input on the computer: [user-languages.md](../features/user-languages.md). The
host offers the US layout for the last five.

`lang/scripts/_gen_set20_cols.py` writes the columns. `lang/tests/set20_test.py` checks the special letters
of the last five, and ǝ ɲ ʒ of fr-TG on Linux. It does not check every letter of fr-TG.

## Decisions

The maintainer chose the languages. Every row is a default that nobody has confirmed.

| Decision | Reason |
|---|---|
| The tag of Mmuock is `bai-CM` | the language has no ISO 639-3 code. `bai` is the ISO 639-5 code of the Bamileke languages |
| The tag of the layout for all languages of Cameroon is `mul-CM` | `mul` is the ISO 639-2 code for several languages. The layout has the letters of the General Alphabet of Cameroon Languages (AGLC) |
| ag-CM is `cm(qwerty)` | `cm(azerty)` and `cm(dvorak)` have the same letters in another order |
| tz-DZ has the keys of Kabyle (kb-DZ) | Windows installs 0000085f for the language, a French AZERTY layout that types none of ɛ ɣ ḍ ḥ ṛ ṣ ṭ ẓ. xkb gives `dz` to both languages |
| The flag has a badge: Ɛ tz-DZ, Ŋ gh-GH, Ʋ vn-GH, Ɣ rf-MA, Ǝ mx-CM, Ɓ ag-CM | another language has the plain flag of the country. fr-TG has the plain flag of Togo |
| A mark that is typed after its letter is on a dotted circle | as for Vietnamese and Skolt Sámi. The marks are named `LATN_DC_<code point>` (font `_LatinTones_`) |
| The accents of mx-CM on \`, - and ' show the spacing form | they are dead keys ([`dead-keys.md`](dead-keys.md)) |
| mx-CM shows the mark of AltGr on 9, S and D, although a dead key types it too | AltGr types a mark on every key from 6 to = and from A to L. Without the three the row has gaps (`again` in `altgr_use.yaml`) |
| AltGr letters are drawn at full hint size | the letters at rest are Latin and leave the room |
| The switch key is empty at rest (/ of mx-CM, ; of ag-CM) | it types no character. Press it, and the next key types its AltGr letter: ; then a gives ɛ, ; twice gives ; |

## Fonts

- Resident: ɑ ɦ ɩ ʊ in `_Schwa_`.
- `latinbig` pack: `_LatinTones_` (16 marks on a dotted circle, U+E646 to U+E655 of the private use
  area), `_LatinAlphaCap_` (Ɑ) and `_LatinSaltillo_` (Ꞌ ꞌ).

The `latinbig` pack has version 5 and the `flags` pack version 13 (the flag of Togo and six badges).

## Limits found

- The switch key works only with the Linux layout. Where the keyboard types Unicode (Windows, macOS),
  the key types nothing and does not switch. AltGr types all the letters there.
- xkb `tg` has no æ and no œ.
- xkb `dz` has no ʷ, so gʷ and kʷ need another way. The macOS layout has it.
- CLDR has no alphabet of Avatime, Tarifit, Mmuock and the group of ag-CM. Their AltGr letters all
  count as used (`letters: all`).
- CLDR lists the French letters only for fr-TG. The 17 letters of Ewe and Kabiye that its Linux layout
  types with AltGr are named in `altgr_use.yaml`.

## Tested

- The keycaps of all 7 languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut, also while Shift or AltGr is held.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
