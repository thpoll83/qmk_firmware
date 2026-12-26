// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// AltGr and a number key, where the computer's layout has no 1 to 0 (Thai on Windows,
// Bengali on Linux): the keyboard types the digit as the keypad key, which every layout of
// Windows and Linux types as a digit. Pure, header-only, unit-tested
// (make test:polykybd_altgr_digit). The layouts: lang/altgr_digits.py, which cog writes to
// lang/lang_lut.c. Typing: keys_com/user_lang_type.c.

#pragma once

#include "base/user_lang_output.h"

#define ALTGR_DIGIT_KC_1    0x1Eu   // KC_1 .. KC_0 are ten keycodes in a row,
#define ALTGR_DIGIT_KC_KP_1 0x59u   // KC_KP_1 .. KC_KP_0 too
#define ALTGR_DIGIT_KEYS    10u

// One bit per number key: bit 0 is the key 1, bit 9 the key 0.
typedef struct {
    uint16_t digits;                // AltGr types the digit of the key
    uint16_t moved;                 // Shift + AltGr types what the layout has on AltGr
} altgr_digits_t;

static inline bool altgr_digit_is_keypad(uint8_t kc) {
    return kc >= ALTGR_DIGIT_KC_KP_1 && kc < ALTGR_DIGIT_KC_KP_1 + ALTGR_DIGIT_KEYS;
}

// What one press does: UOUT_DO_REMAP or UOUT_DO_KEY (nothing special). A shortcut keeps
// the physical key.
static inline uout_action_t altgr_digit_resolve(altgr_digits_t t, uint8_t kc, uout_mods_t m) {
    uout_action_t a = {UOUT_DO_KEY, 0, 0, 0, {0, 0, 0}};
    if (kc < ALTGR_DIGIT_KC_1 || kc >= ALTGR_DIGIT_KC_1 + ALTGR_DIGIT_KEYS || !m.altgr || m.command) return a;
    const uint16_t bit = (uint16_t)(1u << (kc - ALTGR_DIGIT_KC_1));
    if (((m.shift ? t.moved : t.digits) & bit) == 0u) return a;
    a.what    = UOUT_DO_REMAP;
    a.keycode = m.shift ? kc : (uint8_t)(kc - ALTGR_DIGIT_KC_1 + ALTGR_DIGIT_KC_KP_1);
    a.mods    = m.shift ? UOUT_MOD_ALTGR : 0u;
    return a;
}
