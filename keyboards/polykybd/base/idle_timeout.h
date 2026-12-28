// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
// static_assert: a C11 macro from <assert.h>, a keyword in C++. Spelled the
// portable way rather than _Static_assert because this header is compiled by the
// host test suite as C++ (base/tests/idle_timeout_tests.cpp).
#include <assert.h>

// The idle timeout presets (HID cmd 40, protocol v18+): how long the keyboard waits
// without a key event before fading into the idle style.
// Header-only and pure (make test:polykybd_idle_timeout), mainly for the EEPROM
// encoding: an unwritten EEPROM byte reads back as zero, not 0xFF.
// The fade must end before the displays turn off; base/turn_off.h's
// turn_off_deadline_ms() enforces that.

// A closed preset set: an unknown value would be stored and then resolved to another
// duration (unlike an unknown glyph script, which just draws the normal legend).
// Values are append-only: persisted in poly_eeconf_t.idle_timeout and on the wire.
enum poly_idle_timeout {
    IDLE_TIMEOUT_15S  = 0,
    IDLE_TIMEOUT_30S  = 1,
    IDLE_TIMEOUT_45S  = 2,
    IDLE_TIMEOUT_1MIN = 3,   // the default
    IDLE_TIMEOUT_2MIN = 4,   // the default before 2026-12-28
    IDLE_TIMEOUT_5MIN = 5,
    IDLE_TIMEOUT_COUNT
};

// ONE source for the durations: the lookup below, the ceiling assert in state.c and
// the count check all expand from this list, so a preset cannot be added to one and
// missed by the others.
#define POLY_IDLE_TIMEOUT_LIST(X)  \
    X(IDLE_TIMEOUT_15S,   15000u)  \
    X(IDLE_TIMEOUT_30S,   30000u)  \
    X(IDLE_TIMEOUT_45S,   45000u)  \
    X(IDLE_TIMEOUT_1MIN,  60000u)  \
    X(IDLE_TIMEOUT_2MIN, 120000u)  \
    X(IDLE_TIMEOUT_5MIN, 300000u)

// The timeout of a board with a new or reset EEPROM. It was 2 minutes until 2026-12-28.
// A board that stored the old default keeps 2 minutes: save_user_settings() writes the
// timeout with every save, so a stored 2 minutes can be the owner's choice.
#define POLY_DEFAULT_IDLE_TIMEOUT    IDLE_TIMEOUT_1MIN
#define POLY_DEFAULT_IDLE_TIMEOUT_MS 60000u

#define POLY_IDLE_TIMEOUT_ONE(name, ms) + 1
static_assert((0 POLY_IDLE_TIMEOUT_LIST(POLY_IDLE_TIMEOUT_ONE)) == IDLE_TIMEOUT_COUNT,
              "enum poly_idle_timeout and POLY_IDLE_TIMEOUT_LIST have drifted");
#undef POLY_IDLE_TIMEOUT_ONE

// Milliseconds for a preset. Out of range answers the DEFAULT's duration rather
// than 0: every caller here is a deadline, and a zero deadline would idle the board
// on the pass it was read. A switch rather than a table keeps that property
// structural — a designated-initialiser array would leave a silent zero hole for a
// preset added to the enum and missed in the list.
static inline uint32_t idle_timeout_ms_of(uint8_t value) {
    switch (value) {
#define POLY_IDLE_TIMEOUT_CASE(name, ms) case name: return (ms);
        POLY_IDLE_TIMEOUT_LIST(POLY_IDLE_TIMEOUT_CASE)
#undef POLY_IDLE_TIMEOUT_CASE
        default: break;
    }
    return POLY_DEFAULT_IDLE_TIMEOUT_MS;
}


// ---- The EEPROM encoding ---------------------------------------------------
// poly_eeconf_t.idle_timeout stores the enum biased by one, so zero (an unwritten byte)
// means "never chosen". A later change of POLY_DEFAULT_IDLE_TIMEOUT therefore cannot
// overwrite a real choice.
#define IDLE_TIMEOUT_UNSET 0

static inline uint8_t idle_timeout_pack(uint8_t value) {
    return (uint8_t)(value + 1u);
}

// An erased 0xFF, a byte written by a build that predates the field (0), and any
// other nonsense all land in the same arm: the board default.
static inline uint8_t idle_timeout_unpack(uint8_t stored) {
    return (stored == IDLE_TIMEOUT_UNSET || stored > IDLE_TIMEOUT_COUNT)
               ? (uint8_t)POLY_DEFAULT_IDLE_TIMEOUT
               : (uint8_t)(stored - 1u);
}
