/*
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

#include QMK_KEYBOARD_H
#include "quantum/keymap_introspection.h"

#include "fonts/gfxfont.h"

#include <stdint.h>
#include <stdbool.h>


struct display_info {
    uint8_t bitmask[NUM_SHIFT_REGISTERS];
};

#define BITMASK1(x) .bitmask = {~0, ~0, ~0, ~0, (uint8_t)(~(1<<x))}
#define BITMASK2(x) .bitmask = {~0, ~0, ~0, (uint8_t)(~(1<<x)), ~0}
#define BITMASK3(x) .bitmask = {~0, ~0, (uint8_t)(~(1<<x)), ~0, ~0}
#define BITMASK4(x) .bitmask = {~0, (uint8_t)(~(1<<x)), ~0, ~0, ~0}
#define BITMASK5(x) .bitmask = {(uint8_t)(~(1<<x)), ~0, ~0, ~0, ~0}

// Variant parameters consumed by the shared poly_keymap.c:
//   POLY_DISP_ROW_0 / _3 — which keycap display the row-0 / second-half scan starts on
//   POLY_SPLASH_*        — the right-half boot splash (left half is always "POLY"/"KYBD")
//   LATIN_PICKER_SLOTS   — variation keys on the Intl picker row (see _ADDLANG1)
#define POLY_DISP_ROW_0   BITMASK1(0)
#define POLY_DISP_ROW_3   BITMASK4(0)
// The function layer's F-row is ALIGNED at runtime to the active base layout's own
// number row (see fl_aligned_keycode() in poly_keymap.c). split72 only: split42's
// _FL top row carries the number row itself, so there is nothing to align there.
#define POLY_FL_ALIGN_FROW

#define POLY_SPLASH_R1    U"SPLIT"
#define POLY_SPLASH_R2    U" 7 2"
#define POLY_SPLASH_R2_ROW 3

// The picker row has 7 positions per half. The page arrows take the outer ends (as on
// the emoji and language layers), leaving 6 variation slots per block; see
// latin_page_count().
#define LATIN_PICKER_SLOTS 12

void invert_display(uint8_t r, uint8_t c, bool state);

const uint8_t* get_key_disp_bitmask(uint8_t index);

/*
 * True when a per-keycap OLED sits behind matrix (r,c). split72 has 74 keys and 72
 * OLEDs: (3,7) on the left and (8,0) on the right have no OLED and no RGB LED.
 * ⚠️ Call this before invert_display(); without it those keys select the chip of a
 * slot they do not own.
 */
bool key_has_display(uint8_t r, uint8_t c);

/*
 * The display index (0..39, = disp_row*8 + disp_col) behind matrix (r,c), or 255
 * when that position has no panel.
 *
 * ⚠️ Matrix and display index differ on the right half: rows 5..8 have no col-0 key,
 * so matrix col `c` is display col `c-1`. key_display[], SA_GEOM_RIGHT[] and the
 * dirty-window bboxes use display space. `LAYOUT_TO_INDEX(r, c)` does not fold, so
 * it addresses the wrong panel on the right half. This is the one fold;
 * invert_display() calls it.
 */
uint8_t key_display_index(uint8_t r, uint8_t c);

/*
 * Inverse of key_display_index(): display index `idx` on the left (`right == false`)
 * or right half -> matrix (row, col). Returns false for the phantom slot.
 * dev/tools/check_disp_index.py checks the round trip.
 */
bool display_index_to_matrix(bool right, uint8_t idx, uint8_t *row, uint8_t *col);

uint8_t get_disp_bitmask_size(void);

