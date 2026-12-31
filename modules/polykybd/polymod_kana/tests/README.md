# polymod_kana/tests/

The unit-test suite `polymod_kana`.

- `kana_tests.cpp`: `Typist` is a text field and a keyboard. The cases cover the spellings,
  ん and っ, signs, Backspace, Esc, typing while a text is sent, a text of more than 64
  characters, the end of the text for the display, and random keys.
- `testlist.mk`, `rules.mk`: included from `builddefs/testlist.mk` and `builddefs/build_test.mk`.

Run: `make test:polymod_kana` (about 1 s).
