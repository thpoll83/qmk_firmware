// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing what a user language's keys say (HID cmd 51 op 6..10, protocol v52). The rule
// for one press is base/user_lang_output.h; this sends it. Master only.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"
#include "polymod_hangul.h"

#ifdef POLY_USER_LANG
// From process_record_user(). True: the event is done, nothing else may handle it.
bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record);
// At the top of process_record_user(), before a mode can swallow the event: drops what a
// swallowed release or a clear_keyboard() left behind. `only_wakes`: wake_press_is_dead().
void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record, bool only_wakes);
// Modifiers that are held on the board but not sent yet: the keycaps show them.
uint8_t user_lang_type_display_mods(void);
// UOUT_TYPE_*; RAM only. The setter refuses an unknown value.
uint8_t user_lang_typing(void);
bool    user_lang_set_typing(uint8_t typing);
// Korean typed by the keyboard itself (modes 3 and 4, polymod_hangul):
// KC_IME was pressed, after user_lang_type_early(). True: it switched between Hangul and Latin here, send nothing.
bool    user_lang_type_ime_key(void);
// The keys type Latin letters now, and the keycaps show them.
bool    user_lang_type_latin(void);
// Type the syllable that waits, before something else types: the Intl letters have plain
// keycodes, so user_lang_type_early() cannot tell them from a jamo key.
void    user_lang_type_end_syllable(void);
// Every pass on the master: another language ends the syllable, also when the host set it.
void    user_lang_type_task(void);
// The jamo of the syllable that waits, for the status display; empty when none waits.
// False: the keyboard does not compose Hangul now.
bool    user_lang_type_syllable(uint32_t text[HANGUL_MAX_KEYS + 1]);
// The jamo of the syllable that was typed last. Empty when a key went to the computer since.
void    user_lang_type_done(uint32_t text[HANGUL_MAX_KEYS + 1]);
// The jamo that wait blink: true while they are on. Each key starts with them on.
bool    user_lang_type_blink_on(void);
#else
static inline void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record, bool only_wakes) { (void)keycode; (void)record; (void)only_wakes; }
static inline void    user_lang_type_end_syllable(void) {}
static inline void    user_lang_type_task(void) {}
static inline bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record) { (void)keycode; (void)record; return false; }
static inline uint8_t user_lang_type_display_mods(void) { return 0; }
static inline bool    user_lang_type_ime_key(void) { return false; }
static inline bool    user_lang_type_latin(void) { return false; }
static inline bool    user_lang_type_syllable(uint32_t text[HANGUL_MAX_KEYS + 1]) { (void)text; return false; }
static inline void    user_lang_type_done(uint32_t text[HANGUL_MAX_KEYS + 1]) { text[0] = 0; }
static inline bool    user_lang_type_blink_on(void) { return true; }
#endif
