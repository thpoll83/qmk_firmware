// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Column-native (OLED page format) glyph decoding, shared by the blit loops in
// lib/drivers/disp_array.c and split42/status_oled.c.
// ⚠️ xOffset/yOffset are signed; pgm_read_byte() zero-extends, which turns a yOffset of
// -8 into 248. These accessors make the signedness hard to get wrong.
// `static inline` over pgm_read_*: same code as open-coded (checked with
// dev/tools/compare_codegen.py).

#include "fonts/gfxfont.h"

#include <stdint.h>
#include <stdbool.h>

#ifndef pgm_read_byte
#    include "progmem.h"
#endif

// --- metrics -------------------------------------------------------------

static inline uint8_t glyph_width(const GFXglyph *g) {
    return pgm_read_byte(&g->width);
}

static inline uint8_t glyph_height(const GFXglyph *g) {
    return pgm_read_byte(&g->height);
}

static inline uint8_t glyph_x_advance(const GFXglyph *g) {
    return pgm_read_byte(&g->xAdvance);
}

// ⚠️ SIGNED. xOffset/yOffset are int8_t in the GFX format and are routinely
// negative (every text glyph sits above the baseline, so yOffset < 0; the icons
// are -15/-16). Reading them through the raw pgm_read_byte() zero-extends and
// silently plots the glyph off-screen.
static inline int8_t glyph_x_offset(const GFXglyph *g) {
    return (int8_t)pgm_read_byte(&g->xOffset);
}

static inline int8_t glyph_y_offset(const GFXglyph *g) {
    return (int8_t)pgm_read_byte(&g->yOffset);
}

static inline uint32_t glyph_bitmap_offset(const GFXglyph *g) {
    return pgm_read_dword(&g->bitmapOffset);
}

// --- column-native bitmap ------------------------------------------------

// Page-bytes per COLUMN for a glyph of this height. The bitmap is column-native:
// one byte is 8 VERTICAL pixels, LSB = top of the page, so a glyph occupies
// width * col_bytes whole bytes. This is NOT the classic Adafruit row-major
// layout — a row-major reader produces garbage that looks like dither noise.
static inline uint8_t glyph_col_bytes(uint8_t height) {
    return (uint8_t)((height + 7u) >> 3);
}

// True when the pixel at (gx, gy) within the glyph is lit. `bitmap` is the font's
// bitmap base, `bo` the glyph's bitmapOffset, `col_bytes` the value above.
// The reference form; the row pair below is tested against it
// (`RowFormAgreesWithTheDirectForm`). The blit loops use the row pair, which keeps the
// loop-invariant half out of the inner loop.
// The scaling renderers in disp_array.c (_half_at, _double_at) still open-code the
// decode: routing them through these costs +18 and +2 instructions (measured with
// dev/tools/compare_codegen.py). Re-measure before changing that.
static inline bool glyph_pixel_lit(const uint8_t *bitmap, uint32_t bo, uint8_t col_bytes, uint16_t gx, uint16_t gy) {
    const uint8_t byte = pgm_read_byte(&bitmap[bo + (uint16_t)(gx * col_bytes) + (gy >> 3)]);
    return (byte & (uint8_t)(1u << (gy & 7u))) != 0u;
}

// Row-invariant halves of the lookup above, so a `for gy { for gx { } }` blit keeps
// the shape the compiler can hoist.
static inline uint32_t glyph_row_base(uint32_t bo, uint16_t gy) {
    return bo + (uint32_t)(gy >> 3);
}

static inline uint8_t glyph_row_mask(uint16_t gy) {
    return (uint8_t)(1u << (gy & 7u));
}

static inline bool glyph_row_pixel_lit(const uint8_t *bitmap, uint32_t row_base, uint8_t row_mask, uint8_t col_bytes, uint16_t gx) {
    return (pgm_read_byte(&bitmap[row_base + (uint16_t)(gx * col_bytes)]) & row_mask) != 0u;
}

static inline const uint8_t *font_bitmap(const GFXfont *f) {
    return (const uint8_t *)pgm_read_ptr(&f->bitmap);
}

static inline uint8_t font_y_advance(const GFXfont *f) {
    return pgm_read_byte(&f->yAdvance);
}
