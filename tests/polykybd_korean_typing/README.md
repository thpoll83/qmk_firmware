# tests/polykybd_korean_typing/

Runs the real `keyboards/polykybd/keys_com/user_lang_type.c` and `polymod_hangul` under QMK's
event handling (`TestFixture`) and checks what the computer receives, in order: the characters
of the Unicode sequences and every other key press.

- `test_korean_typing.cpp`: the cases. `ComputerLog` turns the keyboard reports into text, for
  example `가<Ctrl>s`.
- `computer_log.hpp`: `ComputerLog`, also used by `tests/polykybd_kana_typing/`.
- `mock/`: replaces the active language (`state.h`), the keycap legends (ko-KR, ja-JP and en-US from
  `lang/lut/`) and the user languages (none).
- It is in `tests/` because only a test there gets QMK's event handling (`FULL_TESTS` in
  `builddefs/testlist.mk`). `polykybd-unit-test.yml` runs every `tests/polykybd_*`.

Run: `make test:polykybd_korean_typing`.
