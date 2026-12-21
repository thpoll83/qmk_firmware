// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Language numbers (protocol v49): 16 bits. Built-in languages are 0 .. NUM_LANG-1,
// the user slots have the fixed numbers LANG_FIRST_SLOT .. +2 at the top of the
// language keycode range (KCL_ENUS + n, 0xA000 .. 0xBFFF), and LANG_NONE is "no
// language". Header-only and pure, so the unit tests include it.
//
// The EEPROM and the split MRU sync keep one BYTE per language (lang_to_byte): the
// numbers below 252 as they are, the user slots as 252 .. 254 (their numbers before
// v49), 255 for none. A built-in language at 252 or above has no byte; the EEPROM
// keeps the active language's high byte in a separate field (lib/system/state.h).

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef uint16_t poly_lang_t;

#define LANG_NONE          ((poly_lang_t)0xFFFFu)
#define LANG_KEYCODE_SPAN  8192u                     // KCL_ENUS + n: 0xA000 .. 0xBFFF
#define LANG_SLOT_COUNT    3u                        // = ULANG_SLOTS (base/user_lang_store.h)
#define LANG_FIRST_SLOT    ((poly_lang_t)(LANG_KEYCODE_SPAN - LANG_SLOT_COUNT))   // 8189
#define LANG_MAX_BUILTIN   LANG_FIRST_SLOT           // NUM_LANG may not exceed this

// The byte form (EEPROM, MRU): 0..251 built-in, 252..254 the slots, 255 none.
#define LANG_BYTE_FIRST_SLOT 252u
#define LANG_BYTE_NONE       0xFFu

static inline uint8_t lang_to_byte(poly_lang_t lang) {
    if (lang < LANG_BYTE_FIRST_SLOT) return (uint8_t)lang;
    if (lang >= LANG_FIRST_SLOT && lang < LANG_FIRST_SLOT + LANG_SLOT_COUNT) {
        return (uint8_t)(LANG_BYTE_FIRST_SLOT + (lang - LANG_FIRST_SLOT));
    }
    return LANG_BYTE_NONE;   // a built-in at 252 or above, or none: no byte form
}

static inline poly_lang_t lang_from_byte(uint8_t b) {
    if (b < LANG_BYTE_FIRST_SLOT) return b;
    if (b < LANG_BYTE_FIRST_SLOT + LANG_SLOT_COUNT) {
        return (poly_lang_t)(LANG_FIRST_SLOT + (b - LANG_BYTE_FIRST_SLOT));
    }
    return LANG_NONE;
}

// A language that has a byte form: lang_from_byte(lang_to_byte(lang)) == lang.
static inline bool lang_has_byte(poly_lang_t lang) {
    return lang_to_byte(lang) != LANG_BYTE_NONE;
}
