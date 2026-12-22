// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing what a user language's keys say (HID cmd 51 op 6..10, protocol v52). The rule
// for one press is base/user_lang_output.h; this sends it. Master only.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"

#ifdef POLY_USER_LANG
// From process_record_user(). True: the event is done, nothing else may handle it.
bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record);
// At the top of process_record_user(), before a mode can swallow the event: drops what a
// swallowed release or a clear_keyboard() left behind.
void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record);
// Modifiers that are held on the board but not sent yet: the keycaps show them.
uint8_t user_lang_type_display_mods(void);
// UOUT_TYPE_*; RAM only. The setter refuses an unknown value.
uint8_t user_lang_typing(void);
bool    user_lang_set_typing(uint8_t typing);
#else
static inline void    user_lang_type_early(uint16_t keycode, const keyrecord_t* record) { (void)keycode; (void)record; }
static inline bool    user_lang_type_record(uint16_t keycode, keyrecord_t* record) { (void)keycode; (void)record; return false; }
static inline uint8_t user_lang_type_display_mods(void) { return 0; }
#endif
