// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Language numbers (protocol v49): 16 bits. Built-in languages are 0 .. NUM_LANG-1,
// the 16 user languages have the fixed numbers 8176 + index at the top of the language
// keycode range (KCL_ENUS + n, 0xA000 .. 0xBFFF; v51). The three user languages before
// v51 were 8189..8191: indices 13..15 now, so a stored keymap keeps their keys. LANG_NONE is
// "no language". Header-only and pure, so the unit tests include it.
//
// A stored language is a 16-bit number: the active one since v49, the recents since v51
// (lib/system/state.h, keys_com/mru.c). The one-byte form before that (lang_to_byte) is
// still written for older firmware: the numbers below 252 as they are, three user slots as
// 252 .. 254 (their numbers before v49), 255 for none and for a built-in at 252 or above.

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint16_t poly_lang_t;

#define LANG_NONE          ((poly_lang_t)0xFFFFu)
#define LANG_KEYCODE_SPAN  8192u                     // KCL_ENUS + n: 0xA000 .. 0xBFFF
#define LANG_SLOT_COUNT    16u                       // = ULANG_SLOTS (base/user_lang_store.h)
#define LANG_FIRST_SLOT    ((poly_lang_t)(LANG_KEYCODE_SPAN - LANG_SLOT_COUNT))   // 8176, user language 0
#define LANG_MAX_BUILTIN   LANG_FIRST_SLOT           // NUM_LANG may not exceed this
// The user languages before v51 were 8189..8191: indices 13..15 since v51.
#define LANG_USER_LANG_V49_FIRST ((poly_lang_t)(LANG_KEYCODE_SPAN - 3u))      // 8189

// A user language's number and its index (0..15, the index of cmd 51): 8176 + index.
static inline bool lang_is_user_lang(poly_lang_t lang) {
    return lang >= LANG_FIRST_SLOT && lang < LANG_KEYCODE_SPAN;
}

static inline poly_lang_t user_lang_number(uint8_t index) {
    return (poly_lang_t)(LANG_FIRST_SLOT + index);
}

// The index of a user language number; call only when lang_is_user_lang(lang).
static inline uint8_t user_lang_index(poly_lang_t lang) {
    return (uint8_t)(lang - LANG_FIRST_SLOT);
}

// The byte form (EEPROM `lang`, the MRU bytes before v51): 0..251 built-in, 252..254 the
// numbers 8189..8191 (user languages 13..15), 255 none. Other user languages have no byte
// form: the EEPROM keeps the active language's high byte separately.
#define LANG_BYTE_FIRST_SLOT 252u
#define LANG_BYTE_NONE       0xFFu

static inline uint8_t lang_to_byte(poly_lang_t lang) {
    if (lang < LANG_BYTE_FIRST_SLOT) return (uint8_t)lang;
    if (lang >= LANG_USER_LANG_V49_FIRST && lang < LANG_KEYCODE_SPAN) {
        return (uint8_t)(LANG_BYTE_FIRST_SLOT + (lang - LANG_USER_LANG_V49_FIRST));
    }
    return LANG_BYTE_NONE;   // a built-in at 252 or above, or none: no byte form
}

static inline poly_lang_t lang_from_byte(uint8_t b) {
    if (b < LANG_BYTE_FIRST_SLOT) return b;
    if (b < LANG_BYTE_FIRST_SLOT + 3u) {
        return (poly_lang_t)(LANG_USER_LANG_V49_FIRST + (b - LANG_BYTE_FIRST_SLOT));
    }
    return LANG_NONE;
}

// A language that has a byte form: lang_from_byte(lang_to_byte(lang)) == lang.
static inline bool lang_has_byte(poly_lang_t lang) {
    return lang_to_byte(lang) != LANG_BYTE_NONE;
}
