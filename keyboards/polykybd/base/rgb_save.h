// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The save value of VIA's RGB matrix channel (legacy id 0x07, value id 5, protocol v57):
// whether the lights are stored as on or off.
// Header-only and pure (make test:polykybd_rgb_save).
enum poly_rgb_save {
    RGB_SAVE_OFF  = 0,
    RGB_SAVE_ON   = 1,
    RGB_SAVE_KEEP = 2,   // the host did not change the switch
    RGB_SAVE_COUNT
};

// The on/off state to store. Dark displays switch the matrix off without changing the
// user's choice (RGB_ON), so KEEP takes that choice while they are dark: a brightness
// saved from the host at that moment must not store the lights as off.
static inline bool rgb_save_enabled(uint8_t op, bool matrix_on, bool displays_on, bool rgb_on_flag) {
    if (op == RGB_SAVE_OFF) return false;
    if (op == RGB_SAVE_ON) return true;
    return matrix_on || (!displays_on && rgb_on_flag);
}
