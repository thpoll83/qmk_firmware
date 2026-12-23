// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PolyKybd's own RGB matrix effects (RGB_MATRIX_CUSTOM_KB = yes in rules.mk). QMK
// includes this file three times: for the effect enum, for the implementations and
// for the dispatch. Custom effects come after every built-in effect in the enum, so
// adding one here does not move the index of any existing effect.
//
// FIREPLACE: a fire on the bottom rows (base/fire_plan.c, the model and its tests).
// Each half runs its own fire, so the halves flicker independently. Brightness is the
// RGB value, the flicker rate is the RGB speed; hue and saturation are not used.

RGB_MATRIX_EFFECT(FIREPLACE)

#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS
#    include "base/fire_plan.h"

static fire_state_t fireplace_state;
static uint32_t     fireplace_last;
static uint8_t      fireplace_ymax;

static bool FIREPLACE(effect_params_t *params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);
    // init stays true for every chunk of the first render pass (QMK resets it only at the
    // flush), so seed and warm up once, at the first chunk
    if (params->init && params->iter == 0) {
        fire_init(&fireplace_state, timer_read32() ^ ((uint32_t)is_keyboard_left() << 31));
        fireplace_ymax = 1;
        for (uint8_t i = 0; i < RGB_MATRIX_LED_COUNT; i++) {
            if (g_led_config.point[i].y > fireplace_ymax) fireplace_ymax = g_led_config.point[i].y;
        }
        // warm up, so the first frame already burns instead of starting dark
        for (uint8_t i = 0; i < FIRE_ROWS * 2; i++) fire_step(&fireplace_state);
        fireplace_last = timer_read32();
    }
    // step once per frame at most, and only at the frame's first LED chunk, so every
    // chunk of one frame reads the same grid
    if (params->iter == 0 && timer_elapsed32(fireplace_last) >= fire_step_ms(rgb_matrix_config.speed)) {
        fireplace_last = timer_read32();
        fire_step(&fireplace_state);
    }
    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        uint8_t heat = fire_heat_at(&fireplace_state, g_led_config.point[i].x, g_led_config.point[i].y, fireplace_ymax);
        uint8_t r, g, b;
        fire_color(heat, rgb_matrix_config.hsv.v, &r, &g, &b);
        rgb_matrix_set_color(i, r, g, b);
    }
    return rgb_matrix_check_finished_leds(led_max);
}
#endif
