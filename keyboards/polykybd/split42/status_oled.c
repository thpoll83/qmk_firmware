// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "status_oled.h"
#include "keys_com/layer_names.h"
#include "lib/display/oled_helper.h"

#include "split42.h"
#include "lib/split_link/bridge_helper.h"
#include "lib/system/state.h"
#include "lib/split_link/side.h"
#include "../base/com.h"
#include "lib/drivers/disp_array.h"
#include "../base/glyph_meta.h"
#include "../base/text_helper.h"
#include "fonts/NotoSans_Medium_Base_8pt.h"
#include "../lang/named_glyphs.h"
#include "../config.h"                          // FULL_BRIGHT

// _Nano_ 10px for the language code and the layout name. Defined in poly_keymap.c's
// translation unit (nano_font.h); extern avoids a duplicate definition.
extern const GFXfont NotoSans_Regular_Nano_10px7b;

#include QMK_KEYBOARD_H
#include "quantum.h"

#include <stdint.h>
#include <stdio.h>

// Status-OLED chrome comes from the resident font set at the front of g_all_fonts[].
#include "base/fontpack.h"
#include "lib/drivers/fw_staging.h"  // fw_staging_active_target/image_size/next_offset, FW_TARGET_*
#include "keys_com/poly_keymap.h"
#include "base/user_lang_store.h"   // ulang_code_part(): "haw-US" over two lines
#include "keys_com/user_lang_type.h" // the Korean syllable that waits
#include "lib/display/jamo_small.h"
#include "lib/display/kana_small.h"

// Role icons are shared with split72 (oled_helper.c).

/*
 * Portrait status screen. The 128x32 OLED is mounted rotated 90°, so it reads as
 * 32 wide x 128 tall. oled_write_raw() bypasses QMK's OLED_ROTATION, so the layout is
 * composed in logical 32x128 space and pset() rotates each pixel. Preview:
 * dev/tools/status_oled42_preview.py (--diag for the clip check).
 *
 *   logical portrait (both halves)          left side        right side
 *   ─────────────────────────────           ─────────        ──────────
 *   role icon + Usb/Lnk                      brightness bars   Num lock
 *   layer icon + number                      WPM + value       Caps lock
 *   layout name (Nano 10px, native)          ┐
 *   [ per-side band ]                         ┴ globe + lang index (both)
 *   globe + lang index                        side L/R (both, very bottom)
 */
#define P_W 32                 // logical portrait width  (= physical panel height)
#define P_H 128                // logical portrait height (= physical panel width)
#define STATUS_STRIDE 128      // scratch page-buffer stride (BUFFER_BYTE_WIDTH)

// 90° mapping: logical (lx,ly) -> physical page format. The only orientation setting:
// flip it if the screen is upside down or mirrored.
#define POLY42_STATUS_ROT_CW 1
static inline void pset(uint8_t* buf, int lx, int ly) {
    if ((unsigned)lx >= P_W || (unsigned)ly >= P_H) return;   // clips negative too
#if POLY42_STATUS_ROT_CW
    int px = ly;               int py = (P_W - 1) - lx;
#else
    int px = (P_H - 1) - ly;   int py = lx;
#endif
    buf[(py >> 3) * STATUS_STRIDE + px] |= (uint8_t)(1u << (py & 7));
}

// Blit a full-scale glyph at (x, baseline) in logical coords. Returns its xAdvance.
static int pdraw_glyph(const GFXfont* const* fonts, font_count_t n, int x, int baseline, uint32_t cp, uint8_t* buf) {
    const GFXfont* f;
    const GFXglyph* g = kdisp_gfx_glyph_font(fonts, n, cp, &f);
    if (!g) return 0;
    uint32_t bo = glyph_bitmap_offset(g);
    int w = glyph_width(g), h = glyph_height(g);
    // ⚠️ Signed (base/glyph_meta.h); read unsigned, a yOffset of -8 becomes 248.
    int xo = glyph_x_offset(g), yo = glyph_y_offset(g);
    const uint8_t* bmp = font_bitmap(f);
    const uint8_t cb = (h > 0) ? glyph_col_bytes((uint8_t)h) : 0;
    for (int gy = 0; gy < h; gy++) {
        const uint32_t vbase = glyph_row_base(bo, (uint16_t)gy);
        const uint8_t  vmsk  = glyph_row_mask((uint16_t)gy);
        for (int gx = 0; gx < w; gx++)
            if (glyph_row_pixel_lit(bmp, vbase, vmsk, cb, (uint16_t)gx))
                pset(buf, x + xo + gx, baseline + yo + gy);
    }
    return glyph_x_advance(g);
}

static int ptext_adv(const GFXfont* const* fonts, font_count_t n, const uint32_t* t) {
    int w = 0;
    for (; *t; t++) { const GFXfont* f; const GFXglyph* g = kdisp_gfx_glyph_font(fonts, n, *t, &f); if (g) w += glyph_x_advance(g); }
    return w;
}

static void pdraw_text(const GFXfont* const* fonts, font_count_t n, int x, int baseline, const uint32_t* t, uint8_t* buf) {
    for (; *t; t++) x += pdraw_glyph(fonts, n, x, baseline, *t, buf);
}

static void pdraw_text_center(const GFXfont* const* fonts, font_count_t n, int baseline, const uint32_t* t, uint8_t* buf) {
    int x = (P_W - ptext_adv(fonts, n, t)) / 2; if (x < 0) x = 0;
    pdraw_text(fonts, n, x, baseline, t, buf);
}

static void pdraw_glyph_center(const GFXfont* const* fonts, font_count_t n, int baseline, uint32_t cp, uint8_t* buf) {
    const GFXfont* f; const GFXglyph* g = kdisp_gfx_glyph_font(fonts, n, cp, &f); if (!g) return;
    int x = (P_W - glyph_x_advance(g)) / 2; if (x < 0) x = 0;
    pdraw_glyph(fonts, n, x, baseline, cp, buf);
}

// Draw a glyph downsampled 2x, raw top-left at (x, top_y). Returns the halved height.
static int pdraw_glyph_half(const GFXfont* const* fonts, font_count_t n, int x, int top_y, uint32_t cp, uint8_t* buf) {
    const GFXfont* f; const GFXglyph* g = kdisp_gfx_glyph_font(fonts, n, cp, &f); if (!g) return 0;
    uint32_t bo = glyph_bitmap_offset(g);
    int w = glyph_width(g), h = glyph_height(g);
    const uint8_t* bmp = font_bitmap(f);
    const uint8_t cb = (h > 0) ? glyph_col_bytes((uint8_t)h) : 0;
    for (int gy = 0; gy < h; gy++) {
        const uint32_t vbase = glyph_row_base(bo, (uint16_t)gy);
        const uint8_t  vmsk  = glyph_row_mask((uint16_t)gy);
        for (int gx = 0; gx < w; gx++)
            if (glyph_row_pixel_lit(bmp, vbase, vmsk, cb, (uint16_t)gx))
                pset(buf, x + gx / 2, top_y + gy / 2);
    }
    return (h + 1) / 2;
}

// The layout name is drawn at native size in the 10px face; a 2x2-OR downsample of a
// larger face closes the counters. Cap top on logical row 52; cap height 7.
#define LAYOUT_NAME_BASE 59

static void pdraw_bitmap(const uint8_t* pgm, int ox, int oy, int w, int h, uint8_t* buf) {
    int bw = (w + 7) / 8;
    for (int gy = 0; gy < h; gy++)
        for (int gx = 0; gx < w; gx++)
            if (pgm_read_byte(&pgm[gy * bw + (gx >> 3)]) & (0x80 >> (gx & 7)))
                pset(buf, ox + gx, oy + gy);
}

static uint8_t count_jamo(const uint32_t* t) {
    uint8_t n = 0;
    while (t[n]) n++;
    return n;
}

// Jamo of a Korean syllable, two in a line.
static void pdraw_jamo(int top_y, const uint32_t* t, uint8_t* buf) {
    for (int n = 0; t[n]; n++) {
        const uint8_t* bitmap = jamo_small(t[n]);
        if (bitmap) {
            pdraw_bitmap(bitmap, 4 + n % 2 * (JAMO_SMALL_SIZE + 2), top_y + n / 2 * (JAMO_SMALL_SIZE + 1),
                         JAMO_SMALL_SIZE, JAMO_SMALL_SIZE, buf);
        }
    }
}

// A frame of 1 px with the corners of kdisp_draw_round_rect(.., 3).
static void pdraw_frame(int x, int y, int w, int h, uint8_t* buf) {
    const int x1 = x + w - 1, y1 = y + h - 1;
    for (int i = x + 2; i <= x1 - 2; i++) { pset(buf, i, y); pset(buf, i, y1); }
    for (int i = y + 2; i <= y1 - 2; i++) { pset(buf, x, i); pset(buf, x1, i); }
    pset(buf, x + 1, y + 1); pset(buf, x1 - 1, y + 1);
    pset(buf, x + 1, y1 - 1); pset(buf, x1 - 1, y1 - 1);
}

// The jamo that wait (user_lang_type_syllable), which blink, and 24 px below in a frame those of the
// syllable that was typed last. The place has room for two lines of each, up to 4 jamo: with
// 5 in one of them the frame is left out. 51 px high.
#define SYLLABLE_ROOM 4
static void pdraw_syllables(int top_y, const uint32_t* waits, uint8_t* buf) {
    if (user_lang_type_blink_on()) pdraw_jamo(top_y, waits, buf);
    uint32_t done[HANGUL_MAX_KEYS + 1];
    user_lang_type_done(done);
    const uint8_t n = count_jamo(done);
    if (n == 0 || n > SYLLABLE_ROOM || count_jamo(waits) > SYLLABLE_ROOM) return;
    pdraw_frame(2, top_y + 24, n == 1 ? JAMO_SMALL_SIZE + 4 : 2 * JAMO_SMALL_SIZE + 6,
                (n + 1) / 2 * (JAMO_SMALL_SIZE + 1) + 3, buf);
    pdraw_jamo(top_y + 26, done, buf);
}

// The end of the Japanese text that waits, in the same place: four lines, each as wide as two
// kana. The letters at the end that are no kana yet blink.
#define KANA_LINE_W (2 * KANA_SMALL_SIZE)
#define KANA_LINES  4
#define KANA_MAX_SHOWN (KANA_LINES * KANA_LINE_W / KANA_SMALL_LATIN)
// Draws text[0 .. n) when `buf` is set. Returns the number of lines.
static uint8_t pdraw_kana_lines(int top_y, const uint32_t* text, uint8_t n, uint8_t* buf) {
    uint8_t lines = 1, width;
    int     x     = 0;
    for (uint8_t i = 0; i < n; i++, x += width) {
        const uint8_t* bitmap = kana_small(text[i], &width);
        if (x + width > KANA_LINE_W) {
            x = 0;
            lines++;
        }
        if (bitmap && buf) pdraw_bitmap(bitmap, 4 + x, top_y + (lines - 1) * KANA_SMALL_SIZE, width, KANA_SMALL_SIZE, buf);
    }
    return lines;
}

// The signs . , : are Latin now, because a digit is before the cursor. In the middle of the
// place: 16 of the 48 px.
static void pdraw_number_mark(int top_y, uint8_t* buf) {
    const uint32_t* text = (const uint32_t*)CHINESE_NUMBER_MARK;
    const int       x    = (P_W - 3 * KANA_SMALL_LATIN) / 2;
    uint8_t         width;
    pdraw_frame(x - 2, top_y + 16, 3 * KANA_SMALL_LATIN + 4, KANA_SMALL_SIZE + 4, buf);
    for (uint8_t i = 0; i < 3; i++) {
        pdraw_bitmap(kana_small(text[i], &width), x + i * KANA_SMALL_LATIN, top_y + 18, KANA_SMALL_LATIN, KANA_SMALL_SIZE, buf);
    }
}

static void pdraw_kana(int top_y, const uint32_t* text, uint8_t n, uint8_t open, uint8_t* buf) {
    while (pdraw_kana_lines(top_y, text, n, NULL) > KANA_LINES) {
        text++;
        n--;
    }
    pdraw_kana_lines(top_y, text, user_lang_type_blink_on() ? n : n - open, buf);
}

// The text that the keyboard makes itself. False: it makes none now.
static bool pdraw_waiting_text(int top_y, uint8_t* buf) {
    uint32_t text[KANA_MAX_SHOWN];
    uint8_t  n, open;
    _Static_assert(KANA_MAX_SHOWN > HANGUL_MAX_KEYS, "text[] is for both languages");
    if (user_lang_type_syllable(text)) {
        pdraw_syllables(top_y, text, buf);
        return true;
    }
    if (!user_lang_type_kana(text, KANA_MAX_SHOWN, &n, &open)) return false;
    pdraw_kana(top_y, text, n, open, buf);
    if (n == 0 && user_lang_type_after_digit(false)) pdraw_number_mark(top_y, buf);
    return true;
}

// 10-segment brightness gauge (contrast 0..FULL_BRIGHT), left-aligned staircase like
// split72's at half the pitch. Unlit segments keep a 1px foot.
#define P42_GAUGE_MIN_H 2
static void pdraw_brightness(uint8_t contrast, int bottom_y, uint8_t* buf) {
    int bars = (contrast * 10 + FULL_BRIGHT / 2) / FULL_BRIGHT; if (bars > 10) bars = 10;
    for (int i = 0; i < 10; i++) {
        int bx = i * 3;
        int h  = (i < bars) ? P42_GAUGE_MIN_H + i : 1;
        for (int yy = 0; yy < h; yy++) { pset(buf, bx, bottom_y - yy); pset(buf, bx + 1, bottom_y - yy); }
    }
}
#define P42_GAUGE_H (P42_GAUGE_MIN_H + 9)   // tallest bar == band height

void oled_update_buffer(void) {
    uint8_t* buf = get_scratch_buffer();
    kdisp_set_buffer(0);                            // clear the whole scratch to black

    const poly_layer_t* gl = get_global_layer();
    const poly_sync_t*  ls = get_local_state();
    const GFXfont* nanoFont[] = { &NotoSans_Regular_Nano_10px7b };
    const GFXfont* tinyFont[] = { &NotoSans_Regular_Nano_10px7b };
    uint32_t nbuf[8];

    // Row 1: role icon + word. The Link icon is half off the left edge; pset() clips it.
    if (is_usb_host_side()) { pdraw_bitmap(usb_status_bitmap,  -3, 0, 16, 16, buf); pdraw_text(tinyFont, 1, 10, 12, U"Usb", buf); }
    else                    { pdraw_bitmap(link_status_bitmap, -8, 0, 16, 16, buf); pdraw_text(tinyFont, 1, 10, 12, U"Lnk", buf); }

    // At 32px there is no room to repeat panels: the layout half shows layer, layout,
    // brightness and speed; the lock half shows the locks and the language slot.
    const bool locks_side = (!side_is_undecided() && !is_left_side());
    // Only on the half with the USB cable: the other one does not know the text that waits. It
    // takes the place of the layout name and the brightness, or of the language slot.
    const bool text = pdraw_waiting_text(locks_side ? 64 : 43, buf);
    if (!locks_side) {
        // Layer icon + number
        pdraw_glyph(g_all_fonts, g_all_font_count, 0, 41, ICON_LAYER[0], buf);
        hex_to_u32_string(nbuf, sizeof(nbuf), get_highest_layer(gl->layer));
        pdraw_text(tinyFont, 1, 18, 38, nbuf, buf);
        if (!text) {
            // Layout name, native size, centred.
            pdraw_text_center(nanoFont, 1, LAYOUT_NAME_BASE, poly_layout_name_short(get_local_layer()->def_layer), buf);
            pdraw_brightness(ls->contrast, 82, buf);
        }
        // Typing speed: dial over the value, 2 px lower under the frame of a syllable
        const int dy = text ? 2 : 0;
        pdraw_bitmap(wpm_gauge_bitmap, (P_W - WPM_ICON_W) / 2, 93 + dy, WPM_ICON_W, WPM_ICON_H, buf);
        num_to_u32_string(nbuf, sizeof(nbuf), get_current_wpm());
        pdraw_text_center(tinyFont, 1, 110 + dy, nbuf, buf);
    } else {
        pdraw_glyph_center(g_all_fonts, g_all_font_count, 36, gl->led_state.num_lock  ? ICON_NUMLOCK_ON[0] : ICON_NUMLOCK_OFF[0], buf);
        pdraw_glyph_center(g_all_fonts, g_all_font_count, 60, gl->led_state.caps_lock ? ICON_CAPSLOCK_ON[0] : ICON_CAPSLOCK_OFF[0], buf);
        // Globe (half-scale) with "xx-YY" stacked under it: one line does not fit
        // ("mn-MN" is 40px at 6pt).
        const int gh = text ? 0 : pdraw_glyph_half(g_all_fonts, g_all_font_count, (P_W - 20) / 2, 68, 0x1F310 /*🌐*/, buf);
        const uint32_t* code = poly_lang_code(ls->lang);
        for(uint8_t half = 0; half < 2 && code[0] && !text; ++half) {
            ulang_code_part(code, half, nbuf);   // "haw-US" (a user slot) splits as "haw" / "US"
            pdraw_text_center(tinyFont, 1, 68 + gh + 12 + half * 12, nbuf, buf);
        }
    }

    // Physical side marker at the very bottom
    pdraw_text_center(tinyFont, 1, 127, side_is_undecided() ? U"?" : (is_left_side() ? U"L" : U"R"), buf);
}

// Flash-in-progress screen (128x32). During a firmware flash the master shows a static
// notice and the slave shows the progress bar.
void oled_update_buffer_fw_update(void) {
    uint32_t buffer[8];
    kdisp_set_buffer(0);
    const GFXfont* smallFont[] = { &NotoSans_Regular_Small_15px7b };
    uint8_t target = fw_staging_active_target();
    bool    fonts = (target == FW_TARGET_FONTPACK || target == FW_TARGET_DOOMWAD);
    uint8_t pct   = fw_update_percent();

    if (!fonts && is_keyboard_master()) {
        // Firmware, master half: static notice (only 32 px tall → two lines).
        kdisp_write_gfx_text(smallFont, 1, 0, 12, U"PolyKybd");
        kdisp_write_gfx_text(smallFont, 1, 0, 28, U"FW Staging...");
        return;
    }

    // During the erase, "0%" and an empty bar looked stalled.
    const bool erasing = fw_update_erasing();

    if (fonts) {
        // Name the bundle being written (fixed slot) so progress shows bundle-by-bundle.
        const char* bname = fontpack_slot_name(fw_staging_fontpack_slot_off());
        kdisp_write_gfx_text(smallFont, 1, 0, 10, U"Fonts:");
        if (bname) {
            ascii_to_u32_string(buffer, sizeof(buffer), bname);
            kdisp_write_gfx_text(smallFont, 1, 44, 10, buffer);
        }
        if (erasing) {
            kdisp_write_gfx_text(smallFont, 1, 0, 22, U"Erasing...");
            return;
        }
        oled_fw_update_percent(smallFont, 24, 22, pct);
        kdisp_write_gfx_text(smallFont, 1, 24, 22, U"% — do not unplug");
    } else if (erasing) {
        kdisp_write_gfx_text(smallFont, 1, 0, 12, U"PolyKybd");
        kdisp_write_gfx_text(smallFont, 1, 0, 28, U"FW Erasing...");
        return;
    } else {
        // Firmware, slave half: live progress.
        kdisp_write_gfx_text(smallFont, 1, 0, 10, U"Progress:");
        oled_fw_update_percent(smallFont, 84, 10, pct);
        kdisp_write_gfx_text(smallFont, 1, 84, 10, U"%");
    }
    oled_fw_update_progress_bar(25, 31, pct);
}
