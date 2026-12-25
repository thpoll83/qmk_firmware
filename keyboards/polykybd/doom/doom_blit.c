// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Keycap blitter: carve the 320x200 8bpp framebuffer into 72x40 keycap tiles,
// ordered-dither to 1bpp and push each over the shift-register + SPI path.
// Bayer, not Floyd-Steinberg: O(1) per pixel and no error propagation, so
// animated frames do not "crawl" (docs/archive/doom-feasibility.md, Challenge 1).
// Tiles are drawn in the visible window only, so kdisp_send_window() (360 B)
// replaces kdisp_send_buffer() (1024 B): ~2.9x less SPI per key.
#include QMK_KEYBOARD_H

#include "doom_blit.h"
#include "doom_mode.h"        // doom_shim_compose_begin/line (engine path)
#include "doom_arena.h"       // compose scratch carve
#include "doom_playpal_luma.h" // ESC-hint STCFN threshold (256 B, per-TU const)

#include "lib/split_link/side.h"            // is_left_side() (bottom-row viewport mapping)
#include "lib/split_link/bridge_helper.h"   // is_usb_host_side() (slave-left viewport shift)
#include "lib/drivers/disp_array.h"
#include "base/fontpack.h"   // g_all_fonts (HUD text keys)
#include "lib/drivers/shift_reg.h"

#include <string.h>

#ifdef POLYKYBD_DOOM

// 4x4 Bayer matrix scaled to 0..255 thresholds (index*16 + 8).
static const uint8_t BAYER4[4][4] = {
    {  8, 136,  40, 168},
    {200,  72, 232, 104},
    { 56, 184,  24, 152},
    {248, 120, 216,  88},
};

// SSD1306 page layout of the shared scratch buffer: 8 pages x 128 columns,
// byte = (y>>3)*stride + x, bit = y&7; the visible 72 px window starts at
// column BUFFER_X (see disp_array.c).
#define OLED_PAGES  (SCREEN_HEIGHT / 8)

// Viewport column -> display column, from the physical positions in
// keyboard.json / g_led_config. The viewport sits inward from the outer edge so
// the outer column(s) stay free for the vitals HUD (master) or the ESC/weapon pad
// (slave). The bottom row keeps raw matrix columns (split72.c invert_display
// shifts rows 5-8 only) and has a thumb-cluster gap.
// A 0xFF entry = physical gap: that canvas tile has no display.
static inline uint8_t view_to_disp_col(uint8_t view_row, uint8_t view_col) {
#if defined(KEYBOARD_polykybd_split72)
    // The inward shift depends on the ROLE:
    //  * left:  MASTER viewport cols 1-5 (col 0 = HUD); SLAVE cols 2-6 (0+1 = pad).
    //  * right: SLAVE cols 0-4 (5+6 = pad); MASTER cols 1-5 (col 6 = HUD), so no
    //    dark column between viewport and HUD.
    const bool master = is_usb_host_side();
    if (view_row == DOOM_VIEW_ROWS - 1) {
        static const uint8_t bottom_left_m[DOOM_VIEW_COLS]  = {1, 2, 3, 0xFF, 4};
        static const uint8_t bottom_left_s[DOOM_VIEW_COLS]  = {2, 3, 0xFF, 4, 0xFF};
        static const uint8_t bottom_right_m[DOOM_VIEW_COLS] = {3, 4, 0xFF, 5, 6};
        static const uint8_t bottom_right_s[DOOM_VIEW_COLS] = {2, 3, 0xFF, 4, 5};
        if (is_left_side()) {
            return master ? bottom_left_m[view_col] : bottom_left_s[view_col];
        }
        return master ? bottom_right_m[view_col] : bottom_right_s[view_col];
    }
    if (is_left_side()) {
        return (uint8_t)(view_col + (master ? 1 : 2));
    }
    return (uint8_t)(view_col + (master ? 1 : 0));
#endif
    return view_col;
}

// Select the keycap display at viewport (row, col); false when the slot does not
// exist on this variant (split42 has 24 slots, so the viewport maps only partly)
// or the cell is in the bottom row's thumb-cluster gap.
static inline bool select_display(uint8_t view_row, uint8_t view_col) {
    const uint8_t disp_col = view_to_disp_col(view_row, view_col);
    if (disp_col == 0xFF) {
        return false;
    }
    const uint8_t disp_idx = (uint8_t)LAYOUT_TO_INDEX(view_row, disp_col);
    if (disp_idx >= (uint8_t)(NUM_SHIFT_REGISTERS * 8)) {
        return false;
    }
    sr_shift_out_buffer_latch(get_key_disp_bitmask(disp_idx), get_disp_bitmask_size());
    return true;
}

// Placement-aware select for the IDDQD screensaver. `inset` < 0 = no placement,
// exactly select_display() (game/mirror path). `inset` 0..4 = anti-burn-in
// placement: the 5x4 block is drawn `row_off` rows lower and `inset` GRID columns
// inward.
//
// GRID columns run OUTER(0) -> INNER on both halves, but display columns do not:
// disp_col 0 is the OUTER edge on the left and the INNER edge on the right
// (invert_display's `c--` fold), and the bottom row is STAGGERED (gaps, and two
// stacked inner thumb keys). So this works in grid space and translates per half
// and row: upper rows have 7 real columns (grid 0..6; 7/8 are phantoms without an
// OLED); the bottom row maps grid -> display col with explicit GAPs and the thumbs
// at grid 7/8. The inset cycle covers every real display on the half.
static inline bool select_display_placed(uint8_t view_row, uint8_t view_col,
                                         uint8_t row_off, int8_t inset) {
    if (inset < 0) {
        return select_display(view_row, view_col);   // game/mirror: no placement
    }
    const uint8_t disp_row = (uint8_t)(view_row + row_off);
    const bool    left     = is_left_side();
    // Content must read LEFT->RIGHT on both halves. Grid runs outer->inner, so on the
    // RIGHT the view column is mirrored within the block (else the frame renders
    // column-reversed). The set of grid slots swept is unchanged.
    const uint8_t vc       = left ? view_col : (uint8_t)(DOOM_VIEW_COLS - 1 - view_col);
    const uint8_t grid     = (uint8_t)(vc + inset);         // 0..7, outer -> inner
    int16_t       disp_col;
    if (grid == 7) {
        // Innermost grid slot = the two STACKED thumb keys, both on the bottom
        // matrix row: the upper one renders the row-above band (disp_row 3), the
        // lower one the bottom band (disp_row 4). Inset 3 lights both.
        // (LEFT upper=col7/lower=col6; RIGHT upper=col0/lower=col1.)
        uint8_t tcol;
        if (disp_row == 3) {
            tcol = left ? 7 : 0;      // upper thumb
        } else if (disp_row == 4) {
            tcol = left ? 6 : 1;      // lower thumb
        } else {
            return false;             // nothing inboard of the upper rows on rows 0..2
        }
        const uint8_t ti = (uint8_t)LAYOUT_TO_INDEX(4, tcol);   // both live on disp_row 4
        if (ti >= (uint8_t)(NUM_SHIFT_REGISTERS * 8)) {
            return false;
        }
        sr_shift_out_buffer_latch(get_key_disp_bitmask(ti), get_disp_bitmask_size());
        return true;
    }
    if (grid > 7) {
        return false;
    }
    if (disp_row < 4) {
        // Upper rows: 7 real display columns (grid 0..6). Left counts up, right down.
        if (grid > 6) {
            return false;
        }
        disp_col = left ? (int16_t)grid : (int16_t)(6 - grid);
    } else {
        // Bottom row grid 0..6 is staggered: grid -> display col, GAP (0xFF) where
        // no key sits under that upper slot.
        static const uint8_t bottom_left[7]  = {0, 1, 2, 3, 0xFF, 4, 5};
        static const uint8_t bottom_right[7] = {7, 6, 5, 4, 0xFF, 3, 2};
        const uint8_t c = left ? bottom_left[grid] : bottom_right[grid];
        if (c == 0xFF) {
            return false;   // physical gap — no keycap under this grid slot
        }
        disp_col = (int16_t)c;
    }
    if (disp_col < 0 || disp_col >= MATRIX_COLS) {
        return false;   // never let LAYOUT_TO_INDEX wrap into the next keycap row
    }
    const uint8_t disp_idx = (uint8_t)LAYOUT_TO_INDEX(disp_row, (uint8_t)disp_col);
    if (disp_idx >= (uint8_t)(NUM_SHIFT_REGISTERS * 8)) {
        return false;
    }
    sr_shift_out_buffer_latch(get_key_disp_bitmask(disp_idx), get_disp_bitmask_size());
    return true;
}

void doom_blit_frame(const uint8_t *fb, uint16_t fb_rows, const uint8_t *luma256) {
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8; // controller bytes per page (128)

    for (uint8_t vr = 0; vr < DOOM_VIEW_ROWS; ++vr) {
        const uint16_t fy0 = (uint16_t)vr * SCREEN_HEIGHT;
        for (uint8_t vc = 0; vc < DOOM_VIEW_COLS; ++vc) {
            const int16_t fx0 = (int16_t)vc * SCREEN_WIDTH - DOOM_CANVAS_XOFF;

            if (!select_display(vr, vc)) {
                continue;
            }
            memset(buf, 0, (size_t)get_scratch_buffer_size());
            for (uint8_t page = 0; page < OLED_PAGES; ++page) {
                uint8_t       *dst = buf + (size_t)page * stride + BUFFER_X;
                const uint16_t fy  = fy0 + (uint16_t)page * 8;
                for (uint8_t x = 0; x < SCREEN_WIDTH; ++x) {
                    const int16_t fx = fx0 + x;
                    if (fx < 0 || fx >= DOOM_FB_WIDTH) {
                        continue; // 20 px canvas margin left/right of the frame
                    }
                    const uint8_t *src  = fb + (size_t)fy * DOOM_FB_WIDTH + fx;
                    uint8_t        bits = 0;
                    for (uint8_t bit = 0; bit < 8; ++bit) {
                        if (fy + bit >= fb_rows) {
                            break; // below the source frame: stays black
                        }
                        const uint8_t v = luma256[src[(size_t)bit * DOOM_FB_WIDTH]];
                        if (v > BAYER4[(fy + bit) & 3][fx & 3]) {
                            bits |= (uint8_t)(1u << bit);
                        }
                    }
                    dst[x] = bits;
                }
            }
            kdisp_send_window();
        }
    }
}

// Scanline-major engine path: canvas rows advance strictly 0..199 so the shim's
// sequential vpatch data offsets hold. Each composed 320 px line is dithered into
// 5 per-column band buffers (360 B tiles, carved from the arena next to the 320 B
// line; no spare .bss), and a finished 40-row band is pushed to its 5 keycaps.
void doom_blit_frame_engine(const uint8_t *luma256, bool skip_bottom_row, bool map_frame,
                            uint8_t place_row_off, int8_t place_col_inset) {
    uint8_t *scratch = doom_arena_at(DOOM_ARENA_COMPOSE_OFF);
    if (!scratch) {
        return;
    }
    uint8_t *line  = scratch;                     // 320 B, 8bpp PLAYPAL indices
    uint8_t *bands = scratch + DOOM_FB_WIDTH;     // 5 x (5 pages x 72 B) 1bpp tiles
    const uint16_t band_bytes = (uint16_t)(SCREEN_HEIGHT / 8) * SCREEN_WIDTH; // 360
    const uint8_t  view_rows  = skip_bottom_row ? DOOM_VIEW_ROWS - 1 : DOOM_VIEW_ROWS;
    const uint16_t total_rows = (uint16_t)view_rows * SCREEN_HEIGHT;

    doom_shim_compose_begin();
    for (uint8_t vr = 0; vr < view_rows; ++vr) {
        memset(bands, 0, (size_t)DOOM_VIEW_COLS * band_bytes);
        for (uint8_t ln = 0; ln < SCREEN_HEIGHT; ++ln) {
            const uint16_t y = (uint16_t)vr * SCREEN_HEIGHT + ln;
            doom_shim_compose_line(line, y);
            const uint16_t page_off = (uint16_t)(ln >> 3) * SCREEN_WIDTH;
            const uint8_t  bit      = (uint8_t)(1u << (ln & 7));
            for (uint8_t vc = 0; vc < DOOM_VIEW_COLS; ++vc) {
                uint8_t      *row = bands + (size_t)vc * band_bytes + page_off;
                const int16_t fx0 = (int16_t)vc * SCREEN_WIDTH - DOOM_CANVAS_XOFF;
                for (uint8_t x = 0; x < SCREEN_WIDTH; ++x) {
                    const int16_t fx = fx0 + x;
                    if (fx < 0 || fx >= DOOM_FB_WIDTH) {
                        continue; // canvas margin stays black
                    }
                    if (luma256[line[fx]] > BAYER4[y & 3][fx & 3]) {
                        row[x] |= bit;
                    }
                }
            }
            if (map_frame) {
                // 2 px frame around the blitted block, in display space, so it
                // hugs the visible key edges including the canvas margins.
                if (y <= 1 || y + 2 > total_rows) {
                    for (uint8_t vc = 0; vc < DOOM_VIEW_COLS; ++vc) {
                        uint8_t *row = bands + (size_t)vc * band_bytes + page_off;
                        for (uint8_t x = 0; x < SCREEN_WIDTH; ++x) {
                            row[x] |= bit;
                        }
                    }
                } else {
                    bands[page_off + 0] |= bit;
                    bands[page_off + 1] |= bit;
                    uint8_t *last = bands + (size_t)(DOOM_VIEW_COLS - 1) * band_bytes + page_off;
                    last[SCREEN_WIDTH - 2] |= bit;
                    last[SCREEN_WIDTH - 1] |= bit;
                }
            }
        }
        uint8_t      *buf    = get_scratch_buffer();
        const int16_t stride = get_scratch_buffer_size() / 8;
        for (uint8_t vc = 0; vc < DOOM_VIEW_COLS; ++vc) {
            if (!select_display_placed(vr, vc, place_row_off, place_col_inset)) {
                continue;
            }
            memset(buf, 0, (size_t)get_scratch_buffer_size());
            for (uint8_t page = 0; page < OLED_PAGES; ++page) {
                memcpy(buf + (size_t)page * stride + BUFFER_X,
                       bands + (size_t)vc * band_bytes + (size_t)page * SCREEN_WIDTH,
                       SCREEN_WIDTH);
            }
            kdisp_send_window();
        }
    }
}

// Select a display by raw DISPLAY coordinates (no viewport mapping), as the
// normal legend renderer does; the HUD is on the outer columns.
static bool select_display_raw(uint8_t row, uint8_t disp_col) {
    const uint8_t disp_idx = (uint8_t)LAYOUT_TO_INDEX(row, disp_col);
    if (disp_idx >= (uint8_t)(NUM_SHIFT_REGISTERS * 8)) {
        return false;
    }
    sr_shift_out_buffer_latch(get_key_disp_bitmask(disp_idx), get_disp_bitmask_size());
    return true;
}

// 10 px label font for the stat keys, defined via poly_keymap.c's inclusion of
// fonts/util_font.h (including the data header again would duplicate the arrays).
extern const GFXfont NotoSans_Regular_Mid_19px7b;
static const GFXfont *const hud_label_fonts[] = {&NotoSans_Regular_Mid_19px7b};

static int8_t center_x(const GFXfont *const *fonts, font_count_t n, const uint32_t *text) {
    int8_t gmin = 0, gmax = 0;
    kdisp_gfx_text_bounds(fonts, n, text, &gmin, &gmax);
    return (int8_t)(BUFFER_X + (SCREEN_WIDTH - (gmax - gmin)) / 2 - gmin);
}

// Word label in the game's small HUD font (STCFN, from the WHX), centred in the
// top band (rows 0..13, digits at 14+). Glyphs are upscaled 3:2 VERTICALLY only
// (7 px -> ~11 px) and thresholded at 64: taller text, same stroke width. False
// when a glyph is unavailable or the label does not fit; nothing is drawn then
// (sizes are probed first) and the caller uses the 10 px mid font.
static bool draw_hufont_label(const uint32_t *label, const uint8_t *luma256) {
    uint8_t chs[10];
    uint8_t n = 0;
    for (const uint32_t *c = label; *c; ++c) {
        uint32_t ch = *c;
        if (ch >= 'a' && ch <= 'z') {
            ch -= 32; // STCFN is uppercase-only
        }
        if (ch < 33 || ch > 95 || n >= (uint8_t)sizeof(chs)) {
            return false;
        }
        chs[n++] = (uint8_t)ch;
    }
    if (!n) {
        return false;
    }
    uint8_t  gw[10], gh[10];
    uint16_t total = 0;
    uint8_t  hmax  = 0;
    for (uint8_t i = 0; i < n; ++i) {
        if (!doom_shim_hufont_glyph(chs[i], NULL, &gw[i], &gh[i])) {
            return false;
        }
        total += (uint16_t)(gw[i] + 1); // 1 px letter spacing
        const uint8_t hout = (uint8_t)((gh[i] * 3 + 1) / 2);
        if (hout > hmax) hmax = hout;
    }
    total -= 1;
    if (total > SCREEN_WIDTH || hmax > 13) {
        return false;
    }
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    uint16_t      x      = (uint16_t)(BUFFER_X + (SCREEN_WIDTH - total) / 2);
    const uint8_t y0     = (uint8_t)((14 - hmax) / 2);
    uint8_t dec[DOOM_HUFONT_MAX_W * DOOM_HUFONT_MAX_H];
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t w = 0, h = 0;
        if (!doom_shim_hufont_glyph(chs[i], dec, &w, &h)) {
            return true; // half-drawn worst case; the next HUD pass repaints
        }
        const uint8_t hout = (uint8_t)((h * 3 + 1) / 2);
        for (uint8_t oy = 0; oy < hout; ++oy) {
            const uint8_t sy = (uint8_t)((uint16_t)oy * h / hout); // 3:2 NN
            for (uint8_t sx = 0; sx < w; ++sx) {
                if (luma256[dec[(size_t)sy * w + sx]] >= 64) {
                    const uint16_t X = x + sx;
                    const uint8_t  Y = (uint8_t)(y0 + oy);
                    buf[(size_t)(Y >> 3) * stride + X] |= (uint8_t)(1u << (Y & 7));
                }
            }
        }
        x += w + 1;
    }
    return true;
}

// One HU-font word at 2x, top-centred in the value band (rows 14..39), threshold
// 64: the ESC hint's "ESC". False when a glyph is unavailable.
static bool draw_hufont_word2x(const uint32_t *word, const uint8_t *luma256) {
    uint8_t chs[6];
    uint8_t n = 0;
    for (const uint32_t *c = word; *c; ++c) {
        uint32_t ch = *c;
        if (ch >= 'a' && ch <= 'z') {
            ch -= 32;
        }
        if (ch < 33 || ch > 95 || n >= (uint8_t)sizeof(chs)) {
            return false;
        }
        chs[n++] = (uint8_t)ch;
    }
    if (!n) {
        return false;
    }
    uint8_t  gw[6], gh[6];
    uint16_t total = 0;
    uint8_t  hmax  = 0;
    for (uint8_t i = 0; i < n; ++i) {
        if (!doom_shim_hufont_glyph(chs[i], NULL, &gw[i], &gh[i])) {
            return false;
        }
        total += (uint16_t)(2 * gw[i] + 2); // 2 px letter spacing at 2x
        if (2 * gh[i] > hmax) hmax = (uint8_t)(2 * gh[i]);
    }
    total -= 2;
    if (total > SCREEN_WIDTH || hmax > SCREEN_HEIGHT - 14) {
        return false;
    }
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    uint16_t      x      = (uint16_t)(BUFFER_X + (SCREEN_WIDTH - total) / 2);
    const uint8_t y0     = (uint8_t)(14 + (SCREEN_HEIGHT - 14 - hmax) / 2);
    uint8_t dec[DOOM_HUFONT_MAX_W * DOOM_HUFONT_MAX_H];
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t w = 0, h = 0;
        if (!doom_shim_hufont_glyph(chs[i], dec, &w, &h)) {
            return true; // half-drawn worst case; the caller restarts clean
        }
        for (uint8_t sy = 0; sy < h; ++sy) {
            for (uint8_t sx = 0; sx < w; ++sx) {
                if (luma256[dec[(size_t)sy * w + sx]] < 64) {
                    continue;
                }
                for (uint8_t d = 0; d < 2; ++d) {
                    const uint8_t Y = (uint8_t)(y0 + 2 * sy + d);
                    for (uint8_t e = 0; e < 2; ++e) {
                        const uint16_t X = (uint16_t)(x + 2 * sx + e);
                        buf[(size_t)(Y >> 3) * stride + X] |= (uint8_t)(1u << (Y & 7));
                    }
                }
            }
        }
        x += (uint16_t)(2 * w + 2);
    }
    return true;
}

// ESC exit-hint face, IDENTICAL on the master's HUD corner and the slave pad's
// corner: "hold" in the small HUD font on top, "ESC" at 2x below. Legacy font
// pair when the STCFN glyphs are unavailable (no WHX / engine down).
void doom_render_esc_key(void) {
    kdisp_set_buffer(0x00);
    if (draw_hufont_label(U"hold", DOOM_PLAYPAL_LUMA) &&
        draw_hufont_word2x(U"ESC", DOOM_PLAYPAL_LUMA)) {
        return;
    }
    kdisp_set_buffer(0x00); // half-drawn worst case: restart clean
    kdisp_write_gfx_text(hud_label_fonts, 1, center_x(hud_label_fonts, 1, U"hold"), 13, U"hold");
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count,
                         center_x(g_all_fonts, g_all_font_count, U"Esc"), 36, U"Esc");
}

void doom_blit_esc_key(uint8_t row, uint8_t disp_col) {
    if (!select_display_raw(row, disp_col)) {
        return;
    }
    doom_render_esc_key();
    kdisp_send_window();
}

// Vitals value in the game's tall red status-bar digits (STTNUM/STTMINUS from the
// WHX): word label on top (STCFN, mid-font fallback), digits centred below at
// native size, thresholded on saturation-floored luma so the red gradient renders
// solid. False when the glyphs are unavailable; nothing is drawn, and the caller
// uses doom_blit_stat_key with font digits.
bool doom_blit_stat_num_key(uint8_t row, uint8_t disp_col, const uint32_t *label,
                            int value, const uint8_t *luma256) {
    // Digits first — bail before touching the display on any decode problem.
    uint8_t glyphs[3];
    uint8_t n = 0;
    if (value < 0) {
        glyphs[n++] = DOOM_TALLNUM_MINUS;
    } else {
        if (value > 999) {
            value = 999;
        }
        if (value >= 100) glyphs[n++] = (uint8_t)(value / 100);
        if (value >= 10)  glyphs[n++] = (uint8_t)((value / 10) % 10);
        glyphs[n++] = (uint8_t)(value % 10);
    }
    uint8_t  gw[3], gh[3];
    uint16_t total = 0;
    uint8_t  hmax  = 0;
    for (uint8_t i = 0; i < n; ++i) {
        if (!doom_shim_tallnum_glyph(glyphs[i], NULL, &gw[i], &gh[i])) {
            return false;
        }
        total += gw[i];
        if (gh[i] > hmax) hmax = gh[i];
    }
    if (total > SCREEN_WIDTH || hmax > SCREEN_HEIGHT - 14) {
        return false;
    }
    if (!select_display_raw(row, disp_col)) {
        return true; // no such display — nothing to fall back to either
    }
    kdisp_set_buffer(0x00);
    if (!draw_hufont_label(label, luma256)) {
        kdisp_write_gfx_text(hud_label_fonts, 1, center_x(hud_label_fonts, 1, label), 13, label);
    }

    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    // Centre the digit run in the band below the label (rows 14..39).
    uint16_t      x  = (uint16_t)(BUFFER_X + (SCREEN_WIDTH - total) / 2);
    const uint8_t y0 = (uint8_t)(14 + (SCREEN_HEIGHT - 14 - hmax) / 2);
    uint8_t dec[DOOM_TALLNUM_MAX_W * DOOM_TALLNUM_MAX_H];
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t w = 0, h = 0;
        if (!doom_shim_tallnum_glyph(glyphs[i], dec, &w, &h)) {
            break; // half-drawn worst case; the next HUD pass repaints
        }
        // Baseline-align digits of differing heights (the minus is short).
        const uint8_t gy = (uint8_t)(y0 + hmax - h);
        for (uint8_t sy = 0; sy < h; ++sy) {
            for (uint8_t sx = 0; sx < w; ++sx) {
                // Threshold inside the digit gradient (luma 40..153): 96 was
                // patchy, 36 too thick; 64 drops only the darkest edge shades.
                if (luma256[dec[(size_t)sy * w + sx]] >= 64) {
                    const uint16_t X = x + sx;
                    const uint8_t  Y = (uint8_t)(gy + sy);
                    buf[(size_t)(Y >> 3) * stride + X] |= (uint8_t)(1u << (Y & 7));
                }
            }
        }
        x += w;
    }
    kdisp_send_window();
    return true;
}

void doom_blit_stat_key(uint8_t row, uint8_t disp_col, const uint32_t *label, const uint32_t *value) {
    if (!select_display_raw(row, disp_col)) {
        return;
    }
    kdisp_set_buffer(0x00);
    // Label in the 10 px mid font at y=13 (a glyph occupies ~[y-10, y]; y=10
    // clipped ascenders); value full-size at y=36 (33 overlapped the label).
    kdisp_write_gfx_text(hud_label_fonts, 1, center_x(hud_label_fonts, 1, label), 13, label);
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count,
                         center_x(g_all_fonts, g_all_font_count, value), 36, value);
    kdisp_send_window();
}

// Fire symbol for the slave pad's Ctrl keys (Ctrl = DOOM's fire): a reticle (2 px
// ring, four axis ticks, centre dot) drawn into the CURRENTLY selected display's
// buffer. The update_displays doom_ctl branch selects, clears and sends.
void doom_render_fire_key(void) {
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    const int16_t cx     = BUFFER_X + SCREEN_WIDTH / 2;
    const int16_t cy     = SCREEN_HEIGHT / 2;
    for (int8_t dy = -18; dy <= 18; ++dy) {
        const int16_t Y = (int16_t)(cy + dy);
        if (Y < 0 || Y >= SCREEN_HEIGHT) {
            continue;
        }
        const int16_t ay = (int16_t)(dy < 0 ? -dy : dy);
        for (int8_t dx = -18; dx <= 18; ++dx) {
            const int16_t X  = (int16_t)(cx + dx);
            const int16_t ax = (int16_t)(dx < 0 ? -dx : dx);
            const int16_t d2 = (int16_t)(dx * dx + dy * dy);
            const bool on = (d2 >= 11 * 11 && d2 <= 13 * 13) ||             // ring
                            (d2 <= 2 * 2) ||                                // centre dot
                            (ax <= 1 && ay >= 8 && ay <= 17) ||             // N/S ticks
                            (ay <= 1 && ax >= 8 && ax <= 17);               // E/W ticks
            if (on) {
                buf[(size_t)(Y >> 3) * stride + X] |= (uint8_t)(1u << (Y & 7));
            }
        }
    }
}

// Fire hint on the MASTER's own Ctrl key: the fire key the player presses is the
// left half's Ctrl, at the bottom of the master's outer HUD column, outside the
// viewport (the right half, usually the slave, has no Ctrl).
void doom_blit_fire_key(uint8_t row, uint8_t disp_col) {
    if (!select_display_raw(row, disp_col)) {
        return;
    }
    kdisp_set_buffer(0x00);
    doom_render_fire_key();
    kdisp_send_window();
}

// Use/open symbol for the pad's Space key (DOOM's use): a door leaf with a knob
// and a recessed panel; same contract as the fire reticle above.
void doom_render_use_key(void) {
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    const int16_t x0     = BUFFER_X + SCREEN_WIDTH / 2 - 13; // 26 x 34 leaf
    const int16_t y0     = 3;
    for (int16_t y = 0; y < 34; ++y) {
        for (int16_t x = 0; x < 26; ++x) {
            const bool edge  = x < 2 || x >= 24 || y < 2 || y >= 32;
            const bool knob  = x >= 19 && x <= 21 && y >= 16 && y <= 18;
            const bool panel = (x >= 5 && x <= 15 && y >= 5 && y <= 28) &&
                               (x == 5 || x == 15 || y == 5 || y == 28);
            if (edge || knob || panel) {
                const int16_t X = x0 + x;
                const int16_t Y = y0 + y;
                buf[(size_t)(Y >> 3) * stride + X] |= (uint8_t)(1u << (Y & 7));
            }
        }
    }
}

// Readable menu mirror on the slave viewport: rows 0-3 of the 5x5 block show the
// master's menu (items in the big menu font at 2x, skull on the selected row's
// first column). `full` repaints all 4x5 keys (snapshot changed); !full only
// column 0 (skull blink). Tiles come from the shim (this half's own WHX).
void doom_blit_menu(const uint8_t *luma256, bool skull_alt, bool full) {
    uint8_t       tile[(SCREEN_HEIGHT / 8) * SCREEN_WIDTH];
    uint8_t      *buf    = get_scratch_buffer();
    const int16_t stride = get_scratch_buffer_size() / 8;
    for (uint8_t vr = 0; vr < DOOM_VIEW_ROWS - 1; ++vr) {
        const uint8_t vc_end = full ? DOOM_VIEW_COLS : 1;
        for (uint8_t vc = 0; vc < vc_end; ++vc) {
            if (!doom_shim_menu_key_tile(vr, vc, tile, luma256, skull_alt)) {
                return; // menu just closed — the regular view resumes
            }
            if (!select_display(vr, vc)) {
                continue;
            }
            memset(buf, 0, (size_t)get_scratch_buffer_size());
            for (uint8_t page = 0; page < OLED_PAGES; ++page) {
                memcpy(buf + (size_t)page * stride + BUFFER_X,
                       tile + (size_t)page * SCREEN_WIDTH, SCREEN_WIDTH);
            }
            kdisp_send_window();
        }
    }
}

void doom_blit_blank_key(uint8_t row, uint8_t disp_col) {
    if (!select_display_raw(row, disp_col)) {
        return;
    }
    kdisp_set_buffer(0x00);
    kdisp_send_window();
}

void doom_blit_blank_all(void) {
    kdisp_set_buffer(0x00);
    for (uint8_t i = 0; i < (uint8_t)(NUM_SHIFT_REGISTERS * 8); ++i) {
        sr_shift_out_buffer_latch(get_key_disp_bitmask(i), get_disp_bitmask_size());
        kdisp_send_window();
    }
}

void doom_blit_invalidate_windows(void) {
    kdisp_invalidate_all_windows();
}

#endif // POLYKYBD_DOOM
