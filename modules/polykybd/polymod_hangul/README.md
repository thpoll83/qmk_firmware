# polymod_hangul

Makes Korean syllables from the jamo keys of a two-set (dubeolsik) keyboard: ㅎ ㅏ ㄴ give 한.
Pure C without QMK headers and without globals. The module sends nothing; it returns the
characters that are complete.

## Files

- `polymod_hangul.h`: the API and the meaning of each field.
- `polymod_hangul.c`: the rules.
- `qmk_module.json`: name, maintainer, license.
- `tests/`: the suite `polymod_hangul`.

## Use

```c
static hangul_t s_hangul;

// on each key press
hangul_press_t p = hangul_press(&s_hangul, jamo, is_backspace, ctrl_alt_or_gui);
if (p.text) register_unicode(p.text);
if (p.done) return false;   // the key has done its work
```

- `jamo` is the character of the key, 0 for a key without one. Conjoining jamo (U+1100, as on
  the ko-KR keycaps) and compatibility jamo (U+3131) mean the same key.
- The syllable that waits is three bytes (`hangul_t`).
- `hangul_keys()` gives the jamo that wait, one per key, for a display. With
  `hangul_split()` it gives those of a character that was typed.
- `hangul_flush()` ends the syllable, for example before another key acts.

## Rules

- A syllable is an initial, a vowel and an optional final: U+AC00 + (initial x 21 + vowel) x
  28 + final.
- A vowel after a final takes the final, or the second half of a double final, as its initial.
- Seven vowels and eleven finals are two keys. ㄲ ㄸ ㅃ ㅆ ㅉ ㅒ ㅖ are keys of their own (Shift).
- ㄸ ㅃ ㅉ are never a final. They start a new syllable.
- Backspace takes back one key, not one jamo: 과 becomes 고. The module does not know if one of
  the seven vowels came from one key, as on some three-set layouts: it counts as two.
- Jamo that form no syllable are given as compatibility jamo (ㅋㅋ).

`keyboards/polykybd/keys_com/user_lang_type.c` uses the module. What the keyboard does with
it: `keyboards/polykybd/docs/features/user-languages.md` → *Korean syllables*.
