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
    uint8_t bitmask[NUM_SHIFT_REGISTERS];  /* split42: 3 shift registers (vs split72's 5) */
};

/*
 * BITMASK macros select one keycap display by pulling one shift-register output low.
 * bitmask[0] is the byte shifted in last, as in split72.
 */
#define BITMASK1(x) .bitmask = {~0, ~0, (uint8_t)(~(1<<(x)))}
#define BITMASK2(x) .bitmask = {~0, (uint8_t)(~(1<<(x))), ~0}
#define BITMASK3(x) .bitmask = {(uint8_t)(~(1<<(x))), ~0, ~0}

// Variant parameters consumed by the shared poly_keymap.c:
//   POLY_DISP_ROW_0 / _3 — unused here (table mode), kept for the shared declarations.
//   POLY_SPLASH_*        — the right-half boot splash (128x32 status OLED, 2 rows).
//
// The 6 columns use only the low 6 bits of each register, so the split72-style walk
// would misalign every row. POLY_DISP_SELECT_BY_TABLE makes the shared scans select
// each key from key_display[], the same table keypress-invert uses.
// ⚠️ The thumb entries in key_display[] (split42.c) are not verified on a right half.
#define POLY_DISP_SELECT_BY_TABLE 1
#define POLY_DISP_ROW_0    BITMASK1(0)
#define POLY_DISP_ROW_3    BITMASK3(2)
#define POLY_SPLASH_R1     U"SPLIT"
#define POLY_SPLASH_R2     U" 4 2"
#define POLY_SPLASH_R2_ROW 2

// The picker row has 6 positions per half. The page arrows take the outer ends,
// leaving 5 variation slots per block. The stored pick is an absolute variation index,
// so it survives moving between the models.
#define LATIN_PICKER_SLOTS 10

// Board name in the GET_ID (cmd 6) string. hid_com.c falls back to "Split72".
#define POLY_KB_NAME "Split42"

void invert_display(uint8_t r, uint8_t c, bool state);

/*
 * The display index behind matrix (r,c), or 255 when there is no panel. No column
 * fold here (see split72.h); only the row offset.
 */
uint8_t key_display_index(uint8_t r, uint8_t c);

/* Inverse of key_display_index(); only the row offset. */
bool display_index_to_matrix(bool right, uint8_t idx, uint8_t *row, uint8_t *col);

const uint8_t* get_key_disp_bitmask(uint8_t index);

/*
 * True when a per-keycap OLED sits behind matrix (r,c): always true on split42. The
 * shared call sites need it for split72.
 */
bool key_has_display(uint8_t r, uint8_t c);

uint8_t get_disp_bitmask_size(void);
