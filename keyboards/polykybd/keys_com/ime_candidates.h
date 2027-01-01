// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Candidates of the host's text conversion on the keys 1 to 0 (HID cmd 55, protocol v62).
// While text waits: a small picture beside the digit, and the key types its digit; for Pinyin and
// Cangjie it picks the candidate. With Intl held: a large picture, and the key picks it. The pictures are in the overlay
// pool, in slots the host chooses. Both halves draw; the master relays the list.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"

#define IME_CMD 55
#define IME_CANDIDATES 10
// What ime_candidate_key() returns for the page arrows of the Intl layer.
#define IME_KEY_PAGE_PREV 10
#define IME_KEY_PAGE_NEXT 11

enum {
    IME_OP_READ,     // the waiting text and what the typist asked for
    IME_OP_PICTURE,  // picture strips into pool slots
    IME_OP_SHOW,     // the list; also the report the slave gets
    IME_OP_ANSWER,   // the text to type
};

// IME_OP_SHOW, from data[3]: serial, count, page << 4 | pages, then the slots (LE) of the small and
// the large pictures.
#define IME_SHOW_BYTES (6u + 4u * IME_CANDIDATES)
#define IME_NO_SLOT 0xFFFFu

#ifdef POLY_USER_LANG
// The candidate that this key picks now: 0..9, IME_KEY_PAGE_*, or -1.
int8_t ime_candidate_key(uint8_t row, uint8_t col);
// From process_record_user(). True: the press picked a candidate or turned the page.
bool   ime_candidates_record(const keyrecord_t* record);
// Draw the key into the buffer when a candidate is on it. False: the key is drawn as usual.
bool   ime_candidates_render(uint8_t row, uint8_t col, uint16_t keycode, led_t state, uint8_t mods);
// Housekeeping on both halves: the relay, and the end of the list.
void   ime_candidates_tick(void);
bool   ime_candidates_slave_receive(const uint8_t* report, uint8_t length);
#else
static inline bool ime_candidates_record(const keyrecord_t* record) { (void)record; return false; }
static inline bool ime_candidates_render(uint8_t row, uint8_t col, uint16_t keycode, led_t state, uint8_t mods) { (void)row; (void)col; (void)keycode; (void)state; (void)mods; return false; }
static inline void ime_candidates_tick(void) {}
static inline bool ime_candidates_slave_receive(const uint8_t* report, uint8_t length) { (void)report; (void)length; return false; }
#endif
// In both builds: without POLY_USER_LANG every op is refused.
void ime_candidates_hid(uint8_t* data, uint8_t length);
