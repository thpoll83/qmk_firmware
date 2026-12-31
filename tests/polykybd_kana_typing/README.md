# tests/polykybd_kana_typing/

Runs the real `keyboards/polykybd/keys_com/user_lang_type.c` and `polymod_kana` under QMK's
event handling and checks what the computer receives when the keyboard types Japanese itself.

- `test_kana_typing.cpp`: the cases. `user_lang_type_task()` runs in each scan loop, as on the
  keyboard, because it sends the characters of a text one by one.
- `computer_log.hpp` and `mock/` are those of `tests/polykybd_korean_typing/`.

Run: `make test:polykybd_kana_typing`.
