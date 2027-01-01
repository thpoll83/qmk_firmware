# Future keyboard-layout languages — research notes

How layout support works here (important context): PolyKybd **relabels keycaps**
for the selected layout; the **OS does the actual character generation**. The
host's "Change System Input Language" switches the OS input source, and
`translate_keycode()` in `split72/keymaps/default/keymap.c` is **display-only**
(its result only ever goes to `kdisp_write_gfx_text()`, never sent as a keycode
or unicode). Consequence: for **every** script below, all shaping / conjunct
formation / matra reordering / transliteration is the **OS's** job — the
firmware never composes characters and needs **no IME**.

Adding a language therefore = three things:
1. a keycap **font** for the script,
2. a per-key **codepoint mapping** in `lang/lut/key_lut/`,
3. a **host** locale → OS-input-source mapping (+ flag, which is automatic).

---

## 2027-01 language set 20: fr-TG tz-DZ gh-GH vn-GH rf-MA mx-CM ag-CM — IMPLEMENTED

Language set 20 (350 → 357): 7 layouts of Africa that Linux has. The decisions, the limits and what was
tested are in [`language-set-20.md`](language-set-20.md).

## 2027-01 language set 19: cu-RU cl-BG cp-EG ot-TR ae-IR ok-MN rv-HU ec-IT gk-GE pg-CN mv-IN vq-AL — IMPLEMENTED

Language set 19 (338 → 350): 12 scripts of the past that one of the three systems has a layout for. The
decisions, the limits and what was tested are in [`language-set-19.md`](language-set-19.md).

## 2026-12 language set 18: me-ME nt-CA nk-CA kt-CA sp-CA cd-US ax-US oh-US wx-MX ld-IT ov-SE ct-RO fx-TW xs-TW cx-RU bl-BY pe-ID gc-IE — IMPLEMENTED

Language set 18 (320 → 338): 13 languages that one or two of the three systems have a layout for, and a
second script or an older type of 5 languages. The decisions, what was left out and what was tested are in
[`language-set-18.md`](language-set-18.md).

## 2026-12 language set 17: bu-ID rj-ID fb-PH md-IQ oy-SO mz-CN xb-CN oi-CN — IMPLEMENTED

Language set 17 (312 → 320): Buginese, Rejang, Filipino in Baybayin, Mandaic, Somali in Osmanya
script, Manchu, Xibe and Oirat in the Todo script. The decisions and what was tested are in
[`language-set-17.md`](language-set-17.md).

## 2026-12 language set 16: hn-MM lz-CN td-CN tu-CN sb-IN hm-US wn-IN lj-NO — IMPLEMENTED

Language set 16 (304 → 312): Shan, Lisu, Tai Nüa, Tai Lü, Sora, Hmong in Pahawh script, Wancho, and
Lule Sámi in Norway. The decisions and what was tested are in
[`language-set-16.md`](language-set-16.md).

## 2026-12 language set 15: pj-SE uj-SE dj-RU uz-AF mw-MM rh-MM — IMPLEMENTED

Language set 15 (298 → 304): Pite, Ume and Kildin Sámi, Uzbek in Arabic script, Mon, and Rohingya
in the Hanifi script. The decisions and what was tested are in
[`language-set-15.md`](language-set-15.md).

The five new codes took the last places of the frozen code table. Since protocol v59 a language
code needs no place there (*Room left for languages*).

## 2026-12 language set 14: jh-IN jk-IN sd-IN mb-IN gz-MD ry-RS zm-LT eo-XW — IMPLEMENTED

Language set 14 (290 → 298): Santali, Kashmiri and Sindhi in Devanagari, Manipuri in Bengali
script, Gagauz, Pannonian Rusyn, Samogitian and Esperanto. Each but Santali has a layout on one
system only. The decisions and what was tested are in [`language-set-14.md`](language-set-14.md).

## 2026-12 language set 13: cw-US ci-US mu-US ap-US np-US ls-US mc-CA pq-CA — IMPLEMENTED

Language set 13 (282 → 290): Choctaw, Chickasaw, Mvskoke, Western Apache, Nez Perce and
Lushootseed (USA), Mi'kmaw and Wolastoqey (Canada). Only macOS has layouts for them. The
decisions and what was tested are in [`language-set-13.md`](language-set-13.md).

## 2026-12 language set 12: kv-RU ma-RU xl-RU um-RU ih-RU ab-GE az-IR ht-HT — IMPLEMENTED

Language set 12 (274 → 282): Komi, Mari, Kalmyk, Udmurt, Ingush, Abkhaz, Azerbaijani in Arabic
script and Haitian Creole. Each has a layout on one system only. The decisions and what was
tested are in [`language-set-12.md`](language-set-12.md).

## 2026-12 language set 11: lj-SE aj-SE nj-FI tj-FI sa-IN kq-IN bx-IN dg-IN mq-IN — IMPLEMENTED

Language set 11 (265 → 274): four Sámi languages and five Indian languages with a layout of
their own on macOS. The decisions and what was tested are in
[`language-set-11.md`](language-set-11.md).

## 2026-12 language set 10: uc-UZ sy-SY ol-IN fa-AF yk-RU ac-AZ oz-US mm-IN mj-MY bc-BA ns-ZA — IMPLEMENTED

Language set 10 (254 → 265): layouts that Windows, Linux or macOS have and we had not. The
decisions and what was tested are in [`language-set-10.md`](language-set-10.md).

## 2026-12 Mongolian, Javanese and Adlam scripts: mn-CN jw-ID ff-GN — IMPLEMENTED

Language set 9 (251 → 254). Each has the layout of Windows. The decisions and what was tested
are in [`mongolian-javanese-adlam.md`](mongolian-javanese-adlam.md).

## 2026-12 ancient scripts: fk-SE gt-UA og-IE — IMPLEMENTED

Language set 8 (248 → 251): runes, Gothic and Ogham, each the layout of Windows. The decisions
and what was tested are in [`ancient-scripts.md`](ancient-scripts.md).

## 2026-12 cuneiform: ut-SY op-IR — TEST

Language set 7 (246 → 248): Ugaritic and Old Persian. The layouts, the decisions and what was
tested are in [`cuneiform.md`](cuneiform.md).

## 2026-12 Inuktitut in Latin script: il-CA — IMPLEMENTED

Language set 6 (245 → 246). iu-CA shows the syllables on every system. il-CA is what
Windows *Inuktitut - Naqittaut* types: Latin letters at rest, the syllables with Caps Lock
and AltGr. Decision of the maintainer, 2026-12-25.

| Code | Tag | Key label | Key A: at rest / Caps Lock | Windows | Linux | macOS |
|---|---|---|---|---|---|---|
| iu-CA | `iu-CA` | iu-CA | ᖑ / ᖑ (macOS: a) | none | `ca(ike)` | Inuktitut-Nunavut |
| il-CA | `iu-Latn-CA` | iul-CA | a / ᖑ | 0001045d | none | none |

- Where it says none, the host offers to install the layout of the keycaps, or the keyboard
  types Unicode.
- The legends of a `none` system are still compared with a measurement: `caps_lock` (the
  Naqittaut layout while Caps Lock is on) and `same_as: windows` in `lang/os_layouts.yaml`.
- No new flag and no new font: il-CA uses the flag of Nunavut.

## 2026-12 second layouts: rl-RS tf-TR bp-BG gp-GR — IMPLEMENTED

Language set 5 (241 → 245). Each is another layout of a language that is already built in
and exists on Windows, Linux and macOS. `lang/scripts/_gen_second_layouts.py` writes the
columns from CLDR release-42; `lang/os_legends.yaml` has the Linux and macOS cells.

| Code | Tag | Key label | Windows KLID | xkb | Apple input source |
|---|---|---|---|---|---|
| rl-RS Serbian Latin | `sr-Latn-RS` | srl-RS | 0000081a | `rs(latin)` | Serbian-Latin |
| tf-TR Turkish F | `tr-Fkey-TR` | trf-TR | 0001041f | `tr(f)` | Turkish-Standard |
| bp-BG Bulgarian phonetic | `bg-Phon-BG` | bgp-BG | 00040402 (Phonetic Traditional) | `bg(phonetic)` | Bulgarian-Phonetic |
| gp-GR Greek polytonic | `el-Poly-GR` | elp-GR | 00060408 | `gr(polytonic)` | GreekPolytonic |

- `Latn` is a script code. `Fkey`, `Phon` and `Poly` are private: the tag field for the
  script tells the layouts apart (`lang_sets.py` `PRIVATE_TAG_VARIANTS`).
- The key label normally is the tag without its middle part, which would be the label of
  the first layout, so these four have their own (`lang_sets.py` `KEY_LABELS`).
- gp-GR shows the accent a dead key adds, not the ASCII character Windows types with
  Space: 12 more `DK_*` glyphs. The archaic letters ϙ Ϛ ϛ ϝ Ϟ Ϡ ϡ are in the `_Greek_` font.
- No new flag and no font-pack change.
- ⚠️ The macOS cells come from CLDR release-42 and a third-party layout list, not yet from
  `dump_macos_layout.py`. Nothing was tested on a keyboard.

## 2026-12 European batch — IMPLEMENTED

`NUM_LANG` 223 → 240, language set 3 (`lang/lang_sets.json`). Generator:
`lang/scripts/_gen_europe_cols.py`. The xkb layouts are compiled with `xkbcomp`, so a
variant's includes are resolved; AltGr legends are the letters (and €) the variant
types with AltGr.

| Locale | Kind | Source |
|---|---|---|
| cg-ME (`cnr`) | hr-HR + AltGr | xkb `me(basic)`: ś on S, ź on Z |
| oc-FR | br-FR + AltGr | xkb `fr(oci)`: á æ ê ë û ú í ó ò œ ø ä â ü î ï ô ö ñ |
| ds-DE (`dsb`) | de-DE + AltGr | xkb `de(dsb_qwertz)`: ě ŕ ž ź ó ś š ć č ń |
| cb-PL (`csb`) | en-US + AltGr | xkb `pl(csb)`: ą é ë ù ò ó ô ã ł ż ń, € on Y |
| sz-PL (`szl`) | en-US + AltGr | xkb `pl(szl)`: ŏ ã ō ô õ ś ż ź ć ń |
| at-ES (`ast`) | es-ES + AltGr | xkb `es(ast)`: ḥ ḷ |
| fu-IT (`fur`) | it-IT + AltGr | xkb `it(fur)`: â ê î ô û, € on 5 |
| sx-IT (`scn`) | it-IT + AltGr | xkb `it(scn)`: ə ë û î ô â š ḍ χ ç |
| ct-UA (`crh`) | tr-TR + diff | xkb `ua(crh)`: x on the `*` key, ñ on X, AltGr í ĭ |
| cv-RU | ru-RU + AltGr | xkb `ru(cv)`: ӳ ӗ ӑ ҫ |
| os-RU | ru-RU + diff | xkb `ru(os_winkeys)`: э on `, ӕ on ', AltGr ё |
| fy-NL, co-FR, sc-IT, wa-BE, kw-GB, gv-IM | fold | nl-NL, br-FR, it-IT, fr-BE, en-GB, en-GB |

- The pseudo-codes `cg ds cb sz at fu sx ct` are appended to `PRIVATE_LANGS` in
  `lang/iso_lang_country.py` (host and rig copies too) and to `PRIVATE_TAG_LANGS` in
  `lang/lang_sets.py`. The tags in `lang_sets.json` carry the ISO 639-3 codes.
- Sorbian is Lower Sorbian (`dsb`): xkb has only a Lower Sorbian layout (ŕ ś, no ř ł),
  and the Windows Sorbian layout types the letters with dead keys, so there is no
  AltGr letter to show for Upper Sorbian.
- The resident Cyrillic fonts (`_Cyrillic_`, `_CyrillicM_`, `_CyrillicL_`) now cover
  0x4D0..0x4F3 for ӑ ӗ ӕ ӳ; the `latinbig` bundle is reshipped.
- New flags: ME and IM.
- Fixed in passing: it-IT showed 4 on the 5 key.

## 2026-12 tier 4 batch: Africa and the Pacific — IMPLEMENTED

`NUM_LANG` 203 → 223, language set 2 (`lang/lang_sets.json`). Generator:
`lang/scripts/_gen_tier4_cols.py`.

| Locale | Kind | Source |
|---|---|---|
| ak-GH | US + diff | xkb `gh(akan)`: ɛ on Q, ɔ on X; Shift+4 is ₵ |
| ee-GH | US + diff | xkb `gh(ewe)`: ɛ ɔ ʋ ɖ ƒ ŋ on base keys, AltGr+G is ɣ |
| ff-GH | US + diff | xkb `gh(fula)`: ƴ ǧ ɗ ı ǝ ɲ ñ ç ş ü on base keys |
| ki-KE | US + diff | xkb `ke(kik)`: ĩ on Q, ũ on X |
| tn-BW | US + diff | Windows Setswana (`lang/layouts/tn-windows.xml`): US-International AltGr |
| bm-ML | br-FR + AltGr | xkb `ml`: French AZERTY + ž ɛ š ɔ ŋ “ ” ɲ on AltGr. Windows ships only N'Ko for Bambara |
| kb-DZ | br-FR + AltGr, pseudo-code `kb` | xkb `dz(la)`: French AZERTY + ẓ ṛ ṭ ɛ ṣ ḍ ǧ ḥ č ɣ on AltGr |
| om-ET ny-MW sn-ZW rn-BI st-LS lg-UG mh-MH | fold | sw-KE (plain US) |
| mg-MG ln-CD | fold | br-FR (French AZERTY) |
| tp-PG, bi-VU, ch-GU | fold, `tp` is a pseudo-code | en-PG, en-VU, en-GU |
| rr-CK | fold, pseudo-code `rr` | mi-NZ (AltGr macron vowels) |

- Kabyle (kab), Tok Pisin (tpi) and Cook Islands Māori (rar) have no ISO 639-1 code:
  `kb`, `tp` and `rr` are appended to `PRIVATE_LANGS` in `lang/iso_lang_country.py`
  (host and rig copies too).
- Fonts: ɔ ɖ ɛ ɣ (U+0254 U+0256 U+025B U+0263) are added to the resident `_Schwa_`
  Latin font. Every other new letter was already in a font.
- Flags: 8 new countries (ML BW MW ZW BI LS MH CK); the `flags` bundle is v8.

## 2026-12 tier 3b batch and four Latin layouts — IMPLEMENTED

`NUM_LANG` 191 → 203. Generator: `lang/scripts/_gen_tier3b_cols.py`.

| Locale | Kind | Source |
|---|---|---|
| km-KH | new column | Windows Khmer (`lang/layouts/km-windows.xml`) |
| lo-LA | new column | Windows Lao |
| my-MM | new column | Windows Myanmar; the font is rendered at 12 pt |
| bo-CN | new column | Windows Tibetan (PRC); the China flag |
| dz-BT | new column | Windows Dzongkha |
| dv-MV | new column | Windows Divehi Phonetic |
| zg-MA | new column, pseudo-code `zg` | xkb `ma(tifinagh)`; a drawn Amazigh flag |
| nq-GN | new column, pseudo-code `nq` | xkb `gn` (N'Ko AZERTY) |
| kl-GL | da-DK + diff | Windows Greenlandic: ß ð ĸ þ on AltGr S D K P, and æ ø on the keys after L |
| gd-GB | en-GB + diff | Windows Scottish Gaelic: á é í ó ú ý on AltGr |
| se-SE, se-FI | sv-SE, fi-FI + diff | Windows Sami Extended Finland-Sweden |

- CLDR release 42 has no Windows Tifinagh or N'Ko layout, so zg-MA and nq-GN come from
  xkb. Tamazight (zgh) and N'Ko (nqo) have no ISO 639-1 code: `zg` and `nq` are appended
  to `PRIVATE_LANGS` in `lang/iso_lang_country.py` (host and rig copies too).
- Fonts: Noto Sans Khmer, Lao, Myanmar, Thaana and Noto Serif Tibetan (no Noto Sans
  Tibetan in Google Fonts) in the `asia` bundle (166,196 B of 256 KB); Noto Sans
  Tifinagh and NKo in `mideast` (48,008 B of 96 KB). Each `Matra` font holds only the
  marks the layouts use, in codepoint order, at PUA 0xE280..0xE35F (Tibetan: 54 marks
  from 0xE2E0). ʒ (Sami AltGr+Z) is in the resident `_Schwa_` font.
- Legends of more than one codepoint (Khmer and Lao vowel + sign pairs) are not drawn.
  xkb `kh` and `bt` type unassigned codepoints (U+17FB..17FF, U+0F48); those are not
  drawn either.
- Linux: km lo my bo dz dv get an `os_legends.yaml` block from xkb `kh` `la` `mm`
  `cn(tib)` `bt` `mv`, with all four legends of every key that differs (`linux()` in the
  generator). Where xkb types the same character as Windows, the tuned Windows cell is
  kept, including a dropped legend. gd-GB and the Sami layouts get small blocks
  (`LINUX_LATIN`).
- da-DK had Ø on the ; key and Æ on the ' key (the Norwegian order). Windows and xkb
  Danish have æ then ø; the column is fixed in this batch, and kl-GL follows it.

## 2026-12 tier 3a batch: kn-IN ml-IN or-IN si-LK — IMPLEMENTED

`NUM_LANG` 187 → 191. Generator: `lang/scripts/_gen_tier3a_cols.py`.

| Locale | Kind | Source |
|---|---|---|
| kn-IN | InScript, hi-IN moved +0x380 | Windows Kannada (`lang/layouts/kn-windows.xml`): 3 AltGr marks |
| ml-IN | InScript, hi-IN moved +0x400 | Windows Malayalam: the chillu letters ർ ൻ ൺ ൽ ൿ ൾ, ൗ on AltGr+Q |
| or-IN | InScript, hi-IN moved +0x200 | Windows Odia: ୱ on B, ୟ on Z and /, 5 AltGr legends |
| si-LK | new column | Windows Sinhala - Wij 9 (Wijesekara, `lang/layouts/si-windows.xml`) with its AltGr layer |

- Fonts: Noto Sans Kannada, Malayalam, Oriya and Sinhala, each with a `Matra` font that
  draws every combining mark of the block on a dotted circle, at PUA 0xE200, 0xE220,
  0xE240 and 0xE260. Malayalam is rendered at 14 pt (like Tamil): at 16 pt its wide
  letters overlap on 8 keys.
- The fonts are in the `asia` bundle (v4 → v5, 84,128 → 127,252 B). Font-pack layout v5
  (`PROTOCOL_VERSION` 43) grows the asia slot to 256 KB for the tier 3 scripts.
- Settings rows come from bn-IN. The Windows Indic layouts type 1 to 0, and the native
  digits on AltGr. Since 2026-12-24 the Windows keycaps show both that way.
- si-LK types several characters with one key (yansaya, rakaransaya, ළු). Each has a glyph of
  its own, named after its characters (`SINH_CJ_…`).
- si-LK on Linux: xkb has only the phonetic `lk(sin_phonetic)`. `si_linux()` in the
  generator compares it with the Windows column and writes the `os_legends.yaml` block:
  44 keys with all four legends. Linux kn-IN, ml-IN and or-IN legends follow `in(kan)`,
  `in(mal)` and `in(ori)`.
- `_gen_tier2_cols.cldr_uncased()` now reads a CLDR AltGr map whose modifiers list
  `ctrl+alt` as an alternative ("altR+caps? ctrl+alt+caps?"). ug-CN has no AltGr map,
  so its column does not change.

## 2026-12 tier 2 batch: as-IN ti-ER ti-ET sd-PK ug-CN ks-IN yi-IL — IMPLEMENTED

`NUM_LANG` 180 → 187. Generator: `lang/scripts/_gen_tier2_cols.py`.

| Locale | Kind | Source |
|---|---|---|
| as-IN | bn-IN clone + 2 keys | Windows Assamese InScript: ৰ on the base of J, ৱ on B |
| ti-ER ti-ET | am-ET clone | the OS layouts type Ge'ez the same way for Tigrinya |
| sd-PK | new column | xkb `pk(snd)`, settings from ur-PK |
| ug-CN | new column | CLDR Windows Uyghur (`lang/layouts/ug-windows.xml`), settings from fa-IR |
| ks-IN | ur-PK clone | no OS layout types the Kashmiri letters (ۄ ؠ ٲ); they are not drawn |
| yi-IL | he-IL clone | Hebrew layout; the Linux digraphs are in `lang/os_legends.yaml` |

- New font: `_SindUyg_` (22 Arabic-block ranges, Noto Sans Arabic) at the end of
  `fonts.yaml`, in the `mideast` bundle (v3 → v4, 41,428 B).
- The host selects `in(ben)` for as-IN, `in(urd-winkeys)` for ks-IN, `pk(snd)` and
  `cn(ug)` (`polyhost/input/xkb_variants.py`). Eritrea has no layout of its own on any
  OS: the host maps `er` to the Ethiopian one.
- yi-IL has no country flag. Its flag is drawn by `fonts/custom_flags.py`: the Israel
  flag glyph with the star replaced by a menorah. The `flags` bundle also gets ER
  (v7, not yet released).
- The uncased scripts put the base letter in `VAR_CAPS` too, so Caps Lock does not show
  the Shift legend.
- Sindhi: Shift+3..6 all type hamza ء in xkb `pk(snd)`, and the keycaps show that.
- Positions for sd-PK, ug-CN, ks-IN and yi-IL were set in the keycap tuner. They are in
  `TUNED` in the generator: 8 nudged sd-PK cells and 12 category offsets.
- yi-IL inherits he-IL's clipped AltGr legend on the backslash key (9 px out of bounds).

## 2026-12 Gujarati (gu-IN) and Punjabi (pa-IN) — IMPLEMENTED

`NUM_LANG` 178 → 180. Generator: `lang/scripts/_gen_indic_cols.py`. Both languages
use InScript, so each column is hi-IN with every Devanagari codepoint moved into the
target block (Gujarati +0x180, Gurmukhi +0x100), the same method as bn-IN, te-IN and
ta-IN.

- New fonts: `_Gujarati_` (U+0A80..0AFF) and `_Gurmukhi_` (U+0A00..0A7F) from Noto
  Sans Gujarati and Noto Sans Gurmukhi, plus `_GujaratiMatra_` (PUA 0xE1C0, 20 marks)
  and `_GurmukhiMatra_` (PUA 0xE1E0, 18 marks) for the combining marks on a dotted
  circle. They are in the `asia` bundle (v3 → v4, 70,044 → 84,128 B).
- A codepoint that does not exist in the target block is dropped. Where a key loses
  its base letter it shows en-US: Z on both, and ` \ = on Punjabi. Several Shift
  legends are empty for the same reason (Gujarati B J V /, Punjabi 1 2 V , /).
- hi-IN's AltGr nukta hints are not copied: the Windows Gujarati and Punjabi layouts
  have no bare nukta on AltGr.
- Punjabi overrides from the CLDR Windows layout: X = tippi ੰ / bindi ਂ, Shift+B = ੲ,
  AltGr+B = ੳ, Shift+J = ੜ, Shift+4 = addak ੱ, AltGr+H = ਫ਼, AltGr+K = ਖ਼.
- Not drawn: the Windows number-row Shift conjuncts (੍ਵ ੍ਯ and similar). They are two
  or more codepoints each.
- The number row shows the native digits on the base layer on Linux (xkb `in(guj)`,
  `in(guru)`) and macOS, as hi-IN does. On Windows it shows 1 to 0, with the native
  digits as AltGr hints, as the Windows layouts type them.
- Both reuse the IN flag. Settings rows are copied from bn-IN (`letter.altgrhalf` 1).

## 2026-12 tier 1 batch: 17 Latin and Cyrillic locales, no new font — IMPLEMENTED

`NUM_LANG` 161 → 178. Generator: `lang/scripts/_gen_tier1_cols.py`. Every codepoint
was already in a resident font (`_Cyrillic_`, `_Schwa_`, `_LatinExtB_`,
`_LatinExtAdd_`, `_CurrencySigns_`), so only the `flags` bundle changed (v6 → v7, five
new flags: AL MD TM SO RW).

| Kind | Locales | Source |
|---|---|---|
| new column | sq-AL tk-TM tt-RU ba-RU ha-NG ig-NG wo-SN | CLDR Windows layout (`lang/layouts/<lang>-windows.xml`) |
| new column | ku-TR | xkb `tr(ku)` on top of tr-TR (Windows has no Kurmanji layout) |
| clone | ro-MD ← ro-RO, nb-NO ← nn-NO, br-FR ← fr-FR | the OS layout these locales use |
| fold (US QWERTY) | zu-ZA xh-ZA so-SO rw-RW ← sw-KE, jv-ID su-ID ← id-ID | |

- ⚠️ **Hausa and Igbo: Windows and macOS agree, xkb does not.** Windows AltGr and
  macOS Option both put ɓ ɗ ƙ ƴ (Hausa) on B D K Y and ị ụ ọ ṅ (Igbo) on I U O N
  (`lang/layouts/{ha,ig}-osx.json`, dumped on macOS 26.7.3). The firmware draws these;
  `lang/os_legends.yaml` changes the legends on Linux and macOS
  ([`os-legends.md`](os-legends.md)).
  - xkb `ng(igbo)` puts ị ṅ ụ ọ on the base of Q X ; [ instead.
  - xkb `ng(hausa)` has no ɓ or ƙ. The host does not select it for ha-NG.
  - macOS Hausa types ʼ (U+02BC) on the base of the `'` key, Windows types `'`.
  - macOS Igbo has no tone-marked letters on Option; tones are dead keys (Option+E
    acute, Option+` grave, Option+A macron).
- Bashkir: the number row holds letters. xkb `ru(bak)` has the digits on AltGr, Windows
  has none. The digits are drawn as AltGr hints.
- Igbo's Windows AltGr also produces tone-marked vowels (ọ́ ụ̀ …). They are two
  codepoints each and are not drawn.
- The CLDR Windows file reports the key left of Enter as `C12`. The generator writes it
  to both `KC_BACKSLASH` and `KC_NONUS_HASH`.
- Caps Lock legends come from the CLDR `caps` key map. An empty `VAR_CAPS` cell makes
  Caps Lock show the Shift legend; a filled one is shown as it is.
- ⚠️ Three source columns have legends that disagree with the CLDR Windows layout. The
  clones are corrected, the source columns are not changed:
  - ro-RO: ş ţ with a cedilla (Windows Romanian Standard and xkb `ro` use ș ț), and
    lowercase ă in `VAR_CAPS`.
  - nn-NO: base and Shift swapped on Ø and Æ, the `'` `*` legends on `KC_NONUS_BACKSLASH`
    instead of `<` `>`, nothing on `KC_NONUS_HASH`, and lowercase å in `VAR_CAPS`.
  - fr-FR: `U_WITH_GRAVE` (Ù) on the base of the ù key.
  - Fixed later: ro-RO ș ț (firmware 1.23.1), nn-NO Ø Æ base and Shift (firmware 1.23.2).
- ⚠️ The CLDR Windows file for Polish (`pl-t-k0-windows`) is Polish (214), KLID 00010415.
  The default Polish layout of Windows is Polish (Programmers), KLID 00000415, which is
  also xkb `pl` and Apple Polish Pro. pl-PL follows Programmers since language set 4;
  the 214 table is pz-PL (tag `pol-PL`), which the host switches to Windows 00010415,
  xkb `pl(qwertz)` and the macOS Polish layout.

### Room left for languages (measured 2027-01-01, with set 20)

| Limit | Used | Max | Left |
|---|---|---|---|
| Language keycodes: `0xA000 + enum lang` (protocol v47) | 357 | 8192 (0xA000..0xBFFF, above `UM(0x1FFF)`) | more than the language numbers allow |
| Language numbers: 16 bits, `NUM_LANG <= 8176`, 16 user languages fixed at 8176..8191 (protocol v51) | 357 | 8176 | 7819. No step at 256: the stored language and the language recents are 16-bit numbers (`dev/tools/tests/mru_lang_numbers_test.py`) |
| Fonts: pack (`FONTPACK_MAX_FONTS`) and resident (`FONTPACK_MAX_RESIDENT`), counted apart since 2026-12-25 | 345 pack, 24 resident | 384 pack, 32 resident | 39 pack, 8 resident. Each place costs 4 bytes of RAM, also an empty one (`dev/tools/tests/fontpack_capacity_test.py`) |
| Firmware image (split72, text + data) | 770 KB, with the compact legend tables | 2 MB partition | about 1.3 MB; one Latin column costs about 1 KB, one Indic column about 1.5 KB |
| Language codes: two letters (cmd 53). A private code is any pair that ISO 639-1 does not have and that is not `qa`..`qp` (user languages) | 256 in `lang/iso_lang_country.py` | 676 pairs | about 400. The table of 256 is frozen: only cmd 27 (protocol v2..v58) and the emoji search dictionaries use it, so a language with a code outside it cannot have a dictionary yet |
| Country codes: the host refuses a list with a country that is not in its `iso_lang_country.py` | 251 | 256 | 5 private country codes; a new one needs a host release first |
| Flags font: the glyph bitmap offset is 32 bits (pack ABI 4) | last flag starts at 61,446 B | 4 GB | no limit of its own |
| `flags` bundle slot | 89,240 B | 131,072 B | about 100 new flags (399 B bitmap + 12 B record each) |
| `asia` bundle slot (font-pack layout v8, as the next four) | 302,000 B | 344,064 B | 41 KB |
| `mideast` bundle slot | 76,528 B | 90,112 B | 13 KB |
| `syllabic` bundle slot (the Americas) | 61,844 B | 73,728 B | 11 KB |
| `ancient` bundle slot | 62,004 B | 65,536 B | 3 KB |
| `symbol` bundle slot | 99,012 B | 114,688 B | 15 KB |

A new script goes into the bundle of its region ([`font-pack.md`](../display/font-pack.md) → *Layout v8*).
It needs one to five of the 39 free font places, and room in its bundle slot:
Adlam took 6 KB, Mongolian and Javanese together 17 KB. The `flags` slot holds about 100 more flags. The
language number (16 bits since v49) leaves room for 7819 more languages (16 user
languages since v51); the recents row holds every language number since v51.

## 2026-10 Japanese: romaji first, and ja-US for the 101-key OS layout — IMPLEMENTED

Most Japanese typists use romaji input, so the Latin key is the one they press.
ja-JP drew only the JIS kana. Now both Japanese entries draw the Latin legend
first and the key's kana as the full-size AltGr hint (de-DE's hint offsets).

- **ja-JP** keeps the JIS punctuation (xkb `jp(common)`): Shift+2 is `"`, `@` sits
  beside P, `:` is on the quote key. Its `` ` `` key is 半角/全角 on a JIS OS
  layout, an IME toggle, so it draws the 英数/かな icon (`U"\x100027"`; the fonts
  carry no 半 or 全). The kana's own Shift forms (ぁ っ 「 」 、 。 ・) are gone: the
  hint slot holds one glyph.
- **ja-US** (index 160) is the same column with US punctuation on the 14 keys that
  differ: 2 6 7 8 9 0 - = [ ] \ ; ' `. The OS, not the board, decides which
  applies: Windows' "hardware keyboard layout" for Japanese (106/109 vs 101),
  macOS's keyboard type (JIS vs ANSI), the X11 layout (`jp` vs `us`). A Japanese
  Windows install defaults to 106/109; Japanese added to an English Windows stays
  on 101. Generated by `_gen_ja_us_cols.py`.
  - No frozen-table change: `ja` and `US` are both ISO codes.
  - The host needs no matching change: `InputHelper` falls back to the language
    half when `ja-US` itself is not installed.
  - It has no flag glyph of its own: `FLAG_ALIAS` in `gen-lang-fonts.sh` files it
    under JP, so `LANG_FLAG_GLYPH` points it at Japan's glyph and the flags
    font-pack bundle needs no reship. On a pre-v6 bundle `lang_flag_glyph()`
    borrows ja-JP's glyph. It sorts beside ja-JP under Asia
    through the host's `LANG_HOME_COUNTRY`, which `_gen_region_tables.py` imports.
  - ja-JP's KC_IME is Caps Lock on Windows and Linux (`IME_FAMILY_JAPANESE_JIS`):
    a JIS layout's Caps key is 英数. macOS and ja-US keep the 英数/かな cycle.

## 2026-06 AltGr-legend audit + backfill — IMPLEMENTED (2026-06-11): 43 existing locales

**Not new languages — this filled in *missing AltGr (level-3) legends* on locales we
already shipped.** Many fold/clone entries from the earlier batches carried a base+shift
column but a sparse or empty AltGr column, so keycaps under-reported what the OS layout
actually produces on `AltGr`/`AltGr+Shift`. The audit cross-checked every locale's AltGr
column against its **xkb native** level-3/4 and backfilled the high-value gaps.

**Method (reusable):** for each locale, `awk` the matching `xkb_symbols "<variant>"` block
out of `/usr/share/X11/xkb/symbols/<file>`, map keysyms → codepoints via `keysymdef.h`
(`/* U+XXXX */` comments) + the `Uxxxx`/single-char fallbacks, **drop combining marks**
(`unicodedata.category startswith "M"` — they'd need a dotted-circle base, see playbook G),
and diff against the current `lang/lut/` AltGr cells. Curate to letters + currency +
high-value symbols (skip generic typographic « » – — …). Apply with
`lut_edit.py set-cell` (playbook B), `dev/scripts/run_cog.sh`, build, verify with
`oled_preview.py --lang xx-YY` before/after.

**⚠️ Platform scope of the AltGr legends.** These come from **xkb (Linux)**. Spot-checked
2026-06-11 (de/fr/es vs CLDR): xkb **level-3 ≡ Windows AltGr exactly** (0 diffs) — so the
legends are correct on Linux *and* Windows — but **macOS Option diverges almost completely**
(de 8/11, fr 18/20, es 7/7 keys differ; Option is a different layer of typographic/math
glyphs ∞ … ‹ ¶ ª). Base/Shift are platform-consistent; only the AltGr **hint** is
macOS-wrong, and there is one legend set (no per-platform switch), so AltGr is
**Linux/Windows-canonical** by design. Cross-platform check = CLDR
`keyboards/{windows,osx}/<loc>-t-k0-{windows,osx}.xml` (the `altR` / bare-`opt` keyMaps).

**Four waves (all build clean, `NUM_LANG` unchanged at 160):**

| Wave | Commit | Locales | Notes |
|------|--------|---------|-------|
| 1 | `46d8cc1a` | **ar-SA → all 17 Arabic country clones**, uk-UA, eu-ES, pl-PL, nl-NL, en-ZA, en-IE | Arabic edit on the `ar-SA` parent propagated to every `ar-*` clone (legends inherited). en-ZA←af-ZA, en-IE←ga-IE pick up the sibling's AltGr. |
| 2 | `6870f967` | se-NO, mn-MN, ka-GE, ca-ES, kk-KZ, zh-CN, lt-LT, is-IS, pt-BR | Sami currency+carons, Mongolian ы Ы э Э, **archaic Georgian ჱ ჲ ჳ ჵ ჶ ჴ**, ŀ, ё, pinyin ü, @, €, § ª. |
| 3+4 | `653d4ac9` | hi-IN, mr-IN, bn-BD, ru-RU, be-BY, az-AZ, en-PH, tl-PH, en-LK | Devanagari **nukta क़ ग़ ज़ ड़ फ़ + ॐ**, Bengali vowels + ৳, **₽ ₱ ₼** currency, ґ, ñ, diaeresis vowels. |
| en-CA | (this batch) | en-CA | Canadian Multilingual Standard (`ca(multix)`) — base is exactly US-QWERTY, so the 21 CMS AltGr legends (± @ £ ¤ { } [ ] ½ ¬ ° µ § ¶ € ~ \| < >) overlay cleanly onto the existing US fold. |

**New named glyphs created (21):** 3 Latin carons (`LATIN_01E5/01E9/01EF`), 6 archaic Georgian
(`GEORGIAN_10F1..10F6`), 6 Devanagari (`DEVANAGARI_0958/095A/095B/095C/095E/0950`), 3 Bengali
(`BENGALI_09CE/09BD/09F3`), 3 currency (`RUBLE_SIGN`/`PESO_SIGN`/`MANAT_SIGN`). All other legends
reused existing tokens or stored ASCII (@ $ < > { } [ ] ~ \|) as **bare chars** — `make_key`
wraps a bare cell in `U"…"` automatically (playbook C), so no glyph entry is needed for ASCII.

**Font work (the only non-trivial part):** ₽ ₱ ₼ weren't in any font. Extended the
`_CurrencySigns_` range in `fonts.yaml` (`+[0x20b1],[0x20bc,0x20bd]`) and regenerated the
**latin** category with the pinned `fontconvert` — the diff was localized to the currency
variant only (verify with `git diff` before committing; other variants must stay byte-identical).
All Devanagari/Bengali/Georgian targets were **already inside existing font ranges** (grep the
generated `*_fonts.h` for `uniXXXX` before creating a token — NotoSans is missing ǧ (`01E7`),
which is why se-NO's G key was dropped).

**Audit over-claims caught by before/after verification (dropped):** fr-FR/fr-BE/nl-BE (`@`
was already mapped, on `KC_0` / `KC_2`; æ/œ marginal); he-IL (already carries the Yiddish
digraphs ױ װ ײ among its 28 legends). Always diff against the *live* cell, not a guess —
the xkb "native" map put `@` on a key we'd already covered elsewhere.

**Combining-mark AltGr (Devanagari/Bengali nukta) — display update (2026-06-12):** the nukta
consonants (क़ ग़ ज़ ड़ फ़) are shown on AltGr as just the **nukta dot** `U+093C` (a small
"+nukta" hint in the corner), not the full precomposed letter — the full glyph overlapped
the Shift consonant on the 72px keycap. ⚠️ But a **lone combining mark renders to 0 pixels
when AltGr is actually HELD** (the active view), so the keycap went blank. `render_key`
(split72 **and** split42) now detects a bare combining-mark AltGr (`altgr_is_bare_combining`:
Devanagari `093C` / Bengali `09BC`) and **composes it onto the base consonant** (क + ़ = क़)
for the held view, while the unshifted preview still shows the lone dot via the cell's own
positioning controls. Extend `altgr_is_bare_combining` if a new layout puts another bare
combining mark on AltGr.

### Cree (`cr-CA`) — no real layout to import (investigated 2026-06-11)
The Wave-2 plan listed a "real CLDR Cree layout" as a follow-up. **CLDR has no Cree keyboard
in any release or `main`** (only Inuktitut `iu`). The authoritative Cree keyboards (Keyman
FirstVoices `fv_plains_cree`/`fv_swampy_cree`/…, Buffalo-Jump `bj_cree_*`) are either **mobile
touch-layouts** (T_* keys, no physical-key map) or **roman→syllabic composing systems** — you
type roman letters and the syllable **rotates by the following vowel**, so there is no direct
key→syllable mapping like Cherokee's CLDR Windows layout had. The current `cr-CA` showcase
(roman base + AltGr **citation-syllabic** hints: vowels ᐊᐁᐃᐅ, consonants in their `-a` forms
ᐸ ᑕ ᑲ …) already reflects that documented system and the standard Plains Cree syllabary, so it
was **left unchanged** rather than fabricate a layout. If a syllabic Cree keycap set is ever
wanted, it has to be authored from the syllabary chart, not imported.

---

## 2026-06 Europe + Americas minority/sibling batch — Wave 1 IMPLEMENTED (2026-06-10): 13 Latin locales

> **STATUS: DONE (Wave 1).** 13 new entries (enum indices 143–155, `NUM_LANG`
> 143 → 156, GET_LANG_LIST now 11 ASCII packets), **all Latin — no new font**.
> The "natural-sibling / minority-recognition" set from the CLAUDE.md gap
> analysis, region tabs **Europe** (+8) and **Americas** (+5):
>
> - **Europe (+8)**: `eu-ES` Basque · `gl-ES` Galician (clone es-ES) · `rm-CH`
>   Romansh (clone de-CH) · `lb-LU` Luxembourgish (clone fr-CH) · `cy-GB` Welsh
>   (clone en-GB + AltGr ŵ ŷ) · `ga-IE` Irish (clone en-GB + AltGr fadas á é í ó ú,
>   xkb `ie`) · `mt-MT` **Maltese** (clone en-GB + ċ ġ ħ ż on the bracket/`<>`
>   keys + €/£ + AltGr grave vowels, xkb `mt`) · `se-NO` **Northern Sami**
>   (partial new map from xkb `no(smi)`: á š ŧ č ž đ ŋ on the home positions with
>   the displaced q w y x as AltGr previews, Nordic å ø æ on `[ ; '`).
> - **Americas (+5)**: `gn-PY` Guarani · `qu-PE` Quechua · `ay-BO` Aymara ·
>   `nh-MX` Nahuatl (all clone es-MX/latam) · `nv-US` **Navajo** (US base + AltGr
>   ł ą ę į ǫ).
>
> **Why these are clones/folds, not new layouts**: Basque/Galician type on the
> Spanish layout; Romansh/Luxembourgish on the Swiss QWERTZ; Guarani/Quechua/
> Aymara/Nahuatl on the Latin-American "latam" layout — so each is a cell-for-cell
> clone of its source column (AltGr legends inherited). Welsh/Irish/Navajo add a
> handful of AltGr letters on top of a UK/US base; **Maltese and Northern Sami are
> the only genuine new mappings** (transcribed from xkb).
>
> **New named glyphs (4)**: `A_WITH_ACUTE`/`A_WITH_ACUTE_SMALL` (Á á, Irish & Sami
> fada) and `LATIN_01EA`/`LATIN_01EB` (Ǫ ǫ, Navajo). All four already fall inside
> the rendered Latin font ranges (`_SupAndExtA_` 0xA1–0x17E and `_LatinExtB_`
> 0x180–0x24F), so **no font regeneration** was needed — just the name→codepoint
> rows. Every other glyph (ċ ġ ħ ż, ŋ ŧ č š ž đ, ŵ ŷ, ł ą ę į, ĩ ũ, å ø æ) already
> existed as a named glyph.
>
> **Frozen table**: only `nh-MX` (Nahuatl, no ISO-639-1 code) needed a pseudo-code
> — `nh` appended to `PRIVATE_LANGS` in `iso_lang_country.py` (synced byte-identical
> to all 3 repos, `cmp`-verified). The other 12 are standard ISO 639-1/3166-1.
>
> **Host**: only `lu=ch,fr` added to `forced_country_match.txt` (Luxembourg has no
> xkb layout); everything else resolves natively (eu/gl→es, rm→ch, cy→gb, mt→mt,
> se→no) or via existing folds (ga via `ie=gb,us`; gn/qu/ay/nh via latam; nv via
> us). No `LANG_REGION` / `LANG_REGION_OVERRIDE` change (all countries already
> mapped to the right continent). `poly_kybd_mock_test.py` updated 143 → 156.
>
> Mechanics: `lang/scripts/_gen_euam_cols.py` → `/tmp/euam_cols.json` + `/tmp/euam_named.json`
> → `_patch_named_glyphs.py` + `_patch_xlsx.py` (surgical sheet rewrites, caches
> intact) → re-cog of all 6 generated files → `lang/scripts/_gen_region_tables.py`
> regenerated `lang_layer.c` REGION_OFFSET/REGION_LANGS from the host
> `lang_regions.py` grouping. **Flags** (`flag_fonts.h`) regenerated with the
> pinned fontconvert (existing 143 byte-identical, +13 new). Both `split72:default`
> and `split42:default` build clean; all 419 host tests pass.
>
> **Post-test fixes (2026-06-11, verified with `PolyKybdHost/tools/oled_preview.py`)**:
> - **AltGr letters clipped ~3–4 px at the panel bottom** (cy-GB ŷ, ga-IE/mt-MT
>   accented vowels, nv-US ą ę į ǫ, se-NO q): the `_SupAndExtA_`/`_LatinExtB_`
>   fonts have yAdvance 44 vs the base 40, so the AltGr preview draws ~4 px low.
>   Lowered the letter `VAR_ALTGR` voffset 13 → 9 (same fix the world batch used
>   for mi-NZ/sm-WS macrons).
> - **gn-PY showed no Guarani nasal vowels**: it was a plain es-MX clone. Added
>   ã ẽ ĩ õ ũ ỹ as AltGr previews. ẽ (U+1EBD) / ỹ (U+1EF9) are Latin Extended
>   Additional and were **outside the `_LatinExtAdd_` font range** (Yoruba-only),
>   so they rendered blank — widened that font entry in `fonts.yaml` and
>   regenerated `latin_fonts.h` with the pinned fontconvert (new
>   `generate_fonts.py --only latin`; the other category headers are untouched).
>
> **Wave 2 (next, needs new fonts)**: Middle East `ps-AF` Pashto (extends the
> Arabic font) + the indigenous syllabaries `ck-US` **Cherokee** (Cherokee
> syllabary), `iu-CA` **Inuktitut** + `cr-CA` **Cree** (Canadian Aboriginal
> Syllabics). These are deferred from this batch because they each require a new
> Noto font + the pinned-fontconvert regeneration.

---

## 2026-06 compat easy-win batch — IMPLEMENTED (2026-06-10): 62 fold/clone locales

> **STATUS: DONE.** 62 new entries (enum indices 81–142, `NUM_LANG` 81 → 143,
> GET_LANG_LIST now 10 ASCII packets), all **easy wins** — no new font, every
> distinct-layout entry is a **clone** of an existing column (so its AltGr
> legends are inherited verbatim) and only true US-QWERTY locales are empty
> **folds**. Ranked by computer/internet users, 4–15 extra per region tab:
>
> - **Americas (+15)** Spanish, clone es-MX (latam): es-CO es-PE es-VE es-CL
>   es-EC es-GT es-DO es-BO es-PY es-CR es-SV es-HN es-PA es-UY es-NI
> - **Europe (+8)**: de-AT (clone de-DE) · nl-BE (clone fr-BE) · ca-ES (clone
>   es-ES) · en-IE (fold) · bs-BA, sl-SI (clone hr-HR) · fr-CH (clone de-CH) ·
>   fo-FO (clone da-DK)
> - **Middle East & Caucasus (+10)** Arabic, clone ar-SA (ara): ar-AE ar-SY
>   ar-JO ar-LB ar-YE ar-KW ar-OM ar-PS ar-QA ar-BH
> - **Africa (+15)**: ar-DZ ar-SD ar-TN ar-LY (clone ar-SA) · fr-CD fr-CI fr-CM
>   fr-SN fr-MG (clone fr-FR) · pt-AO pt-MZ (clone pt-PT) · en-GH en-UG en-ZM
>   sw-TZ (fold)
> - **Asia (+8)**: bn-BD (clone bn-IN — real Bengali, the standout) · en-IN
>   en-PK en-PH en-SG en-LK (fold) · ky-KG tg-TJ (clone ru-RU, Cyrillic)
> - **Oceania (+6)**: en-GU en-SB en-VU en-FM (fold) · fr-NC (clone fr-FR) ·
>   to-TO (clone sm-WS)
>
> **AltGr correctness**: clones copy all four variants per key (VAR_SMALL/SHIFT/
> CAPS/**ALTGR**) and rows 56–61 (the settings/offset block), so an es-CO board
> shows the latam AltGr legends, ar-AE the ar-SA Arabic-Indic digits on AltGr,
> fr-CD the French AZERTY AltGr (€ etc.), exactly like their source layouts.
> The 14 English/Swahili folds intentionally carry no AltGr (en-US fallback).
>
> **No frozen-table change**: every language and country code is already in
> `iso_lang_country.py` (standard ISO 639-1 / 3166-1), so the 3-repo frozen
> index table is byte-untouched (verified by `cmp`). Flags occupy PUA
> 0xE000–0xE08E, still clear of the 0xE100 matra composites.
>
> Mechanics: `lang/_gen_compat62_cols.py` → `/tmp/compat62_cols.json` →
> `_patch_xlsx.py` (surgical sheet2 rewrite, formula caches intact) → re-cog of
> all 6 generated files (`lang_lut.{c,h}`, `named_glyphs.h`, `keycode_helper.h`,
> `hid_com.c`, `split72/keymaps/default/keymap.c`) → flags regenerated with the
> **pinned** fontconvert (existing 81 byte-identical) → `lang_layer.c`
> REGION_OFFSET/REGION_LANGS regenerated from the host `lang_regions.py`
> grouping (country-asc, enum-tie). Host: 62 folds added to
> `forced_country_match.txt` (xx→latam/ara/fr/pt/ru/us…); the country-keyed
> fold has the pre-existing limit that en-IN/en-PK fall back to US only when the
> native IN/PK layout is *not* installed (the native layout wins the country
> match first — same as tl-PH/zh-TW). `poly_kybd_mock_test.py` updated to 143.
> Both `split72:default` and `split42:default` build clean; all host tests pass.

---

## 2026-06 world batch — IMPLEMENTED (2026-06-10): Oceania + Africa candidates + per-tab computer-user picks

> **STATUS: DONE.** 23 new entries (enum indices 58–80, `NUM_LANG` 58 → 81,
> GET_LANG_LIST now 6 packets): the full CLAUDE.md Oceania/Africa candidate set
> plus ~2 extra picks per non-Europe region tab ranked by potential computer
> users (DataReportal Digital-2025 internet-user counts × layout
> distinctiveness, same method as docs/lang/language-market-analysis.md):
>
> - **Americas** `en-CA` (fold, ~36M users), `es-AR` (es-MX/latam clone, ~41M)
> - **Middle East** `ar-IQ` (ar-SA clone, ~33M — largest Arab gap), `ku-IQ`
>   **Sorani Kurdish** (real new layout from xkb `ir(ku_ara)`; 6 new Arabic
>   glyphs ڕ ڤ ڵ ۆ ێ ە in the `_Sorani_` font entry)
> - **Africa** `en-NG` (~107M — Africa's largest internet population; ₦ on
>   Shift+4 from xkb `ng`), `ar-MA` (ar-SA clone, ~35M)
> - **Asia** `ms-MY` (fold, ~33M — plain US QWERTY like id-ID), `uz-UZ`
>   (Uzbek Latin, ~27M; xkb `uz(latin)` = US + ʻ tutuq on the quote key)
> - **Oceania** `en-PG` (fold, ~3.6M; covers Tok Pisin which has no 2-letter
>   code), `ty-PF` (Tahitian, fr-FR clone + host fold `pf=fr`)
>
> CLAUDE.md candidates: `en-AU en-NZ fj-FJ tl-PH en-ZA sw-KE` = folds;
> `mi-NZ` = AltGr macrons (xkb `nz(mao)`); `sm-WS` = macrons + ʻ okina AltGr;
> `hw-US` = Hawaiian (ʻokina on the quote key, AltGr macrons — pseudo-code
> `hw`, see below); `af-ZA` = xkb `za` AltGr accents (Latin-1/Ext-A subset, no
> new glyphs); `ar-EG` = ar-SA clone; `yo-NG` = xkb `ng(yoruba)` (ẹ ọ ṣ on
> Q/X/V + ₦, new `_LatinExtAdd_` dot-below glyphs); `am-ET` = **Amharic** from
> xkb `et(olpc)` — new `ethiopic` font category (NotoSansEthiopic, block
> 0x1200–0x137C), 58 new `ETHIOPIC_*` named glyphs, Ge'ez numerals as AltGr
> previews on the digit row, ar-SA-style settings offsets.
>
> **Protocol constraint discovered**: language codes are fixed 2+2 chars
> end-to-end (HID `GET_LANG_LIST`/`CHANGE_LANG`, host `lang[2:]` slicing, flag
> labels), so ISO-639-2/3 codes are impossible — Hawaiian ships as `hw-US`,
> Sorani as `ku-IQ` (the ISO-639-1 macro-language code), Tok Pisin folded into
> `en-PG`.
>
> Post-hardware-test fixes (2026-06-10): naira keys carry `4` in
> VAR_SMALL/VAR_CAPS (a NULL base makes `translate_keycode` fall back to en-US
> *entirely*, so the language's own VAR_SHIFT — ₦ — was never shown when shift
> was held; ku-IQ's `` ` `` `.` `/` keys got bases for the same reason); the
> AltGr letter voffset for mi-NZ/sm-WS/hw-US/af-ZA is **9, not 13** (the
> SupAndExtA/Okina fonts have yAdvance 44 vs the base 40, drawing 4 px lower —
> 13 clipped the macron vowels at the panel bottom); the AltGr preview is now
> right-edge-clamped in keymap.c like the shift preview (the fr-FR/ty-PF `@`
> overflowed); `kdisp_write_gfx_vtext` clamps over-tall label columns (mn-MN's
> 42 px label clipped its bottom `m`); hw-US lives in the **Oceania** tab via a
> geographic override (host `LANG_REGION_OVERRIDE` + firmware comment in
> `lang_layer.c`) — ar-EG deliberately stays in Africa (Egypt is in Africa;
> the tabs are continents).
>
> Mechanics: columns generated by `lang/scripts/_gen_world_cols.py` →
> `_patch_named_glyphs.py` + `_patch_xlsx.py`, re-cog of all 5 generated files,
> flags regenerated (81), `lang_layer.c` REGION_OFFSET/REGION_LANGS extended
> (every region keeps host ordering: alphabetical by country, enum order on
> ties). Host: `forced_country_match.txt` folds (au/nz/fj/ws/ph/za/ke/et/ng/
> my/ca/pg/uz→us, pf→fr, eg/ma/iq→ara, ar→latam), GET_LANG_LIST tests updated
> to 6 packets / 81 langs. `dl-fonts.sh` also gained the previously-missing
> fetch entries (bengali/telugu/tamil/thai/georgian/armenian/tc + ethiopic).
> Both `split72:default` and `split42:default` build clean;
> `generate_fonts.py --check` passes.

---

## Deferred batch — NOW IMPLEMENTED (2026-06-06): Bengali, Thai, Telugu, Tamil

> **STATUS: DONE.** Added as `LANG_THTH`, `LANG_BNIN`, `LANG_TEIN`, `LANG_TAIN`
> (enum indices 46–49).
> - **Fonts**: NotoSansBengali / NotoSansTelugu / NotoSansTamil / NotoSansThai
>   added to `fonts/fonts.yaml` as new categories (`bengali`/`telugu`/`tamil`/`thai`),
>   each with a block-range entry **and** a `-C` dotted-circle matra/tone-mark
>   composite entry at its own PUA range (bn 0xE120, te 0xE140, ta 0xE160,
>   th 0xE180 — clear of DEVA_DC 0xE100–13 and the flags at 0xE000+). Headers
>   regenerated with the **pinned** fontconvert; `generate_fonts.py --check` passes
>   (existing headers byte-identical).
> - **Mappings**: bn/te/ta are InScript clones of hi-IN — each Devanagari codepoint
>   shifted into the target block (+0x80 / +0x300 / +0x280) and **validated against
>   the target font's cmap** (`lang/_gen_script_cols.py`); slots with no glyph in
>   the target script are left NULL → English fallback. Thai is the **Kedmanee**
>   layout transcribed from xkb `symbols/th`. New `BENGALI_*/TELUGU_*/TAMIL_*/THAI_*`
>   (base) and `*_DC_*` (composite) named glyphs were appended to the
>   `named_glyphs` sheet via `lang/scripts/_patch_named_glyphs.py`.
> - **Flags**: TH IN IN IN appended to `fonts/gen-lang-fonts.sh` `COUNTRIES[]`
>   (50 flags total).
> - **Host**: no fold needed — Thai `th` and India `in` xkb layouts already exist
>   (bn/te/ta share country IN with hi-IN, same as the existing Indic entries).
> - **Caveat (Tamil)**: Tamil has far fewer consonants than Devanagari, so the
>   InScript clone leaves several keys on the English fallback. This is the
>   documented "InScript map is a clone" limitation; a dedicated **Tamil99** map
>   (a separate column, not a clone) remains the better long-term option.
> - `split72:default` builds clean (~570 KB flash, well within the 8 MB budget).

### Original research notes (kept for reference)

| Language | Locale | Speakers (~) | Script / block | Std layout | Noto font | New font? |
|----------|--------|-------------|----------------|------------|-----------|-----------|
| Bengali  | bn-IN / bn-BD | 270M | Bengali, U+0980–09FF | InScript (IN); Jatiyo/Bijoy (BD) | NotoSansBengali | yes |
| Thai     | th-TH  | 60–70M | Thai, U+0E00–0E7F   | Kedmanee   | NotoSansThai   | yes |
| Telugu   | te-IN  | 95M | Telugu, U+0C00–0C7F   | InScript   | NotoSansTelugu | yes |
| Tamil    | ta-IN  | 85M | Tamil, U+0B80–0BFF    | Tamil99 / InScript | NotoSansTamil | yes |

### Key efficiency: InScript is ONE unified layout across Indic scripts
The Indian-government InScript layout puts the **same phonetic letter on the
same physical key across every Indic script** (the key that is क/ka in
Devanagari is the ka of Bengali, Telugu, Tamil, …). So once **Hindi InScript**
exists in `lang/lut/`, Bengali/Telugu/Tamil InScript are the *same key map
with the per-key codepoint shifted into the target Unicode block* — scriptable.
After Hindi, the real remaining cost of each Indic language is basically just
the **font**.

### Per-language notes

**Bengali (~270M, U+0980–09FF)** — Bangladesh (~170M) + India West
Bengal/Tripura/Assam (~100M); 6th–7th most spoken worldwide. India uses
**InScript**. Bangladesh overwhelmingly uses **Avro phonetic** (a
transliteration IME on Latin keys — needs no special hardware layout), with
Jatiyo/Bijoy as the keymap-style options. Heavy conjuncts + i-kar (ি)
reordering — all OS-side. The InScript entry mainly serves the Indian market.

**Thai (~60–70M, U+0E00–0E7F)** — Layout **Kedmanee** (standard; heavy Shift
use for 44 consonants + vowels + 4 tone marks). Pattachote is a rare ergonomic
alternative. Notably **no stacked conjuncts and no Indic-style reordering** —
even the "leading" vowels เ แ โ ใ ไ are typed in visual order — so Thai input is
more linear/simpler than Indic (still OS-driven either way). New font; large
key map (base + shift both full).

**Telugu (~95M, U+0C00–0C7F)** — Layout **InScript** = Hindi InScript key map
with Telugu codepoints. Subjoined-consonant conjuncts + matras (OS shaper).
New font + mechanical InScript clone → cheap once Hindi lands.

**Tamil (~85M, U+0B80–0BFF)** — **Tamil99** is the most popular layout in
Tamil Nadu (syllabic, Tamil-specific) and worth offering *in addition to*
InScript (Tamil). Simpler abugida than Devanagari (fewer consonants, far fewer
ligatures). New font; InScript map is a clone, Tamil99 is a separate map if we
want the popular option.

---

## Shared implementation checklist
(applies to the batch above *and* the current Hindi / Persian / Urdu / Tier-C work)

1. **Font** — add `NotoSans<Script>` to `fonts/fonts.yaml` (new category),
   fetch via `fonts/dl-fonts.sh`, regenerate headers with the **pinned**
   fontconvert, then `generate_fonts.py --check`. For Persian/Urdu and
   Serbian-Cyrillic/Macedonian there is **no new font** — just widen the
   existing Arabic / Cyrillic ranges (NotoSansArabic / NotoSans are already in
   the tree).
2. **Mapping** — add one layout file per language to `lang/lut/key_lut/`
   (`lut_edit.py add-layouts`); add any new named glyphs to
   `lang/lut/named_glyphs.yaml` (or inline `U"\xXXXX"`). Re-run
   `dev/scripts/run_cog.sh`.
3. **Host** — `polyhost/lang/lang_compat.py` locale → OS-input-source map; the
   flag emoji is automatic via `langcode_to_flag()` (regional-indicator letters
   from the country code).
4. **Display nuance** — combining matras / tone marks render on a dotted circle
   ◌ on keycaps. This is expected and matches physical Indic/Thai keycaps.
5. **No firmware IME** — the OS handles all shaping / conjuncts / reordering /
   transliteration. Same architecture already used for ru/el/ar/he.
6. **Flag + language label** (language-selection layer) — every new language
   needs a country flag. Add its ISO-3166-1 alpha-2 code to `COUNTRIES=()` in
   `fonts/gen-lang-fonts.sh` **in the exact same order as `enum lang_layer`**
   (since 2026-10 the script emits ONE glyph per country and
   `fonts/generated/lang_flag_glyph.h` maps each `LANG_*` to it, so a
   language whose country already has a flag adds no glyph; `poly_keymap.c`
   asserts the table has `NUM_LANG` entries), then regenerate `fonts/flag_fonts.h` with the pinned
   fontconvert + NotoColorEmoji (`-F` sequence option). Caveat: languages that
   share a country (e.g. Serbian Cyrillic & Serbian Latin both = RS → 🇷🇸) get
   the **same** flag and "sr" label, so they are indistinguishable on the
   selection layer — prefer a single entry per country unless the labels are
   disambiguated.

## Glyph-coverage facts (verified 2026-06-06 against `named_glyphs.h`)
- Latin-1 Supplement + Latin Extended-A fully present → **all European Latin
  layouts need zero new glyphs** (pt-BR, hr, sr-Latn, bs, sk, sl, lt, lv, et).
- Cyrillic: 96 glyphs; Mongolian Өө/Үү **present**; Serbian (ђћљњџ ј) and
  Macedonian (ѓќѕ + ljnjdžj) extras **missing** (~16 shared, easy to add).
- Perso-Arabic core (پچژگکی) and Urdu extras (ٹڈڑںہھے) **missing** — add to the
  existing Arabic font range.
- Devanagari (U+0900–097F): **0 glyphs** → genuine new font (NotoSansDevanagari).

## Regional variants to add as SEPARATE entries (NOT compat folds)

> **STATUS (2026-06-06): IMPLEMENTED.** All five Latin regional variants below
> are now in the firmware as `LANG_ENGB`, `LANG_ESMX`, `LANG_DECH`, `LANG_FRBE`,
> `LANG_FRCA` (enum indices 41–45). Mapping columns were generated from the
> authoritative xkb `symbols/{gb,latam,ch,be,ca}` data (see
> `lang/_gen_latin_cols.py` + `lang/scripts/_patch_xlsx.py`), flags added to
> `fonts/gen-lang-fonts.sh` `COUNTRIES[]`, and the host fold `mx=latam` added to
> `PolyKybdHost/polyhost/res/forced_country_match.txt` (es-419 was realised as
> **es-MX**, flag 🇲🇽, since "419" is not an ISO-3166 country the flag/label
> machinery can use). Swiss is a single `de-CH` entry (Swiss German QWERTZ;
> `fr-CH` is the same physical layout). `split72:default` builds clean.

These share a *language* with an existing entry but use a **genuinely different
physical layout**, so — exactly like `pt-BR` vs `pt-PT` — they need their own
mapping column + flag, NOT a `forced_country_match.txt` fold:

| Layout | Locale / xkb | Differs from | Why separate |
|--------|--------------|--------------|--------------|
| Latin-American Spanish | es-419 / `latam` | es-ES | different symbol & dead-key positions; ~400M speakers |
| Swiss (German/French) | de-CH / fr-CH / `ch` | de-DE & fr-FR | own QWERTZ; ä ö ü reached via different keys |
| Belgian | fr-BE / nl-BE / `be` | fr-FR (AZERTY) | Belgian AZERTY differs from French AZERTY |
| British | en-GB / `gb` | en-US | £ " @ # \ ¬ positions differ |
| Canadian French | fr-CA / `ca` | fr-FR | CSA / Multilingual-Standard layout, distinct |

All are Latin-script → **no new font/glyphs**, just a new mapping column + flag.
For contrast, the *folds* that DID happen (identical keymaps, handled host-side in
`PolyKybdHost/polyhost/res/forced_country_match.txt`): Austrian→`de`,
Bosnian/Montenegrin/Slovenian→`hr`, and every Arab state→`ara` via the xkb `ara`
code. Rule of thumb: **identical keymap → fold; different keymap → own entry.**

---

# Implementation playbook — hard-won mechanics (2026-06-06)

Everything below is the "how" that cost real iterations. Read it before touching
layouts again; it will save a session.

## A. Re-cog ALL generated files (not just lang_lut)
`lang/lut/` feeds **five** cog-generated files. Adding/changing a language
means re-running cog on every one or the language is half-wired:
- `lang/lang_lut.c` + `lang/lang_lut.h` — the LUT, `poly_settings`, the
  `enum lang_layer` + `NUM_LANG`.
- `lang/named_glyphs.h` — the `#define <NAME> U"\xXXXX"` table.
- `keycode_helper.h` — the `KCL_*` keycodes (`KCL_x - KCL_ENUS == LANG_x`).
- `hid_com.c` — the `GET_LANG_LIST` response.
- `split72/keymaps/default/keymap.c` — the `_LL` language-selection layer cog
  block (the grid of `KCL_*` keys).

Command: `python3 -m cogapp -r <file>` (`pip install cogapp`).
**Symptom of forgetting:** "new languages not selectable" — only `lang_lut` was
re-cogged, so the `_LL` layer / `KCL_*` enum / HID list were stale.

## B. Editing the tables in `lang/lut/`
- `lut/key_lut/NNN-<code>.yaml` is one layout: `cells: {row name: [VAR_SMALL,
  VAR_SHIFT, VAR_CAPS, VAR_ALTGR]}`. The row names are in `lut/key_lut/_rows.yaml`
  (`header` for row 1, then `KC_A` …, the `{category.name}` settings rows, and
  `row<N>` for an unnamed row). The file number is the layout's index (`LANG_*`
  order); the numbers must run from `000` without a gap.
- `lang_table.py` presents the tables as the old workbook's sheets for the cog
  blocks: layout `i` is columns `2 + i*4` … `5 + i*4` of `key_lut`, row 1 is the
  layout code.
- Edit with `lang/scripts/lut_edit.py` (`add-layouts`, `set-cell`, `insert-setting`,
  `add-glyphs`, `add-latin`) or by hand, then run `dev/scripts/run_cog.sh` and
  check that `git diff` shows only the intended cells.
- For a spreadsheet view: `lang/scripts/yaml_to_xlsx.py` and `xlsx_to_yaml.py`
  (need `openpyxl`).

## C. cog `make_key` cell semantics (key_lut → C)
A cell becomes a C token thus: if it starts with `u"` **or** is a name present
in the `named_glyphs` table **or** contains multiple space-separated tokens →
emitted **verbatim** (with `u"`→`U"`); otherwise wrapped as `U"<cell>"`; empty →
`NULL`. So a bare reference like `DEVA_DC_0902` **must exist in named_glyphs** to
be emitted unwrapped. (Gotcha: a literal `"` in a cell makes `U"""` — use the
`QUOTE` named glyph instead.)

## D. Keycap display geometry — the thing that bit us 3× on ur-PK
- The per-keycap OLED is **72×40 px**, but the render buffer is **128 px wide**
  and the panel shows the **centre 72 px**: visible window = buffer
  `x ∈ [BUFFER_X, BUFFER_X+SCREEN_WIDTH) = [28, 100)` (`lib/drivers/disp_array.h`:
  `SCREEN_WIDTH 72`, `BUFFER_X 28`).
- Every draw uses origin `x = 28 + h_off`, baseline `y = 23 + v_off`. So
  **`h_off = 0` is the LEFT edge of the visible area, not the centre.** Usable
  `h_off` ≈ `[0, 72]`. A glyph is fully visible iff
  `28 + h_off + xOffset ≥ 28` and `… + width ≤ 99`.
- A glyph drawn at `x < 28` is in the buffer but **off-screen** → it
  "disappears". (First ur-PK regression: a `-26` h_off put the base at x≈2.)

## E. `poly_settings` offsets + the VAR_SMALL trap
- Setting rows come **after the key rows** in `lut/key_lut/_rows.yaml`:
  `{letter.hoffset} {letter.voffset} {num.hoffset} {num.voffset} {sym.hoffset}
  {sym.voffset}` (the first row name starting with `{` ends the key loop and
  begins the settings loop).
- Each = a 4-tuple per language `[SMALL, SHIFT, CAPS, ALTGR]`; empty → `0`;
  literal `HIDE` → `-128` (`HIDE_KEY`, suppresses that preview).
- Routing: `KC_A..KC_Z` → letter offsets; `KC_1..KC_0` → num; else → sym.
- **VAR_SMALL is the offset of the ACTIVE glyph** — the base when unshifted AND
  the shift letter when shift is held. **Never raise VAR_SMALL to make room for
  a preview**: it clips tall letters / high marks (e.g. Arabic SHADDA vanished)
  when shift is held. Only VAR_SHIFT / VAR_ALTGR are preview-only and free.

## F. Dual base+preview rendering & generic auto-placement (2026-06-06)
`keycode_to_disp_text()` draws, for the active layer letter: the active glyph at
VAR_SMALL; an unshifted **shift preview** at VAR_SHIFT (skipped on shift/caps or
HIDE); an **altgr preview** at VAR_ALTGR. Latin langs usually `HIDE` the shift
preview; Arabic-script langs (ar/fa/ur) show base+shift (both real letters).
- Added `kdisp_gfx_text_bounds()` (`lib/drivers/disp_array.c/.h`) — measures a string's
  pixel min/max x without drawing (mirrors the cursor advance).
- The shift preview is now placed **generically, glyph-width driven** (no
  per-language code): start at the VAR_SHIFT x, push right to clear the base's
  measured right edge, clamp to the window's right edge. Only a preview that
  would actually overlap/overflow moves, so other languages are untouched.
- For two glyphs too wide to ever separate in 72 px (only ur-PK `ص`/`ض`, both
  39 px), when overlap is unavoidable the **flat base is lifted and the preview
  dropped** so they read diagonally. This is in the unshifted preview path only,
  so it never moves the shift-held active glyph (see E).

## G. Combining marks → dotted circle (matras / harakat / Thai tone marks)
Isolated combining marks render invisibly or as a stray dot (nothing to attach
to). Composite each onto a **dotted circle U+25CC**, as the Unicode charts and
physical InScript keycaps do.
- Mechanism: **fontconvert `-C` composite mode** (added 2026-06-06 in
  AdafruitGFX). In `-S` sequence mode it shapes each comma-group with HarfBuzz
  and composites ALL glyphs of the group into ONE 1-bit bitmap using the GPOS
  x/y offsets (mono path; opt-in, default behaviour unchanged). Example:
  `-S "25CC 0901, 25CC 0902, …" -F0xE100 -C` → one glyph per mark at PUA
  `0xE100..`, mark correctly attached to the circle.
- Wire-up: a `fonts.yaml` entry with `sequence:` + `extra_args: ['-F0xE100','-C']`
  (devanagari category); `DEVA_DC_xxxx` named glyphs → those PUA codepoints in
  `lut/named_glyphs.yaml`; remap the matra cells (VAR_SMALL/CAPS and any combining
  VAR_SHIFT) from bare `DEVANAGARI_xxxx` → `DEVA_DC_xxxx`. **Keep the fonts.yaml
  sequence order identical to the DEVA_DC_* codepoint order.** Drop any old `\v`
  control-char nudges — the composite is self-positioned.
- **PUA `0xE100+` is free in `ALL_FONTS`** (the lang-layer flags use a SEPARATE
  array at `0xE000+`, not in ALL_FONTS; IconsFont sits at low codepoints).

## H. Verify display WITHOUT hardware (the biggest time-saver)
`kdisp_write_gfx_char` is trivial to mirror: draw the 1-bit glyph bitmap at
`(cursor + xOffset, baseline + yOffset)`, advance by `xAdvance`; bitmaps are
row-major, continuous, byte-padded per glyph; `first`/`last`/`height` in the
struct. So a ~30-line Python parser of a fontconvert `.h` + the same draw loop on
a 128-wide canvas, **cropped to [28,100)** and saved as PNG (`pypng`), reproduces
**exactly** what a keycap shows. Render candidates before building. For composited
matras, prototype the GPOS placement with `uharfbuzz` + `freetype-py`, confirm
visually, then port to `-C` and re-verify by simulating the generated header.
Libs: `pip install pypng fonttools uharfbuzz freetype-py`.

The production renderer is **`PolyKybdHost/tools/oled_preview.py`** (don't write a
new one). Two diagnostics added 2026-06-11: **`--overshoot N`** keeps up to N px
outside the 72×40 viewport on a **red margin with clipped pixels in yellow** —
without it the preview clips silently like the hardware, so a cut-off glyph is
invisible (default 2; raise it to measure spill); **`--channels`** colours
base=green / Shift=blue / AltGr=red so any overlap between the three mixes
(cyan/yellow/magenta/white). Fix a clipped AltGr glyph with a **`\f` per-glyph
nudge** (form-feed `0x0C` = cursor up 2 px, `u"\f\f" MICRO_SIGN`) rather than
dropping the whole category — the standard AltGr V-offset is **12** (13 lands the
44 px-`yAdvance` baselines on the bottom edge → 1 px clip). Also drop any AltGr
cell that renders the same glyph as the key's inherited Shift/Base (it draws the
character twice).

## I. Toolchain in the container
- ARM: `sudo apt-get install -y gcc-arm-none-eabi binutils-arm-none-eabi`
  (skip `apt-get update` — broken distro PPAs make the chained install fail).
- qmk: venv (`pip install qmk cogapp pyyaml`), `export QMK_HOME=<repo>`, build
  `qmk compile -kb polykybd/split72 -km default` (~0.5 MB `.uf2`).
- fontconvert pinned build: `fontconvert/cmake-build-debug/` (FreeType 2.13.3 /
  HarfBuzz 2.6.7); rebuild with `cmake --build .`; committed font headers must be
  produced with it (provenance comment references `/tmp/fontconvert_pinned`), via
  `generate_fonts.py --fontconvert /tmp/fontconvert_pinned` then `--check`.
- Produce a flashable artifact: `qmk compile` writes `.uf2`; for a raw `.bin`,
  `arm-none-eabi-objcopy -O binary .build/…default.elf …default.bin`.

## Future language candidates

Adding a language requires: (1) a new `LANG_*` entry in `lang/lang_lut.c` (code-generated from `lang/lut/` via cog), (2) re-running `fonts/gen-lang-fonts.sh` to generate the flag glyph and update `flag_fonts.h`, (3) updating the host's `LANG_REGION` map in `PolyKybdHost/polyhost/services/lang_regions.py` if the country code isn't already there. The host map covers all standard ISO 3166-1 alpha-2 country codes; only non-standard or private-use codes need a new entry added manually. Full mechanics in [`docs/lang/future-languages.md`](future-languages.md) (the "Implementation playbook").

> **STATUS (2026-06-10): `NUM_LANG` is now 156** (11 GET_LANG_LIST ASCII packets) after the
> **2026-06 Europe + Americas minority/sibling batch (Wave 1)** — 13 Latin locales (no new
> font): Europe `eu-ES gl-ES rm-CH cy-GB ga-IE mt-MT lb-LU se-NO`, Americas `gn-PY qu-PE
> ay-BO nv-US nh-MX`. Mostly clones of es-ES/de-CH/fr-CH/en-GB/es-MX; Maltese & Northern
> Sami are genuine new xkb mappings, Welsh/Irish/Navajo add AltGr letters. Only Nahuatl
> needed a frozen-table pseudo-code (`nh`); only Luxembourg needed a host fold (`lu=ch`).
> Wave 2 (Pashto, Cherokee, Inuktitut, Cree — all need new fonts) is pending. See the
> "Europe + Americas minority/sibling batch" section in `docs/lang/future-languages.md`.
>
> **STATUS (2026-06-10): `NUM_LANG` is now 143** (10 GET_LANG_LIST ASCII packets) after the
> **2026-06 compat easy-win batch** — 62 fold/clone locales (no new font), 4–15 per region
> tab, ranked by computer users; see the "2026-06 compat easy-win batch" section in
> `docs/lang/future-languages.md`. Distinct-layout entries are **clones** (AltGr legends inherited);
> US-QWERTY locales are folds. Adding more fold/clone languages needs no `LANG_REGION` edit
> (all ISO country codes are already mapped) and no frozen-table edit (all standard ISO codes).
>
> **STATUS (2026-06-10): the whole Oceania + Africa candidate set below is IMPLEMENTED**, together
> with two extra computer-user picks per non-Europe region tab (see the
> "2026-06 world batch" section in `docs/lang/future-languages.md`): Americas `en-CA` `es-AR`,
> Middle East `ar-IQ` `ku-IQ` (Sorani), Africa `en-NG` `ar-MA`, Asia `ms-MY` `uz-UZ`,
> Oceania `en-PG` `ty-PF`. 23 new entries, `NUM_LANG` 58 → 81 (6 GET_LANG_LIST packets).
> Protocol codes are fixed 2+2 chars, so ISO-639-2/3 languages use pseudo-codes stored
> verbatim: Hawaiian = **`hw-US`** (not `haw`), Sorani = **`ku-IQ`** (not `ckb`), and PNG is
> covered as **`en-PG`** (Tok Pisin has no 2-letter code and types on plain Latin anyway).
> `am-ET` got a real Ethiopic column (xkb `et(olpc)`, new NotoSansEthiopic font);
> the plain-QWERTY locales (`en-AU/NZ/ZA/CA/PG`, `fj-FJ`, `tl-PH`, `sw-KE`, `ms-MY`) are
> id-ID-style folds (flag + OS locale switch, en-US keycaps).

### Oceania
| Code | Language / Country | Notes |
|------|--------------------|-------|
| `en-AU` | English / Australia | Largest tech market in Oceania; distinct locale (date format, spelling) |
| `en-NZ` | English / New Zealand | High tech adoption; ~5 M users |
| `tl-PH` | Filipino / Philippines | Largest Pacific-adjacent user base; geographically SE Asia — host places it in **Asia** submenu via `PH` |
| `mi-NZ` | Māori / New Zealand | Official NZ language; Latin + macrons (ā ē ī ō ū) + okina; active digital revitalisation |
| `hw-US` | Hawaiian / United States | Polynesian; Latin + okina (ʻ) + kahakō macrons. Implemented as pseudo-code `hw-US` — the HID protocol carries fixed 4-char codes, so ISO-639-2 `haw` cannot be stored. Placed in **Oceania** by geographic override (host `LANG_REGION_OVERRIDE` + firmware `REGION_LANGS`), not the US country code's Americas. |
| `sm-WS` | Samoan / Samoa | Most widely spoken Polynesian language; large diaspora in NZ/AU; Latin with macrons |
| `fj-FJ` | Fijian / Fiji | Most developed Pacific island nation outside AU/NZ; Latin-based |

### Africa
| Code | Language / Country | Notes |
|------|--------------------|-------|
| `en-ZA` | English / South Africa | Largest tech ecosystem on the continent |
| `ar-EG` | Arabic / Egypt | ~90 M internet users; complements existing `ar-SA` with Egyptian locale |
| `sw-KE` | Swahili / Kenya | ~200 M speakers across East Africa; Kenya is the continent's leading tech hub; genuinely distinct from existing entries |
| `am-ET` | Amharic / Ethiopia | Unique Ge'ez (Ethiopic) script; ~120 M people; fast-growing tech sector |
| `yo-NG` | Yoruba / Nigeria | ~50 M speakers; Nigeria has Africa's largest developer community; Latin with tone diacritics |
| `af-ZA` | Afrikaans / South Africa | Germanic/Latin; well-established digital presence; distinct from `en-ZA` |

---


## Language list encoding (`lang/iso_lang_country.py`)

_Moved verbatim from `CLAUDE.md` on 2026-10-10. CLAUDE.md keeps a short pointer._

⚠️ The table is frozen since protocol v59: a new language adds nothing to it. Its private code
goes into `lang/lang_sets.py` (`PRIVATE_TAG_LANGS` or `PRIVATE_TAG_VARIANTS`) only. The host
still needs the table for firmware v2..v45, and the emoji dictionaries store the language as
an index in it.

The packed list (cmd `27`, protocol v2..v58) mapped each 4-char code to two 1-byte indices: the
language's position in the ISO 639-1 table and the country's in ISO 3166-1
alpha-2. `lang/iso_lang_country.py` is the **frozen** index table —
generated once from the `iso-codes` package then frozen (indices never reorder;
new ISO codes append at the next free slot; private pseudo-codes with no ISO
639-1 entry, e.g. `hw`, live in a reserved block above the standard codes). The firmware
does not contain it.
- ⚠️ **Single source of truth across three repos**: this file is byte-identical
  to `PolyKybdHost/polyhost/services/iso_lang_country.py` and
  `polykybd-ctnd/station/iso_lang_country.py`. When it changes, copy it to all
  three (verify with `cmp`); a mismatch silently decodes wrong languages on the
  host/rig.
- Re-run `cog -r lib/hid/hid_com.c` (from `keyboards/polykybd/`) after any change to the language list (needs
  `cogapp` + `pyyaml`).

