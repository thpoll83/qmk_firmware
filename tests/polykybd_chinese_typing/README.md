# tests/polykybd_chinese_typing/

Runs the real `keyboards/polykybd/keys_com/user_lang_type.c`, `ime_convert.c` and
`base/chinese_typing.h` under QMK's event handling and checks what the computer receives when the
keyboard types Chinese with the host: Pinyin on zh-CN, Zhuyin on zh-TW, Cangjie on zh-HK.

- `test_chinese_typing.cpp`: the cases. The test plays the host.
- `computer_log.hpp` and `mock/` are those of `tests/polykybd_korean_typing/`.

Run: `make test:polykybd_chinese_typing`.
