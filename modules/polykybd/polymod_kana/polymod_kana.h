// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hiragana from Latin letters (romaji): the keys k y a make きゃ. The text waits here until
// the typist ends it, so that a later step can turn whole words into kanji.
// Pure C: no QMK headers, no globals, nothing is sent. The caller sends the characters.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// The most characters that wait. When one more comes, the first one is sent.
#define KANA_MAX 64

// The text. All zeros: nothing waits.
//   text[0 .. sends)  has ended and is on its way to the computer: kana_next()
//   text[sends .. n)  waits; its last letters can still become a kana
typedef struct {
    uint8_t  n;
    uint8_t  sends;
    uint16_t text[KANA_MAX + 1]; // one more than waits: the character that pushes the first one out
} kana_t;

typedef enum {
    KANA_KEY_CHAR,      // a key that types a character
    KANA_KEY_BACKSPACE, // takes back the last character that waits
    KANA_KEY_END,       // Enter, Space: the text is complete
    KANA_KEY_DROP,      // Esc: forget the text
    KANA_KEY_OTHER,     // every other key, and every shortcut: ends the text, then acts
} kana_key_t;

// What one key press does.
typedef struct {
    uint32_t text; // the character to send first, 0 for none
    bool     done; // the press is used up. false: send all of kana_next(), then the key acts
} kana_press_t;

// Any key press. `cp` is the character that the key types, for KANA_KEY_CHAR.
kana_press_t kana_press(kana_t *k, kana_key_t key, uint32_t cp);

// End the text: all of it goes to the computer. An n at the end becomes ん.
void kana_end(kana_t *k);

// Forget the text that waits. What has ended is still on its way.
void kana_drop(kana_t *k);

// The next character for the computer, 0 when none is on its way.
uint32_t kana_next(kana_t *k);

// One more character behind the text that has ended, as it is.
// Only while no text waits. False: no room, or text waits.
bool kana_put(kana_t *k, uint32_t cp);

// The same for a text that waits, for other input methods that keep their text here (Chinese).
// False: no room.
bool kana_join(kana_t *k, uint32_t cp);

// What has ended and was not sent yet waits again.
void kana_wait_again(kana_t *k);

// Forget the first `count` characters, ended or not: something else was typed for them.
void kana_skip(kana_t *k, uint8_t count);

// Character `index` of the whole text, 0 behind its end.
uint32_t kana_char_at(const kana_t *k, uint8_t index);

// Does text wait that has not ended?
bool kana_waiting(const kana_t *k);

// The last characters that wait, up to `max`, for a display. Returns how many there are.
// `open` is how many of them, at the end, are letters that can still become a kana.
uint8_t kana_tail(const kana_t *k, uint32_t *out, uint8_t max, uint8_t *open);
