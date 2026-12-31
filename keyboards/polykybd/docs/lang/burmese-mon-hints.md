# Small Shift and AltGr letters on Burmese, Mon and Shan keycaps

Decided by the maintainer on 2026-12-30, because the keycaps looked crowded. It applies to `my-MM`
(Burmese) and `mw-MM` (Mon). `hn-MM` (Shan) follows them since language set 16.

Example, the K key of Burmese:

| Modifier held | Keycap |
|---|---|
| none | ု large, ဒ small at the top right, k at half size at the bottom right |
| Shift | ဒ large |
| AltGr | k large |

## How it works

- The Shift cell starts with `\x10` (`HINT_SMALL`). The firmware draws that text small at rest and
  large while Shift is held.
- The small letters are fonts of their own, rendered at 20 px as for Devanagari and Bengali:
  `_MyanmarHint_`, `_MyanmarHintMatra_`, `_MonHintMatra_` and `_ShanHint*_` in `fonts/fonts.yaml`.
- The Latin letters that AltGr types are the large ones cut to half: `{letter.altgrhalf}` = 2. The
  digits and signs keep their size.
- Positions of the letter keys: Shift at 42, −6 and AltGr at 62, 19. The digits and signs get their
  place with nudges in the cell. The Shift letter of a digit key is 6 px further left, because the
  digit beside it is large.
- What is not a letter keeps its size: digits, Latin signs, ၊ and ။.
- ဪ (Shift on `]` of my-MM) is too wide at 20 px. It is cut to half (`\x10\x1C`).

## When you add or change a letter

Add the character to `_MyanmarHint_` (or to the font of its language). `lang/tests/small_letters_test.py` fails when one is missing,
and when a Shift letter is not marked as small.
