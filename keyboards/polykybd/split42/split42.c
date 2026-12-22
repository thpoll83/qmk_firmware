// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "split42.h"

#include "quantum.h"

#include "lib/split_link/side.h"
#include "base/com.h"
#include "lib/drivers/disp_array.h"
#include "lib/drivers/helpers.h"
#include "lib/drivers/spi_helper.h"
#include "lib/drivers/shift_reg.h"
#include "base/text_helper.h"

#include <string.h>

/*
 * key_display[] maps LAYOUT_TO_INDEX(r,c) = r*6 + c to the shift-register bitmask of
 * that key's OLED (CRKBD: 4 rows x 6 cols per side). Row n uses register n+1, bits
 * 0..5.
 * ⚠️ Keep the table 6 wide (one matrix row per line); split72's 8-wide layout would
 * shift every row after row 0 by 2.
 */
static const struct display_info key_display[] = {
        /* row 0 (idx  0.. 5) */ {BITMASK1(0)}, {BITMASK1(1)}, {BITMASK1(2)}, {BITMASK1(3)}, {BITMASK1(4)}, {BITMASK1(5)},
        /* row 1 (idx  6..11) */ {BITMASK2(0)}, {BITMASK2(1)}, {BITMASK2(2)}, {BITMASK2(3)}, {BITMASK2(4)}, {BITMASK2(5)},
        /* row 2 (idx 12..17) */ {BITMASK3(0)}, {BITMASK3(1)}, {BITMASK3(2)}, {BITMASK3(3)}, {BITMASK3(4)}, {BITMASK3(5)},
        /*
         * Thumbs (bench-verified on the left half): bit 6 of successive registers,
         * left to right. Left thumbs are cols 3..5; cols 0..2 are KC_NO on the left
         * and matter only for the right half, whose order is a guess.
         * ⚠️ Verify on a real right half.
         */
        /* idx 18-20 (RIGHT thumbs, cols 0-2) */ {BITMASK1(6)}, {BITMASK2(6)}, {BITMASK3(6)},
        /* idx 21-23 (LEFT  thumbs, cols 3-5) */ {BITMASK1(6)}, {BITMASK2(6)}, {BITMASK3(6)}
};

const uint8_t* get_key_disp_bitmask(uint8_t index) {
    return key_display[index].bitmask;
}

uint8_t get_disp_bitmask_size(void) {
    return sizeof(key_display->bitmask);
}

bool key_has_display(uint8_t r, uint8_t c) {
    // Every split42 key has an OLED; see the header. Parameters are unused.
    (void)r;
    (void)c;
    return true;
}

uint8_t key_display_index(uint8_t r, uint8_t c) {
    /* No right-half column fold here (see the header) — just the row fold. */
    r = r % MATRIX_ROWS_PER_SIDE;
    const uint8_t disp_idx = LAYOUT_TO_INDEX(r, c);
    const uint8_t table_size = (uint8_t)(sizeof(key_display) / sizeof(key_display[0]));
    return (disp_idx < table_size) ? disp_idx : 255;
}

bool display_index_to_matrix(bool right, uint8_t idx, uint8_t *row, uint8_t *col) {
    *row = (uint8_t)(idx / MATRIX_COLS + (right ? MATRIX_ROWS_PER_SIDE : 0));
    *col = (uint8_t)(idx % MATRIX_COLS);
    return (*row < MATRIX_ROWS) && (*col < MATRIX_COLS);
}

void invert_display(uint8_t r, uint8_t c, bool state) {
    /*
     * Symmetric CRKBD: no right-half column fold (unlike split72). Fold the row into
     * this half's 0..3 range and bound to the table size.
     */
    const uint8_t disp_idx = key_display_index(r, c);
    if (disp_idx == 255) return;
    const uint8_t* bitmask = get_key_disp_bitmask(disp_idx);
    sr_shift_out_buffer_latch(bitmask, sizeof(key_display->bitmask));

    kdisp_invert(state);
}

/* invert displays directly on key press/release (no split sync needed) */
extern matrix_row_t matrix[MATRIX_ROWS];
static matrix_row_t last_matrix[MATRIX_ROWS_PER_SIDE];

void matrix_scan_kb(void) {
    const uint8_t first = is_left_side() ? 0 : MATRIX_ROWS_PER_SIDE;
    bool changed = false;
    for (uint8_t r = first; r < first + MATRIX_ROWS_PER_SIDE; r++) {
        if (last_matrix[r - first] != matrix[r]) {
            changed = true;
            for (uint8_t c = 0; c < MATRIX_COLS; c++) {
                bool old     = ((last_matrix[r - first] >> c) & 1) == 1;
                bool current = ((matrix[r] >> c) & 1) == 1;
                if (!old && current) {
                    invert_display(r, c, true);
                } else if (old && !current) {
                    invert_display(r, c, false);
                }
            }
        }
    }
    if (changed) {
        memcpy(last_matrix, &matrix[first], sizeof(last_matrix));
    }
    matrix_scan_user();
}

void matrix_slave_scan_kb(void) {
    matrix_scan_kb();
}
