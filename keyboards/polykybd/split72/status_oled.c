// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "status_oled.h"

#include "split72.h"
#include "lib/split_link/bridge_helper.h"
#include "lib/system/state.h"
#include "lib/split_link/side.h"
#include "../base/com.h"
#include "lib/drivers/disp_array.h"
#include "../base/text_helper.h"
#include "fonts/NotoSans_Medium_Base_8pt.h"
// _Mid_ (19px) font, defined in poly_keymap.c's translation unit. Use extern; including
// util_font.h again would duplicate its PROGMEM tables.
extern const GFXfont NotoSans_Regular_Mid_19px7b;
// _Nano_ (10px), same ownership. Only for the language index: "159" is 25px in the 8pt
// status font, wider than the 17px column; at 6pt it is 19px.
extern const GFXfont NotoSans_Regular_Nano_10px7b;
#include "../lang/named_glyphs.h"
#include "lib/display/oled_helper.h"

#include QMK_KEYBOARD_H
#include "quantum.h"

#include <stdint.h>
#include <stdio.h>

// Status-OLED chrome comes from the resident font set at the front of g_all_fonts[].
#include "base/fontpack.h"
#include "lib/drivers/fw_staging.h"  // fw_staging_active_target/image_size/next_offset, FW_TARGET_*
#include "keys_com/poly_keymap.h"
#include "features/emoji/emoji_layer.h"
#include "keys_com/layers.h"
#include "base/user_lang_store.h"   // ulang_code_part(): "haw-US" over two lines
#include "keys_com/user_lang_type.h" // the Korean or Japanese text that waits
#include "lib/display/jamo_small.h"
#include "lib/display/kana_small.h"

// Top-row role icons are shared with split42 (oled_helper.c).

// Keycap-brightness gauge (row 3 of the left/USB panel): 11x11 sun, then a bar meter.
static const uint8_t brightness_sun_bitmap[] PROGMEM = {
    0x04, 0x00,
    0x44, 0x40,
    0x20, 0x80,
    0x0e, 0x00,
    0x1f, 0x00,
    0xdf, 0x60,
    0x1f, 0x00,
    0x0e, 0x00,
    0x20, 0x80,
    0x44, 0x40,
    0x04, 0x00,
};
#define SUN_W 11
#define SUN_H 11

// Language-slot globe (row 4). Hand-drawn: the U+1F310 emoji is 20x20 even halved,
// too tall for this ~16px row. The curved meridians make it read as a globe.
static const uint8_t lang_globe_bitmap[] PROGMEM = {
    0x0f, 0x80,
    0x38, 0xe0,
    0x68, 0xb0,
    0x48, 0x90,
    0x90, 0x48,
    0x90, 0x48,
    0xff, 0xf8,
    0x90, 0x48,
    0x90, 0x48,
    0x48, 0x90,
    0x68, 0xb0,
    0x38, 0xe0,
    0x0f, 0x80,
};
#define GLOBE_W 13
#define GLOBE_H 13

// The RGB-off layout draws the real globe (U+1F310, halved to 20x20). It fits only
// because that panel moves its text origin to 26; the RGB-on row 4 keeps the bitmap.

// The status font is ASCII only, so the degree sign is a bitmap.
static const uint8_t degree_ring_bitmap[] PROGMEM = {    // 3x3 degree sign
    0xe0, 0xa0, 0xe0,
};
#define DEGREE_W 3
#define DEGREE_H 3
static const uint8_t superscript2_bitmap[] PROGMEM = {   // 5x6, for "Splash²"
    0x70, 0x88, 0x10, 0x20, 0x40, 0xf8,
};
#define SUPER2_W 5
#define SUPER2_H 6

// Saturation / value markers for the RGB panel's bottom row (~12px high). An icon must
// be <= 9px wide for a group to fit next to "100%". Droplet = saturation, sun = value.
static const uint8_t sat_droplet_bitmap[] PROGMEM = {   // 9x10
    0x08, 0x00,
    0x08, 0x00,
    0x1c, 0x00,
    0x1c, 0x00,
    0x3e, 0x00,
    0x7f, 0x00,
    0x7f, 0x00,
    0x7f, 0x00,
    0x3e, 0x00,
    0x1c, 0x00,
};
#define DROPLET_W 9
#define DROPLET_H 10
#define DROPLET_Y 53                                    // bottom row lands on the digits'
static const uint8_t val_sun_bitmap[] PROGMEM = {       // 9x9
    0x08, 0x00,
    0x41, 0x00,
    0x1c, 0x00,
    0x3e, 0x00,
    0xbe, 0x80,
    0x3e, 0x00,
    0x1c, 0x00,
    0x41, 0x00,
    0x08, 0x00,
};
#define SUN_SMALL_W 9
#define SUN_SMALL_H 9
#define SUN_SMALL_Y 54
#define SV_ICON_GAP 2

// A 0..255 byte as a rounded percentage. Saturation only; value has its own scale.
static uint8_t byte_to_percent(uint8_t v) {
    return (uint8_t)(((uint16_t)v * 100u + 127u) / 255u);
}

// The value against RGB_MATRIX_MAXIMUM_BRIGHTNESS (100), not 255. The clamp guards an
// EEPROM written by a build with a higher cap.
static uint8_t val_to_percent(uint8_t v) {
    if(v > RGB_MATRIX_MAXIMUM_BRIGHTNESS) v = RGB_MATRIX_MAXIMUM_BRIGHTNESS;
    return (uint8_t)(((uint16_t)v * 100u + (RGB_MATRIX_MAXIMUM_BRIGHTNESS / 2u))
                     / RGB_MATRIX_MAXIMUM_BRIGHTNESS);
}

// "<pct>%" into a uint32_t[] (the kdisp text pipeline is 32-bit).
// ⚠️ Takes uint32_t*, not char*: a widening cast is what -Wcast-align rejects (rules.mk).
static void pct_to_u32_string(uint32_t* out, uint8_t out_len, uint8_t pct) {
    uint32_t* s = out;
    uint8_t   cap = out_len / (uint8_t)sizeof(uint32_t);
    uint8_t   i = 0;
    uint32_t digits[6];
    num_to_u32_string(digits, sizeof(digits), pct);
    for(uint8_t d = 0; digits[d] && i < cap; ++d) s[i++] = digits[d];
    if(i < cap) s[i++] = U'%';
    if(i < cap) s[i] = 0;
}

// RGB speed as a vertical gauge in the indicator column, in the footprint of the
// Num/Caps lock icons on the other panel (17 px wide, 2px rounded border), filled from
// the bottom.
// Width of the indicator column both panels reserve on their inner edge.
#define COL_W 17

#define SPEED_BOX_Y 0
#define SPEED_BOX_W COL_W
#define SPEED_BOX_H 44                                     // Num Lock top .. Caps Lock bottom
#define SPEED_FILL_W (SPEED_BOX_W - 6)
#define SPEED_FILL_BOTTOM (SPEED_BOX_Y + SPEED_BOX_H - 4)  // last fillable row
#define SPEED_FILL_H (SPEED_BOX_H - 6)                     // full-scale column height

static void draw_speed_gauge(int8_t x, uint8_t speed) {
    kdisp_draw_round_rect(x, SPEED_BOX_Y, SPEED_BOX_W, SPEED_BOX_H, 3);
    kdisp_draw_round_rect((int8_t)(x + 1), SPEED_BOX_Y + 1, SPEED_BOX_W - 2, SPEED_BOX_H - 2, 2);
    const uint8_t fill = (uint8_t)(((uint16_t)speed * SPEED_FILL_H + 127u) / 255u);
    if(fill) {
        kdisp_fill_rect((int8_t)(x + 3), (int8_t)(SPEED_FILL_BOTTOM - fill + 1), SPEED_FILL_W, (int8_t)fill);
    }
}

// Bars sit one pixel above the row baseline and stay clear of the row above.
#define GAUGE_SEGMENTS 10
#define GAUGE_BAR_W    4
#define GAUGE_PITCH    6
#define GAUGE_MIN_H    3   // height of the first (leftmost) bar; each next one is +1

// Staircase meter with `level` of GAUGE_SEGMENTS bars lit. An unlit bar keeps a 1px
// foot so the full scale stays visible.
static void draw_brightness_bars(int8_t x, int8_t bottom_y, uint8_t level) {
    for (uint8_t i = 0; i < GAUGE_SEGMENTS; ++i) {
        const int8_t bx = (int8_t)(x + i * GAUGE_PITCH);
        const int8_t h  = (int8_t)(GAUGE_MIN_H + i);
        if (i < level) {
            kdisp_fill_rect(bx, (int8_t)(bottom_y - h + 1), GAUGE_BAR_W, h);
        } else {
            kdisp_fill_rect(bx, bottom_y, GAUGE_BAR_W, 1);
        }
    }
}

// contrast (0..FULL_BRIGHT) -> lit bars, rounded so a low nonzero value lights one bar.
static uint8_t brightness_to_level(uint8_t contrast) {
    if (contrast > FULL_BRIGHT) contrast = FULL_BRIGHT;
    uint8_t level = (uint8_t)(((uint16_t)contrast * GAUGE_SEGMENTS + (FULL_BRIGHT / 2)) / FULL_BRIGHT);
    if (level > GAUGE_SEGMENTS) level = GAUGE_SEGMENTS;
    return level;
}

// Row baselines. The last row ends on screen row 63. The spacing differs per panel
// because the descenders are on row B of the layout panel and row C of the RGB panel.
#define LOCK_ROW_B    29   // layout name          (19..33 incl. descenders)
#define LOCK_ROW_C    48   // speed + language     (36..48, globe is 13 tall)
#define LOCK_ROW_D    63   // brightness           (51..63, tallest bar is 12)
#define RGB_ROW_B     30   // effect index + name  (19..30)
#define RGB_ROW_C     45   // colour name + hue    (35..49 incl. descenders)
#define RGB_ROW_D     63   // saturation + value   (53..63)
// With RGB off the RGB panel is almost empty, so two groups move there and each
// panel uses three rows, again ending on row 63.
// The side marker is the last item in the indicator column on either panel.
// Caps Lock baseline, chosen so the gaps above the side marker are even.
// ⚠️ SPEED_BOX_H spans Num Lock top to Caps Lock bottom: keep it at CAPS_LOCK_BASE + 1.
#define CAPS_LOCK_BASE 43
#define SIDE_MARKER_BASE 63
#define OFF_ROW_B      37  // layout name  (27..41 incl. descenders)
#define OFF_ROW_C      63  // speed        (53..63; no globe here, so shorter than row C)
#define RGB_OFF_ROW_B  39  // "RGB Off"    (28..39 — no descenders, so 2px below the
                           //               layout name to keep ITS gaps even)
#define RGB_OFF_ROW_C  63  // brightness   (51..63)
#define OFF_GLOBE_Y    1   // big globe top, in the column the gauge vacated
#define OFF_CODE1_BASE 31  // "en" under it, then "US" under that -- the code does not fit
#define OFF_CODE2_BASE 43  // on one line in a 17px column ("TW" alone is 18px at 6pt)

// Brightness: sun icon, the value, then the meter, placeable at either panel's origin.
static void draw_brightness_row(const GFXfont* const* font, int8_t x, int8_t base_y, uint8_t contrast) {
    uint32_t buffer[8];
    kdisp_draw_bitmap(x, (int8_t)(base_y - 11), brightness_sun_bitmap, SUN_W, SUN_H);
    num_to_u32_string(buffer, sizeof(buffer), contrast);
    kdisp_write_gfx_text(font, 1, (int8_t)(x + 15), base_y, buffer);
    draw_brightness_bars((int8_t)(x + 40), (int8_t)(base_y - 1), brightness_to_level(contrast));
}

// Language slot for the indicator column: globe, then "xx-YY" on two lines, each
// centred on the column.
static void draw_lang_column(const GFXfont* const* font, int8_t x, poly_lang_t lang) {
    uint32_t line[4];
    const uint32_t* code = poly_lang_code(lang);
    // Wider than the column: pin it to the column origin.
    kdisp_draw_glyph_half_at(g_all_fonts, g_all_font_count, x, OFF_GLOBE_Y, U'\U0001F310');
    if(code[0] == 0) return;
    // Language over country; the line break replaces the separator.
    for(uint8_t half = 0; half < 2; ++half) {
        ulang_code_part(code, half, line);
        int8_t lo = 0, hi = 0;
        kdisp_gfx_text_bounds(font, 1, line, &lo, &hi);
        int8_t nx = (int8_t)(x + (COL_W - (hi - lo + 1)) / 2 - lo + 1);
        // "TW" is 1px wider than the column; clamp so it grows into the gutter.
        if(nx < x) nx = x;
        kdisp_write_gfx_text(font, 1, nx, half ? OFF_CODE2_BASE : OFF_CODE1_BASE, line);
    }
}

// The row of the Korean syllables, in place of the text of that row: on the left the jamo
// that wait (user_lang_type_syllable), which blink, and against `right` in a frame those of
// the syllable that was typed last. The frame is left out when it has no room.
#define JAMO_PITCH (JAMO_SMALL_SIZE + 2)

static uint8_t count_jamo(const uint32_t* text) {
    uint8_t n = 0;
    while(text[n]) ++n;
    return n;
}

static void draw_jamo(int8_t x, int8_t baseline, const uint32_t* text) {
    for(; *text; ++text, x += JAMO_PITCH) {
        const uint8_t* bitmap = jamo_small(*text);
        if(bitmap) kdisp_draw_bitmap(x, (int8_t)(baseline - JAMO_SMALL_SIZE + 1), bitmap, JAMO_SMALL_SIZE, JAMO_SMALL_SIZE);
    }
}

static void draw_syllables(int8_t left, int8_t right, int8_t baseline, const uint32_t* waits) {
    if(user_lang_type_blink_on()) draw_jamo(left, baseline, waits);
    uint32_t done[HANGUL_MAX_KEYS + 1];
    user_lang_type_done(done);
    const uint8_t n = count_jamo(done);
    // 1 px of frame and 1 px of space around the jamo; 3 px between the two syllables.
    const int16_t width = n * JAMO_PITCH + 2;
    const int16_t x     = right - width;
    if(n == 0 || x < left + count_jamo(waits) * JAMO_PITCH + 1) return;
    kdisp_draw_round_rect((int8_t)x, (int8_t)(baseline - JAMO_SMALL_SIZE - 1), (int8_t)width, JAMO_SMALL_SIZE + 4, 3);
    draw_jamo((int8_t)(x + 2), baseline, done);
}

// The Japanese text that waits, in the same row: as many of its last characters as fit. The
// letters at the end that are no kana yet blink.
#define KANA_ROW_MAX 18
static void draw_kana(int8_t left, int8_t right, int8_t baseline, const uint32_t* text, uint8_t n, uint8_t open) {
    uint8_t first = n, width;
    int16_t room  = right - left + 1;
    while(first > 0 && kana_small(text[first - 1], &width) && width <= room) {
        room -= width;
        --first;
    }
    if(!user_lang_type_blink_on()) n -= open;
    for(int8_t x = left; first < n; ++first, x += width) {
        const uint8_t* bitmap = kana_small(text[first], &width);   // sets width: before the call
        kdisp_draw_bitmap(x, (int8_t)(baseline - 9), bitmap, (int8_t)width, KANA_SMALL_SIZE);
    }
}

// The signs . , : are Latin now, because a digit is before the cursor: in the same row and frame
// as a Korean syllable that is done.
static void draw_number_mark(int8_t right, int8_t baseline) {
    const int8_t width = 3 * KANA_SMALL_LATIN + 4, x = (int8_t)(right - width);
    kdisp_draw_round_rect(x, (int8_t)(baseline - KANA_SMALL_SIZE + 1), width, KANA_SMALL_SIZE + 4, 3);
    draw_kana((int8_t)(x + 2), (int8_t)(right - 2), baseline, (const uint32_t*)CHINESE_NUMBER_MARK, 3, 0);
}

// The row of the text that the keyboard makes itself. False: it makes none now.
static bool draw_waiting_text(int8_t left, int8_t right, int8_t baseline) {
    uint32_t text[KANA_ROW_MAX];
    uint8_t  n, open;
    _Static_assert(KANA_ROW_MAX > HANGUL_MAX_KEYS, "text[] is for both languages");
    if(user_lang_type_syllable(text)) {
        draw_syllables(left, right, baseline, text);
        return true;
    }
    if(!user_lang_type_kana(text, KANA_ROW_MAX, &n, &open)) return false;
    draw_kana(left, right, baseline, text, n, open);
    if (n == 0 && user_lang_type_after_digit(false)) draw_number_mark(right, baseline);
    return true;
}

// Renders status screen with layer, lock states, RGB settings, display brightness, WPM, and language on OLED.
// The pad view needs POLYMOD_CIRQUE_GESTURES_ACTIVE (Cirque Pinnacle in absolute mode).
#ifdef COMMUNITY_MODULE_POLYMOD_CIRQUE_GESTURES_ENABLE
#    include "polymod_cirque_gestures.h"
#endif
#ifdef POLYMOD_CIRQUE_GESTURES_ACTIVE
#    define POLY_PAD_VIEW
#endif
#ifdef POLY_PAD_VIEW
#    include "polymod_cirque_gesture_fsm.h" /* the zone radii the view draws */

/* The trackpad view: shown while the pad is in use, until about a second after the
 * finger leaves. Drawn as a circle because the pad is round, although the sensor and
 * the gesture zones are square.
 * Radii must not overlap (else the finger dot merges with the rim or marker):
 * marker 32-33, rim 31, finger 0..27, dial ring 24.
 */
#    define PAD_CX 64
#    define PAD_CY 32
#    define PAD_R 31                 /* the pad rim: as large as 64 rows allow      */
#    define PAD_DOT_R (PAD_R - 4)    /* how far the finger dot travels              */
#    define PAD_RING_R ((PAD_DOT_R * POLY_GEST_RING_R) / (POLY_GEST_SPAN / 2))

static void pad_plot(int16_t x, int16_t y) {
    if (x < 0 || x > 127 || y < 0 || y > 63) return;
    kdisp_fill_rect((int8_t)x, (int8_t)y, 1, 1);
}

/* Midpoint circle. `dash` leaves two of every three spans out (the dial boundary). */
static void pad_circle(int16_t r, bool dash) {
    int16_t x = r, y = 0, err = 1 - r;
    uint8_t n = 0;
    while (x >= y) {
        if (!dash || (n % 3) == 0) {
            pad_plot(PAD_CX + x, PAD_CY + y);
            pad_plot(PAD_CX + y, PAD_CY + x);
            pad_plot(PAD_CX - y, PAD_CY + x);
            pad_plot(PAD_CX - x, PAD_CY + y);
            pad_plot(PAD_CX - x, PAD_CY - y);
            pad_plot(PAD_CX - y, PAD_CY - x);
            pad_plot(PAD_CX + y, PAD_CY - x);
            pad_plot(PAD_CX + x, PAD_CY - y);
        }
        n++;
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

/* The two corner markers, just outside the rim. Both span 29..61 degrees; tested as
 * integer slopes (tan = 554 and 1804 per 1000). `left` is the dial wedge, drawn
 * dashed to match the dial ring; solid means right click. */
static void pad_sector(bool left, bool dash) {
    for (int16_t y = -PAD_R - 4; y <= 0; y++) {
        for (int16_t x = 0; x <= PAD_R + 4; x++) {
            const int32_t rsq = (int32_t)x * x + (int32_t)y * y;
            if (rsq < (PAD_R + 1) * (PAD_R + 1) || rsq > (PAD_R + 4) * (PAD_R + 4)) continue;
            const int32_t up = -(int32_t)y * 1000;
            if (up < 554 * x || up > 1804 * x) continue;
            if (dash && ((x + y) & 2)) continue;
            pad_plot(PAD_CX + (left ? -x : x), PAD_CY + y);
        }
    }
}

static void pad_disc(int16_t cx, int16_t cy, int16_t r) {
    for (int16_t dy = -r; dy <= r; dy++) {
        for (int16_t dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy <= r * r) pad_plot(cx + dx, cy + dy);
        }
    }
}

void oled_draw_pad_view(void) {
    uint32_t          buf[16];
    poly_cirque_dbg_t d;
    /* 15px face. A three-digit value is ~24px wide and stays clear of the circle. */
    const GFXfont*    f[] = {&NotoSans_Regular_Small_15px7b};

    poly_cirque_debug_snapshot(&d);

    pad_circle(PAD_R, false);      /* the pad, as the hand meets it */
    pad_circle(PAD_RING_R, true);  /* where a dial arms             */
    pad_sector(false, false);      /* where a tap is a right click  */
    pad_sector(true, true);        /* the dedicated dial-start wedge */

    /* The finger, scaled by the pad's on-axis half-extent and clamped to the travel
     * radius, so a diagonal reach stays inside the circle. */
    if (d.down) {
        int32_t x = ((int32_t)d.px - POLY_GEST_SPAN / 2) * PAD_DOT_R / (POLY_GEST_SPAN / 2);
        int32_t y = ((int32_t)d.py - POLY_GEST_SPAN / 2) * PAD_DOT_R / (POLY_GEST_SPAN / 2);
        const int32_t msq = x * x + y * y;
        if (msq > (int32_t)PAD_DOT_R * PAD_DOT_R) {
            const int32_t m = (int32_t)poly_gest_isqrt((uint32_t)msq);
            if (m) {
                x = x * PAD_DOT_R / m;
                y = y * PAD_DOT_R / m;
            }
        }
        pad_disc((int16_t)(PAD_CX + x), (int16_t)(PAD_CY + y), d.tap_flash ? 4 : 2);
    }

    /* Position in the bottom corners, where the circle is narrowest. */
    num16_to_u32_string(buf, sizeof(buf), d.px);
    kdisp_write_gfx_text(f, 1, 0, 63, buf);
    num16_to_u32_string(buf, sizeof(buf), d.py);
    {
        int8_t lo, hi;
        kdisp_gfx_text_bounds(f, 1, buf, &lo, &hi);
        kdisp_write_gfx_text(f, 1, (int8_t)(127 - (hi - lo)), 63, buf);
    }
}

bool oled_pad_view_active(void) {
    poly_cirque_dbg_t d;
    poly_cirque_debug_snapshot(&d);
    return d.active;
}
#endif

void oled_update_buffer(void) {
    uint32_t buffer[32];

    kdisp_set_buffer(0);

#ifdef POLY_PAD_VIEW
    /* Only while the pad is in use — otherwise the normal status screen stands. */
    if (is_right_side() && oled_pad_view_active()) {
        oled_draw_pad_view();
        return;
    }
#endif

    const poly_layer_t* global_layer = get_global_layer();
    // Top row shares _Mid_ with the fw-update screens.
    const GFXfont* displayFont[] = { &NotoSans_Regular_Mid_19px7b };
    const GFXfont* smallFont[] = { &NotoSans_Regular_Small_15px7b };
    const GFXfont* tinyFont[]  = { &NotoSans_Regular_Nano_10px7b };   // language index only

    // Emoji search mode: both halves show the query (with a cursor) and the result
    // count, in the keycap fonts; a long query scrolls out on the left.
    if (emj_search_active() && get_highest_layer(global_layer->layer) == _EMJ) {
        kdisp_write_gfx_text(smallFont, 1, 0, 13, U"Emoji search");
        uint32_t q[24];
        uint8_t  n = emj_search_query(q, 22);
        q[n++]     = U'_';
        q[n]       = 0;
        // Grow the shown tail one letter at a time. The bbox extent is int8_t, so a
        // tail over 127 px wraps; one letter adds far less, so the wrap is caught.
        uint8_t first = n - 1u;
        while (first > 0) {
            int8_t xmin, xmax, ymin, ymax;
            kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, q + first - 1, &xmin, &xmax, &ymin, &ymax);
            if (xmax < xmin || xmax >= 126) break;
            --first;
        }
        kdisp_write_gfx_text(g_all_fonts, g_all_font_count, 0, 44, q + first);
        if (n > 1) {
            uint16_t t = emj_search_total();
            uint8_t k  = 0;
            char    num[8];
            snprintf(num, sizeof(num), "%u", (unsigned)t);
            for (const char* c = num; *c && k < 8; ++c) buffer[k++] = (uint32_t)*c;
            const uint32_t* tail = (t == 1) ? U" result" : U" results";
            while (*tail && k < 30) buffer[k++] = *tail++;
            buffer[k] = 0;
            kdisp_write_gfx_text(smallFont, 1, 0, 62, buffer);
        }
        return;
    }

    // Each indicator column is on the panel's inner edge, so elements are placed
    // relative to TEXT_X / TEXT_R. RGB_MATRIX_SPLIT syncs the matrix config, so both
    // halves agree on rgb_on and re-flow together.
    const bool rgb_on = rgb_matrix_is_enabled();

    const bool lock_panel = !is_right_side();
    const int8_t COL_X  = lock_panel ? 108 : 0;    // indicator column (17px wide)
    // With RGB off the origin moves 6px right so the 19px language index in the 17px
    // column does not touch "RGB Off".
    const int8_t TEXT_X = lock_panel ? 0 : (rgb_on ? 20 : 26);
    const int8_t TEXT_R = lock_panel ? 104 : 127;  // right limit for right-aligned content

    kdisp_write_gfx_text(g_all_fonts, g_all_font_count, TEXT_X, 15, ICON_LAYER);
    hex_to_u32_string(buffer, sizeof(buffer), get_highest_layer(global_layer->layer));
    kdisp_write_gfx_text(displayFont, 1, (int8_t)(TEXT_X + 20), 15, buffer);
    // Top-row role follows is_usb_host_side().
    if(is_usb_host_side()) {
        kdisp_draw_bitmap((int8_t)(TEXT_X + 38), 0, usb_status_bitmap, 16, 16);
        kdisp_write_gfx_text(displayFont, 1, (int8_t)(TEXT_X + 57), 15, U"USB");
    } else {
        kdisp_draw_bitmap((int8_t)(TEXT_X + 38), 0, link_status_bitmap, 16, 16);
        kdisp_write_gfx_text(displayFont, 1, (int8_t)(TEXT_X + 57), 15, U"Link");
    }

    // Lock LEDs are on the layout panel only.
    if(lock_panel) {
        kdisp_write_gfx_text(g_all_fonts, g_all_font_count, COL_X, 16, global_layer->led_state.num_lock ? ICON_NUMLOCK_ON : ICON_NUMLOCK_OFF);
        kdisp_write_gfx_text(g_all_fonts, g_all_font_count, COL_X, CAPS_LOCK_BASE, global_layer->led_state.caps_lock ? ICON_CAPSLOCK_ON : ICON_CAPSLOCK_OFF);
    }
    // Scroll lock is shown on its keycap (keycode_helper.c), not here.
    if(side_is_undecided()) {
        kdisp_write_gfx_text(smallFont, 1, (int8_t)(COL_X + 6), SIDE_MARKER_BASE, U"?");
    } else if(is_left_side()) {
        kdisp_write_gfx_text(smallFont, 1, (int8_t)(COL_X + 6), SIDE_MARKER_BASE, U"L");
    } else {
        // R sits 1px in from L so the wider glyph stays centred.
        kdisp_write_gfx_text(smallFont, 1, (int8_t)(COL_X + 5), SIDE_MARKER_BASE, U"R");
    }

    // draw_waiting_text(): only on the half with the USB cable, the other one does not know the
    // text. The row stays free between two words, so the name does not flash there at every space.

    if(is_right_side()) {
        if(!rgb_on) {
            // Off state: this panel also shows the speed and the language slot.
            // WPM is valid here (SPLIT_WPM_ENABLE).
            const poly_sync_t* local_state = get_local_state();
            if(!draw_waiting_text(TEXT_X, TEXT_R, RGB_OFF_ROW_B)) {
                kdisp_write_gfx_text(smallFont, 1, TEXT_X, RGB_OFF_ROW_B, U"RGB");
                kdisp_write_gfx_text(smallFont, 1, (int8_t)(TEXT_X + 34), RGB_OFF_ROW_B, U"Off");
            }
            kdisp_draw_bitmap(TEXT_X, (int8_t)(RGB_OFF_ROW_C - 8), wpm_gauge_bitmap, WPM_ICON_W, WPM_ICON_H);
            num_to_u32_string(buffer, sizeof(buffer), get_current_wpm());
            kdisp_write_gfx_text(smallFont, 1, (int8_t)(TEXT_X + 15), RGB_OFF_ROW_C, buffer);
            draw_lang_column(tinyFont, COL_X, local_state->lang);
        } else {
            // Effect: index + name, from TEXT_X+22 to TEXT_R.
            if(!draw_waiting_text(TEXT_X, TEXT_R, RGB_ROW_B)) {
                const uint8_t mode = rgb_matrix_get_mode();
                const uint32_t* mode_name = get_led_matrix_text(mode);
                num_to_u32_string(buffer, sizeof(buffer), mode);
                kdisp_write_gfx_text(smallFont, 1, TEXT_X, RGB_ROW_B, buffer);
                const int8_t name_x = (int8_t)(TEXT_X + 22);
                kdisp_write_gfx_text(smallFont, 1, name_x, RGB_ROW_B, mode_name);
                if(led_matrix_text_superscript2(mode)) {
                    // "Splash²": the superscript goes right after the measured name.
                    int8_t lo = 0, hi = 0;
                    kdisp_gfx_text_bounds(smallFont, 1, mode_name, &lo, &hi);
                    kdisp_draw_bitmap((int8_t)(name_x + hi + 2), 18, superscript2_bitmap, SUPER2_W, SUPER2_H);
                }
            }
            draw_speed_gauge(COL_X, rgb_matrix_get_speed());

            // Colour as a name + degrees on the wheel.
            const uint8_t hue = rgb_matrix_get_hue();
            const uint8_t sat = rgb_matrix_get_sat();
            kdisp_write_gfx_text(smallFont, 1, TEXT_X, RGB_ROW_C, get_hue_name(hue, sat));
            oled_draw_num16_right(smallFont, (int8_t)(TEXT_R - 4), RGB_ROW_C, hue_to_degrees(hue));
            kdisp_draw_bitmap((int8_t)(TEXT_R - 2), 34, degree_ring_bitmap, DEGREE_W, DEGREE_H);

            // Saturation / value as percentages behind their icons. The value group
            // aligns right, so its icon is placed from the measured digits.
            pct_to_u32_string(buffer, sizeof(buffer), byte_to_percent(sat));
            kdisp_draw_bitmap(TEXT_X, DROPLET_Y, sat_droplet_bitmap, DROPLET_W, DROPLET_H);
            kdisp_write_gfx_text(smallFont, 1, (int8_t)(TEXT_X + DROPLET_W + SV_ICON_GAP), RGB_ROW_D, buffer);

            pct_to_u32_string(buffer, sizeof(buffer), val_to_percent(rgb_matrix_get_val()));
            int8_t val_lo = 0, val_hi = 0;
            kdisp_gfx_text_bounds(smallFont, 1, buffer, &val_lo, &val_hi);
            const int8_t val_x = (int8_t)(TEXT_R - val_hi);
            kdisp_draw_bitmap((int8_t)(val_x - SV_ICON_GAP - SUN_SMALL_W), SUN_SMALL_Y,
                              val_sun_bitmap, SUN_SMALL_W, SUN_SMALL_H);
            kdisp_write_gfx_text(smallFont, 1, val_x, RGB_ROW_D, buffer);
        }
    } else {
        const poly_sync_t* local_state = get_local_state();
        // With RGB off two groups move to the other panel; the remaining rows spread out.
        const int8_t row_b = rgb_on ? LOCK_ROW_B : OFF_ROW_B;
        if(!draw_waiting_text(TEXT_X, TEXT_R, row_b)) {
            oled_draw_layout_name(smallFont, 0, row_b, get_local_layer()->def_layer);
        }

        if(rgb_on) {
            // Speed row: WPM dial + rate, then the language code in 6pt to fit 105px.
            // The brightness meter (~98px) needs a row of its own.
            kdisp_draw_bitmap(0, (int8_t)(LOCK_ROW_C - 8), wpm_gauge_bitmap, WPM_ICON_W, WPM_ICON_H);
            num_to_u32_string(buffer, sizeof(buffer), get_current_wpm());
            kdisp_write_gfx_text(smallFont, 1, 15, LOCK_ROW_C, buffer);
            kdisp_draw_bitmap(46, (int8_t)(LOCK_ROW_C - 12), lang_globe_bitmap, GLOBE_W, GLOBE_H);
            kdisp_write_gfx_text(tinyFont, 1, 62, LOCK_ROW_C, poly_lang_code(local_state->lang));
            draw_brightness_row(smallFont, 0, LOCK_ROW_D, local_state->contrast);
        } else {
            // Brightness is the bottom row in both modes.
            draw_brightness_row(smallFont, 0, OFF_ROW_C, local_state->contrast);
        }
    }
}

// Flash-in-progress screen (128x64). During a firmware flash the master cannot repaint
// a moving bar, so it shows a static notice and the slave shows the progress bar.
void oled_update_buffer_fw_update(void) {
    uint32_t buffer[8];
    kdisp_set_buffer(0);
    const GFXfont* small[] = { &NotoSans_Regular_Mid_19px7b };
    const uint8_t target = fw_staging_active_target();
    const bool fonts = (target == FW_TARGET_FONTPACK || target == FW_TARGET_DOOMWAD);
    uint8_t pct   = fw_update_percent();

    if(fonts) {
        if(is_keyboard_master()) {
            if (target == FW_TARGET_DOOMWAD) {
                // Keep the game-data label without spoilers.
                kdisp_write_gfx_text(small, 1, 0, 14, U"Game data:");
                kdisp_write_gfx_text(small, 1, 0, 36, U"E1M1");
            } else {
                const char* fontpack_name = fontpack_slot_name(fw_staging_fontpack_slot_off());
                kdisp_write_gfx_text(small, 1, 0, 14, U"Fontpack:");
                if (fontpack_name) {
                    ascii_to_u32_string(buffer, sizeof(buffer), fontpack_name);
                    kdisp_write_gfx_text(small, 1, 0, 36, buffer);
                } else {
                    kdisp_write_gfx_text(small, 1, 0, 36, U"<EMPTY>");
                }
            }
            kdisp_write_gfx_text(small, 1, 0, 58, U"Upload...");
            return;
        }
        if (fw_update_erasing()) {
            kdisp_write_gfx_text(small, 1, 0, 14, U"Erasing...");
            return;
        }
        kdisp_write_gfx_text(small, 1, 0, 14, U"Progress:");
        oled_fw_update_percent(small, 70, 36, pct);
        kdisp_write_gfx_text(small, 1, 70, 36, U"%");
        oled_fw_update_progress_bar(50, 63, pct);
    } else {
        if(is_keyboard_master()) {
            // Firmware, master half: static notice. "Staging": the image is written
            // to the staging area; "Applying Firmware" follows as its own screen.
            kdisp_write_gfx_text(small, 1, 0, 14, U"PolyKybd");
            kdisp_write_gfx_text(small, 1, 0, 36, U"Firmware");
            kdisp_write_gfx_text(small, 1, 0, 58, U"Staging...");
            return;
        }
        // Firmware, slave half: "0%" during the erase looked stalled.
        if (fw_update_erasing()) {
            kdisp_write_gfx_text(small, 1, 0, 14, U"PolyKybd");
            kdisp_write_gfx_text(small, 1, 0, 36, U"Firmware");
            kdisp_write_gfx_text(small, 1, 0, 58, U"Erasing...");
            return;
        }
        kdisp_write_gfx_text(small, 1, 0, 14, U"Progress:");
        oled_fw_update_percent(small, 70, 36, pct);
        kdisp_write_gfx_text(small, 1, 70, 36, U"%");
        oled_fw_update_progress_bar(50, 63, pct);
    }
}
