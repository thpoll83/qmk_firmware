# Runes (fk-SE), Gothic (gt-UA) and Ogham (og-IE)

Added 2026-12-27 on request of the maintainer, after the two [cuneiform](cuneiform.md)
alphabets. Windows has a layout for each script, so no key had to be invented.

Example, the K key:

| Language | Key | Shift | Linux |
|---|---|---|---|
| fk-SE | ᚲ, Elder Futhark | ᚴ, Younger Futhark | no layout |
| gt-UA | 𐌺 | the same | 𐌺 |
| og-IE | ᚖ | the same | ᚖ |

`lang/scripts/_gen_ancient_cols.py` writes the three columns from the measured Windows layouts.
`lang/tests/ancient_scripts_test.py` types every legend through `base/legend_typing.h` and
fails when a sign is on no key.

## Decisions

All are *Default*, chosen without a decision of the maintainer, unless a row says *Maintainer*.

| Decision | Reason |
|---|---|
| Codes `fk-SE`, `gt-UA`, `og-IE` | ISO 639-1 has no two-letter code for them |
| Tag `gem-SE` for the runes | runes are a script of several languages. `gem` is ISO 639-2 *Germanic languages*. CLDR gives the script Sweden, which has the most rune stones |
| Tag `got-UA` for Gothic | CLDR gives the language Ukraine |
| Tag `sga-IE` for Ogham | Old Irish, the language that CLDR gives the script |
| Language set 8, 251 languages | the sets are append-only |
| Windows: the layouts *Futhark* (00120C00), *Gothic* (000C0C00) and *Ogham* (00040C00) | they are part of Windows |
| Linux: `ancient(got)` and `ie(ogam)`; the runes have no layout | xkb has no other. Without a layout the host installs the layout of the keycaps, or the keyboard types Unicode |
| macOS: no layout for any of the three | none is in the 249 layouts of the CI dump. The same two ways as for the runes on Linux |
| fk-SE: Shift and Caps Lock have 7 runes of the Younger Futhark | Windows does it. At rest the keys have the 24 runes of the Elder Futhark. The other 9 of the 16 Younger runes are the same characters in both |
| fk-SE on Windows: 7 more variants are not on the keycaps: ᚭ ᚽ ᛆ ᛌ ᛓ ᛙ ᛧ | Windows types them with the dead key `\` and a rune. The keycap shows `\` |
| Keys that the Windows layout leaves empty have a sign where the system has no layout: fk-SE on Linux and macOS | *Maintainer*, 2026-12-28. The entries are in `os_legends.yaml`. Windows and Linux keep the keycaps of their own layout |
| fk-SE there: the 7 variants on 1 to 6 and `-`; ᛍ ᚡ ᛪ on C, V, X; ᛄ ᚪ ᚫ on `=`, `[`, `]`; ᚩ ᚳ ᚣ ᛡ ᛠ on Shift+O, C, Y, I, E | *Maintainer*, 2026-12-28. With them all 29 Anglo-Saxon runes are on a key. Unicode names ᛍ, ᚡ and ᛪ the runic letters C, V and X |
| og-IE on macOS has the keycaps of Windows. A key without a sign shows the US character with every other line dark and types nothing | *Maintainer*, 2026-12-29: the rule for every unused key ([`os-legends.md`](os-legends.md) → *Unused keys*). Every Ogham sign is on a key already |
| gt-UA: the keys Y, `` ` `` and `\` have a joined glyph | Y types 𐌹 and U+0308. `` ` `` types U+0331 and U+0304, `\` types U+0305: marks, drawn on a dotted circle |
| gt-UA on Linux: Y is 𐌾, J is 𐌸, C is c, and the number row has Gothic letters | `ancient(got)` types them. Gothic writes numbers with letters: 𐌰 is 1 |
| og-IE: the space mark U+1680 is on `'` | Windows. Its glyph is a line. On Linux it is on `\` and `/` |
| Digits that a layout lacks are on AltGr. In fk-SE the keys 7, 8 and 9 have a rune, and 0 is a digit | the rule of [`altgr_digits.py`](../../lang/altgr_digits.py), as for Thai |
| Flag: white on a black flag. ᚠ for the runes, 𐌲 for Gothic, the word ᚑᚌᚐᚋ (*ogam*) for Ogham | *Maintainer* for the design, 2026-12-26 (Ugaritic and Old Persian). One Ogham letter is a line with strokes and says little. The flags are PolyKybd's own design, not historical ones |
| The language keys read `gem`, `got` and `sga`, without a country | as for the cuneiform alphabets |
| Fonts Noto Sans Runic and Noto Sans Gothic at 16 pt, Noto Sans Ogham at 20 pt, in the `syllabic` font pack | at 16 pt the strokes of Ogham are too close together |

All three are written from left to right here, so no bracket is mirrored.

## Tested

- Linux, in a container (Xvfb), in a Qt text field and in xterm, one key press per sign:
  `ancient(got)` typed the 27 letters except 𐍁 and 𐍊 (they are on the number row there and were
  not pressed), `ie(ogam)` the 26 letters and both marks. The layout that PolyKybdHost makes of
  the fk-SE keycaps typed the 24 Elder and the 16 Younger runes, and 7, 8 and 9 with AltGr.
- Not tested: a keyboard, Windows, macOS.
- ⚠️ `ancient(got)` is in `evdev.extras.xml`. GNOME lists such layouts only when
  `show-all-sources` is on.
- ⚠️ A computer without a font for the script shows boxes, although the characters are right.
