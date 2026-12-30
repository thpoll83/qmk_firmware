// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hangul syllables from the jamo of a two-set (dubeolsik) keyboard: the keys ㅎ ㅏ ㄴ make
// 한. The syllable that is being typed waits here until a key shows that it is complete.
// Pure C: no QMK headers, no globals, nothing is sent. The caller sends the characters.
//
// A key names its jamo by code point: a conjoining one (U+1100..U+1112, U+1161..U+1175) or
// a compatibility one (ㄱ U+3131 .. ㅣ U+3163, without the clusters such as ㄳ).

#pragma once

#include <stdbool.h>
#include <stdint.h>

// The most keys one syllable takes: ㄱ ㅗ ㅏ ㄴ ㅈ for 괁.
#define HANGUL_MAX_KEYS 5

// The syllable that waits. Every number counts from 1 in Unicode order, 0 is none. All
// zeros: nothing waits.
typedef struct {
    uint8_t initial;            // 1..19: ㄱ ㄲ ㄴ .. ㅎ
    uint8_t vowel;              // 1..21: ㅏ ㅐ ㅑ .. ㅣ
    uint8_t final;              // 1..27: ㄱ ㄲ ㄳ .. ㅎ; only after an initial and a vowel
} hangul_t;

// What one key press does.
typedef struct {
    uint32_t text;              // the character to send first, 0 for none
    bool     done;              // the press is used up. false: the key then does its own job
} hangul_press_t;

// Does this code point name a jamo that a key can type?
bool hangul_is_jamo(uint32_t cp);

// Does a syllable wait?
bool hangul_waiting(const hangul_t *h);

// The character that waits: a syllable, or a single jamo as U+31xx. 0 for none.
uint32_t hangul_char(const hangul_t *h);

// The reverse of hangul_char(): the parts of a character that was typed, for
// hangul_keys(). All zeros for a character that is not Korean.
hangul_t hangul_split(uint32_t cp);

// Any key press, in one call:
//   `jamo`      the character that the key types; only a jamo joins the syllable, 0 is none
//   `backspace` the key is Backspace: it takes back one key of the waiting syllable
//   `command`   Ctrl, Alt or GUI is held: a shortcut, whatever the key shows
// Every other key gives the waiting character in `text` and does its own job after it.
hangul_press_t hangul_press(hangul_t *h, uint32_t jamo, bool backspace, bool command);

// The steps of hangul_press(), for a caller that needs only one of them:
// add a jamo; returns the character that is complete now, 0 for none.
uint32_t hangul_type(hangul_t *h, uint32_t jamo);
// Take back the last key. false: nothing waits.
bool hangul_backspace(hangul_t *h);
// End the syllable; returns its character, 0 for none.
uint32_t hangul_flush(hangul_t *h);

// The jamo of the waiting syllable, one per key, as conjoining code points (a final as the
// initial of the same letter). Returns how many there are.
uint8_t hangul_keys(const hangul_t *h, uint32_t out[HANGUL_MAX_KEYS]);
