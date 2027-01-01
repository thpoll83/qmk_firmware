# polymod_kana

Makes Japanese kana from Latin letters (romaji): k y a give きゃ. The text waits in the module
until the typist ends it. Pure C without QMK headers and without globals. The module sends
nothing.

## Files

- `polymod_kana.h`: the API and the meaning of each field.
- `polymod_kana.c`: the table of the spellings and the rules.
- `qmk_module.json`: name, maintainer, license.
- `tests/`: the suite `polymod_kana`.

## Use

```c
static kana_t s_kana;

// on each key press
kana_press_t p = kana_press(&s_kana, key, character);
if (p.text) register_unicode(p.text);
if (p.done) return false;   // the key has done its work
for (uint32_t cp; (cp = kana_next(&s_kana)) != 0;) register_unicode(cp);

// in each pass of the main loop: a text that has ended goes out one character at a time
uint32_t cp = kana_next(&s_kana);
if (cp) register_unicode(cp);
```

- `key` says if the key types a character, is Backspace, ends the text (Enter, Space), drops
  it (Esc) or is another key.
- `kana_t` is 132 bytes: two per character, for 64 that wait and one more.
- `kana_tail()` gives the end of the text for a display.
- `kana_char_at()`, `kana_skip()` and `kana_put()` are for a converter: read the text, remove the
  part that was replaced, and add a key that came while it converted.
- `kana_join()` and `kana_wait_again()` are for other input methods that keep their letters here
  (Chinese): add a character as it is, and let a text that had ended wait again.

## Rules

- The longest spelling at the end of the text decides: `shi` is し, `hi` is ひ.
- `nn`, `n'` and `xn` are ん, so こんな is `konnna`. `n` before a consonant and at the end is ん too.
- A double consonant is っ and the consonant. `ww` is not, because `www` is typed as laughter.
- Letters that make no kana stay as they are.
- The spellings include those of libkkc's default table, except `z` with a sign or h j k l.
  `tha` is てゃ, not てぁ.
- The signs `, . [ ] / ~ ! ?` become 、 。 「 」 ・ 〜 ！ ？. `-` becomes ー only while text waits.
  The other signs, digits and capitals stay.

`keyboards/polykybd/keys_com/user_lang_type.c` uses the module. What the keyboard does with
it: `keyboards/polykybd/docs/features/user-languages.md` → *Japanese kana*.
