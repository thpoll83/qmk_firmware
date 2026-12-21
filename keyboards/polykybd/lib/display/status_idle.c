// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The status panel's idle screen (split72): plasma bands with "Poly Kybd" being typed,
// then a short poem typed across both panels.
//
// The plasma (four sines of Eden's table, one fed by the distance from the centre) is
// drawn as contour bands: a dithered plasma reads as noise on a 1-bit panel. Both
// panels are one field across the physical gap.
//
// "Poly Kybd" (FreeSansBold24pt7b) is one line across both panels, typed and erased
// with an underscore cursor. Letters and cursor are a 1 px outline, dark inside, cut
// out of the bands by a 2 px black ring. The bands are scanlines (dark rows are not
// computed). ⚠️ The lit rows swap every cycle (si_band_parity()), so both age alike.
// The panel is already at contrast 0; dimming through VCOMH or pre-charge flickered,
// so the light comes off the content.
//
// Then a poem (idle_poems in base/idle_poem_plan.c, random per cycle) is typed in
// NotoSans_Regular_Base_14pt7b as one line; past the right edge each keystroke shifts
// the line left, and Backspace deletes it from the end. Letters in the panel gap are
// not shown. ⚠️ Its outline is 1 px outside the glyph: at this size the strokes are
// 2 px wide, and an inside outline would fill them.
//
// Nothing is stored: each frame is computed from the fonts and Eden's tables.
//
// ⚠️ Frame pacing: nearly all 16 blocks are dirty every frame, and QMK sends a few per
// pass (OLED_UPDATE_PROCESS_LIMIT), ~3 ms per pass, ~23 ms per frame. So:
//   - compose only when the previous frame is fully sent (oled_dirty == 0), or the
//     halves of two frames show;
//   - at most one frame per SI_FRAME_MS (SI_FRAME_FAST_MS with Eden on core1), because
//     Eden's idle loop runs in the same main loop;
//   - the panel and Eden take turns (status_idle_holds_bus()); interleaved, Eden's
//     frames took two to three times as long.
// Frames are composed from status_idle_task() on every pass, not from oled_task_user()
// (every 66 ms), which would rarely hit Eden's gap. Motion is a function of time.
// oled_render_dirty(true) would block the matrix scan ~26 ms per frame.

#include "status_idle.h"

#include <stdbool.h>
#include <stdint.h>
#include "quantum.h"
#include "oled_driver.h"
#include "lib/drivers/disp_array.h"    // get_scratch_buffer, kdisp_set_buffer
#include "base/font_lookup.h"   // kdisp_gfx_glyph_font, pgm_read_bitmap_ptr
#include "base/glyph_meta.h"    // glyph_* accessors, column-native layout
#include "features/anim/startup_anim.h"  // Eden's sine table, distance and noise tile
#include "lib/system/poly_util.h"          // poly_heavy_font(): the Eden splash face
#include "lib/split_link/side.h"               // is_left_side
#include "lib/system/state.h"              // get_local_state
#include "base/com.h"           // DISP_IDLE
#include "base/idle_poem_plan.h" // the poems, their timeline and the pick

#define SI_W 128
#define SI_H 64
extern OLED_BLOCK_TYPE oled_dirty;   // drivers/oled/oled_driver.c: blocks not yet sent

// The two panels as one field: the right one starts after the physical gap.
#define SI_GAP_PX 40
#define SI_RIGHT_X0 (SI_W + SI_GAP_PX)
#define SI_FIELD_CX ((2 * SI_W + SI_GAP_PX) / 2)
#define SI_FIELD_CY (SI_H / 2)

// The timeline:
//   1. the cursor blinks under the P's place;
//   2. "Poly Kybd" is typed; the word gap is two cursor stops (after the y, at the right
//      panel's start); the last key removes the cursor;
//   3. the text stands alone;
//   4. the cursor returns under the d and walks back to the P;
//   5. Del, one key at a time; the rest of the line moves left, across the gap;
//   then the poem (phases 6..8), and it starts over.
// Both halves run the same timeline and lay out the whole line in field columns.
// Slots: 0..NL-1 left letters, NL..NL+SP-1 spaces, then the right letters.
// ⚠️ The place after the d is never used: "Kybd" centred leaves the underscore only
// 4 px there.
#define SI_KEY_MS     300u     // one keystroke: letter, space or Del
#define SI_STEP_MS    150u     // one cursor step while walking back
#define SI_WAIT_MS    4000u    // 1: cursor blinking before typing
#define SI_DONE_MS    5000u    // 3: finished text, no cursor
#define SI_APPEAR_MS  1200u    // 4: cursor back on the d, blinking, before it walks
#define SI_PAUSE_MS   800u     // 4: cursor blinking under the P before the first Del
#define SI_GAP_MS     3000u    // 8: nothing, before starting over
#define SI_BLINK_MS   530u     // cursor half-period while it waits
#define SI_RING       2        // the black ring's radius, px
// Sideways reach of a pixel's look-up: the ring plus the poem's outside outline.
#define SI_REACH      (SI_RING + 1)
#define SI_WIN        (2 * SI_REACH + 1)
// Divides SI_STEP_MS and SI_KEY_MS, so the typing stays even.
#define SI_FRAME_MS   150u
// With Eden on core1 (no turn-taking). Also divides SI_STEP_MS and SI_KEY_MS. 50 ms
// slowed Eden on hardware: each frame still holds core0 ~31 ms.
#define SI_FRAME_FAST_MS 75u
// Eden waits for our flush at most this long, so a stuck bus cannot freeze the keycaps.
#define SI_HOLD_MAX_MS 100u
// The poem: 6. typed, pausing at each line break; 7. Backspace deletes it from the
// end; 8. pause, then start over. Timing in base/idle_poem_plan.h; these are layout.
#define SI_POEM_X0      4      // field column the poem starts at
#define SI_POEM_MARGIN  4      // px kept free at the right panel's right edge
#define SI_POEM_NL_SP   3u     // a line break takes the room of this many spaces
// Glyphs one panel (plus the ring's window) can show: the narrowest advances 4 px.
// A longer run is cut at the right edge (si_poem_visible()).
#define SI_POEM_VIS_MAX 34u
// The plasma bands run on a slowed clock (5/32 of real time).
#define SI_PLASMA_NUM 5u
#define SI_PLASMA_DEN 32u

static const uint32_t SI_WORD_LEFT[]  = U"Poly";
static const uint32_t SI_WORD_RIGHT[] = U"Kybd";
#define SI_NL    ((uint8_t)(sizeof(SI_WORD_LEFT) / sizeof(SI_WORD_LEFT[0]) - 1u))
#define SI_NR    ((uint8_t)(sizeof(SI_WORD_RIGHT) / sizeof(SI_WORD_RIGHT[0]) - 1u))
#define SI_SP    2u            // cursor stops between the words
#define SI_SLOTS ((uint8_t)(SI_NL + SI_SP + SI_NR))
// Phases 1..5: "Poly Kybd" typed and deleted.
#define SI_NAME_MS (SI_WAIT_MS + SI_SLOTS * SI_KEY_MS + SI_DONE_MS + SI_APPEAR_MS + \
                    (SI_SLOTS - 1u) * SI_STEP_MS + SI_PAUSE_MS + SI_SLOTS * SI_KEY_MS)

// extern so its tables are not linked twice (gfx_used_fonts.h, RESIDENT_FONTS).
extern const GFXfont NotoSans_Regular_Base_14pt7b;

// One slot, laid out per session: field column x, row relative to the tallest top.
typedef struct {
    int16_t  x;          // first field column of the ink
    int16_t  pen0, pen1; // pen before / after: the underscore spans this advance
    uint32_t bo;         // bitmap offset (0 with w == 0: a space)
    uint8_t  w, h;       // ink size
    uint8_t  top;        // first row of the ink below the tallest letter's top
} si_slot_t;

static si_slot_t      s_slot[SI_SLOTS];
static uint8_t        s_base;        // baseline row, below the tallest letter's top
static const uint8_t *s_bitmap;

// The poem's layout, measured once per session.
static const uint8_t *s_pbitmap;
static uint8_t        s_pbase;
static uint8_t        s_pcur_w;
static uint32_t       s_cycle_ms;   // fixed: the poem phase fits the longest poem
static const char    *s_poem;       // the poem this cycle (si_poem_select())

// One poem glyph in view this frame, in field columns before the scroll is applied.
typedef struct {
    int16_t  x;
    uint32_t bo;
    uint8_t  w, h, top;
} si_pglyph_t;
static si_pglyph_t s_pvis[SI_POEM_VIS_MAX];
static uint8_t     s_pnvis;
static int16_t     s_pcur_x;       // the cursor's first column, -1 for none

static uint32_t s_t0;
static uint16_t s_frames;         // frames composed since the last console report
static uint32_t s_last_call;
static uint32_t s_last_frame;     // when the last frame was composed
static bool     s_started;
static uint16_t s_seed;           // the poem pick's seed, taken at the session's start
static bool     s_owned;          // oled_task_user() gave the panel to the idle screen
static uint8_t  s_worst_ms;
static uint32_t s_next_log;

static inline int16_t si_s8(int32_t t) { return (int16_t)startup_anim_sin((uint8_t)t) - 128; }

// Lays a word into slots [first, first + n), centred on its panel. Returns the lowest
// yOffset.
static int8_t si_layout_word(const uint32_t *text, uint8_t first, int16_t panel_x0) {
    const GFXfont *const face[] = {poly_heavy_font()};
    int16_t pen = 0, left = 32767, right = -32767;
    int8_t  top = 127;
    uint8_t i   = first;
    for (const uint32_t *c = text; *c; ++c, ++i) {
        const GFXfont  *font = NULL;
        const GFXglyph *g    = kdisp_gfx_glyph_font(face, 1, *c, &font);
        if (g == NULL) continue;
        s_bitmap = pgm_read_bitmap_ptr(font);
        const int8_t yo = glyph_y_offset(g);
        s_slot[i] = (si_slot_t){.x = (int16_t)(pen + glyph_x_offset(g)), .pen0 = pen,
                                .pen1 = (int16_t)(pen + glyph_x_advance(g)),
                                .bo = glyph_bitmap_offset(g), .w = glyph_width(g),
                                .h = glyph_height(g), .top = (uint8_t)yo};
        if (s_slot[i].x < left) left = s_slot[i].x;
        if (s_slot[i].x + s_slot[i].w > right) right = (int16_t)(s_slot[i].x + s_slot[i].w);
        if (yo < top) top = yo;
        pen = s_slot[i].pen1;
    }
    const int16_t dx = (int16_t)(panel_x0 + (SI_W - (right - left)) / 2 - left);   // centre the ink
    for (uint8_t k = first; k < i; ++k) {
        s_slot[k].x    = (int16_t)(s_slot[k].x + dx);
        s_slot[k].pen0 = (int16_t)(s_slot[k].pen0 + dx);
        s_slot[k].pen1 = (int16_t)(s_slot[k].pen1 + dx);
    }
    return top;
}

static void si_layout(void) {
    const int8_t tl  = si_layout_word(SI_WORD_LEFT, 0, 0);
    const int8_t tr  = si_layout_word(SI_WORD_RIGHT, (uint8_t)(SI_NL + SI_SP), SI_RIGHT_X0);
    const int8_t top = tl < tr ? tl : tr;
    for (uint8_t k = 0; k < SI_SLOTS; ++k)
        if (k < SI_NL || k >= SI_NL + SI_SP) s_slot[k].top = (uint8_t)((int8_t)s_slot[k].top - top);
    // The spaces share the run from the pen after the y to the pen before the K equally.
    const int16_t a = s_slot[SI_NL - 1].pen1, b = s_slot[SI_NL + SI_SP].pen0;
    for (uint8_t k = 0; k < SI_SP; ++k) {
        const int16_t p0 = (int16_t)(a + (b - a) * k / SI_SP), p1 = (int16_t)(a + (b - a) * (k + 1) / SI_SP);
        s_slot[SI_NL + k] = (si_slot_t){.x = p0, .pen0 = p0, .pen1 = p1, .bo = 0, .w = 0, .h = 0, .top = 0};
    }
    s_base = (uint8_t)(-top);                  // pen y 0 is the baseline
}

// Column `gx` of a glyph as a 64-bit column, bit 0 = the glyph's top row.
static uint64_t si_glyph_col(const uint8_t *bitmap, uint32_t bo, uint8_t h, uint8_t gx) {
    const uint8_t  cb = glyph_col_bytes(h);
    const uint8_t *p  = bitmap + bo + (uint16_t)gx * cb;
    uint64_t v = 0;
    for (uint8_t b = 0; b < cb; ++b) v |= (uint64_t)pgm_read_byte(p + b) << (8u * b);
    if (h < 64) v &= ((uint64_t)1 << h) - 1u;
    return v;
}

// Field column `fx` as 64 bits (bit 0 = tallest top): slots [from, to) shifted left
// by `shift`, plus a 5 px underscore under slot `cur` (-1: none).
static uint64_t si_line_col(int16_t fx, uint8_t from, uint8_t to, int16_t shift, int8_t cur) {
    uint64_t col = 0;
    fx = (int16_t)(fx + shift);
    if (cur >= 0) {
        // A letter's advance, or a space's run (partly in the panel gap).
        const si_slot_t *c  = &s_slot[cur];
        const int16_t    x0 = (int16_t)(c->pen0 + (c->w ? 1 : 2));
        const int16_t    x1 = (int16_t)(c->pen1 - (c->w ? 1 : 2));
        if (fx >= x0 && fx < x1) col = (uint64_t)0x1Fu << (s_base + 2u);   // 5 px thick
    }
    for (uint8_t i = from; i < to; ++i) {
        const si_slot_t *g  = &s_slot[i];
        const int16_t    gx = (int16_t)(fx - g->x);
        if (gx < 0 || gx >= g->w) continue;
        col |= si_glyph_col(s_bitmap, g->bo, g->h, (uint8_t)gx) << g->top;
    }
    return col;
}

// The line `u` ms into the cycle: slots shown, left shift, cursor slot (-1: none).
typedef struct {
    uint8_t from, to;
    int16_t shift;
    int8_t  cur;
} si_state_t;

static bool si_blink(uint32_t u) { return ((u / SI_BLINK_MS) & 1u) == 0u; }

static si_state_t si_state(uint32_t u) {
    const uint8_t S = SI_SLOTS;
    if (u < SI_WAIT_MS) return (si_state_t){0, 0, 0, si_blink(u) ? 0 : -1};              // 1
    u -= SI_WAIT_MS;
    if (u < S * SI_KEY_MS) {                                                                // 2
        const uint8_t typed = (uint8_t)(u / SI_KEY_MS + 1u);
        return (si_state_t){0, typed, 0, typed < S ? (int8_t)typed : -1};
    }
    u -= S * SI_KEY_MS;
    if (u < SI_DONE_MS) return (si_state_t){0, S, 0, -1};                                 // 3
    u -= SI_DONE_MS;
    if (u < SI_APPEAR_MS) return (si_state_t){0, S, 0, si_blink(u) ? (int8_t)(S - 1u) : -1};   // 4
    u -= SI_APPEAR_MS;
    if (u < (S - 1u) * SI_STEP_MS) return (si_state_t){0, S, 0, (int8_t)(S - 2u - u / SI_STEP_MS)};
    u -= (S - 1u) * SI_STEP_MS;
    if (u < SI_PAUSE_MS) return (si_state_t){0, S, 0, si_blink(u) ? 0 : -1};
    u -= SI_PAUSE_MS;
    if (u < S * SI_KEY_MS) {                                                                // 5
        // Del: slot `gone` and the cursor now stand where the P stood.
        const uint8_t gone = (uint8_t)(u / SI_KEY_MS + 1u);
        if (gone >= S) return (si_state_t){0, 0, 0, -1};
        return (si_state_t){gone, S, (int16_t)(s_slot[gone].pen0 - s_slot[0].pen0), (int8_t)gone};
    }
    return (si_state_t){0, 0, 0, -1};                                                       // 5 done
}

// --- the poem --------------------------------------------------------------

static const GFXglyph *si_poem_glyph(char c) {
    const GFXfont *const face[] = {&NotoSans_Regular_Base_14pt7b};
    const GFXfont        *font  = NULL;
    const GFXglyph       *g     = kdisp_gfx_glyph_font(face, 1, (uint32_t)(uint8_t)c, &font);
    if (g != NULL) s_pbitmap = pgm_read_bitmap_ptr(font);
    return g;
}

// How far the pen moves for one character; a line break is SI_POEM_NL_SP spaces.
static uint8_t si_poem_advance(char c) {
    const GFXglyph *g = si_poem_glyph(c == '\n' ? ' ' : c);
    const uint8_t   a = g ? glyph_x_advance(g) : 0u;
    return c == '\n' ? (uint8_t)(a * SI_POEM_NL_SP) : a;
}

// Once per session. All poems share one baseline and one cycle length (the longest
// poem), so the cycle stays a plain modulo.
static void si_poem_layout(void) {
    int8_t top = 0;
    for (uint8_t p = 0; p < idle_poem_count; ++p)
        for (const char *c = idle_poems[p]; *c; ++c) {
            if (*c == ' ' || *c == '\n') continue;
            const GFXglyph *g = si_poem_glyph(*c);
            if (g != NULL && glyph_y_offset(g) < top) top = glyph_y_offset(g);
        }
    s_pbase  = (uint8_t)(-top);
    const uint8_t n = si_poem_advance('n');
    s_pcur_w = (uint8_t)(n > 2u ? n - 2u : n);
    s_cycle_ms = SI_NAME_MS + idle_poem_phase_ms() + SI_GAP_MS;
}

// Random per cycle, never the same twice in a row. ⚠️ Seed and cycle must match on
// both halves: the seed is the last letter key (poly_last_t.latin_kc, already synced
// by USER_SYNC_LASTKEY_DATA). A slave rebooted alone reads 0 until the next letter.
static void si_poem_select(uint32_t t) { s_poem = idle_poems[idle_poem_pick(s_seed, t / s_cycle_ms)]; }

// Visible glyphs into s_pvis and the cursor column into s_pcur_x, `u` ms into
// phase 6. False when nothing shows (phase 8).
static bool si_poem_visible(uint32_t u, int16_t fx0) {
    s_pnvis  = 0;
    s_pcur_x = -1;
    idle_poem_frame_t f;
    if (!idle_poem_frame(s_poem, u, &f)) return false;
    const uint8_t typed  = f.typed;
    const bool    cursor = f.cursor;

    int16_t pen = SI_POEM_X0;
    for (uint8_t i = 0; i < typed; ++i) pen = (int16_t)(pen + si_poem_advance(s_poem[i]));
    // Keep the cursor inside the right panel; the line shifts left instead.
    const int16_t right = (int16_t)(SI_RIGHT_X0 + SI_W - SI_POEM_MARGIN - s_pcur_w - 1);
    const int16_t shift = pen > right ? (int16_t)(pen - right) : 0;

    pen = (int16_t)(SI_POEM_X0 - shift);
    for (uint8_t i = 0; i < typed; ++i) {
        const char c = s_poem[i];
        if (c != ' ' && c != '\n') {
            const GFXglyph *g = si_poem_glyph(c);
            if (g != NULL) {
                const int16_t x = (int16_t)(pen + glyph_x_offset(g));
                const uint8_t w = glyph_width(g);
                if (x + w > fx0 - SI_REACH && x < fx0 + SI_W + SI_REACH && s_pnvis < SI_POEM_VIS_MAX)
                    s_pvis[s_pnvis++] = (si_pglyph_t){.x = x, .bo = glyph_bitmap_offset(g), .w = w,
                                                      .h = glyph_height(g),
                                                      .top = (uint8_t)(glyph_y_offset(g) + s_pbase)};
            }
        }
        pen = (int16_t)(pen + si_poem_advance(c));
    }
    if (cursor) s_pcur_x = (int16_t)(pen + 1);
    return true;
}

// Like si_line_col(), with a 3 px cursor.
static uint64_t si_poem_col(int16_t fx) {
    uint64_t col = 0;
    if (s_pcur_x >= 0 && fx >= s_pcur_x && fx < s_pcur_x + s_pcur_w) col = (uint64_t)0x7u << (s_pbase + 2u);
    for (uint8_t k = 0; k < s_pnvis; ++k) {
        const si_pglyph_t *g  = &s_pvis[k];
        const int16_t      gx = (int16_t)(fx - g->x);
        if (gx < 0 || gx >= g->w) continue;
        col |= si_glyph_col(s_pbitmap, g->bo, g->h, (uint8_t)gx) << g->top;
    }
    return col;
}

// Even rows one cycle, odd the next.
static uint8_t si_band_parity(uint32_t t) { return (uint8_t)((t / s_cycle_ms) & 1u); }

// A column grown by `k` px up and down.
static uint64_t si_spread(uint64_t v, uint8_t k) {
    uint64_t r = v;
    for (uint8_t i = 1; i <= k; ++i) r |= (v << i) | (v >> i);
    return r;
}

// Column `fx` of whichever line the cycle is on.
static uint64_t si_col(int16_t fx, const si_state_t *st, bool poem) {
    return poem ? si_poem_col(fx) : si_line_col(fx, st->from, st->to, st->shift, st->cur);
}

static uint32_t si_frame_ms(void) {
    return startup_anim_idle_on_core1() ? SI_FRAME_FAST_MS : SI_FRAME_MS;
}

void status_idle_screen(void) {
    const uint32_t now = timer_read32();
    if (!s_started || timer_elapsed32(s_last_call) > 500u) {   // a new idle session
        s_started    = true;
        s_seed       = get_local_last_latin_keycode();
        s_t0         = now;
        s_last_frame = now - SI_FRAME_MS;   // the first frame is due at once
        // The console count is per session.
        s_frames     = 0;
        s_worst_ms   = 0;
        s_next_log   = now + 60000u;
        si_layout();
        si_poem_layout();
    }
    s_last_call = now;
    s_owned     = true;
}

void status_idle_release(void) { s_owned = false; }

bool status_idle_holds_bus(void) {
    return s_owned && oled_dirty && timer_elapsed32(s_last_frame) < SI_HOLD_MAX_MS;
}

void status_idle_task(void) {
    // A wake between two oled_task_user() calls must not compose one more frame.
    if (!s_owned || (get_local_state()->flags & DISP_IDLE) == 0) return;
    if (oled_dirty) return;   // the previous frame is still going out over I2C
    if (timer_elapsed32(s_last_frame) < si_frame_ms()) return;
    if (startup_anim_frame_busy()) return;   // Eden is mid-frame: let it finish first
    const uint32_t now = timer_read32();
    s_last_frame = now;
    ++s_frames;

    const uint32_t t_start = timer_read32();
    const uint32_t t       = timer_elapsed32(s_t0);
    const int16_t  fx0     = is_left_side() ? 0 : SI_RIGHT_X0;   // this panel's field column 0

    const uint32_t   u      = t % s_cycle_ms;
    const bool       poem   = u >= SI_NAME_MS;   // phases 6..8
    const si_state_t st     = poem ? (si_state_t){0, 0, 0, -1} : si_state(u);
    if (poem) si_poem_select(t);
    const bool       any    = poem ? si_poem_visible(u - SI_NAME_MS, fx0) : (st.to > st.from || st.cur >= 0);
    const uint8_t    parity = si_band_parity(t);
    const uint32_t   tp     = (t * SI_PLASMA_NUM) / SI_PLASMA_DEN;   // the bands' slowed clock
    // Centred on the letter body (tallest top to baseline), not the ink box.
    const uint8_t    wy0 = (uint8_t)((SI_H - (poem ? s_pbase : s_base)) / 2);

    kdisp_set_buffer(0);
    uint8_t *buf = get_scratch_buffer();

    // Columns x-3 .. x+3 (centre win[3]). The ring is the shape grown by a radius-2
    // disc, minus the shape. ⚠️ Only the ring: closing the gaps between letters too
    // painted black wedges between them.
    uint64_t win[SI_WIN];
    for (int8_t k = 0; k < SI_WIN; ++k)
        win[k] = any ? (si_col((int16_t)(fx0 - SI_REACH + k), &st, poem) << wy0) : 0;

    for (int16_t x = 0; x < SI_W; ++x) {
        const uint64_t ink = win[3];
        // shape: outline + dark inside; edge: the lit outline; ring: the black ring.
        uint64_t shape, edge, ring;
        if (poem) {
            // The glyph grown by 1 px in all eight directions; the outline is the growth.
            shape = si_spread(win[2], 1) | si_spread(ink, 1) | si_spread(win[4], 1);
            edge  = shape & ~ink;
            // Radius-2 disc around the square growth: 3 px within one column, 2 at two,
            // 1 at three.
            ring = (si_spread(win[2], 3) | si_spread(ink, 3) | si_spread(win[4], 3) |
                    si_spread(win[1], 2) | si_spread(win[5], 2) |
                    si_spread(win[0], 1) | si_spread(win[6], 1)) & ~shape;
        } else {
            // Shrunk by 1 px (all four neighbours ink); ink minus core = outline.
            const uint64_t core = ink & (ink << 1) & (ink >> 1) & win[2] & win[4];
            shape = ink;
            edge  = ink & ~core;
            ring  = si_spread(ink, 2) | si_spread(win[2], 1) | si_spread(win[4], 1) | win[1] | win[5];
        }
        const int16_t fx = (int16_t)(fx0 + x);
        uint64_t      lit = 0;
        for (uint8_t y = 0; y < SI_H; ++y) {
            const uint64_t bit  = (uint64_t)1 << y;
            if (shape & bit) {   // the letter: a 1 px outline, dark inside
                if (edge & bit) lit |= bit;
                continue;
            }
            if (ring & bit) continue;                   // the 2 px black ring
            if ((y & 1u) != parity) continue;           // the bands: one row in two
            // Plasma bands: four sines, one of them of the distance from the field centre.
            const int16_t d = (int16_t)startup_anim_dist((int16_t)((fx - SI_FIELD_CX) * 2),
                                                         (int16_t)((y - SI_FIELD_CY) * 4));
            const int16_t v = (int16_t)(si_s8(fx * 2 + (int32_t)(tp >> 4)) +
                                        si_s8(y * 3 - (int32_t)(tp / 22u)) +
                                        si_s8(fx + y + (int32_t)(tp / 13u)) +
                                        si_s8(d / 2 + (int32_t)(tp / 9u)));
            if ((((v + 512) >> 4) & 3) == 0) lit |= bit;
        }
        for (uint8_t p = 0; p < SI_H / 8; ++p) buf[(uint16_t)p * SI_W + (uint16_t)x] = (uint8_t)(lit >> (8u * p));
        for (uint8_t k = 0; k < SI_WIN - 1; ++k) win[k] = win[k + 1];
        win[SI_WIN - 1] = any ? (si_col((int16_t)(fx + 1 + SI_REACH), &st, poem) << wy0) : 0;
    }

    const uint32_t took = timer_elapsed32(t_start);
    if (took > s_worst_ms) s_worst_ms = (uint8_t)(took > 255u ? 255u : took);
    if ((int32_t)(now - s_next_log) >= 0) {
        // Once a minute, like Eden's idle line (startup_anim.c).
        uprintf("Status idle: %u frames/60s, worst compose %ums\n", s_frames, s_worst_ms);
        s_frames   = 0;
        s_worst_ms = 0;
        s_next_log = now + 60000u;
    }
    oled_write_raw((char *)get_scratch_buffer(), get_scratch_buffer_size());
}
