// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "disp_array.h"
#include "base/glyph_meta.h"
#include <string.h>

//#include "polykybd.h"
#include "helpers.h"
#include "spi_helper.h"
#include "shift_reg.h"
#include "spi_master.h"

#include "fonts/base_font.h"
#include "base/com.h"

// HINT_MID (\x16) draws the rest of the string in this 19px UI face, which is not
// in g_all_fonts (no codepoint reaches it).
// ⚠️ A single-font array: kdisp_write_gfx_char aligns by
// `font->yAdvance - fonts[0]->yAdvance`, which is then 0. ASCII only; other glyphs
// fall back to the caller's pool per glyph (the default: case).
extern const GFXfont NotoSans_Regular_Mid_19px7b;
static const GFXfont *const s_mid_font[] = { &NotoSans_Regular_Mid_19px7b };

#define SSD1306_MEMORYMODE 0x20           ///< See datasheet
#define SSD1306_COLUMNADDR 0x21           ///< See datasheet
#define SSD1306_PAGEADDR 0x22             ///< See datasheet
#define SSD1306_SETCONTRAST 0x81          ///< See datasheet
#define SSD1306_CHARGEPUMP 0x8D           ///< See datasheet
#define SSD1306_SEGREMAP 0xA0             ///< See datasheet
#define SSD1306_DISPLAYALLON_RESUME 0xA4  ///< See datasheet
#define SSD1306_DISPLAYALLON 0xA5         ///< Not currently used
#define SSD1306_NORMALDISPLAY 0xA6        ///< See datasheet
#define SSD1306_INVERTDISPLAY 0xA7        ///< See datasheet
#define SSD1306_SETMULTIPLEX 0xA8         ///< See datasheet
#define SSD1306_DISPLAYOFF 0xAE           ///< See datasheet
#define SSD1306_DISPLAYON 0xAF            ///< See datasheet
#define SSD1306_COMSCANINC 0xC0           ///< Not currently used
#define SSD1306_COMSCANDEC 0xC8           ///< See datasheet
#define SSD1306_SETDISPLAYOFFSET 0xD3     ///< See datasheet
#define SSD1306_SETDISPLAYCLOCKDIV 0xD5   ///< See datasheet
#define SSD1306_SETPRECHARGE 0xD9         ///< See datasheet
#define SSD1306_SETCOMPINS 0xDA           ///< See datasheet
#define SSD1306_SETVCOMDETECT 0xDB        ///< See datasheet

#define SSD1306_SETLOWCOLUMN 0x00   ///< Not currently used
#define SSD1306_SETHIGHCOLUMN 0x10  ///< Not currently used
#define SSD1306_SETSTARTLINE 0x40   ///< See datasheet

#define SSD1306_RIGHT_HORIZONTAL_SCROLL 0x26              ///< Init rt scroll
#define SSD1306_LEFT_HORIZONTAL_SCROLL 0x27               ///< Init left scroll
#define SSD1306_VERTICAL_AND_RIGHT_HORIZONTAL_SCROLL 0x29 ///< Init diag scroll
#define SSD1306_VERTICAL_AND_LEFT_HORIZONTAL_SCROLL 0x2A  ///< Init diag scroll
#define SSD1306_DEACTIVATE_SCROLL 0x2E                    ///< Stop scroll
#define SSD1306_ACTIVATE_SCROLL 0x2F                      ///< Start scroll
#define SSD1306_SET_VERTICAL_SCROLL_AREA 0xA3             ///< Set scroll range

#define SPI_MODE 3


#define GET_BUFFER_OFFSET(x, y) (((y) >> 3) * BUFFER_BYTE_WIDTH + (x))
#define WITHIN_BUFFER(x, y) ((x)>=0 && (y)>=0 && GET_BUFFER_OFFSET(x, y) < BUFFER_BYTE_WIDTH * BUFFER_BYTE_HEIGHT)
#define SET_PIXEL(x, y) scratch_buffer[GET_BUFFER_OFFSET(x, y)] |= (1 << ((y)&0x7))
#define CLEAR_PIXEL(x, y) scratch_buffer[GET_BUFFER_OFFSET(x, y)] &= ~(1 << ((y)&0x7))
#define SET_PIXEL_CLIPPED(x, y) if(WITHIN_BUFFER(x, y)) { SET_PIXEL(x, y); }
#define CLEAR_PIXEL_CLIPPED(x, y) if(WITHIN_BUFFER(x, y)) { CLEAR_PIXEL(x, y); }
#define COPY_TO_BUFFER_XY(unint16X, uint16Y, srcBuffer, numBytes) memcpy_P(&scratch_buffer[GET_BUFFER_OFFSET((unint16X), (uint16Y))], (srcBuffer), (numBytes))


uint8_t scratch_buffer[BUFFER_BYTE_WIDTH * BUFFER_BYTE_HEIGHT];

// Offset for every gfx draw; non-zero only during an idle jitter redraw.
static int8_t s_draw_ox = 0;
static int8_t s_draw_oy = 0;

void kdisp_set_draw_offset(int8_t ox, int8_t oy) {
    s_draw_ox = ox;
    s_draw_oy = oy;
}

// Erase mode: glyph pixels clear the buffer. Restore to false after the draw.
static bool s_gfx_erase = false;

void kdisp_set_gfx_erase(bool erase) {
    s_gfx_erase = erase;
}

// Scanline dimming: 0 off, 1 fine (1-on/1-off), 2 coarse (2-on/2-off). Gated on
// absolute buffer y. Restore to 0 after the draw.
static uint8_t s_gfx_scanline = 0;

// Band alignment: 0..1 fine, 0..3 coarse. ⚠️ Anti-burn-in: rolling the phase is the
// only thing that moves the lit panel rows (the draw offset moves only the glyph).
static uint8_t s_gfx_scanline_phase = 0;

static inline bool scanline_skip_row(int abs_y) {
    const int y = abs_y + (int)s_gfx_scanline_phase;
    switch (s_gfx_scanline) {
        case 1:  return (y & 1);   // 1-on/1-off: phase 0 skips odd rows, 1 skips even
        case 2:  return (y & 2);   // 2-on/2-off: phase 0..3 = four band alignments
        default: return false;
    }
}

// `phase` is a parameter so no caller enables the mode without choosing it.
void kdisp_set_gfx_scanline(bool scanline, uint8_t phase) {
    s_gfx_scanline       = scanline ? 1 : 0;
    s_gfx_scanline_phase = scanline ? (uint8_t)(phase & 1u) : 0;
}

void kdisp_set_gfx_scanline2(bool scanline, uint8_t phase) {
    s_gfx_scanline       = scanline ? 2 : 0;
    s_gfx_scanline_phase = scanline ? (uint8_t)(phase & 3u) : 0;
}

// Plots one ink pixel with the erase and scanline modes. ⚠️ Every glyph and composite
// op (\x0F, \x11, \x15, \x13, \x12) must plot through here. Not in SET_PIXEL_CLIPPED:
// fills and bitmap blits ignore the modes.
static inline void kdisp_plot_ink(int x, int y) {
    if (s_gfx_erase) {
        CLEAR_PIXEL_CLIPPED(x, y);
    } else if (!scanline_skip_row(y)) {
        SET_PIXEL_CLIPPED(x, y);
    }
}

// Glyph bitmaps are column-native (OLED page format, gfxfont.h), so whole bytes are
// blitted from flash. Lookup and bounding box: base/font_lookup.c (unit-tested).

uint8_t* get_scratch_buffer(void) {
    return scratch_buffer;
}

int16_t get_scratch_buffer_size(void) {
    return BUFFER_BYTE_WIDTH * BUFFER_BYTE_HEIGHT;
}

// Body of _half_at (any_of_block = true) and _thin_at (false). always_inline with a
// constant argument, so the branch is removed at compile time.
static inline void __attribute__((always_inline))
draw_glyph_halved_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch, bool any_of_block) {
    const GFXfont *font = NULL;
    const GFXglyph *glyph = kdisp_gfx_glyph_font(fonts, num_fonts, ch, &font);
    if (glyph == NULL || font == NULL) return;
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);
    uint32_t bo = glyph_bitmap_offset(glyph);
    int16_t w = glyph_width(glyph);
    int16_t h = glyph_height(glyph);
    // Round up to keep an odd trailing column/row; the bounds check below guards it.
    int16_t hw = (w + 1) / 2, hh = (h + 1) / 2;
    const uint8_t cb = glyph_col_bytes((uint8_t)h);   // column-major page-bytes per column
    for (int16_t dy = 0; dy < hh; ++dy) {
        for (int16_t dx = 0; dx < hw; ++dx) {
            bool lit = false;
            if (any_of_block) {
                for (int16_t oy = 0; oy < 2 && !lit; ++oy) {
                    for (int16_t ox = 0; ox < 2; ++ox) {
                        int16_t sx = dx * 2 + ox, sy = dy * 2 + oy;
                        if (sx >= w || sy >= h) continue;
                        // Column-major (OLED page) source read: byte holds 8 vertical px.
                        uint8_t byte = pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]);
                        if (byte & (1u << (sy & 7))) { lit = true; break; }
                    }
                }
            } else {
                // Top-left pixel; (hw-1)*2 <= w-1, so no bounds check.
                const int16_t sx = dx * 2, sy = dy * 2;
                uint8_t byte = pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]);
                if (byte & (1u << (sy & 7))) { lit = true; }
            }
            if (lit) { kdisp_plot_ink(x + dx, y + dy); }
        }
    }
}

void kdisp_draw_glyph_half_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch) {
    draw_glyph_halved_at(fonts, num_fonts, x, y, ch, true);
}

void kdisp_draw_glyph_thin_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch) {
    draw_glyph_halved_at(fonts, num_fonts, x, y, ch, false);
}

// ⚠️ Rotates at full resolution, then halves: halving first breaks the edges. Each
// output pixel inverse-maps its four source positions, so nothing is buffered. The
// frame comes from kdisp_gfx_rot_half_extent() (font_lookup.c).
void kdisp_draw_glyph_rot_half_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch, uint8_t step) {
    const GFXfont  *font  = NULL;
    const GFXglyph *glyph = kdisp_gfx_glyph_font(fonts, num_fonts, ch, &font);
    if (glyph == NULL || font == NULL) return;
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);
    const uint32_t bo = glyph_bitmap_offset(glyph);
    const int16_t  w  = glyph_width(glyph);
    const int16_t  h  = glyph_height(glyph);
    if (w <= 0 || h <= 0) return;
    const uint8_t cb = glyph_col_bytes((uint8_t)h);

    // From font_lookup.c, so the bounding box measures exactly what is plotted.
    kdisp_rot_half_t rot;
    kdisp_gfx_rot_half_extent(w, h, step, &rot);
    const int32_t ct = rot.ct, st = rot.st;
    const int32_t cx = rot.cx, cy = rot.cy;
    const int32_t x0 = rot.x0, y0 = rot.y0;
    const int16_t hw = rot.w, hh = rot.h;
    const uint8_t n = rot.n;   // 2 = half, 3 = third (see KDISP_ROT_THIRD_STEP)

    for (int16_t dy = 0; dy < hh; ++dy) {
        for (int16_t dx = 0; dx < hw; ++dx) {
            bool lit = false;
            for (uint8_t o = 0; o < n * n && !lit; ++o) {
                // Centre-relative, so the inverse is a pure rotation.
                const int32_t fx = (((int32_t)(dx * n + (o % n))) << 8) + x0;
                const int32_t fy = (((int32_t)(dy * n + (o / n))) << 8) + y0;
                const int32_t sx = ((fx * ct + fy * st) >> 8) + cx;
                const int32_t sy = ((-fx * st + fy * ct) >> 8) + cy;
                // Round before narrowing.
                const int32_t ix = (sx + 128) >> 8;
                const int32_t iy = (sy + 128) >> 8;
                if (ix < 0 || ix >= w || iy < 0 || iy >= h) continue;
                const uint8_t byte = pgm_read_byte(&bitmap[bo + (uint16_t)ix * cb + (iy >> 3)]);
                if (byte & (1u << (iy & 7))) lit = true;
            }
            if (lit) { kdisp_plot_ink(x + dx, y + dy); }
        }
    }
}

void kdisp_draw_glyph_double_at(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch) {
    const GFXfont *font = NULL;
    const GFXglyph *glyph = kdisp_gfx_glyph_font(fonts, num_fonts, ch, &font);
    if (glyph == NULL || font == NULL) return;
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);
    uint32_t bo = glyph_bitmap_offset(glyph);
    int16_t  w  = glyph_width(glyph);
    int16_t  h  = glyph_height(glyph);
    const uint8_t cb = glyph_col_bytes((uint8_t)h);   // column-major page-bytes per column
    for (int16_t sx = 0; sx < w; ++sx) {
        for (int16_t sy = 0; sy < h; ++sy) {
            uint8_t byte = pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]);
            if (!(byte & (1u << (sy & 7)))) continue;
            kdisp_plot_ink(x + sx * 2,     y + sy * 2);
            kdisp_plot_ink(x + sx * 2 + 1, y + sy * 2);
            kdisp_plot_ink(x + sx * 2,     y + sy * 2 + 1);
            kdisp_plot_ink(x + sx * 2 + 1, y + sy * 2 + 1);
        }
    }
}


void kdisp_fill_rect(int8_t x_start, int8_t y_start, int8_t width, int8_t height) {
    for (int x = x_start; x < (x_start + width); ++x) {
        for (int y = y_start; y < (y_start + height); ++y) {
            SET_PIXEL_CLIPPED(x, y);
        }
    }
}

// Plain memsets in page format: the north band first (page 0, 0x07), then the rails
// (0xFF), which overwrite it at the corners. Draw onto a cleared buffer, glyph after.
void kdisp_draw_tab_frame(void) {
    const uint8_t xw = BUFFER_X;                     // west rail columns: xw .. xw+2
    const uint8_t xe = BUFFER_X + SCREEN_WIDTH - 3;  // east rail columns: xe .. xe+2
    memset(&scratch_buffer[BUFFER_X], 0x07, SCREEN_WIDTH);   // north band, page 0 rows 0..2
    for (uint8_t p = 0; p < BUFFER_BYTE_VIS_HEIGHT; ++p) {
        memset(&scratch_buffer[p * BUFFER_BYTE_WIDTH + xw], 0xFF, 3);
        memset(&scratch_buffer[p * BUFFER_BYTE_WIDTH + xe], 0xFF, 3);
    }
    CLEAR_PIXEL(BUFFER_X,     0); CLEAR_PIXEL(BUFFER_X + 1, 0); CLEAR_PIXEL(BUFFER_X,     1);
    CLEAR_PIXEL(BUFFER_X + SCREEN_WIDTH - 1, 0); CLEAR_PIXEL(BUFFER_X + SCREEN_WIDTH - 2, 0);
    CLEAR_PIXEL(BUFFER_X + SCREEN_WIDTH - 1, 1);
}

void kdisp_draw_tab_underline(void) {
    const uint8_t p = (SCREEN_HEIGHT - 3) >> 3;   // page holding rows 37..39
    for (uint8_t x = BUFFER_X; x < BUFFER_X + SCREEN_WIDTH; ++x) {
        scratch_buffer[p * BUFFER_BYTE_WIDTH + x] |= 0xE0;   // rows 37..39
    }
}

// \x06 moves the cursor 2 px right, \x16 is HINT_MID (lang/named_glyphs.h).
const uint32_t *kdisp_page_key_legend(uint32_t arrow, uint8_t page, uint8_t pages) {
    // nudge, arrow, MID, 3 nudges, up to "255/255", NUL
    static uint32_t buf[1 + 1 + 1 + 3 + 7 + 1];
    if (pages <= 1) {
        buf[0] = 0;
        return buf;
    }
    uint8_t n = 0;
    buf[n++] = U'\x06';
    buf[n++] = arrow;
    buf[n++] = U'\x16';
    buf[n++] = U'\x06';
    buf[n++] = U'\x06';
    buf[n++] = U'\x06';
    const uint8_t vals[2] = {(uint8_t)(page + 1), pages};
    for (uint8_t k = 0; k < 2; ++k) {
        if (k) buf[n++] = U'/';
        const uint8_t v = vals[k];
        if (v >= 100) buf[n++] = U'0' + v / 100;
        if (v >= 10) buf[n++] = U'0' + (v / 10) % 10;
        buf[n++] = U'0' + v % 10;
    }
    buf[n] = 0;
    return buf;
}

// For the menu cascade's zoom-in (features/anim/menu_cascade.c).
void kdisp_zoom_half_window(void) {
    enum { HW = SCREEN_WIDTH / 2, HH = SCREEN_HEIGHT / 2, HP = (HH + 7) / 8 };
    uint8_t half[HP][HW];
    memset(half, 0, sizeof(half));
    for (int y = 0; y < HH; ++y) {
        for (int x = 0; x < HW; ++x) {
            const int sx = BUFFER_X + 2 * x, sy = 2 * y;
            const bool on = ((scratch_buffer[GET_BUFFER_OFFSET(sx, sy)] >> (sy & 7)) & 1) ||
                            ((scratch_buffer[GET_BUFFER_OFFSET(sx + 1, sy)] >> (sy & 7)) & 1) ||
                            ((scratch_buffer[GET_BUFFER_OFFSET(sx, sy + 1)] >> ((sy + 1) & 7)) & 1) ||
                            ((scratch_buffer[GET_BUFFER_OFFSET(sx + 1, sy + 1)] >> ((sy + 1) & 7)) & 1);
            if (on) half[y >> 3][x] |= (uint8_t)(1u << (y & 7));
        }
    }
    memset(scratch_buffer, 0, sizeof(scratch_buffer));
    for (int y = 0; y < HH; ++y) {
        for (int x = 0; x < HW; ++x) {
            if ((half[y >> 3][x] >> (y & 7)) & 1) SET_PIXEL(BUFFER_X + HW / 2 + x, HH / 2 + y);
        }
    }
}

bool kdisp_window_is_blank(void) {
    for (int y = 0; y < SCREEN_HEIGHT; ++y) {
        for (int x = 0; x < SCREEN_WIDTH; ++x) {
            if ((scratch_buffer[GET_BUFFER_OFFSET(BUFFER_X + x, y)] >> (y & 7)) & 1) return false;
        }
    }
    return true;
}

void kdisp_clear_rect(int8_t x_start, int8_t y_start, int8_t width, int8_t height) {
    for (int x = x_start; x < (x_start + width); ++x) {
        for (int y = y_start; y < (y_start + height); ++y) {
            CLEAR_PIXEL_CLIPPED(x, y);
        }
    }
}

// 1px outline (midpoint-circle corners), clipped.
void kdisp_draw_round_rect(int8_t x, int8_t y, int8_t width, int8_t height, int8_t r) {
    if (width < 2 || height < 2) return;
    int x0 = x, y0 = y, x1 = x + width - 1, y1 = y + height - 1;
    if (r < 0) r = 0;
    if (r > (width - 1) / 2)  r = (width - 1) / 2;
    if (r > (height - 1) / 2) r = (height - 1) / 2;
    // straight edges
    for (int i = x0 + r; i <= x1 - r; ++i) { kdisp_plot_ink(i, y0); kdisp_plot_ink(i, y1); }
    for (int j = y0 + r; j <= y1 - r; ++j) { kdisp_plot_ink(x0, j); kdisp_plot_ink(x1, j); }
    // corner arcs (centres at the four inset corner points)
    int cxl = x0 + r, cxr = x1 - r, cyt = y0 + r, cyb = y1 - r;
    int f = 1 - r, ddF_x = 1, ddF_y = -2 * r, px = 0, py = r;
    while (px < py) {
        if (f >= 0) { py--; ddF_y += 2; f += ddF_y; }
        px++; ddF_x += 2; f += ddF_x;
        kdisp_plot_ink(cxr + px, cyt - py); kdisp_plot_ink(cxr + py, cyt - px); // top-right
        kdisp_plot_ink(cxl - px, cyt - py); kdisp_plot_ink(cxl - py, cyt - px); // top-left
        kdisp_plot_ink(cxr + px, cyb + py); kdisp_plot_ink(cxr + py, cyb + px); // bottom-right
        kdisp_plot_ink(cxl - px, cyb + py); kdisp_plot_ink(cxl - py, cyb + px); // bottom-left
    }
}

// Horizontal inset of a rounded-rect row: how far in from each edge row `j` starts.
static int rr_row_inset(int j, int top, int bot, int r) {
    const int d = (j < top + r) ? (top + r - j) : ((j > bot - r) ? (j - (bot - r)) : 0);
    if (d <= 0) return 0;
    const int rem = r * r - d * d;
    int k = 0;
    while ((k + 1) * (k + 1) <= rem) ++k;   // k = floor(sqrt(rem))
    return r - k;
}

// Scanline-filled from rr_row_inset(), so both states share one silhouette.
// ⚠️ Not kdisp_draw_round_rect(): its arc gives insets 1,0 for r = 2 (not 2,1,0),
// and two nested rects leave a hole in each corner.
void kdisp_draw_badge_rect(int8_t x, int8_t y, int8_t width, int8_t height, int8_t r, int8_t border) {
    if (width < 2 || height < 2) return;
    if (r < 0) r = 0;
    if (r > (width - 1) / 2)  r = (width - 1) / 2;
    if (r > (height - 1) / 2) r = (height - 1) / 2;
    if (border < 0) border = 0;
    const int x0 = x, y0 = y, x1 = x + width - 1, y1 = y + height - 1;
    // The hole is the shape inset by `border`, with a 1px corner nick whenever the
    // outer corner is rounded, to match ICON_CAPSLOCK_OFF.
    const int hx0 = x0 + border, hy0 = y0 + border, hx1 = x1 - border, hy1 = y1 - border;
    int hr = r - border;
    if (hr < 1) hr = (r > 0) ? 1 : 0;
    for (int j = y0; j <= y1; ++j) {
        const int ins = rr_row_inset(j, y0, y1, r);
        const int a = x0 + ins, b = x1 - ins;
        if (border > 0 && j >= hy0 && j <= hy1 && hx0 <= hx1) {
            const int hins = rr_row_inset(j, hy0, hy1, hr);
            const int ha = hx0 + hins, hb = hx1 - hins;
            for (int i = a; i <= b; ++i) {
                if (i < ha || i > hb) kdisp_plot_ink(i, j);
            }
            continue;
        }
        for (int i = a; i <= b; ++i) kdisp_plot_ink(i, j);
    }
}

// One codepoint (SMP allowed) at baseline-left (x,y).
int8_t kdisp_write_gfx_char(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch, int8_t cy_radius) {
    const GFXfont * currentFont = 0;
    uint32_t first = 0;
    uint32_t last = 0;
    ch = kdisp_drawn_char(ch);

    // The first font whose [first,last] contains `ch`; order is precedence. A small
    // MRU cache skips the scan, but only for fonts that overlap no other font, so
    // precedence is kept.
    enum { FONT_MRU_N = 4 };
    static const GFXfont *const *s_set = 0;     // font set the cache was built for
    static font_count_t s_set_n = 0;
    static uint8_t s_disjoint[16];              // bitmap: 1 = font[i] is cacheable (≤128 fonts)
    static uint8_t s_mru[FONT_MRU_N];           // MRU list of cacheable font indices
    static uint8_t s_mru_len = 0;

    if (fonts != s_set || num_fonts != s_set_n) {
        s_set = fonts; s_set_n = num_fonts; s_mru_len = 0;
        memset(s_disjoint, 0, sizeof(s_disjoint));
        if (num_fonts <= 128) {
            for (font_count_t i = 0; i < num_fonts; ++i) {
                uint32_t fi = pgm_read_dword(&fonts[i]->first);
                uint32_t li = pgm_read_dword(&fonts[i]->last);
                bool overlaps = false;
                for (font_count_t j = 0; j < num_fonts; ++j) {
                    if (j == i) continue;
                    uint32_t fj = pgm_read_dword(&fonts[j]->first);
                    uint32_t lj = pgm_read_dword(&fonts[j]->last);
                    if (fi <= lj && fj <= li) { overlaps = true; break; }
                }
                if (!overlaps) s_disjoint[i >> 3] |= (uint8_t)(1u << (i & 7));
            }
        }
    }

    bool hit = false;
    for (uint8_t k = 0; k < s_mru_len; ++k) {
        uint8_t idx = s_mru[k];
        currentFont = fonts[idx];
        first = pgm_read_dword(&currentFont->first);
        last  = pgm_read_dword(&currentFont->last);
        if (ch >= first && ch <= last) {
            for (uint8_t m = k; m > 0; --m) s_mru[m] = s_mru[m - 1];
            s_mru[0] = idx;                     // move to front
            hit = true;
            break;
        }
    }

    if (!hit) {
        // 0xFFFF = none: with resident + pack fonts an index can be 255.
        font_count_t found = 0xFFFFu;
        for (font_count_t idx = 0; idx < num_fonts; ++idx) {
            currentFont = fonts[idx];
            first = pgm_read_dword(&currentFont->first);
            last  = pgm_read_dword(&currentFont->last);
            if (ch >= first && ch <= last) {
                // Skip empty 0x0 gap glyphs, so a later font with the codepoint wins.
                // A real space is (1,1) with an advance, so it is never skipped.
                const GFXglyph *gg = pgm_read_glyph_ptr(currentFont, ch - first);
                if (pgm_read_byte(&gg->width) == 0 && pgm_read_byte(&gg->height) == 0
                    && pgm_read_byte(&gg->xAdvance) == 0) continue;
                found = idx; break;
            }
        }
        if (found == 0xFFFFu) {
            // No match: '!' from a font that has it. ⚠️ Not fonts[0] (IconsFont at
            // U+100000: '!' - first underflows to a wild pointer). Same rule in
            // bbox_walk(). No '!' anywhere: draw nothing.
            const GFXfont *bang = NULL;
            if (kdisp_gfx_glyph_font(fonts, num_fonts, U'!', &bang) == NULL) return 0;
            currentFont = bang;
            first = pgm_read_dword(&currentFont->first);
            last  = pgm_read_dword(&currentFont->last);
            ch = U'!';
        } else if (found < 128 && (s_disjoint[found >> 3] & (uint8_t)(1u << (found & 7)))) {
            uint8_t m = (s_mru_len < FONT_MRU_N) ? s_mru_len : (FONT_MRU_N - 1);
            for (; m > 0; --m) s_mru[m] = s_mru[m - 1];
            s_mru[0] = (uint8_t)found;          // cache cacheable winner (found < 128)
            if (s_mru_len < FONT_MRU_N) ++s_mru_len;
        }
    }
    ch -= first;
    const GFXglyph *glyph  = pgm_read_glyph_ptr(currentFont, ch);
    const uint8_t  *bitmap = pgm_read_bitmap_ptr(currentFont);

    //adjust to the first font y-offset if the two fonts have different heights
    y += pgm_read_byte(&currentFont->yAdvance) - pgm_read_byte(&fonts[0]->yAdvance);

    uint32_t bo = pgm_read_dword(&glyph->bitmapOffset);
    int8_t  w = pgm_read_byte(&glyph->width), h = pgm_read_byte(&glyph->height);
    int8_t   xo = pgm_read_byte(&glyph->xOffset), yo = pgm_read_byte(&glyph->yOffset);
    int8_t  xx, yy;
    // `cb` page bytes per column, LSB at the top (gfxfont.h), like the scratch buffer.
    const uint8_t cb = (h > 0) ? (uint8_t)((h + 7) >> 3) : 0;

    if(cy_radius > 0) {
        kdisp_clear_bitmap_courtyard(x+xo, y+yo, &bitmap[bo], w, h, cy_radius);
    }

    const int gx0 = x + xo, gy0 = y + yo;
    const bool glyph_in_buffer = (gx0 >= 0) && (gy0 >= 0) &&
                                 (gx0 + w <= BUFFER_BYTE_WIDTH) &&
                                 (gy0 + h <= BUFFER_BYTE_HEIGHT * 8);

    // Fast path: shift whole column bytes into page alignment and OR them in. Only
    // for a fully in-buffer glyph without erase or scanline mode.
    if (glyph_in_buffer && !s_gfx_erase && s_gfx_scanline == 0 && w > 0 && h > 0) {
        const uint8_t *col   = &bitmap[bo];
        const uint8_t  shift = (uint8_t)(gy0 & 7);
        const int      page0 = gy0 >> 3;
        const uint8_t  nb    = (uint8_t)((h + shift + 7) >> 3);  // buffer pages spanned
        // Carry the shift overflow into the next page in 16 bits: M0+ 64-bit
        // variable shifts are slow.
        for (uint8_t cx = 0; cx < (uint8_t)w; cx++) {
            const uint8_t *cp  = &col[(uint16_t)cx * cb];
            uint8_t       *dst = &scratch_buffer[page0 * BUFFER_BYTE_WIDTH + gx0 + cx];
            uint8_t        carry = 0;
            for (uint8_t p = 0; p < nb; p++) {
                uint16_t s = (p < cb) ? ((uint16_t)pgm_read_byte(&cp[p]) << shift) : 0u;
                dst[p * BUFFER_BYTE_WIDTH] |= (uint8_t)s | carry;
                carry = (uint8_t)(s >> 8);
            }
        }
        return pgm_read_byte(&glyph->xAdvance);
    }

    if (glyph_in_buffer && !s_gfx_erase) {
        // Scanline mode: per pixel, so the row gate applies.
        for (yy = 0; yy < h; yy++) {
            const int     py   = gy0 + yy;
            const bool    skip = scanline_skip_row(py);
            uint8_t      *row  = &scratch_buffer[(py >> 3) * BUFFER_BYTE_WIDTH + gx0];
            const uint8_t mask = (uint8_t)(1u << (py & 7));
            const uint32_t base = bo + (uint16_t)(yy >> 3);
            const uint8_t  vmsk = (uint8_t)(1u << (yy & 7));
            for (xx = 0; xx < w; xx++) {
                if ((pgm_read_byte(&bitmap[base + (uint16_t)xx * cb]) & vmsk) && !skip) {
                    row[xx] |= mask;
                }
            }
        }
    } else {
        // Erase mode, or the glyph runs off the buffer: fully clipped per-pixel plot.
        for (yy = 0; yy < h; yy++) {
            const uint32_t base = bo + (uint16_t)(yy >> 3);
            const uint8_t  vmsk = (uint8_t)(1u << (yy & 7));
            for (xx = 0; xx < w; xx++) {
                if (pgm_read_byte(&bitmap[base + (uint16_t)xx * cb]) & vmsk) {
                    kdisp_plot_ink(x + xo + xx, y + yo + yy);
                }
            }
        }
    }

    return pgm_read_byte(&glyph->xAdvance);
}

// HINT_SMALL (\x10): half scale with baseline and advance semantics, for text.
// Unlike kdisp_draw_glyph_half_at() (literal top-left, no advance). The baseline is
// not halved, only the glyph offsets. A character with a hint-face glyph
// (kdisp_gfx_small_glyph) is drawn from that glyph instead, unless `cut` (HINT_CUT).
static int8_t kdisp_write_gfx_char_half(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch, bool cut) {
    const GFXfont  *font  = NULL;
    bool            native = false;   // a hint-face glyph: plot it as it is
    const GFXglyph *glyph = kdisp_gfx_small_glyph(fonts, num_fonts, ch, cut, &font, &native);
    if (glyph == NULL || font == NULL) return 0;
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);
    const uint32_t bo = glyph_bitmap_offset(glyph);
    const int16_t  w  = glyph_width(glyph);
    const int16_t  h  = glyph_height(glyph);
    const int16_t  xo = (int16_t)(int8_t)pgm_read_byte(&glyph->xOffset);
    const int16_t  yo = (int16_t)(int8_t)pgm_read_byte(&glyph->yOffset);
    const int16_t  yadj = (int16_t)pgm_read_byte(&font->yAdvance) - (int16_t)pgm_read_byte(&fonts[0]->yAdvance);
    const uint8_t  cb = glyph_col_bytes((uint8_t)h);
    if (native) {
        const int16_t nx = (int16_t)(x + xo), ny = (int16_t)(y + yadj + yo);
        for (int16_t sx = 0; sx < w; ++sx) {
            for (int16_t sy = 0; sy < h; ++sy) {
                if (pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]) & (1u << (sy & 7))) {
                    kdisp_plot_ink(nx + sx, ny + sy);
                }
            }
        }
        return (int8_t)pgm_read_byte(&glyph->xAdvance);
    }
    const int16_t  gx0 = (int16_t)(x + glyph_half_floor(xo));
    const int16_t  gy0 = (int16_t)(y + glyph_half_floor((int16_t)(yadj + yo)));
    const int16_t  hw = (int16_t)((w + 1) / 2), hh = (int16_t)((h + 1) / 2);
    for (int16_t dy = 0; dy < hh; ++dy) {
        for (int16_t dx = 0; dx < hw; ++dx) {
            bool lit = false;
            for (int16_t oy = 0; oy < 2 && !lit; ++oy) {
                for (int16_t ox = 0; ox < 2; ++ox) {
                    int16_t sx = (int16_t)(dx * 2 + ox), sy = (int16_t)(dy * 2 + oy);
                    if (sx >= w || sy >= h) continue;
                    if (pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]) & (1u << (sy & 7))) { lit = true; break; }
                }
            }
            if (!lit) continue;
            kdisp_plot_ink(gx0 + dx, gy0 + dy);
        }
    }
    return (int8_t)((pgm_read_byte(&glyph->xAdvance) + 1) / 2);
}

// HINT_3Q (\x1B): 3/4 scale; pixel (sx, sy) goes to (3*sx/4, 3*sy/4), ORed, so no
// stroke is lost. For legends taller than 40 px. kdisp_gfx_text_bbox mirrors it.
static int8_t kdisp_write_gfx_char_3q(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, uint32_t ch) {
    const GFXfont  *font  = NULL;
    const GFXglyph *glyph = kdisp_gfx_glyph_font(fonts, num_fonts, ch, &font);
    if (glyph == NULL || font == NULL) return 0;
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);
    const uint32_t bo = glyph_bitmap_offset(glyph);
    const int16_t  w  = glyph_width(glyph);
    const int16_t  h  = glyph_height(glyph);
    const int16_t  xo = (int16_t)(int8_t)pgm_read_byte(&glyph->xOffset);
    const int16_t  yo = (int16_t)(int8_t)pgm_read_byte(&glyph->yOffset);
    const int16_t  yadj = (int16_t)pgm_read_byte(&font->yAdvance) - (int16_t)pgm_read_byte(&fonts[0]->yAdvance);
    const int16_t  gx0 = (int16_t)(x + glyph_3q_floor(xo));
    const int16_t  gy0 = (int16_t)(y + glyph_3q_floor((int16_t)(yadj + yo)));
    const uint8_t  cb = glyph_col_bytes((uint8_t)h);
    for (int16_t sx = 0; sx < w; ++sx) {
        for (int16_t sy = 0; sy < h; ++sy) {
            if (pgm_read_byte(&bitmap[bo + (uint16_t)sx * cb + (sy >> 3)]) & (1u << (sy & 7))) {
                kdisp_plot_ink(gx0 + (sx * 3) / 4, gy0 + (sy * 3) / 4);
            }
        }
    }
    return (int8_t)((pgm_read_byte(&glyph->xAdvance) * 3 + 3) / 4);
}

void kdisp_write_gfx_text(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, const uint32_t *text) {
    kdisp_write_gfx_text_cy(fonts, num_fonts, x, y, text, 0);
}

// One walk of the display list (twice with a courtyard, see kdisp_write_gfx_text_cy).
static void gfx_text_run(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, const uint32_t *text, int8_t cy_radius) {
    // ⚠️ The jitter offset is applied once, to the cursor, so the composite ops move
    // with the text.
    x = kdisp_sat8((int16_t)x + s_draw_ox);
    y = kdisp_sat8((int16_t)y + s_draw_oy);
    int8_t x_cursor = x;
    int8_t y_cursor = y;
    // HINT_SMALL (\x10) latches for the rest of the string (\x17 undoes it).
    bool   cut      = false;
    bool   small    = false;
    // HINT_MID (\x16) latches too; after it \x10 half-scales the 19px face.
    bool   mid      = false;
    // HINT_3Q (\x1B) latches too; SMALL takes priority.
    bool   three_q  = false;
    // HINT_ERASE (\x14) latches too. ⚠️ s_gfx_erase is static: the previous value is
    // restored at the exit (a caller may already be erasing).
    bool       erase_latched = false;
    const bool erase_prev    = s_gfx_erase;
    while (*text != 0) {
        switch(*text) {
            case U'\x05'://enquiry
                y_cursor += 2;
                break;
            case U'\x06'://acknowledge - nudge right 2px (symmetric with \b left, \x05 down)
                x_cursor += 2;
                break;
            case U'\x18'://cancel
                x_cursor = x;
                y_cursor = y;
                break;
            case U'\x19'://HINT_HELD: a held-only cell marker (render_key.c), draws nothing
                break;
            case U'\x1A'://HINT_TOP: keep-the-top clamp marker (render_key.c), draws nothing
                break;
            case U'\b':
                x_cursor = x_cursor>1 ? x_cursor - 2 : 0;
                break;
            case U'\f':
                y_cursor = y_cursor>1 ? y_cursor - 2 : 0;
                break;
            case U'\t':
                x_cursor += ((x_cursor-x)/36+1)*36;
                break;
            case U'\n':
                y_cursor += pgm_read_byte(&fonts[0]->yAdvance);
                x_cursor = x;
                break;
            case U'\v':
                y_cursor += ((y_cursor-y)/15+1)*15;
                break;
            case U'\r':
                x_cursor = x;
                break;
            // ---- display-list ops: composite art at a chosen position ----
            case U'\x0E':   // MOVE cursor to buffer coords (next two codepoints = x, y)
                             //   ⚠️ Absolute, so it re-applies the jitter offset.
                if (text[1] && text[2]) {
                    x_cursor = kdisp_sat8((int16_t)(int8_t)text[1] + s_draw_ox);
                    y_cursor = kdisp_sat8((int16_t)(int8_t)text[2] + s_draw_oy);
                    text += 2;
                }
                break;
            case U'\x10':   // SMALL: draw every FOLLOWING glyph half-scale, advancing half
                small = true;
                break;
            case U'\x1B':   // 3Q: draw every FOLLOWING glyph at 3/4 scale (unless SMALL)
                three_q = true;
                break;
            case U'\x1C':   // CUT: a SMALL run halves the full-size glyph, hint face or not
                cut = true;
                break;
            case U'\x0F':   // HALF: draw the next codepoint half-scale (2x2-OR) at the cursor, no advance
                if (text[1]) { kdisp_draw_glyph_half_at(fonts, num_fonts, x_cursor, y_cursor, text[1]); text++; }
                break;
            case U'\x11':   // THIN: as HALF but decimating, for icons whose gaps matter
                if (text[1]) { kdisp_draw_glyph_thin_at(fonts, num_fonts, x_cursor, y_cursor, text[1]); text++; }
                break;
            case U'\x15':   // ROT: rotate the next codepoint counter-clockwise and halve it,
                            //   plotting at the cursor with no advance (as HALF does). Next TWO
                            //   codepoints are the angle in 15-degree steps (1..24) and the glyph.
                            //   25..48 is the same angle at one third (KDISP_ROT_THIRD_STEP).
                            //   The angle cannot be 0 (terminator); \x0F is the 0-degree case.
                if (text[1] && text[2]) {
                    kdisp_draw_glyph_rot_half_at(fonts, num_fonts, x_cursor, y_cursor, text[2], (uint8_t)text[1]);
                    text += 2;
                }
                break;
            case U'\x13':   // BADGE: a lock-indicator box at the cursor. Next THREE codepoints
                            //   are w, h and style — 1 = 2px outline (released), 2 = solid
                            //   (engaged), 3 = 1px outline (the context-menu frame), 4 = square
                            //   solid (the context-menu bars). Solid + \x14 punches the glyph
                            //   out, like ICON_CAPSLOCK_ON.
                            //   ⚠️ Fixed KDISP_BADGE_RADIUS to match the baked lock glyphs;
                            //   \x12 keeps its own radius. Style cannot be 0 (terminator).
                if (text[1] && text[2] && text[3]) {
                    // Style 4 is square: a 4px-tall rounded badge loses its corners.
                    kdisp_draw_badge_rect(x_cursor, y_cursor, (int8_t)text[1], (int8_t)text[2],
                                          (text[3] == 4) ? 0 : KDISP_BADGE_RADIUS,
                                          (text[3] == 2 || text[3] == 4) ? 0
                                          : (text[3] == 3)               ? 1
                                                                         : KDISP_BADGE_BORDER);
                    text += 3;
                }
                break;
            case U'\x14':   // ERASE: everything following is a hole, composite ops included
                            //   (kdisp_plot_ink()).
                erase_latched = true;
                s_gfx_erase   = true;
                break;
            case U'\x12':   // FRAME: 2px nested rounded rect at the cursor (next two codepoints = w, h)
                if (text[1] && text[2]) {
                    int8_t fw = (int8_t)text[1], fh = (int8_t)text[2];
                    kdisp_draw_round_rect(x_cursor, y_cursor, fw, fh, 4);
                    kdisp_draw_round_rect(x_cursor + 1, y_cursor + 1, (int8_t)(fw - 2), (int8_t)(fh - 2), 3);
                    text += 2;
                }
                break;
            case U'\x16':   // MID: draw the REST of the string from the standalone 19px UI
                            //   face. See s_mid_font above for why it is a single-font array.
                mid = true;
                break;
            case U'\x17':   // BASE: back to the full-size caller pool; undoes \x10, \x16,
                            //   \x1B and \x1C.
                small   = false;
                mid     = false;
                three_q = false;
                cut     = false;
                break;
            default: {
                // In a MID run, non-ASCII falls back to the caller's pool.
                const bool            use_mid = mid && kdisp_gfx_glyph(s_mid_font, 1, *text) != NULL;
                const GFXfont *const *f = use_mid ? s_mid_font : fonts;
                const font_count_t    n = use_mid ? 1u : num_fonts;
                x_cursor += small   ? kdisp_write_gfx_char_half(f, n, x_cursor, y_cursor, *text, cut)
                          : three_q ? kdisp_write_gfx_char_3q(f, n, x_cursor, y_cursor, *text)
                          :           kdisp_write_gfx_char(f, n, x_cursor, y_cursor, *text, cy_radius);
                break;
            }
        }
        text++;
    }
    if (erase_latched) s_gfx_erase = erase_prev;
}

void kdisp_write_gfx_text_cy(const GFXfont *const *fonts, font_count_t num_fonts, int8_t x, int8_t y, const uint32_t *text, int8_t cy_radius) {
    // ⚠️ Two passes with a courtyard: it is cleared per glyph, so glyph N+1's margin
    // cuts into glyph N. Pass 2 redraws without clearing and restores that ink; the
    // art underneath stays cleared. Every op is idempotent.
    if (cy_radius > 0) {
        gfx_text_run(fonts, num_fonts, x, y, text, cy_radius);
    }
    gfx_text_run(fonts, num_fonts, x, y, text, 0);
}

void kdisp_gfx_text_bbox(const GFXfont *const *fonts, font_count_t num_fonts, const uint32_t *text,
                         int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax) {
    // Binds s_mid_font, so measurement and draw use the same \x16 face.
    kdisp_gfx_text_bbox_in(fonts, num_fonts, s_mid_font, 1, text, out_xmin, out_xmax, out_ymin, out_ymax);
}

void kdisp_gfx_text_bbox_abs(const GFXfont *const *fonts, font_count_t num_fonts, int8_t origin_x, int8_t origin_y,
                             const uint32_t *text,
                             int8_t *out_xmin, int8_t *out_xmax, int8_t *out_ymin, int8_t *out_ymax) {
    // Binds s_mid_font, like kdisp_gfx_text_bbox.
    kdisp_gfx_text_bbox_abs_in(fonts, num_fonts, s_mid_font, 1, text, origin_x, origin_y,
                               out_xmin, out_xmax, out_ymin, out_ymax);
}

void kdisp_gfx_text_bounds(const GFXfont *const *fonts, font_count_t num_fonts, const uint32_t *text, int8_t *out_min, int8_t *out_max) {
    int8_t ymin, ymax;
    kdisp_gfx_text_bbox(fonts, num_fonts, text, out_min, out_max, &ymin, &ymax);
}

// Single font, no fallback.
void kdisp_write_gfx_vtext(const GFXfont *font, int8_t col_x, const uint32_t *text, bool selected) {
    const uint32_t first  = pgm_read_dword(&font->first);
    const uint32_t last   = pgm_read_dword(&font->last);
    const uint8_t *bitmap = pgm_read_bitmap_ptr(font);

    // First pass: total advance (column length) and the left (baseline) extent.
    int16_t total = 0;
    int8_t  min_x = 127, first_xo = 0;
    for (const uint32_t *p = text; *p; ++p) {
        if (*p < first || *p > last) continue;
        const GFXglyph *g = pgm_read_glyph_ptr(font, *p - first);
        if (total == 0) first_xo = pgm_read_byte(&g->xOffset);
        int8_t yo = pgm_read_byte(&g->yOffset);
        if (col_x + yo < min_x) min_x = (int8_t)(col_x + yo);
        total += pgm_read_byte(&g->xAdvance);
    }
    if (total <= 0) return;

    int8_t top_y = (int8_t)((SCREEN_HEIGHT - total) / 2);
    // A column as long as the screen or longer: the ink of the first glyph is in the last row.
    if (top_y + total > SCREEN_HEIGHT - 1) top_y = (int8_t)(SCREEN_HEIGHT - 1 - total + first_xo);
    if (selected) {
        // Full-height bar: from 3 px left of the text to the last visible column
        // (the vertical label sits against the keycap's right edge).
        const int8_t bx = (int8_t)(min_x - 3);
        kdisp_fill_rect(bx, 0, (int8_t)((BUFFER_X + SCREEN_WIDTH - 1) - bx + 1),
                        SCREEN_HEIGHT);
    }

    // Second pass: render each glyph rotated, advancing upward from the bottom.
    int16_t vcur = top_y + total;
    for (const uint32_t *p = text; *p; ++p) {
        if (*p < first || *p > last) continue;
        const GFXglyph *g = pgm_read_glyph_ptr(font, *p - first);
        uint32_t bo = pgm_read_dword(&g->bitmapOffset);
        int8_t   w  = pgm_read_byte(&g->width),  h  = pgm_read_byte(&g->height);
        int8_t   xo = pgm_read_byte(&g->xOffset), yo = pgm_read_byte(&g->yOffset);
        const uint8_t cb = (h > 0) ? (uint8_t)((h + 7) >> 3) : 0;   // column-major page-bytes/col
        for (int8_t gy = 0; gy < h; ++gy) {
            const uint32_t base = bo + (uint16_t)(gy >> 3);
            const uint8_t  vmsk = (uint8_t)(1u << (gy & 7));
            for (int8_t gx = 0; gx < w; ++gx) {
                if (pgm_read_byte(&bitmap[base + (uint16_t)gx * cb]) & vmsk) {
                    int8_t sx = (int8_t)(col_x + yo + gy);
                    int8_t sy = (int8_t)(vcur  - xo - gx);
                    if (selected) { CLEAR_PIXEL_CLIPPED(sx, sy); }
                    else          { SET_PIXEL_CLIPPED(sx, sy); }
                }
            }
        }
        vcur -= pgm_read_byte(&g->xAdvance);
    }
}

void kdisp_write_base_char(int8_t x, int8_t y, const char ch) {
    int8_t font_index = (uint8_t)ch;  // font based on unsigned type for index
    if (font_index < BASIC_FONT_START || font_index > BASIC_FONT_END) {
        memset(&scratch_buffer[GET_BUFFER_OFFSET(x, y)], 0x00, BASIC_FONT_WIDTH);
    } else {
        const uint8_t *glyph = &font[(font_index - BASIC_FONT_START) * BASIC_FONT_WIDTH];
        COPY_TO_BUFFER_XY(x, y, glyph, BASIC_FONT_WIDTH);
    }
}

void kdisp_draw_bitmap(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height) {
    int8_t byte_width           = (bmp_width + 7) / 8;
    uint8_t vertical_pixel_row_8 = 0;

    for (int8_t bmp_y = 0; bmp_y < bmp_height; bmp_y++, y++) {
        for (int8_t bmp_x = 0; bmp_x < bmp_width; bmp_x++) {
            if (bmp_x & 0x07) {
                vertical_pixel_row_8 <<= 1;
            } else {
                vertical_pixel_row_8 = pgm_read_byte(&pgm_bmp[bmp_y * byte_width + (bmp_x >> 3)]);
            }
            if (vertical_pixel_row_8 & 0x80) {
                SET_PIXEL_CLIPPED(x + bmp_x, y);
            }
        }
    }
}

void kdisp_draw_bitmap_dimmed(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height) {
    const int8_t byte_width = (bmp_width + 7) / 8;
    for (int8_t bmp_y = 0; bmp_y < bmp_height; bmp_y += 2) {
        for (int8_t bmp_x = 0; bmp_x < bmp_width; bmp_x += 2) {
            if (pgm_read_byte(&pgm_bmp[bmp_y * byte_width + (bmp_x >> 3)]) & (0x80 >> (bmp_x & 7))) {
                SET_PIXEL_CLIPPED(x + bmp_x, y + bmp_y);
            }
        }
    }
}

void clear_line(int8_t from_x, int8_t to_x, int8_t y) {
    for (int8_t x = from_x; x < to_x; ++x) {
        CLEAR_PIXEL_CLIPPED(x, y);
    }
}

// Courtyard: clears every pixel within Chebyshev distance `radius` of an on-pixel
// (square-kernel dilation), so gaps between strokes stay open. Per horizontal run,
// widened by `radius`, across rows [bmp_y-radius, bmp_y+radius]; clipped.
// ⚠️ Match the variant to the draw call:
//   column-native (page-format), pairs with kdisp_write_gfx_char  -> _courtyard()
//   row-major MSB-first,         pairs with kdisp_draw_bitmap     -> _rowmajor_courtyard()
// A 72x40 image is 360 bytes in both layouts, so a mismatch fails silently.

// `dy` is int16_t: at radius == INT8_MAX an int8_t counter never ends the loop.
static void courtyard_clear_run(int8_t x, int8_t y, int8_t bmp_y,
                                int8_t run_start, int8_t run_end, int8_t radius) {
    for (int16_t dy = -(int16_t)radius; dy <= (int16_t)radius; ++dy) {
        clear_line(x + run_start - radius, x + run_end + 1 + radius, bmp_y + y + dy);
    }
}

// Column-native source; runs are still scanned row by row.
void kdisp_clear_bitmap_courtyard(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height, int8_t radius) {
    if (radius <= 0) return;
    const uint8_t cb = (bmp_height > 0) ? (uint8_t)((bmp_height + 7) >> 3) : 0;
    for (int8_t bmp_y = 0; bmp_y < bmp_height; ++bmp_y) {
        const uint16_t base = (uint16_t)(bmp_y >> 3);
        const uint8_t  vmsk = (uint8_t)(1u << (bmp_y & 7));
        int8_t run_start = -1;
        for (int8_t bmp_x = 0; bmp_x < bmp_width; ++bmp_x) {
            bool on = (pgm_read_byte(&pgm_bmp[base + (uint16_t)bmp_x * cb]) & vmsk) != 0;
            if (on) {
                if (run_start < 0) run_start = bmp_x;      // run begins
            } else if (run_start >= 0) {                    // run [run_start, bmp_x-1] ends
                courtyard_clear_run(x, y, bmp_y, run_start, (int8_t)(bmp_x - 1), radius);
                run_start = -1;
            }
        }
        if (run_start >= 0) {                               // run reaches the row's end
            courtyard_clear_run(x, y, bmp_y, run_start, (int8_t)(bmp_width - 1), radius);
        }
    }
}

// Row-major MSB-first source (overlay images, `(bmp_width+7)/8` bytes per row).
void kdisp_clear_rowmajor_courtyard(int8_t x, int8_t y, const uint8_t pgm_bmp[], int8_t bmp_width, int8_t bmp_height, int8_t radius) {
    if (radius <= 0) return;
    const uint8_t bw = (bmp_width > 0) ? (uint8_t)((bmp_width + 7) >> 3) : 0;
    for (int8_t bmp_y = 0; bmp_y < bmp_height; ++bmp_y) {
        const uint16_t base = (uint16_t)bmp_y * bw;
        int8_t run_start = -1;
        for (int8_t bmp_x = 0; bmp_x < bmp_width; ++bmp_x) {
            bool on = (pgm_read_byte(&pgm_bmp[base + (uint16_t)(bmp_x >> 3)]) & (0x80u >> (bmp_x & 7))) != 0;
            if (on) {
                if (run_start < 0) run_start = bmp_x;
            } else if (run_start >= 0) {
                courtyard_clear_run(x, y, bmp_y, run_start, (int8_t)(bmp_x - 1), radius);
                run_start = -1;
            }
        }
        if (run_start >= 0) {
            courtyard_clear_run(x, y, bmp_y, run_start, (int8_t)(bmp_width - 1), radius);
        }
    }
}

void kdisp_set_buffer(uint8_t vertical_pixel_row_of_8_pixels) {
    memset(scratch_buffer, vertical_pixel_row_of_8_pixels, BUFFER_BYTE_WIDTH * BUFFER_BYTE_HEIGHT);
}

void kdisp_send_buffer(void) {
    //spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);

    spi_prepare_commands();

    static const uint8_t PROGMEM dlist1[] = {SSD1306_PAGEADDR,
                                             0,                       // Page start address
                                             0xFF,                    // Page end (not really, but works here)
                                             SSD1306_COLUMNADDR, 0};  // Column start address
    spi_transmit(dlist1, sizeof(dlist1));
    spi_write(BUFFER_PIXEL_WIDTH - 1);  // Column end address

    spi_prepare_data();

    spi_transmit(scratch_buffer, BUFFER_BYTE_WIDTH * BUFFER_BYTE_HEIGHT);

    //spi_stop();
}

// --- Dirty-window keycap send ---
// Per panel, the box last sent; only union(prev, new) is sent (new zeros erase old
// pixels), through the SSD1315 address window (0x21/0x22) in one DMA. Opt-in via
// kdisp_track_panel(); untracked sends (idle, Eden, DOOM) send the whole window.
#define WIN_BYTES (BUFFER_BYTE_VIS_HEIGHT * BUFFER_BYTE_VIS_WIDTH)   // 5*72 = 360
static uint8_t s_win_buf[WIN_BYTES];

#ifndef NUM_SHIFT_REGISTERS
#  define NUM_SHIFT_REGISTERS 6
#endif
#define KDISP_NUM_PANELS  (NUM_SHIFT_REGISTERS * 8)
#define WIN_BBOX_EMPTY    0xFFu   // c0 == this -> panel currently blank (nothing lit)

// Window-relative bbox: cols 0..BUFFER_BYTE_VIS_WIDTH-1, pages 0..BUFFER_BYTE_VIS_HEIGHT-1.
typedef struct { uint8_t c0, c1, p0, p1; } win_bbox_t;
// The empty sentinel, not zero (0 is a valid column).
static win_bbox_t s_prev_win[KDISP_NUM_PANELS] = {
    [0 ... KDISP_NUM_PANELS - 1] = { WIN_BBOX_EMPTY, 0, 0, 0 },
};
static int16_t    s_track_panel = -1;   // >=0 only during the awake keycap render

void kdisp_track_panel(uint8_t idx) {
    s_track_panel = (idx < KDISP_NUM_PANELS) ? (int16_t)idx : -1;
}

void kdisp_invalidate_all_windows(void) {
    for (uint16_t i = 0; i < KDISP_NUM_PANELS; ++i) {
        s_prev_win[i].c0 = 0;
        s_prev_win[i].c1 = BUFFER_BYTE_VIS_WIDTH - 1;
        s_prev_win[i].p0 = 0;
        s_prev_win[i].p1 = BUFFER_BYTE_VIS_HEIGHT - 1;
    }
}

// [c0..c1] x [p0..p1] (window-relative, validated) in one DMA.
static void send_window_rect(uint8_t c0, uint8_t c1, uint8_t p0, uint8_t p1) {
    const uint8_t ncols = (uint8_t)(c1 - c0 + 1);
    spi_prepare_commands();
    const uint8_t dlist[6] = {SSD1306_PAGEADDR, p0, p1,
                              SSD1306_COLUMNADDR, (uint8_t)(BUFFER_X + c0), (uint8_t)(BUFFER_X + c1)};
    spi_transmit(dlist, sizeof(dlist));

    uint16_t n = 0;
    for (uint8_t page = p0; page <= p1; ++page) {
        memcpy(&s_win_buf[n],
               &scratch_buffer[(size_t)page * BUFFER_BYTE_WIDTH + BUFFER_X + c0],
               ncols);
        n += ncols;
    }
    spi_prepare_data();
    spi_transmit(s_win_buf, n);
}

// The visible window starts at column BUFFER_X of scratch_buffer.
void kdisp_send_window(void) {
    const int16_t panel = s_track_panel;
    s_track_panel = -1;                       // one-shot: this send consumes the tracking

    if (panel < 0) {                          // untracked (idle / Eden / DOOM): whole window
        send_window_rect(0, BUFFER_BYTE_VIS_WIDTH - 1, 0, BUFFER_BYTE_VIS_HEIGHT - 1);
        return;
    }

    // Scan the visible window for the new content's bbox (col x page granularity).
    uint8_t nc0 = 0xFF, nc1 = 0, np0 = 0xFF, np1 = 0;
    for (uint8_t page = 0; page < BUFFER_BYTE_VIS_HEIGHT; ++page) {
        const uint8_t *row = &scratch_buffer[(size_t)page * BUFFER_BYTE_WIDTH + BUFFER_X];
        bool page_has = false;
        for (uint8_t c = 0; c < BUFFER_BYTE_VIS_WIDTH; ++c) {
            if (row[c]) { page_has = true; if (c < nc0) nc0 = c; if (c > nc1) nc1 = c; }
        }
        if (page_has) { if (page < np0) np0 = page; if (page > np1) np1 = page; }
    }
    const bool new_empty = (np0 == 0xFF);

    win_bbox_t *prev = &s_prev_win[panel];
    const bool prev_empty = (prev->c0 == WIN_BBOX_EMPTY);

    if (!(new_empty && prev_empty)) {
        // Send union(prev, new) — erases the old content and draws the new.
        uint8_t uc0 = 0xFF, uc1 = 0, up0 = 0xFF, up1 = 0;
        if (!new_empty)  { uc0 = nc0;      uc1 = nc1;      up0 = np0;      up1 = np1;      }
        if (!prev_empty) {
            if (prev->c0 < uc0) uc0 = prev->c0;
            if (prev->c1 > uc1) uc1 = prev->c1;
            if (prev->p0 < up0) up0 = prev->p0;
            if (prev->p1 > up1) up1 = prev->p1;
        }
        send_window_rect(uc0, uc1, up0, up1);
    }

    // Remember the new content as this panel's window for next time.
    if (new_empty) { prev->c0 = WIN_BBOX_EMPTY; }
    else           { prev->c0 = nc0; prev->c1 = nc1; prev->p0 = np0; prev->p1 = np1; }
}

void kdisp_invert(bool invert) {
    //spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);
    spi_prepare_commands();
    spi_write(invert ? SSD1306_INVERTDISPLAY : SSD1306_NORMALDISPLAY);
    //spi_stop();
}

void kdisp_scroll_vlines(uint8_t lines0to63) {
    spi_prepare_commands();
    spi_write(SSD1306_SET_VERTICAL_SCROLL_AREA);
    spi_write(0); //fixed lines
    spi_write(lines0to63);
}

void kdisp_scroll(bool activate) {
    //spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);
    spi_prepare_commands();
    spi_write(activate ? SSD1306_ACTIVATE_SCROLL : SSD1306_DEACTIVATE_SCROLL);
    //spi_stop();
}

//also setup the lines to scroll via kdisp_scroll_vlines
void kdisp_scroll_modeh(bool left, uint8_t hspeed0to7) {
    spi_prepare_commands();
    if(left) {
        spi_write(SSD1306_LEFT_HORIZONTAL_SCROLL);
    } else {
        spi_write(SSD1306_RIGHT_HORIZONTAL_SCROLL);
    }
    spi_write(0); //dummy
    spi_write(0); //start page
    switch(hspeed0to7) {
        case 0: spi_write(7); break; //2
        case 1: spi_write(4); break; //3
        case 2: spi_write(5); break; //4
        case 3: spi_write(0); break; //5
        case 4: spi_write(6); break; //25
        case 5: spi_write(1); break; //64
        case 6: spi_write(2); break; //128
        default: spi_write(3); break; //256
    }

    spi_write(0x05); //end page, maybe as param?
    spi_write(0); //dummy
    spi_write(0xff); //dummy
}

//also setup the lines to scroll via kdisp_scroll_vlines
void kdisp_scroll_modehv(bool left, uint8_t hspeed0to7, uint8_t voffset0to63) {
    spi_prepare_commands();
    if(left) {
        spi_write(SSD1306_VERTICAL_AND_LEFT_HORIZONTAL_SCROLL);
    } else {
        spi_write(SSD1306_VERTICAL_AND_RIGHT_HORIZONTAL_SCROLL);
    }
    spi_write(0); //dummy
    spi_write(0); //start page
    switch(hspeed0to7) {
        case 0: spi_write(7); break; //2
        case 1: spi_write(4); break; //3
        case 2: spi_write(5); break; //4
        case 3: spi_write(0); break; //5
        case 4: spi_write(6); break; //25
        case 5: spi_write(1); break; //64
        case 6: spi_write(2); break; //128
        default: spi_write(3); break; //256
    }

    spi_write(0x05); //end page, maybe as param?
    spi_write(voffset0to63&63);
}

void kdisp_set_contrast(uint8_t contrast) {
    //spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);
    spi_prepare_commands();
    spi_write(SSD1306_SETCONTRAST);
    spi_write(contrast);
    //spi_stop();
}

void kdisp_enable(bool enable) {
    //spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);
    spi_prepare_commands();
    spi_write(enable ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
    //spi_stop();
}

void kdisp_hw_setup(void) {
    //make sure the pins are output pins and low
    #if defined(KEY_DISPLAYS_VDD_PIN)
        gpio_set_pin_output(KEY_DISPLAYS_VDD_PIN);
        gpio_write_pin_low(KEY_DISPLAYS_VDD_PIN);
    #endif

    #if defined(KEY_DISPLAYS_VBAT_PIN)
        gpio_set_pin_output(KEY_DISPLAYS_VBAT_PIN);
        gpio_write_pin_low(KEY_DISPLAYS_VBAT_PIN);
    #endif

    sr_hw_setup();
}

void kdisp_init(const int8_t num_shift_regs) {
    // first turn on logic power supply
    #if defined(KEY_DISPLAYS_VDD_PIN)
        gpio_set_pin_output(KEY_DISPLAYS_VDD_PIN);
        gpio_write_pin_high(KEY_DISPLAYS_VDD_PIN);
        wait_ms(5);
    #endif

    // and then the power supply for the displays
    #if defined(KEY_DISPLAYS_VBAT_PIN)
        gpio_set_pin_output(KEY_DISPLAYS_VBAT_PIN);
        gpio_write_pin_high(KEY_DISPLAYS_VBAT_PIN);
    #endif

    sr_init();

    //make sure we are talking to all shift registers
    uint8_t all[num_shift_regs];
    for(int8_t i=0;i<num_shift_regs;++i) {
        all[i] = 0;
    }
    sr_shift_out_buffer_latch(all, num_shift_regs);


    spi_init();
    spi_start(SPI_SS_PIN, false, SPI_MODE, SPI_DIVISOR);

    peripherals_reset();
}

void kdisp_setup(bool turn_on) {

    spi_prepare_commands();

    spi_write(SSD1306_DISPLAYOFF);
    static const uint8_t PROGMEM clockDiv[] = {SSD1306_SETDISPLAYCLOCKDIV, 0x80};
    spi_transmit(clockDiv, sizeof(clockDiv));
    static const uint8_t PROGMEM dispOffset[] = {SSD1306_SETDISPLAYOFFSET, 0x00};
    spi_transmit(dispOffset, sizeof(dispOffset));
    spi_write(SSD1306_SETSTARTLINE | 0x0);
    spi_write(SSD1306_DISPLAYALLON_RESUME);
    spi_write(SSD1306_NORMALDISPLAY);
    static const uint8_t PROGMEM chargePump[] = {SSD1306_CHARGEPUMP, 0x95};  // 0x14?
    spi_transmit(chargePump, sizeof(chargePump));
    static const uint8_t PROGMEM memMode[] = {SSD1306_MEMORYMODE, 0x00};
    spi_transmit(memMode, sizeof(memMode));
    spi_write(SSD1306_SEGREMAP | 0x1); //rotate by 180: remove 0x01
    spi_write(SSD1306_COMSCANDEC); //rotate by 180: SSD1306_COMSCANINC
    static const uint8_t PROGMEM contrast[] = {SSD1306_SETCONTRAST, 0x00};
    spi_transmit(contrast, sizeof(contrast));
    spi_write(SSD1306_SETPRECHARGE);
    spi_write(0x22);  // ext vcc
    static const uint8_t PROGMEM vCom[] = {SSD1306_SETVCOMDETECT, 0x20};
    spi_transmit(vCom, sizeof(vCom));
    spi_write(SSD1306_SETMULTIPLEX);
    spi_write(40 - 1);  // height - 1
    spi_write(SSD1306_SETCOMPINS);
    spi_write(0x12);

    static const uint8_t PROGMEM fin[] = {0xad, 0x30};
    spi_transmit(fin, sizeof(fin));

    if(turn_on) {
        spi_write(SSD1306_DISPLAYON);
    }

    //spi_stop();
}
