# Language set 11: four Sámi languages and five Indian languages

Added 2026-12-29 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 265 → 274 languages.

| Code | Language | Windows | Linux (xkb) | macOS |
|---|---|---|---|---|
| lj-SE | Lule Sámi | 0002083b | `se(smi)` | JulevSami |
| aj-SE | Southern Sámi | 0000083b | `se(smi)` | SouthernSami |
| nj-FI | Inari Sámi | 0002083b | `fi(smi)` | InariSami |
| tj-FI | Skolt Sámi | 0002083b | `fi(smi)` | SkoltSami |
| sa-IN | Sanskrit | 00000439 | `in` | Sanskrit |
| kq-IN | Konkani | 00000439 | `in` | Konkani |
| bx-IN | Bodo | 00000439 | `in` | Bodo |
| dg-IN | Dogri | 00000439 | `in` | Dogri |
| mq-IN | Maithili | 00000439 | `in` | Maithili |

Example, the Q key of Skolt Sámi at rest:

| System | Key | AltGr (Option) |
|---|---|---|
| Windows and Linux | á | q |
| macOS | â | q |

Only macOS has a layout for each language. On Windows and Linux the five Indian languages have
the layout of Hindi, and the Sámi languages have the one of Northern Sámi (`se-SE`, `se-FI`).
Southern Sámi has the Swedish layout with Sámi letters on Windows.

`lang/scripts/_gen_set11_cols.py` writes the columns. `lang/tests/set11_test.py` fails when a
letter of a language is on no key; it names the letters that a system's layout does not have.

## Decisions

*Maintainer*: the maintainer decided it. *Default*: chosen without a decision of the maintainer.

| Decision | Who | Reason |
|---|---|---|
| Where the Shift letter is the letter of the key with a dot below (न ऩ, र ऱ, य य़ on V, J and `/`), it shows only while Shift is held. Also for Hindi and Marathi | *Maintainer*, 2026-12-29 | the Shift letter shows at rest only when it does not look like the letter of the key. These pairs share 86 to 94 % of their pixels, the next one (प फ) shares 65 % |
| The Shift letter stays at rest where a vowel letter contains the vowel sign of the key (ा आ) | *Maintainer*, 2026-12-29 | आ is much more than ा, and other vowel keys (ि इ) would keep theirs |
| Two-letter codes `lj` `aj` `nj` `tj` `kq` `bx` `dg` `mq` | *Default* | the languages have no ISO 639-1 code. The key shows the language tag (smj-SE, kok-IN) |
| Lule and Southern Sámi are for Sweden, Inari and Skolt Sámi for Finland | *Default* | the country that Microsoft lists first. Lule and Southern Sámi are also written in Norway, with æ and ø on their own keys |
| Lule, Inari and Skolt Sámi have Sami Extended on Windows | *Default* | as Northern Sámi. Microsoft's default for them has most Sámi letters on AltGr |
| Southern Sámi has Microsoft's default on Windows | *Default* | the language needs only ï beside the Swedish letters, and y stays on its key. In Sami Extended y is on AltGr |
| Dogri and Maithili have Devanagari - INSCRIPT on Windows | *Default* | they are not on Microsoft's list. The other three have it there |
| ॐ of Sanskrit (Shift+AltGr on X) shows at rest with every other line dark | *Default* | Sanskrit writes it in ordinary text. In Hindi it is religious only |
| The Sámi flag for the four Sámi languages, and सं को ब डो मै on the flag of India | *Default* | as for Northern Sámi and for the other Indian languages |

## What the layouts cannot type

- ʹ of Skolt Sámi on Windows and Linux: no key has it. On macOS it is on `\`. The font draws it
  with the same shape as the ’ on Shift.
- Some rare letters of the Indian languages on macOS (`lang/layout_lacks.yaml`): the Vedic
  accents ॑ ॒ of Sanskrit and Dogri, ऍ of Konkani, ऍ ऑ of Bodo, ँ ळ of Dogri.

## Fonts

ʹ (U+02B9) is in the resident font `_Okina_`. No font pack changes.

## Tested

- The keycaps of all nine languages on Windows, Linux and macOS in `oled_preview.py`. No legend
  is cut and none overlaps.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
