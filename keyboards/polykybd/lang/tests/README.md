# lang/tests/

Host-side tests for the legend tables in `lang/`. CI runs them
(`.github/workflows/polykybd-unit-test.yml`).

```bash
python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
```

The 6-bit Latin pick packing has its own unit test suite in CI:
`make test:polykybd_latin_bits` (`../../base/tests/latin_bits_tests.cpp`, testing
`../../base/latin_bits.h`).

## Files

- `shift_preview_test.py`: tests `lang/shift_preview.py`, which decides per language
  and key whether the small Shift preview on the unshifted keycap is redundant. The
  cog block in `lang/lang_lut.c` uses it to emit the `shift_preview_redundant` bitmap.
  `ResolveCellTest` pins how a cell resolves (named glyphs, literals, hex escapes,
  unknown names). `RedundancyTest` pins the rule: a case pair or identical glyphs
  are redundant; a different character, a caseless script, a multi-glyph legend, a
  missing cell or an unresolvable cell are not. `CodepointRuleTest` checks that the
  codepoint form agrees with the cell form.

- `typed_legends_test.py`: builds `ltype_text()` (`../../base/legend_typing.h`) with the C
  compiler (`CC`, else `cc`) and checks that every legend of the `shift_altgr[]` table types
  the character of the reference layout, and that a legend with a combining mark is typed whole.

- `compact_lang_test.py`: builds the lookups of `../lang_lookup.h` with the C compiler and
  compares them with the readable tables of `lang_lut.c` for every language, key, variant
  and OS. Also fails when `lang_compact.h` is out of date.

## Core concepts

- `shift_preview.py` runs at build time (cog), where Python's Unicode case tables
  are available. The firmware only reads the generated bitmap.
- The Shift cell keeps the uppercase legend. The rule suppresses only the preview.

## Important

- ⚠️ Do not empty a Shift cell to hide a preview. The cell is also the legend drawn
  while Shift is held, and `translate_keycode()` then falls back to the lower case.
- ⚠️ The rule fails safe: a cell it cannot resolve keeps its preview.

## Related

- [`../README.md`](../README.md)
- [`../../docs/display/legend-layout.md`](../../docs/display/legend-layout.md)
- [`../../docs/features/intl-layer.md`](../../docs/features/intl-layer.md)

- `indic_small_test.py`: every Shift letter of the Devanagari and Bengali layouts is marked as
  small, and every small letter has a glyph made for that size (`../../docs/lang/indic-hints.md`).
