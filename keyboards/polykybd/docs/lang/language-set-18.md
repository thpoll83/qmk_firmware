# Language set 18: 13 more languages, and a second script of 5

Added 2026-12-31 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 320 → 338 languages.

| Code | Language tag | Language | Layout |
|---|---|---|---|
| me-ME | `cnr-Cyrl-ME` | Montenegrin in Cyrillic script | Serbian on all three systems |
| nt-CA | `iu-Natt-CA` | Inuktitut, Nattilik | Windows 0002045d, macOS Inuktitut Nattilik |
| nk-CA | `iu-Nvik-CA` | Inuktitut, Nunavik | macOS Inuttitut Nunavik |
| kt-CA | `kut-CA` | Kutenai | Linux `ca(kut)` |
| sp-CA | `shs-CA` | Secwepemctsín (Shuswap) | Linux `ca(shs)` |
| cd-US | `crd-US` | Coeur d'Alene | Linux `us(crd)` |
| ax-US | `ats-US` | Atsina (Gros Ventre) | Linux `us(ats)` |
| oh-US | `cst-US` | Chochenyo | macOS Chochenyo |
| wx-MX | `hch-MX` | Wixárika (Huichol) | macOS Wixarika |
| ld-IT | `lld-IT` | Ladin | Linux `it(lld)` |
| ov-SE | `ovd-SE` | Elfdalian | Linux `se(ovd)` |
| ct-RO | `crh-RO` | Crimean Tatar of Dobruja | Linux `ro(crh_dobruja)` |
| fx-TW | `fox-TW` | Indigenous languages of Taiwan | Linux `tw(indigenous)` |
| xs-TW | `xsy-TW` | Saisiyat | Linux `tw(saisiyat)` |
| cx-RU | `cv-Latn-RU` | Chuvash in Latin script | Linux `ru(cv_latin)` |
| bl-BY | `be-Latn-BY` | Belarusian in Latin script | Linux `by(latin)` |
| pe-ID | `id-Arab-ID` | Indonesian in Arabic script (Pegon) | Linux `id(pegon-phonetic)` |
| gc-IE | `ga-Latg-IE` | Irish in the Gaelic type | Linux `ie(CloGaelach)` |

Example, the T key of Kutenai: t, and with AltGr ǂ. The B key of Irish in the Gaelic type: b, and with
AltGr ḃ, which the Latin type writes as bh.

Where a system has no layout, it shows the characters of the layout in the table (`same_as` in
[`os_layouts.yaml`](../../lang/os_layouts.yaml)). The keyboard types them as Unicode there, or the host
offers a layout that is close.

`lang/scripts/_gen_set18_cols.py` writes the columns. One cell is changed by hand after it: Shift+S of
pe-ID (ش) is 8 px higher, so that it does not touch the hint ص. `lang/tests/set18_test.py` fails when a
letter is missing.

## Decisions

The maintainer chose the languages. Every row is a default that nobody has confirmed.

| Decision | Reason |
|---|---|
| Kazakh in Latin script is left out | xkb `kz(latin)` has the alphabet with acutes of 2018 (á ń ǵ ú). An alphabet with other letters (ä ñ ö ğ ş ü ū) was presented in 2021, and it was not in official use in 2024. The layout has no digits, and types M on Shift+V. A language cannot be taken out of the list again |
| `Natt` and `Nvik` in the tags of nt-CA and nk-CA | both are Inuktitut in Canada in the syllabic script, as iu-CA. No ISO 15924 script tells them apart. The keys show `iut-CA` and `iuk-CA` |
| `fox` for the indigenous languages of Taiwan | the layout is for all 16 of them. `fox` is the ISO 639-5 code of the Formosan languages |
| Montenegrin in Cyrillic is a copy of sr-RS | the three systems use the Serbian layout |
| In Inuktitut (nt-CA, nk-CA and iu-CA) the Shift and AltGr hints are at half size on all keys | maintainer, 2026-12-31: the keycaps were too crowded. The Shift cell starts with `\x10\x1C` (cut to half), then nudges to the top right corner. While Shift is held the letter is large. Low signs (`_ = : " ~ '`) keep their size. Letters drawn for 16 px were tried: their loops are clearer, but the lines are thinner |
| In Inuktitut (nt-CA, nk-CA and iu-CA) a letter that differs from the one beside it only by a dot or a line is not shown at rest | maintainer, 2026-12-31. ᖐ beside ᖏ is the same letter with a dot: it shows while AltGr is held (`repeats: held` in `altgr_use.yaml`). ᒋ beside ᖏ and ᐱ beside ᐃ show while Shift is held (keys Q A Z W S X). Another character stays a hint: ᐆ on A of Windows Nattilik, `#` on Shift+AltGr+F of Nunavik |
| The hints at rest of the Latin layouts: the letters of the language and the common symbols | the general rule. CLDR has no alphabet for most of them, so `altgr_use.yaml` names the letters |
| The marks of Kutenai, Secwepemctsín, Atsina, Coeur d'Alene and Elfdalian on a dotted circle | they are typed after the letter, so they are no dead keys |
| A letter beside the national flag: Ц ᓇ ᓄ K S ɫ A Č Ɨ Ë Ą Ñ ʉ S Ĕ Ł ڮ Ġ | a letter of the language |

## Fonts

- `syllabic` pack: `_CanAborig_` goes to U+1676 now, and `_CanNattilik_` has the 12 syllables U+11AB0 to
  U+11ABB.
- `latinbig` pack: `_LatinMarks_` (t̤ and T̤ of Chochenyo, and four marks on a dotted circle) and
  `_LatinSuper_` (ᴺ).
- `mideast` pack: ڎ ڟ ڮ and ؍ of Pegon.
- Resident: ſ ɪ ɫ ɼ ʉ ʕ ʾ ˀ in the Latin fonts.

## Limits found

- Windows Nattilik has the long vowels of the A row one key to the left of their short vowel: AltGr+A
  types ᐆ, and ᐅ is on S. macOS has ᐆ on S. The keycaps show what each system types.
- No system has a key for the letters с́ and з́ of Montenegrin.
- ⁊ ſ ɼ of the Gaelic type have no legend. CLDR does not list them for Irish, so the hint rule leaves
  them out. The keys still type them.
- Windows Nattilik types 𑪲 on AltGr+2 and also on Shift+AltGr+2. No key types 𑪳.
- “ and ” differ by 4 pixels per stroke on a keycap, as in all languages (V and B of Ladin).

## Tested

- The keycaps of all 18 languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut, also while Shift or AltGr is held.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
