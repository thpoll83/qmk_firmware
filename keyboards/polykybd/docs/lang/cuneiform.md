# Cuneiform: Ugaritic (ut-SY) and Old Persian (op-IR)

A test of 2026-12-26, on request of the maintainer. Both scripts are alphabets of 30 to 36
signs, so each sign has a key. Sumerian and Akkadian cuneiform (U+12000, more than 900 signs)
is not here: it needs an input method.

Example, the M key:

| Language | Key | Shift | AltGr |
|---|---|---|---|
| ut-SY | ʼ (U+02BC) | ' | nothing |
| op-IR | 𐎶 ma | 𐎷 mi | nothing |

`lang/scripts/_gen_cuneiform_cols.py` writes both layouts. `lang/tests/cuneiform_test.py` types
every legend through `base/legend_typing.h` and fails when a sign is on no key.

## Decisions

All are *Default*, chosen without a decision of the maintainer, unless a row says *Maintainer*.

| Decision | Reason |
|---|---|
| Codes `ut-SY` and `op-IR`, tags `uga-SY` and `peo-IR` | ISO 639-1 has no two-letter code for them. Ugarit is in Syria. `ug` is Uyghur |
| Language set 7, 248 languages | the sets are append-only |
| Ugaritic follows xkb `ancient(uga)` on every key | it is the only layout that a system has. Windows and macOS have none, so there the host installs the layout of the keycaps or the keyboard types Unicode |
| The Ugaritic layouts of Keyman (QWERTY by sound) and of Langlois (AZERTY) are not used | neither is part of a system |
| Old Persian has the letters of the Keyman keyboard *Old Persian* 1.0 (SIL, MIT licence) | no system has a layout. The keys follow the sound: T is ta, Shift+T is tu |
| Shift+M is 𐎷 mi | the Keyman keyboard types ma there a second time and has no mi |
| The key `'` types the word divider 𐏐; `'` itself is on AltGr | the divider stands between all words, and the Keyman keyboard has none. The Keyman keyboard for Ugaritic has its divider on this key |
| The 8 word signs are on AltGr and Shift+AltGr of their first sound | A: 𐏈 𐏉 Ahuramazda, H: 𐏊 of Ahuramazda, X: 𐏋 king, D: 𐏌 𐏍 country, B: 𐏎 god and 𐏏 earth. The Keyman keyboard has none |
| The numbers 1, 2, 10, 20 and 100 are on AltGr+1 to AltGr+5 | Unicode has only these five, and no zero. AltGr+6 to AltGr+0 are empty. Other numbers repeat signs: 7 is 𐏒𐏒𐏒𐏑 |
| A key of op-IR with one sign types it with Shift too | the Keyman keyboard types nothing there |
| Caps Lock changes nothing | the scripts have no capitals; `ancient(uga)` does the same |
| The digits stay 1 to 0, the symbols of op-IR are those of US English | as in `ancient(uga)` and the Keyman keyboard |
| Flag: a white sign on a black flag, 𐎜 for Ugaritic and 𐎱 for Old Persian (*Maintainer*, 2026-12-26) | no state of today is theirs, so the flags of Syria and Iran are not shown. Each sign is the first letter of the language's own name: 𐎜𐎂𐎗𐎚 ugrt, 𐎱𐎠𐎼𐎿 Pārsa. The flags are PolyKybd's own design, not historical ones |
| The language keys read `uga` and `peo`, without a country | the same reason. The country stays in the tag, which needs one; it puts the key beside ar-SY and fa-IR |
| Fonts Noto Sans Ugaritic and Noto Sans Old Persian at 16 pt, in the `mideast` font pack, at the end of `fonts.yaml` | in the middle of the list they change the bytes of the `asia` pack |

Both scripts are written from left to right, so no bracket is mirrored.

## Tested

- Linux, in a container (Xvfb): `type_linux_layouts.py --only "ancient(uga)"` types every key,
  with and without Caps Lock. The layout that PolyKybdHost makes of the op-IR keycaps typed all
  its levels in a Qt text field and in xterm.
- Not tested: a keyboard, Windows, macOS.
- ⚠️ `ancient(uga)` is in `evdev.extras.xml`. GNOME lists such layouts only when
  `show-all-sources` is on.
- ⚠️ A computer without a font for the script shows boxes, although the characters are right.
- In the rest view the half-size hints of the two signs on A, B and D touch each other. While
  AltGr is held they are full size.
