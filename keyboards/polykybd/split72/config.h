// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

/*
Copyright 2015 Jun Wako <wakojun@gmail.com>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#pragma once


/* key matrix size */
#define MATRIX_ROWS_PER_SIDE 5
#define MATRIX_ROWS 10
#define MATRIX_COLS 8

#define LAYOUT_TO_INDEX(row, col) ((row)*MATRIX_COLS+(col))
// Display slots per half in DISPLAY space (some phantom: not every slot has a panel).
#define DISP_SLOTS_PER_HALF (MATRIX_ROWS_PER_SIDE * MATRIX_COLS)

#define RGBLED_NUM       72
#define DRIVER_LED_TOTAL RGBLED_NUM
#define RGB_MATRIX_LED_COUNT RGBLED_NUM
#define RGB_MATRIX_SPLIT { 36, 36 }


#define NUM_SHIFT_REGISTERS 5


#define MATRIX_COL_PINS \
    { GP10, GP11, GP12, GP13, GP14, GP15, GP16, GP3 }
#define MATRIX_ROW_PINS \
    { GP18, GP19, GP20, GP21, GP22 }


#define WS2812_DI_PIN GP2


// SPI interface to write to the selected display
#define SPI_DRIVER SPID0
#define SPI_SS_PIN GP17
#define SPI_DC_PIN GP8
#define HW_RST_PIN GP9
#define SPI_SCK_PIN GP6
#define SPI_MOSI_PIN GP7
#define SPI_MISO_PIN GP4

#define SPI_DIVISOR (CPU_CLOCK / 10000000) // CPU_CLOCK is the live clk_sys, so
                                           // SPI stays at 10 MHz whatever the clock

// Shift register to select the display
#define SR_CLK_PIN GP27
#define SR_DATA_PIN GP26
#define SR_LATCH_PIN GP28


#define ENCODER_RESOLUTION 2

//see also https://docs.qmk.fm/#/feature_pointing_device?id=split-keyboard-configuration


// Cirque in ABSOLUTE mode: polymod_cirque_gestures.c takes the report function over
// and decides tap, right click and scroll in the pad's physical frame. The stock
// absolute gestures size their ring for Cirque's 40 mm pad and never fire on this
// 35 mm one.
#define CIRQUE_PINNACLE_DIAMETER_MM 35
#define CIRQUE_PINNACLE_POSITION_MODE CIRQUE_PINNACLE_ABSOLUTE_MODE
// No stock gesture defines: polymod_cirque_gestures.c replaces get_report, so they
// would compile in dead code. Its POLY_CIRQUE_* values are the tuning.


// ADC gain 4X. Measured z for hover / super-light / normal / firm:
//     1X   0-63 / 63 / 63 / 63
//     2X      0 / 30 / 63 / 63
//     4X      0 /  0 / 30 / 38-42 (45 hard, 48 peak)
// 1X and 2X saturate on contact, so a firm press and a light brush read the same.
// Only 4X gives a scale the tap thresholds in polymod_cirque_gestures.c can use.
#define CIRQUE_PINNACLE_ATTENUATION EXTREG__TRACK_ADCCONFIG__ADC_ATTENUATE_4X

// Measured reachable window of this pad (defaults describe the 40 mm pad). Every
// normalised position is measured against it.
#define CIRQUE_PINNACLE_X_LOWER 280
#define CIRQUE_PINNACLE_X_UPPER 1660
#define CIRQUE_PINNACLE_Y_LOWER 190
#define CIRQUE_PINNACLE_Y_UPPER 1340

// Lowers WIDEZMIN for edge touches and forces a calibration (its 2X default does not
// apply: the gain is set above). Keep it: without it the corner tap moved and needed
// a harder press. It is also the only reason cirque_pinnacle_calibrate() runs at init
// when the ASIC already holds 4X.
#define CIRQUE_PINNACLE_CURVED_OVERLAY

// Enable use of pointing device on slave split.
#define SPLIT_POINTING_ENABLE

// Pointing device is on the right split.
// Use POINTING_DEVICE_COMBINED instead if a left trackpad is also added.
#define POINTING_DEVICE_RIGHT

// Limits the frequency that the sensor is polled for motion.
#define POINTING_DEVICE_TASK_THROTTLE_MS 1

// No POINTING_DEVICE_ROTATION_90: the gesture layer already emits deltas in the
// physical frame (the affine fit in polymod_cirque_gesture_fsm.h), so a rotation
// here would turn the cursor twice.
// Pimoroni trackball fallback (lib/peripherals/trackball_fallback.c): speed tunable.
//#define PIMORONI_TRACKBALL_SCALE 5

#define RAW_USAGE_PAGE 0xFF61
#define RAW_USAGE_ID 0x62
#define RAW_EPSIZE 64

// Only layers 0..8 are host-remappable (EEPROM). Layers 9..12 (_SL, _LL, _ADDLANG1,
// _EMJ) come from flash via poly_keycode_at(). QMK requires
// DYNAMIC_KEYMAP_LAYER_COUNT >= the compiled layer count, so it stays 13.
#define DYNAMIC_KEYMAP_LAYER_COUNT 13

// Fixed EEPROM base for the dynamic keymap, so growing EECONFIG_USER_DATA_SIZE does
// not move the keymap and reset it. The real size must stay <= this reservation
// (static_assert in state.h). ⚠️ Raising it moves the keymap once and resets custom
// layouts.
#define POLY_EECONFIG_USER_RESERVED 256
#define DYNAMIC_KEYMAP_EEPROM_ADDR  (EECONFIG_BASE_SIZE + EECONFIG_KB_DATA_SIZE + POLY_EECONFIG_USER_RESERVED)
#define POLY_EEPROM_MAGIC_ADDR      DYNAMIC_KEYMAP_EEPROM_ADDR

/* Status OLED — 128×64 */
#define OLED_DISPLAY_128X64

/* RGB matrix effects enabled for split72 */
#define RGB_MATRIX_FRAMEBUFFER_EFFECTS
#define RGB_MATRIX_KEYPRESSES
#define RGB_MATRIX_MAXIMUM_BRIGHTNESS 100

// Startup values, written only when the RGB eeconfig is fresh. Each is a fraction of
// its own full scale.
// ⚠️ Plain integers only: `qmk lint --strict` parses them into info.json with int().
#define RGB_MATRIX_DEFAULT_VAL 20   // 20% of RGB_MATRIX_MAXIMUM_BRIGHTNESS (100)
#define RGB_MATRIX_DEFAULT_SPD 25   // 10% of the 0..255 speed range

#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_SIMPLE
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_WIDE
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTIWIDE
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_CROSS
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTICROSS
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_NEXUS
#define ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTINEXUS
#define ENABLE_RGB_MATRIX_SPLASH
#define ENABLE_RGB_MATRIX_MULTISPLASH
#define ENABLE_RGB_MATRIX_SOLID_SPLASH
#define ENABLE_RGB_MATRIX_SOLID_MULTISPLASH
#define ENABLE_RGB_MATRIX_ALPHAS_MODS
#define ENABLE_RGB_MATRIX_GRADIENT_UP_DOWN
#define ENABLE_RGB_MATRIX_GRADIENT_LEFT_RIGHT
#define ENABLE_RGB_MATRIX_BREATHING
#define ENABLE_RGB_MATRIX_BAND_SAT
#define ENABLE_RGB_MATRIX_BAND_VAL
#define ENABLE_RGB_MATRIX_BAND_PINWHEEL_SAT
#define ENABLE_RGB_MATRIX_BAND_PINWHEEL_VAL
#define ENABLE_RGB_MATRIX_BAND_SPIRAL_SAT
#define ENABLE_RGB_MATRIX_BAND_SPIRAL_VAL
#define ENABLE_RGB_MATRIX_CYCLE_ALL
#define ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
#define ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
#define ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
#define ENABLE_RGB_MATRIX_CYCLE_OUT_IN
#define ENABLE_RGB_MATRIX_CYCLE_OUT_IN_DUAL
#define ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
#define ENABLE_RGB_MATRIX_CYCLE_SPIRAL
#define ENABLE_RGB_MATRIX_DUAL_BEACON
#define ENABLE_RGB_MATRIX_RAINBOW_BEACON
#define ENABLE_RGB_MATRIX_RAINBOW_PINWHEELS
#define ENABLE_RGB_MATRIX_RAINDROPS
#define ENABLE_RGB_MATRIX_JELLYBEAN_RAINDROPS
#define ENABLE_RGB_MATRIX_HUE_BREATHING
#define ENABLE_RGB_MATRIX_HUE_PENDULUM
#define ENABLE_RGB_MATRIX_HUE_WAVE
#define ENABLE_RGB_MATRIX_PIXEL_FRACTAL
#define ENABLE_RGB_MATRIX_PIXEL_FLOW
#define ENABLE_RGB_MATRIX_PIXEL_RAIN

#define RGB_MATRIX_HUE_STEP 2
#define RGB_MATRIX_SAT_STEP 2
#define RGB_MATRIX_VAL_STEP 1
#define RGB_MATRIX_SPD_STEP 1

// --- Tap-hold / home row mods --------------------------------------------------
// These affect only the eight home-row mods on the Workman layer (_L4); see the
// comment above [_L4] in keymaps/default/keymap.c. No other key is a tap-hold key.
// ⚠️ PERMISSIVE_HOLD and HOLD_ON_OTHER_KEY_PRESS are config.h defines; in rules.mk
// they do nothing.

// Default hold threshold. The live value is a setting (HID cmd 44, base/tap_terms.h,
// get_tapping_term() in keys_com/tap_hold.c, which asserts it equals
// POLY_DEFAULT_TAPPING_TERM_MS).
#define TAPPING_TERM 200

// A tap-hold settles as held only when the next key is on the other half, so
// same-hand rolls type letters. Handedness: chordal_hold_handedness() in
// keys_com/tap_hold.c.
#define CHORDAL_HOLD

// Settle as held when another key is pressed and released inside the tapping term.
// CHORDAL_HOLD filters the same-hand rolls.
#define PERMISSIVE_HOLD

// Flow Tap: a mod-tap pressed within this many ms of the previous key is a tap.
// Default term; the live value is a setting (HID cmd 44, get_flow_tap_term()).
#define FLOW_TAP_TERM 150

// ⚠️ HOLD_ON_OTHER_KEY_PRESS is deliberately not defined: it turns fast rolls into
// modifier chords, which CHORDAL_HOLD and FLOW_TAP_TERM prevent.
