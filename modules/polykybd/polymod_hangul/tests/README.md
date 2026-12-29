# polymod_hangul/tests/

The unit-test suite `polymod_hangul`.

- `hangul_tests.cpp`: 20 cases. `Typist` is a text field: it adds what the module returns and
  deletes on a Backspace that the module does not use. `keys_of()` takes a syllable apart into
  its keys with its own tables, so the tests do not repeat the tables of the module.
- The cases cover all 11,172 syllables, the boundaries between two syllables, random text,
  Backspace after every key, shortcuts, jamo that form no syllable, and the code points that
  are no key.
- `testlist.mk`, `rules.mk`: included from `builddefs/testlist.mk` and `builddefs/build_test.mk`.

Run: `make test:polymod_hangul` (about 1 s).
