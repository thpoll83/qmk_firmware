// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "fonts/gfxfont.h"
// Glyph lookup and measurement (kdisp_gfx_glyph, kdisp_gfx_text_bbox_in); separate
// so it links on the host for tests.
#include "base/font_lookup.h"

#include <stdint.h>
#include <stdbool.h>

// The visible window of one keycap OLED, and its x in the scratch buffer.
#define SCREEN_WIDTH 72
#define SCREEN_HEIGHT 40
#define BUFFER_X 28

// The scratch buffer: 128x64 px (8 SSD1306 pages). The window is columns
// BUFFER_X..BUFFER_X+71 of pages 0..4; kdisp_send_window() sends only that, so ink
// in the slack is never shown.
// ⚠️ The slack is not symmetric: 28 px west, 28 east, 24 south, none north. So
// legend_plan_idle_travel may move a legend off any edge but the top: a negative y
// is outside the array and takes the per-pixel clipped draw path.
#define BUFFER_BYTE_VIS_WIDTH SCREEN_WIDTH
#define BUFFER_BYTE_VIS_HEIGHT 5
#define BUFFER_BYTE_WIDTH 128
#define BUFFER_BYTE_HEIGHT 8
#define BUFFER_PIXEL_WIDTH BUFFER_BYTE_WIDTH
#define BUFFER_PIXEL_HEIGHT (BUFFER_BYTE_HEIGHT * 8)

#define BUFFER_SLACK_N 0
#define BUFFER_SLACK_S (BUFFER_PIXEL_HEIGHT - SCREEN_HEIGHT)
#define BUFFER_SLACK_W BUFFER_X
#define BUFFER_SLACK_E (BUFFER_PIXEL_WIDTH - BUFFER_X - SCREEN_WIDTH)

// Courtyard radius (Chebyshev) cleared behind a glyph; `cy_radius` 0 disables it.
#define KDISP_CY_DEFAULT 3

int8_t kdisp_write_gfx_char(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t c, int8_t cy_radius);

// Pixel offset added to every following gfx-char/text draw (idle jitter). 0,0 = off.
void kdisp_set_draw_offset(int8_t ox, int8_t oy);

// Erase mode: following draws clear glyph pixels. Restore to false after the draw.
void kdisp_set_gfx_erase(bool erase);

// Lights only every other buffer row (half brightness). Restore with (false, 0).
// ⚠️ The gate is on absolute buffer y; `phase` (0..1) picks the rows. An
// anti-burn-in caller must roll the phase: the draw offset does not move the rows.
void kdisp_set_gfx_scanline(bool scanline, uint8_t phase);

// 2-on/2-off scanline, for large glyphs where 1-on/1-off flickers. `phase` 0..3.
// Restore with (false, 0).
void kdisp_set_gfx_scanline2(bool scanline, uint8_t phase);

// Glyph halved (2x2 OR) with its top-left at (x,y); no baseline align.
void kdisp_draw_glyph_half_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t c);

// Halved by decimation (one pixel per 2x2). Pick per glyph: _half_at keeps thin
// strokes but closes gaps (the Windows logo becomes a square); _thin_at keeps gaps
// but drops a 1 px stroke on an odd row/column (Alt keeps 54%, so it uses _half_at).
void kdisp_draw_glyph_thin_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t c);

// Rotates counter-clockwise by `step` (1..24) * 15 degrees, halves, plots at (x,y)
// like _half_at. The font pack has no diagonal arrow.
void kdisp_draw_glyph_rot_half_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch, uint8_t step);

// Glyph doubled (nearest) with its top-left at (x,y). For the A/R confirm prompt:
// the largest face is 27 px.
void kdisp_draw_glyph_double_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t c);

void kdisp_write_gfx_text(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, const uint32_t *text);

void kdisp_write_gfx_text_cy(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, const uint32_t *text, int8_t cy_radius);

// Leftmost / rightmost lit pixel of `text` relative to origin x, without drawing.
// Both 0 for blank text.
void kdisp_gfx_text_bounds(const GFXfont *const *fonts, font_count_t num_fonts, const uint32_t *text, int8_t *out_min, int8_t *out_max);

// Pixel box of `text` relative to origin x and the baseline, as
// kdisp_write_gfx_text_cy draws it. All 0 for blank text. Binds s_mid_font.
void kdisp_gfx_text_bbox(const GFXfont *const *fonts, font_count_t num_fonts, const uint32_t *text,
                         int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax);

// Absolute-buffer box if drawn at (origin_x, origin_y). Resolves MOVE and the
// composite ops, which the relative form cannot (font_lookup.h).
void kdisp_gfx_text_bbox_abs(const GFXfont *const *fonts, font_count_t num_fonts, int8_t origin_x, int8_t origin_y,
                             const uint32_t *text,
                             int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax);

// Text rotated -90° (bottom-to-top), centred vertically, baseline at x = col_x.
// `selected`: dark text on a filled bar.
void kdisp_write_gfx_vtext(const GFXfont *font, int8_t col_x, const uint32_t *text, bool selected);

void kdisp_write_base_char(int8_t x, int8_t y, char c);

void kdisp_draw_bitmap(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height);
// Every other row and column (25% of the pixels): a dimmed overlay icon (cmd 33).
void kdisp_draw_bitmap_dimmed(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height);

// Clears a dilated courtyard behind artwork. ⚠️ Match the variant to the draw call
// (a mismatch dilates a garbage mask):
//   _courtyard()          column-native page-format, pairs with kdisp_write_gfx_char
//   _rowmajor_courtyard() row-major MSB-first,       pairs with kdisp_draw_bitmap
void kdisp_clear_bitmap_courtyard(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height, int8_t radius);
void kdisp_clear_rowmajor_courtyard(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height, int8_t radius);

void kdisp_set_buffer(uint8_t vertical_pixel_row_of_8_pixels);

void kdisp_send_buffer(void);

void kdisp_send_window(void);

// Marks the panel of the next kdisp_send_window(), which then sends only the union
// of the previous and the new box. Untracked sends (idle, Eden, DOOM) send it whole.
void kdisp_track_panel(uint8_t idx);

// Next tracked send to each panel is full. Call at boot and when returning from an
// untracked mode (idle, Eden, DOOM).
void kdisp_invalidate_all_windows(void);

void kdisp_invert(bool invert);

void kdisp_scroll(bool activate);

void kdisp_scroll_modeh(bool left, uint8_t horizontal_speed_0to7);
void kdisp_scroll_modehv(bool left, uint8_t horizontal_speed_0to7, uint8_t vertical_offset_0to63);
void kdisp_scroll_vlines(uint8_t lines_0to63);

void kdisp_set_contrast(uint8_t contrast);

void kdisp_enable(bool enable);

void kdisp_hw_setup(void);

void kdisp_init(const int8_t num_shift_regs);

void kdisp_setup(bool turn_on);

uint8_t* get_scratch_buffer(void);

int16_t get_scratch_buffer_size(void);

void kdisp_fill_rect(int8_t x_start, int8_t y_start, int8_t width, int8_t height);
void kdisp_clear_rect(int8_t x_start, int8_t y_start, int8_t width, int8_t height);
// Halves the window's contents about its centre (2x2 OR).
void kdisp_zoom_half_window(void);
// True when the keycap window of the scratch buffer has no pixel set.
bool kdisp_window_is_blank(void);

void kdisp_draw_round_rect(int8_t x, int8_t y, int8_t width, int8_t height, int8_t r);
// Lock badge: solid when `border` is 0, else a ring that thick (same silhouette).
void kdisp_draw_badge_rect(int8_t x, int8_t y, int8_t width, int8_t height, int8_t r, int8_t border);

// Lock badge (HINT_BADGE, \x13): matches the ICON_CAPSLOCK_* / ICON_NUMLOCK_* glyphs
// (corner insets 2,1,0 px).
#define KDISP_BADGE_RADIUS 2
#define KDISP_BADGE_BORDER 2

// Tab chrome for the emoji and language layers: the selected-tab frame (3 px N/E/W,
// open at the bottom, chamfered top corners) and the underline of the others.
void kdisp_draw_tab_frame(void);
void kdisp_draw_tab_underline(void);

// Page-key legend: arrow, then "page/pages" (1-based) in HINT_MID, e.g. "▶ 3/9".
// Fits up to 19 pages with 2 px clear. "" when pages <= 1. Valid until the next call.
const uint32_t *kdisp_page_key_legend(uint32_t arrow, uint8_t page, uint8_t pages);

// Saturating narrow to int8_t: a sum of int8_t offsets can wrap and draw the art
// at a wrong place instead of clamped at the edge.
static inline int8_t kdisp_sat8(int16_t v) {
    return (int8_t)((v < -128) ? -128 : ((v > 127) ? 127 : v));
}

