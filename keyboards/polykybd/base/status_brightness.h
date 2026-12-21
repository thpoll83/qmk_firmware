// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <assert.h>   // static_assert in C11; a keyword in C++ (the unit test)
#include "config.h"   // FULL_BRIGHT, DISP_OFF, OLED_BRIGHTNESS

// One brightness scale for both display families: the keycaps' synced contrast
// (1..FULL_BRIGHT, register contrast - 1) is mapped onto the status panel's register,
// with FULL_BRIGHT at OLED_BRIGHTNESS. No extra setting is needed; cmd 13 and the KC_D*
// keys drive both.
// ⚠️ Feed it the synced `local_state->contrast`, not get_active_brightness(): on the
// slave g_user_brightness is updated only on an edge that is skipped for syncs with
// DISP_IDLE or IDLE_TRANSITION. status_oled_level() in poly_keymap.c is the one caller.
// The idle branch returns POLY_STATUS_IDLE_BRIGHT before this map, so the pulse's
// contrast cycle never reaches it.
// POLY_STATUS_MIN_BRIGHT is the floor of the mapped range (thin text on a 128x64 panel
// may need more than a keycap legend); raising it rescales the map, FULL_BRIGHT stays.
#define POLY_STATUS_MIN_BRIGHT 2

static_assert(FULL_BRIGHT > 1, "FULL_BRIGHT must span at least two levels");
static_assert(OLED_BRIGHTNESS >= POLY_STATUS_MIN_BRIGHT,
              "status floor must not exceed the full-scale value");

// contrast (0..FULL_BRIGHT) -> status OLED contrast register.
// DISP_OFF maps to 0; 1..FULL_BRIGHT map linearly onto
// [POLY_STATUS_MIN_BRIGHT .. OLED_BRIGHTNESS], rounded to nearest.
static inline uint8_t poly_status_brightness(uint8_t contrast) {
    if (contrast <= DISP_OFF) return 0;
    if (contrast > FULL_BRIGHT) contrast = FULL_BRIGHT;

    const uint16_t span  = (uint16_t)(OLED_BRIGHTNESS - POLY_STATUS_MIN_BRIGHT);
    const uint16_t steps = (uint16_t)(FULL_BRIGHT - 1);
    return (uint8_t)(POLY_STATUS_MIN_BRIGHT +
                     (((uint16_t)(contrast - 1) * span + steps / 2u) / steps));
}

// Status panel level while idling. oled_task_user() hands the panel to the idle
// screen during DISP_IDLE (status_idle.c's animation on split72, a blank panel on
// split42); register 0 is the faintest an SSD1306 goes while still displaying. It is
// NOT oled_off(), which would stop the animation.
#define POLY_STATUS_IDLE_BRIGHT 0
