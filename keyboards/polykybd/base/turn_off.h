// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
// static_assert from <assert.h>: this header is also compiled as C++ by the unit
// tests (base/tests/turn_off_tests.cpp), as base/idle_timeout.h is.
#include <assert.h>

// The display TURN-OFF presets (HID cmd 40, protocol v44): how long after the last
// key event the keycaps go dark (poly_suspend(), "Turning off"). This replaces the
// compile-time TURN_OFF_TIME, which was 20 minutes on every board.
//
// Header-only and pure, like base/idle_timeout.h, so the presets, the EEPROM
// encoding, the cmd 40 wire range and the deadline rule are tested on the host
// (make test:polykybd_turn_off).
//
// A CLOSED preset set, for the reason idle_timeout.h gives: an unknown value would be
// stored and persisted and then resolved to some other duration. Values are
// append-only: persisted in poly_eeconf_t.turn_off and sent on the wire.
enum poly_turn_off {
    TURN_OFF_5MIN  = 0,
    TURN_OFF_10MIN = 1,
    TURN_OFF_20MIN = 2,   // what TURN_OFF_TIME always was: the default
    TURN_OFF_30MIN = 3,
    TURN_OFF_60MIN = 4,
    TURN_OFF_COUNT
};

#define POLY_TURN_OFF_LIST(X)      \
    X(TURN_OFF_5MIN,   300000u)    \
    X(TURN_OFF_10MIN,  600000u)    \
    X(TURN_OFF_20MIN, 1200000u)    \
    X(TURN_OFF_30MIN, 1800000u)    \
    X(TURN_OFF_60MIN, 3600000u)

// The preset of a board on which nothing was chosen: the 20 minutes every board had
// before this setting existed.
#define POLY_DEFAULT_TURN_OFF    TURN_OFF_20MIN
#define POLY_DEFAULT_TURN_OFF_MS 1200000u

#define POLY_TURN_OFF_ONE(name, ms) + 1
static_assert((0 POLY_TURN_OFF_LIST(POLY_TURN_OFF_ONE)) == TURN_OFF_COUNT,
              "enum poly_turn_off and POLY_TURN_OFF_LIST have drifted");
#undef POLY_TURN_OFF_ONE

// Milliseconds for a preset. Out of range answers the default, never 0: a zero
// deadline would turn the displays off on the pass it was read.
static inline uint32_t turn_off_ms_of(uint8_t value) {
    switch (value) {
#define POLY_TURN_OFF_CASE(name, ms) case name: return (ms);
        POLY_TURN_OFF_LIST(POLY_TURN_OFF_CASE)
#undef POLY_TURN_OFF_CASE
        default: break;
    }
    return POLY_DEFAULT_TURN_OFF_MS;
}

// The deadline the housekeeping chain uses. The idle delay (cmd 40, up to 5 min) and
// the turn-off (from 5 min) are separate settings, so a pair can put the turn-off
// before the idle style has faded in. The chain tests the fade branch first, so the
// board would then go dark without ever showing the idle style, and the DOOM
// screensaver, which subtracts its elapsed time from this deadline, would get no
// window. So the turn-off waits until 1 s after the fade has ended: with idle at
// 5 min and turn-off at 5 min the keycaps go dark at 5 min 11 s.
#define POLY_TURN_OFF_AFTER_FADE_MS 1000u

static inline uint32_t turn_off_deadline_ms(uint32_t turn_off_ms, uint32_t idle_after_ms, uint32_t fade_ms) {
    const uint32_t earliest = idle_after_ms + fade_ms + POLY_TURN_OFF_AFTER_FADE_MS;
    return turn_off_ms > earliest ? turn_off_ms : earliest;
}

// ---- The EEPROM encoding ----------------------------------------------------
//
// poly_eeconf_t.turn_off stores the enum BIASED BY ONE, so that zero (an unwritten
// byte reads back as 0) means "never chosen". Same scheme as idle_timeout.h.
#define TURN_OFF_UNSET 0

static inline uint8_t turn_off_pack(uint8_t value) {
    return (uint8_t)(value + 1u);
}

static inline uint8_t turn_off_unpack(uint8_t stored) {
    return (stored == TURN_OFF_UNSET || stored > TURN_OFF_COUNT)
               ? (uint8_t)POLY_DEFAULT_TURN_OFF
               : (uint8_t)(stored - 1u);
}

// ---- The cmd 40 wire range --------------------------------------------------
//
// Cmd 40's argument byte was 0..5 (set the idle timeout) or 0xFF (read it), and the
// firmware NACKs every other value since v18. v44 uses two unused ranges of that
// byte instead of a new command: 0x80 + preset sets the turn-off, 0xFE reads it.
// Firmware from v18 to v43 NACKs both, and the host gates them on v44.
#define TURN_OFF_WIRE_SET_BASE 0x80u
#define TURN_OFF_WIRE_QUERY    0xFEu
#define IDLE_TIMEOUT_WIRE_QUERY 0xFFu

// Every cmd 40 reply echoes the request byte here (v44), so a host can match a reply
// to its request: an idle-timeout reply and a turn-off reply are otherwise alike.
#define CMD40_REPLY_ECHO_IDX 6

static_assert(TURN_OFF_WIRE_SET_BASE + TURN_OFF_COUNT <= TURN_OFF_WIRE_QUERY,
              "the turn-off set range must end below the query value");

static inline uint8_t turn_off_wire_set(uint8_t value) {
    return (uint8_t)(TURN_OFF_WIRE_SET_BASE + value);
}

// True when `arg` asks to set a turn-off preset; *value is then the preset. False
// for every other byte, including the presets past TURN_OFF_COUNT, which the caller
// NACKs.
static inline bool turn_off_wire_is_set(uint8_t arg, uint8_t* value) {
    if (arg < TURN_OFF_WIRE_SET_BASE || arg >= TURN_OFF_WIRE_SET_BASE + TURN_OFF_COUNT) {
        return false;
    }
    *value = (uint8_t)(arg - TURN_OFF_WIRE_SET_BASE);
    return true;
}

// ---- Cmd 15 "turn off now" (v44) --------------------------------------------
//
// Cmd 15's byte was 0 (stop idle) or any other value (start idle). v44 gives 2 its
// own meaning: turn the displays off now, as the turn-off deadline does. Firmware
// before v44 reads 2 as "start idle", so the host gates it on v44.
#define HID_IDLE_STOP          0u
#define HID_IDLE_START         1u
#define HID_IDLE_TURN_OFF_NOW  2u
