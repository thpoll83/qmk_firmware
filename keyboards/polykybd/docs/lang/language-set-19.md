# Language set 19: 12 scripts of the past

Added 2027-01-01 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 338 → 350 languages. The scripts that we had before are in
[`ancient-scripts.md`](ancient-scripts.md) and [`cuneiform.md`](cuneiform.md).

| Code | Language tag | Key | Language | Layout |
|---|---|---|---|---|
| cu-RU | `cu-RU` | chu | Church Slavonic | Linux `ru(chu)` |
| cl-BG | `cu-Glag-BG` | glag | Church Slavonic in Glagolitic script | Linux `pl(glagolica)` |
| cp-EG | `cop-EG` | cop | Coptic | Linux `eg(cop)` |
| ot-TR | `ota-TR` | ota | Ottoman Turkish | Linux `tr(ot)` |
| ae-IR | `ae-IR` | ave | Avestan | Linux `ancient(ave)` |
| ok-MN | `otk-MN` | otk | Old Turkic | Linux `tr(otk)` |
| rv-HU | `hu-Hung-HU` | hung | Hungarian in Old Hungarian script | Linux `hu(oldhunlig)` |
| ec-IT | `ett-IT` | ett | Old Italic (Etruscan, Oscan, Umbrian) | Windows 000f0c00 |
| gk-GE | `ka-Geok-GE` | geok | Georgian in the old letters (Khutsuri) | Windows 00040437 |
| pg-CN | `lzh-Phag-CN` | phag | Phags-pa | Windows 000a0c00 |
| mv-IN | `mr-Modi-IN` | modi | Marathi in Modi script | Linux `in(modi-kagapa)` |
| vq-AL | `sq-Vith-AL` | vith | Albanian in Vithkuqi (Veqilharxhi) script | Linux `al(veqilharxhi)` |

Example, the W key of Phags-pa: ꡓ at rest, with the small ꡧ of Shift beside it. The keycap shows ꡧ
large while Shift is held.

Where a system has no layout, it shows the characters of the layout in the table (`same_as` in
[`os_layouts.yaml`](../../lang/os_layouts.yaml)), and the keyboard types them as Unicode there. Only
Church Slavonic has a close layout that the host can offer, Russian. No system offers another one.

`lang/scripts/_gen_set19_cols.py` writes the columns. `lang/tests/set19_test.py` fails when a letter is
missing.

## Decisions

The maintainer chose the languages. Every row is a default that nobody has confirmed.

| Decision | Reason |
|---|---|
| The countries RU BG EG TR IR MN HU IT GE CN IN AL | CLDR (`likelySubtags`) names them for the language with its script. Most of these languages are older than the country |
| The flag is black, with a white letter of the script | as for runes, Gothic and cuneiform (maintainer). Ѧ Ⰳ Ϣ ع 𐬀 𐱅 𐲘 𐌓 Ⴞ ꡏ 𑘦 𐖍. Coptic has Ϣ, because Ϯ, the first letter of its name, looks like a cross |
| The language key shows the language or the script without a country | as `gem`, `got` and `sga` |
| ot-TR and ok-MN have the order of the Turkish Q keyboard | xkb has both orders; `tr(otf)` and `tr(otkf)` follow the F keyboard, which fewer people use |
| rv-HU is `hu(oldhunlig)` | xkb removed its first layout `hu(oldhun)` in 2023 in favour of this one. `oldhun_sk_sh` and `oldhun_sk_sz` are for the Slovak keyboard |
| Modi is in the `asia` pack, and the old Georgian letters are beside Georgian | a script goes into the pack of its region. All of them in `ancient` would leave 1.4 KB there |
| Phags-pa letters are turned upright | the script is written from top to bottom, as Mongolian (`fontconvert -R`) |
| The Shift letters of cl-BG, ae-IR, ok-MN, pg-CN and mv-IN are 20 px high | two large letters fill the keycap. The same size as for Hindi (maintainer). The AltGr letters of cl-BG, pg-CN and mv-IN are small too |
| A third letter on a key of cl-BG and pg-CN shows only while AltGr is held | two letters at rest at most (maintainer, for Javanese) |
| The capitals of cu-RU, cp-EG, rv-HU, gk-GE and vq-AL show only while Shift is held | the general rule for a pair of a small letter and its capital. Z of gk-GE is another letter with Shift and shows both |
| The letters above a letter of cu-RU (ⷰ, ⷡ, ⷢ …) show only while AltGr is held | 27 keys have one, and the big letter is the one that people look for. They are drawn 6 px lower, so that the top is not cut |
| ́ of cu-RU and ̇ ̈ ̄ of cp-EG on a dotted circle | they are typed after the letter, so they are no dead keys |
| Shift+H, K, C and L of ae-IR show the joined letters ah, ša, šc and št | the layout types U+E100 to U+E103, code points for private use. Its author also made the font [Ahuramazda](https://fontlibrary.org/font/ahuramazda), whose page names them: AHE, SHEA, SHECE, SHETE. Noto Sans Avestan has the four shapes. The keyboard types the two letters, which each Avestan font can join |
| gj, rr, xh and zh of vq-AL have a legend, although Unicode has not assigned them | the layout types U+1057B, U+1058B, U+10593, U+10596 and the small letters U+105A2, U+105B2, U+105BA, U+105BD. The [proposal of the script](https://www.unicode.org/L2/L2020/20187r2-n5138r2-vithkuqi.pdf) (6.1 to 6.5) names them. The committee keeps the places empty until somebody shows the letters in use. No current font has them, so `fonts/vithkuqi_letters.py` draws them as in the chart of the proposal |
| Digits on AltGr for cl-BG, ae-IR and ec-IT | their layouts have no digits (`lang/altgr_digits.py`). ok-MN has them on AltGr itself |
| The thin space (Shift+Space) and variation selector 1 (Shift+\\) of pg-CN have a sign in a dotted box | as the other characters without a shape |
| ot-TR, ae-IR, ok-MN and rv-HU are drawn as right-to-left layouts | the brackets are mirrored. `bidi_rtl_letter()` has the blocks U+10B00 to U+10B7F and U+10C00 to U+10D3F for it |

## Fonts

Noto fonts at 16 pt, the small letters at 20 px (`offset: 0xD0000`).

- `ancient` pack: Glagolitic, Coptic, Avestan, the numbers of Inscriptional Pahlavi (keys 1 to 8 of
  ae-IR), Old Turkic, Old Hungarian, Old Italic, Phags-pa, Vithkuqi with its four drawn letters, and 〔 〕.
- `asia` pack: Modi, and the small letters of old Georgian.
- `latinbig` pack: the letters of Church Slavonic, its marks on a dotted circle, and punctuation.
- `symbol` pack: the two new signs for invisible characters.

## Limits found

- Older layouts got legends from the same research, on Linux: AltGr+Y and AltGr+U of ps-AF and uz-AF
  (U+E656 and U+E659 are the signs U+0656 and U+0659, as in the
  [Afghan locale document](https://www.evertype.com/standards/af/af-locales.pdf)), and Shift+B of kn-IN
  (U+0CB4 is the old letter ೞ, U+0CDE, *Default*: derived from the place of this letter in the blocks of
  Tamil and Malayalam). The meaning of AltGr+B, U, I, Y and R of Sindhi (U+FDE1, FDE3 to FDE6) is not
  known, and Shift+4 of Dzongkha (U+0F48) is an error of the layout.
- On Linux, Shift+H, K, L and C of Avestan type a code point for private use. The text shows the joined
  letter only with the font Ahuramazda, and an empty box with another one.
- gj, rr, xh and zh of Vithkuqi show as empty boxes in a text with the fonts of today.
- No key types the Vithkuqi letter U+10572 / U+10599 (BE); B types U+10571 / U+10598 (BBE).
- Ⱕ of Glagolitic is on Shift+AltGr+E and has no legend. No key types Ⱒ.
- Windows types Ⴑ with Shift+Z of old Georgian, where the capital of ⴟ (Ⴟ) is expected. No key types
  Ⴟ, Ⴢ, Ⴣ, Ⴥ and ⴣ there.
- No key types U+1031F (ESS) of Old Italic. Many of its keys are empty.
- Coptic ⲋ, which is only the number 6, is on no key.
- Signs that are not in daily use (© 🄯 ‼ of rv-HU, ₺ £ of ok-MN) are typed with AltGr and have no legend.

## Tested

- The keycaps of all 12 languages on Windows, Linux and macOS in `oled_preview.py`. No legend is
  cut, also while Shift or AltGr is held.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these scripts has checked the keycaps.
