# Small Shift and AltGr letters on Devanagari and Bengali keycaps

Decided by the maintainer on 2026-12-30, because the keycaps of these layouts looked crowded.
It applies to 15 layouts: `hi-IN` `mr-IN` `ne-NP` `sa-IN` `kq-IN` `bx-IN` `dg-IN` `mq-IN` `jh-IN`
`jk-IN` `sd-IN` in Devanagari, and `bn-IN` `bn-BD` `as-IN` `mb-IN` in Bengali script.

Example, the P key of Hindi:

| Modifier held | Keycap |
|---|---|
| none | ज large, झ small at the top right, ज़ small below it |
| Shift | झ large |
| AltGr | ज़ large |

A letter of these scripts is about as wide as half the keycap. With three large letters on a key
they touched.

## How it works

- The Shift cell starts with `\x10` (`HINT_SMALL`). The firmware draws that text small at rest and
  large while Shift is held. `{letter.altgrhalf}` = 1 does the same for the AltGr hints of the
  letter keys, and `\x10` in the AltGr cell for the digits and signs.
- The small letters are fonts of their own, rendered at 20 px, not the large ones cut to half:
  `_DevaHint_`, `_DevaHintMatra_`, `_DevaHintJoined_`, `_KashmiriHintMatra_`, `_BengaliHint_` and
  `_BengaliHintMatra_` in `fonts/fonts.yaml`. The large letters are 31 px. At 17 px the strokes and
  the vowel signs were hard to read. At 22 px the letters moved beside each other again.
- Positions of the letter keys: Shift at 42, −6 and AltGr at 44, 12. The digits and signs get the
  same place with nudges in the cell, because their Latin characters stay where they were.
- What is not a letter of the script stays at full size: digits and signs of Latin, the danda, and
  a mark alone (॔ ॓ ॢ).
- A key with a full-size AltGr sign has that sign below the small letter (`<` on M), or the small
  letter further left (the digits of Marathi and Nepali).

## When you add or change a letter

Add the character to the `_*Hint_` font of the script. `lang/tests/indic_small_test.py` fails
when one is missing, and when a Shift letter is not marked as small.

The other Indian scripts (Gujarati, Gurmukhi, Odia, Telugu, Kannada, Malayalam, Tamil, Sinhala)
have large Shift letters and small AltGr hints of 17 px.
