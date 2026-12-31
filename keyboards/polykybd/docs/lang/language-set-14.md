# Language set 14: four languages of India, three of Europe, and Esperanto

Added 2026-12-30 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 290 → 298 languages. Each but Santali has a layout on one system
only.

| Code | Language tag | Key label | Language | Layout | Letters that the related language does not have |
|---|---|---|---|---|---|
| jh-IN | `sat-Deva-IN` | sad-IN | Santali in Devanagari | Windows INSCRIPT, Linux `in`, macOS Santali | none, the keys are the ones of Hindi |
| jk-IN | `ks-Deva-IN` | ksd-IN | Kashmiri in Devanagari | macOS | ॲ on Shift+1, the signs ॏ ऺ ऻ ॖ ॗ with Option |
| sd-IN | `sd-Deva-IN` | sd-IN | Sindhi in Devanagari | macOS | ॻ ॼ ॾ ॿ with Shift on J N V B |
| mb-IN | `mni-Beng-IN` | mnb-IN | Manipuri in Bengali script | macOS | ৱ on B |
| gz-MD | `gag-MD` | gag-MD | Gagauz | Linux `md(gag)` | ţ on Q, ê on W, ç on X, ä on `,` |
| ry-RS | `rsk-RS` | rsk-RS | Pannonian Rusyn | Linux `rs(rue)` | QWERTZ by sound: я on Q, є on W, ї on X, ґ on G |
| zm-LT | `sgs-LT` | sgs-LT | Samogitian | Linux `lt(sgs)` | the macron on `` ` ``, typed after the letter |
| eo-XW | `eo-XW` | eo-001 | Esperanto | Linux `epo` | ŝ ĝ ŭ ĉ on Q W Y X, ĵ ĥ on `[` `]` |

Example, the J key of Sindhi. It shows र and ॻ.

| Active layout | J types | Shift + J types |
|---|---|---|
| macOS, Sindhi – Devanagari | र | ॻ |
| Windows or Linux, Hindi | र | ऱ, or ॻ when the keyboard types Unicode |

A system without a layout shows the characters of the one that exists (`same_as` in
[`os_layouts.yaml`](../../lang/os_layouts.yaml)). The host app offers the layout of a related
language there (Hindi, Bengali, Turkish Q, Ukrainian, Lithuanian, US), or the keyboard types
Unicode.

`lang/scripts/_gen_set14_cols.py` writes the columns. `lang/tests/set14_test.py` fails when a
letter is missing.

## Decisions

*Maintainer*: the maintainer decided it. *Default*: chosen without a decision of the maintainer.

| Decision | Who | Reason |
|---|---|---|
| The eight languages, the Esperanto flag and the tag eo-001 | *Maintainer*, 2026-12-30 | |
| Two-letter codes `jh` `jk` `mb` `gz` `ry` `zm` | *Default* | the languages have no ISO 639-1 code, or their code belongs to the other script |
| `XW` instead of `001` on the wire | *Default* | a country code has two letters in the protocol. XW is in the range that ISO 3166 keeps for private use. The key shows eo-001 |
| Esperanto is in the Europe tab of the language layer | *Default* | it was first published in Warsaw, and the layer has no tab for the world |
| The macron of Samogitian on a dotted circle | *Default* | Linux types it after the letter, so it is no dead key |
| Hints for the letters of the language on AltGr (ज़, ड़, ৎ and the Kashmiri signs) | *Default* | they are in everyday words. |
| Small Shift and AltGr letters on the four Indian layouts, 20 px | *Maintainer*, 2026-12-30 | the keycaps looked crowded ([`indic-hints.md`](indic-hints.md)) |
| Badges स ॲ ॻ ৱ beside the Indian flag | *Default* | one letter that the related languages do not have, or the first letter of the name. Two letters touch the label |
| Flags of Gagauzia, of the Pannonian Rusyns, of Samogitia and of Esperanto | *Default* | the first two are in official use. The Samogitian flag is in common use only. The keycap has the shapes in black and white, the app in colour |

## Fonts

- Five Kashmiri signs on a dotted circle, `DEVA_DC_093A` to `DEVA_DC_0957`, in `_KashmiriMatra_`
  of the `asia` pack, version 10.
- ড় ঢ় ख़ ढ़ have a named glyph. Before, the Shift+AltGr hints drew the letter and the dot one
  after the other, with the dot at the right of the letter.
- A language label of 41 px (gag-MD, chm-RU) keeps its last pixel column
  (`kdisp_write_gfx_vtext()`).

## Limits found

- Lithuanian counts as a complete layout for Samogitian in the host app, because the macron is a
  mark and not a letter.
- With Caps Lock, the macOS layouts of Kashmiri, Sindhi and Manipuri type the digits 1 to 9. The
  Windows layout file that the host writes cannot, on the keys where Shift types several
  characters.
- Apple's Sindhi layout has no ॅ and ॉ (`lang/layout_lacks.yaml`).

## Tested

- The keycaps of all eight languages on Windows, Linux and macOS in `oled_preview.py`. No legend
  is cut.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
