// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Pure font lookup + legend measurement — no display, no SPI, no quantum.h, so the
// glyph resolver and the display-list bounding-box interpreter are unit-tested on the
// host. disp_array.h re-exports this header.
#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "fonts/gfxfont.h"

// A count of fonts in a font list. 16 bits: g_all_fonts holds up to FONTPACK_MAX_FONTS
// pack fonts plus the resident ones (base/fontpack.h), which is more than 255.
typedef uint16_t font_count_t;

// Host-built tests have no AVR/ARM progmem macros; QMK's progmem.h maps the
// accessors to plain reads there. Firmware builds get them from quantum.h before
// this header is reached (same pattern as glyph_meta.h).
#ifndef pgm_read_byte
#    include "progmem.h"
#endif

// The Adafruit-GFX originals carried an #ifdef __AVR__ pointer-punning branch
// here; this firmware only ever targets the RP2040 (and the host test harness),
// where program memory is addressed like any other, so the accessors are the
// plain reads the non-AVR branch always compiled to.
static inline GFXglyph *pgm_read_glyph_ptr(const GFXfont *font, uint32_t c) {
    return font->glyph + c;
}

static inline uint8_t *pgm_read_bitmap_ptr(const GFXfont *font) {
    return font->bitmap;
}

// Floor division by two. Glyph offsets are negative (above the baseline) and C
// truncates toward zero, which would round those the wrong way and put a lowercase
// glyph 1px off its run's baseline. Written out rather than `>> 1` because a right
// shift of a negative value is only arithmetic by implementation guarantee.
static inline int16_t glyph_half_floor(int16_t v) {
    return (int16_t)((v >= 0) ? (v / 2) : -((int16_t)(((-v) + 1) / 2)));
}

// Floor of v * 3/4, for HINT_3Q (\x1B): the same rounding rule as glyph_half_floor,
// so a negative offset (above the baseline) rounds away from zero.
static inline int16_t glyph_3q_floor(int16_t v) {
    const int16_t t = (int16_t)(v * 3);
    return (int16_t)((t >= 0) ? (t / 4) : -((int16_t)(((-t) + 3) / 4)));
}

// The size of a w-pixel run at 3/4 scale: source pixel s lands on floor(3s/4).
static inline int16_t glyph_3q_extent(int16_t w) {
    return (w > 0) ? (int16_t)(((w - 1) * 3) / 4 + 1) : 0;
}

// Locate the glyph for codepoint `ch` in a font set, front to back, skipping empty
// (0x0) gap glyphs, like the renderer. Returns NULL when no font covers `ch` (no '!'
// fallback). out_font (if not NULL) gets the owning font: the single-font baseline
// paths draw through it alone, because kdisp_write_gfx_char aligns every glyph to
// fonts[0]->yAdvance.
const GFXglyph *kdisp_gfx_glyph_font(const GFXfont *const *fonts, font_count_t num_fonts, uint32_t ch, const GFXfont **out_font);

static inline const GFXglyph *kdisp_gfx_glyph(const GFXfont *const *fonts, font_count_t num_fonts, uint32_t ch) {
    return kdisp_gfx_glyph_font(fonts, num_fonts, ch, NULL);
}

// Brackets are drawn mirrored: ( for ). On while a legend of a right-to-left language is
// measured and drawn (lang_is_rtl()), off again after it. It applies to every lookup here,
// so the bounding box and the pixels agree.
void kdisp_set_mirror_brackets(bool on);

// The character that is drawn for `ch`: another one only for a mirrored bracket. ⚠️ A function
// that searches the fonts itself, as kdisp_write_gfx_char() does, must call it.
uint32_t kdisp_drawn_char(uint32_t ch);

// The hint face: a glyph drawn at the size of a HINT_SMALL run, stored at
// KDISP_HINT_FACE_BASE + ch (fonts/fonts.yaml, the _*Hint_ fonts). Returns the glyph a
// SMALL run draws for `ch`. *out_native is true for a hint-face glyph, which is drawn
// pixel for pixel, and false for the full-size glyph, which is cut to half. A font pack
// without the hint face gives the full-size glyph, and so does `cut` (HINT_CUT, \x1C).
#define KDISP_HINT_FACE_BASE 0xD0000u
const GFXglyph *kdisp_gfx_small_glyph(const GFXfont *const *fonts, font_count_t num_fonts, uint32_t ch, bool cut, const GFXfont **out_font, bool *out_native);

// The display-list bounding box with the HINT_MID face pool passed explicitly:
// mid_font/mid_count is the single-font array \x16 switches to, per glyph, with
// fallback to the caller's pool; NULL/0 = no mid face. disp_array.c's
// kdisp_gfx_text_bbox binds the resident mid face.
// Mirrors the draw's cursor rules, op-argument consumption and per-glyph yAdvance
// shift. A MOVE (\x0E) is unknowable here: its arguments are consumed, the move is
// ignored. Empty / whitespace-only input reports all-zero.
void kdisp_gfx_text_bbox_in(const GFXfont *const *fonts, font_count_t num_fonts, const GFXfont *const *mid_font, font_count_t mid_count, const uint32_t *text, int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax);

// The geometry of kdisp_draw_glyph_rot_half_at(): a `w` x `h` glyph (plotted size)
// rotated counter-clockwise by `step` * 15 degrees and then halved, as the rotated frame
// the drawer inverse-maps through, in 8.8 fixed point.
// ⚠️ Here, not in the drawer, because the bounding box needs the same numbers; a box
// that disagrees with the pixels makes the idle jitter clip the legend.
typedef struct {
    int32_t ct, st;   // cos / sin of the applied angle
    int32_t cx, cy;   // centre of the source box
    int32_t x0, y0;   // origin of the rotated frame
    int16_t w, h;     // plotted (downscaled) output size, in pixels
    uint8_t n;        // the downscale: 2 (half) for steps 1..24, 3 (third) for 25..48
} kdisp_rot_half_t;

// The ROT op's argument carries the scale as well as the angle: steps 1..24 turn by
// step*15 degrees and halve; steps 25..48 turn by (step-24)*15 degrees and draw at one
// third (the context-menu pointer). One op and one geometry function for the drawer
// and both bounding boxes.
#define KDISP_ROT_THIRD_STEP 24u

void kdisp_gfx_rot_half_extent(int16_t w, int16_t h, uint8_t step, kdisp_rot_half_t *out);

// The absolute sibling of kdisp_gfx_text_bbox_in: the box the same display list inks
// when drawn at (origin_x, origin_y), in buffer coordinates. Knowing the origin, it
// resolves a MOVE (\x0E) and measures the composite ops (\x0F HALF, \x11 THIN, \x15 ROT,
// \x13 BADGE, \x12 FRAME), which the relative form skips. The idle jitter measures with
// this, because it moves the whole legend.
void kdisp_gfx_text_bbox_abs_in(const GFXfont *const *fonts, font_count_t num_fonts, const GFXfont *const *mid_font, font_count_t mid_count, const uint32_t *text, int8_t origin_x, int8_t origin_y, int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax);
