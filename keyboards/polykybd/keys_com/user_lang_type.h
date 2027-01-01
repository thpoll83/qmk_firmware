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
#include "polymod_kana.h"
#include "base/chinese_typing.h"

#ifdef POLY_USER_LANG
// From process_record_user(). True: the event is done, nothing else may handle it.
bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record);
// At the top of process_record_user(), before a mode can swallow the event: drops what a
// swallowed release or a clear_keyboard() left behind. `only_wakes`: wake_press_is_dead().
void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record, bool only_wakes);
// Modifiers that are held on the board but not sent yet: the keycaps show them.
uint8_t user_lang_type_display_mods(void);
// UOUT_TYPE_*; RAM only. The setter refuses an unknown value. Below UOUT_TYPE_LEGENDS_US it
// forgets the text that waits.
uint8_t user_lang_typing(void);
bool    user_lang_set_typing(uint8_t typing);
// Korean, Japanese and Chinese typed by the keyboard itself (modes 3 and 4, polymod_hangul and
// polymod_kana). True: it does so for the language that is shown. Chinese only while the host
// converts it (ime_convert.h).
bool    user_lang_type_makes_text(void);
// KC_IME was pressed, after user_lang_type_early(). True: it switched between Hangul or kana
// and Latin letters here, send nothing.
bool    user_lang_type_ime_key(void);
// What the letters of the language that is shown are, for the host's conversion.
ime_script_t user_lang_type_script(void);
// The keys 1 to 0 pick a candidate without Intl now.
bool    user_lang_type_digits_pick(void);
// The keys of a Korean or Chinese keyboard type Latin letters now, and the keycaps show en-US.
bool    user_lang_type_latin(void);
// The last key typed a digit, and . , : after it stay Latin signs (zh-CN and zh-HK). `settled`:
// for the keycaps, only when no other key followed soon, so that typing a number redraws nothing.
bool    user_lang_type_after_digit(bool settled);
// Type the text that waits, before something else types: the Intl letters have plain
// keycodes, so user_lang_type_early() cannot tell them from a letter key.
void    user_lang_type_end_text(void);
// Every pass on the master: sends the next character of a Japanese text that has ended. Another
// language forgets the text that waits, also when the host set it.
void    user_lang_type_task(void);
// The jamo of the syllable that waits, for the status display; empty when none waits.
// False: the keyboard does not compose Hangul now.
bool    user_lang_type_syllable(uint32_t text[HANGUL_MAX_KEYS + 1]);
// The jamo of the syllable that was typed last. Empty when a key went to the computer since.
void    user_lang_type_done(uint32_t text[HANGUL_MAX_KEYS + 1]);
// The last `max` characters of the Japanese or Chinese text that waits, for the status display.
// `open` letters at the end can still change. False: the keyboard makes no such text now.
bool    user_lang_type_kana(uint32_t* text, uint8_t max, uint8_t* n, uint8_t* open);
// For the host that converts the text (ime_convert.h). The text that waits, or the text that the
// last Space ended, from character `first`: `*n` UTF-16 units, at most `max`. Returns the length
// of the whole text. The serial is another number after each change.
uint8_t user_lang_type_text_serial(void);
uint8_t user_lang_type_text(uint8_t first, uint16_t* out, uint8_t max, uint8_t* n);
// The host's answer: `text` replaces the first `used` characters. `space`: of the ended text.
void    user_lang_type_converted(bool space, uint8_t used, const uint16_t* text, uint8_t n);
// The jamo that wait and the open letters blink: true while they are on. Each key starts with
// them on.
bool    user_lang_type_blink_on(void);
#else
static inline void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record, bool only_wakes) { (void)keycode; (void)record; (void)only_wakes; }
static inline void    user_lang_type_end_text(void) {}
static inline bool    user_lang_type_makes_text(void) { return false; }
static inline bool    user_lang_type_kana(uint32_t* text, uint8_t max, uint8_t* n, uint8_t* open) { (void)text; (void)max; *n = *open = 0; return false; }
static inline void    user_lang_type_task(void) {}
static inline bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record) { (void)keycode; (void)record; return false; }
static inline uint8_t user_lang_type_display_mods(void) { return 0; }
static inline bool    user_lang_type_ime_key(void) { return false; }
static inline bool    user_lang_type_latin(void) { return false; }
static inline bool    user_lang_type_after_digit(bool settled) { (void)settled; return false; }
static inline bool    user_lang_type_syllable(uint32_t text[HANGUL_MAX_KEYS + 1]) { (void)text; return false; }
static inline void    user_lang_type_done(uint32_t text[HANGUL_MAX_KEYS + 1]) { text[0] = 0; }
static inline bool    user_lang_type_blink_on(void) { return true; }
#endif
