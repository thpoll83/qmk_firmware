// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Procedural boot animation — see startup_anim.h. split72 only; stubs elsewhere.
#include "startup_anim.h"

#if defined(KEYBOARD_polykybd_split72)

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "quantum.h"                       // timer_read32/elapsed32, keymaps
#include "lib/drivers/disp_array.h"               // scratch buffer, BUFFER_X, kdisp_*
#include "lib/drivers/shift_reg.h"                // sr_shift_out_buffer_latch
#include "lib/split_link/side.h"                           // is_left_side()
#include "lib/split_link/bridge_helper.h"                  // is_usb_host_side() — for the startup trace
#include QMK_KEYBOARD_H                     // get_key_disp_bitmask, NUM_SHIFT_REGISTERS
#include "lib/system/poly_util.h"                      // poly_heavy_font(): the splash face, one copy
#include "startup_anim_geom.h"             // SA_GEOM_*, SA_LETTER_*, SA_TARGETS, SA_BOARD_*
#include "keys_com/poly_keymap.h"
#include "lib/display/multicore_exec.h"          // core1_eden_key(), core1_eden_available()
#include "polymod_core1.h"                 // dmb(); core1_stack_high_water_mark() (CORE1_STACK_HWM)

// Cut a key's resting legend out of the idle comet field (dark silhouette). Defined
// in poly_keymap.c (it needs the keycode/legend tables); no-op for image legends.
extern bool eden_idle_erase_legend(uint8_t disp_idx);

// ---- timeline (ms) ----
#define SA_INTRO_MS 5000    // sparks stream + converge, letters form, sparks wink out
#define SA_HOLD_MS  5000    // hold the PolyKybd logo (letters up)
#define SA_FADE_MS  3200    // final fade: the letters dissolve to black (slow, gradual)
// Stars twinkle from the moment POLYKYBD is solid (SA_STAR_START_MS) to the end of
// the show. Each keycap has SA_STAR_SLOTS chances; a hash decides which are used,
// when, where, and which of SA_STAR_SHAPES. A star lasts SA_STAR_LIFE_MS in five
// equal stages (pixel, small, full, small, pixel). Drawn LAST, so the scanline wipe
// and the dither do not erase one. Count and speed were tuned on hardware.
#define SA_STAR_SLOTS    3
#define SA_STAR_USE      64    // of 255: ~25 % of slots light at all
#define SA_STAR_LIFE_MS  3600
#define SA_STAR_SHAPES   5
#define SA_BLACK_MS 1000    // hold on black at the end before the normal display returns
#define SA_TOTAL_MS (SA_INTRO_MS + SA_HOLD_MS + SA_FADE_MS + SA_BLACK_MS)
// WELCOME TAIL: when the tutorial follows (startup_anim_set_tail()), the black stage
// runs this much longer, the stars keep falling, and the status panels show the
// tutorial's welcome. The tutorial then opens on the first letter
// (tut_begin_at_letters()); this REPLACES its own TUT_BLANK + TUT_TEXT opening.
#define SA_TAIL_MS  2600
// The background haze dissolves from the start of the hold over SA_BG_FADE_MS, so it
// clears while the letters stay up.
#define SA_BG_FADE_START_MS SA_INTRO_MS   // start of the hold (letters are formed)
#define SA_BG_FADE_MS       1800          // quick background dissolve
// Scanline glitch: SA_LINE_CLEAR_DELAY_MS after the background has faded, every second
// line of the text is wiped for the rest of the show.
//
// ⚠️ Each key trips at its own moment, spread over SA_LINE_CLEAR_SPREAD_MS by a hash of
// its index: one simultaneous flip on 36 panels looks like a fault. The spread must end
// before the final fade starts; the static_assert enforces it.
#define SA_LINE_CLEAR_DELAY_MS  1000
#define SA_LINE_CLEAR_AT_MS     (SA_BG_FADE_START_MS + SA_BG_FADE_MS + SA_LINE_CLEAR_DELAY_MS)
// The star window: from the moment the letters are SOLID (dither-in ends at tt 165 of
// 256 of the intro, see `letter_in` in sa_render_frame) to the END of the show (black
// stage and welcome tail included). Each star is placed to finish inside it.
#define SA_STAR_START_MS        ((SA_INTRO_MS * 165u) / 256u)
#define SA_STAR_WINDOW_MS       (SA_TOTAL_MS - SA_STAR_START_MS)
_Static_assert(SA_STAR_WINDOW_MS > SA_STAR_LIFE_MS, "a star must fit in its window");
#define SA_LINE_CLEAR_SPREAD_MS 1200
_Static_assert(SA_LINE_CLEAR_AT_MS + SA_LINE_CLEAR_SPREAD_MS < SA_INTRO_MS + SA_HOLD_MS,
               "the staggered scanline must finish before the letters start dissolving");

// ---- effect tuning ----
#define SA_NSPARK      340      // one L→R comet per spark; more of them → denser streaks
#define SA_TRAIL_MAX    24      // longest comet trail (px); each spark rolls its own length
#define SA_PGAIN         6      // background plasma density (out of 255) — a very faint haze
#define SA_STRIDE      128      // scratch bytes per page
// ---- ring (expanding ripple) tuning — parsed by the host firmware-port sim ----
// Circular ripple: sparkle density peaks at each ring crest and falls off between
// rings; the field dissolves as `ring` fades. Density = crest(rv) * ring, dithered
// against the noise tile.
#define SA_RING_FREQ   300      // spatial frequency: higher = MORE concentric rings on the board
#define SA_RING_ASPECT 230      // oval aspect: ax = (gx-cxr)*SA_RING_ASPECT>>8 (230/256≈0.9, near
                                // round). A shift, NOT a divide — no per-pixel software divide.

// Number of keycap slots per half in the generated geometry tables.
#define SA_NUM_KEYS DISP_SLOTS_PER_HALF
// Both halves share the `idx < SA_NUM_KEYS` loop, so assert BOTH: a regenerated geom
// header that changed one table would read past the shorter one.
_Static_assert(sizeof(SA_GEOM_LEFT) / sizeof(SA_GEOM_LEFT[0]) == SA_NUM_KEYS,
               "SA_NUM_KEYS must match the generated SA_GEOM_LEFT table length");
_Static_assert(sizeof(SA_GEOM_RIGHT) / sizeof(SA_GEOM_RIGHT[0]) == SA_NUM_KEYS,
               "SA_NUM_KEYS must match the generated SA_GEOM_RIGHT table length");

static bool     s_active;
static bool     s_loop;       // true: idle screensaver — restart at the end instead of ending
static bool     s_tail;       // the welcome tail is armed: the tutorial follows this show
static bool     s_tail_said;  // this show ended having said the welcome (consumed once)

// The one-shot's length: the welcome tail adds SA_TAIL_MS.
static uint32_t sa_total_ms(void) { return SA_TOTAL_MS + (s_tail ? SA_TAIL_MS : 0u); }
static uint32_t sa_star_window_ms(void) { return sa_total_ms() - SA_STAR_START_MS; }
static uint32_t s_start;
static uint32_t s_next_log;   // next elapsed-ms threshold at which to emit a progress log
static bool     s_logged_c1;  // the core the last idle-loop log line reported (core1 = true)
#define EDEN_IDLE_LOG_MS 60000u  // idle-loop log cadence; a core change logs at once
static uint32_t s_last_frame; // last idle-loop frame time (frame-rate throttle, loop only)

// ---- idle-loop frame slicing (the responsiveness lever) ----
// A full idle frame (~36 keycaps, each procedural render + 360 B SPI push) takes tens of
// ms. Rendered as one blocking unit, the main loop cannot scan the matrix, so a short
// tap inside a frame is never seen, and USB and the split transport stall too.
//
// So a frame is rendered in TIME-SLICED chunks: each tick renders keycaps until
// EDEN_IDLE_SLICE_MS is spent and the next tick resumes at the same keycap. The frame
// uses one latched `el` and one spark build, so the slices form one coherent frame.
// The budget is checked AFTER each keycap, so at least one always makes progress.
#define EDEN_IDLE_SLICE_MS 3

static uint32_t s_frame_el;    // `el` latched for the frame currently being sliced
static uint8_t  s_frame_idx;   // next keycap index to render in that frame
static bool     s_frame_busy;  // a frame is partially rendered (slices pending)
// Telemetry for the idle log: total render ms per frame, and the WORST single slice
// (the longest main-loop stall). Watch the worst slice when tuning EDEN_IDLE_SLICE_MS.
static uint16_t s_frame_ms;
static uint16_t s_slice_worst_ms;
static bool     s_logged_frame;   // a completed frame has been reported this session
static uint16_t s_frames_done;    // frames completed since the last report

// Minimum GAP (ms) between idle-loop frames, measured from the END of the previous
// frame (not a period, so it cannot collapse to "render every pass" when a frame is
// slow). Slicing hands the loop back; this only guarantees one clean main-loop pass per
// frame. Do NOT set it to 0. The latency setting is EDEN_IDLE_SLICE_MS. The boot intro
// is unthrottled and unsliced.
#define EDEN_IDLE_FRAME_MS 10

// --- small integer helpers -------------------------------------------------
static inline uint8_t sa_hash8(uint32_t v) {
    v ^= v >> 15; v *= 0x2c1b3c6dU;
    v ^= v >> 12; v *= 0x297a2d39U;
    v ^= v >> 15; return (uint8_t)v;
}
// White-noise dither threshold from a 64x64 table (faster than a per-pixel hash). The
// 4 KB table is const in FLASH: SRAM is nearly full (~1.7 KB free).
static inline uint8_t sa_noise(int16_t x, int16_t y) {
    return SA_NOISE[(((uint8_t)y & SA_NOISE_MASK) << 6) | ((uint8_t)x & SA_NOISE_MASK)];
}
// Cheap octagonal distance (alpha*max + beta*min): no FPU/divide/sqrt. It runs for
// almost every background pixel in the ring phase, so it sets the frame rate.
static inline uint16_t sa_dist(int16_t a, int16_t b) {
    a = (int16_t)abs(a); b = (int16_t)abs(b);
    uint16_t mx = a > b ? a : b, mn = a > b ? b : a;
    return (uint16_t)(((uint32_t)mx * 123 + (uint32_t)mn * 51) >> 7);
}
static inline uint8_t sa_sin(uint8_t t) { return SA_SIN[t]; }   // local table, no lib8tion dep
static inline uint8_t sa_plasma(int16_t gx, int16_t gy, uint8_t tp) {
    uint8_t a = sa_sin((uint8_t)(((int32_t)gx * 3) >> 2) + tp);   // gx * 0.75
    uint8_t b = sa_sin((uint8_t)gy - tp);                         // gy * 1.0
    uint8_t c = sa_sin((uint8_t)((gx + gy) >> 1) + tp);           // (gx+gy) * 0.5
    return (uint8_t)((((uint16_t)a + b + c) * 85u) >> 8);         // /3 as *85>>8 (no divide)
}

// `win` points at the keycap WINDOW's first byte (page 0, column 0) and `stride` is the
// bytes per page: SA_STRIDE into the scratch buffer (win = scratch + BUFFER_X), or
// SCREEN_WIDTH into core1's compact buffer (see sa_idle_key_compute).
static inline void sa_set(uint8_t *win, uint8_t stride, int16_t lx, int16_t ly) {
    if (lx >= 0 && lx < SCREEN_WIDTH && ly >= 0 && ly < SCREEN_HEIGHT)
        win[(size_t)(ly >> 3) * stride + (size_t)lx] |= (uint8_t)(1u << (ly & 7));
}

// Background DENSITY (0..255) at a board point: max of the plasma haze and the ring
// ripple. The caller does the noise compare, so this value can be 2x2-coarsened.
static inline uint8_t sa_bg(int16_t gx, int16_t gy, uint8_t tp, uint8_t tprg,
                            uint8_t ring, uint16_t pgain, int16_t cxr, int16_t cyr) {
    uint8_t pv   = sa_plasma(gx, gy, tp);
    uint8_t dens = (uint8_t)(((uint16_t)pv * pgain) >> 8);      // faint plasma haze
    if (ring) {                                                 // + dissolved ripple
        int16_t  ax = (int16_t)(((int32_t)(gx - cxr) * SA_RING_ASPECT) >> 8);
        int16_t  ay = (int16_t)(gy - cyr);
        uint16_t rr = sa_dist(ax, ay);
        rr = (uint16_t)((int16_t)rr + ((sa_sin((uint8_t)(gx + 2 * gy)) - 128) >> 3));  // wobble
        uint8_t  rv    = sa_sin((uint8_t)(((uint32_t)rr * SA_RING_FREQ >> 8) - tprg));
        // Idle screensaver: lower crest threshold = thicker, denser rings. Boot keeps 215.
        uint8_t  thr   = s_loop ? 200 : 215;
        uint8_t  crest = rv > thr ? (uint8_t)(rv - thr) : 0;
        uint8_t  rdens = (uint8_t)(((uint16_t)crest * ring) >> 9);
        if (rdens > dens) dens = rdens;
    }
    return dens;
}

// Each spark is ONE L->R comet: a bright head + a continuous trail behind it. Heads are
// in board space, the same for every keycap. `thick` = 2 px trail, `tlen` = trail length.
//
// ⚠️ COMPUTED PER KEY, NOT CACHED. A spark is a pure function of its index and the
// frame's latched (el, cv, spark_fade), so a per-frame table (2040 B SRAM, ~1.7 KB free)
// saved nothing. Every key still draws the same instant. Do not borrow the overlay
// buffer instead: the idle screensaver runs while overlays are loaded, and would force
// a full overlay resend on wake.
typedef struct { int16_t sx, sy; uint8_t thick, tlen; } sa_spark_pt_t;
static uint32_t s_spk_el;      // the frame's time, converge and fade, latched per frame
static uint8_t  s_spk_cv;
static uint8_t  s_spk_fade;
static uint8_t       s_brow[SCREEN_WIDTH];   // one 2x2-block row of background density (sa_bg)

static void sa_build_sparks(uint32_t el, uint8_t cv, uint8_t spark_fade) {
    s_spk_el   = el;
    s_spk_cv   = cv;
    s_spk_fade = spark_fade;
}

// Spark `s` at time `el`, or false when not lit (winked out, or thinned in idle). Pure
// function; the keycaps pass the frame's latched values (sa_spark_at).
static inline bool sa_spark_eval(uint16_t s, uint32_t el, uint8_t cv, uint8_t fade, bool loop,
                                 sa_spark_pt_t *pt) {
    const int16_t  margin     = SA_BOARD_W / 8;
    // Each spark winks out once `spark_fade` passes its own hash threshold (a few at a time).
    if (sa_hash8(s * 3u + 7u) < fade) return false;
    // Idle keeps ~37% of the sparks: calmer and cheaper to render.
    if (loop && sa_hash8(s * 19u + 11u) < 190u) return false;
    uint8_t  p0   = sa_hash8(s * 2u + 1u);
    // Speed 1..8 in the boot intro; idle uses 1..16 so the comets visibly differ, and
    // the extra el-shift below keeps even the fast ones slower than at boot.
    uint8_t  spd  = loop ? (1u + (sa_hash8(s * 7u + 3u) & 15u))
                           : (1u + (sa_hash8(s * 7u + 3u) & 7u));
    int16_t  lane = (int16_t)(((uint32_t)sa_hash8(s * 5u + 9u) * SA_BOARD_H) >> 8);
    uint8_t  bw   = 1u + (sa_hash8(s * 11u + 2u) & 3u);
    uint8_t  ph   = sa_hash8(s * 13u + 5u);
    int16_t  bob  = 6 + (int16_t)(sa_hash8(s * 17u) & 31u);
    uint8_t  hv   = sa_hash8(s * 23u + 4u);                   // per-spark look variety
    // Idle: shift `el` two more bits so comets and their bob crawl.
    uint8_t tsh = loop ? 7 : 4;
    uint8_t xn = (uint8_t)(p0 + (uint8_t)((el >> tsh) * spd));  // head phase (streams L→R)
    int16_t sx = (int16_t)(-margin + (int16_t)(((uint32_t)xn * (SA_BOARD_W + 2 * margin)) >> 8));
    int16_t sy = (int16_t)(lane + (((int16_t)(sa_sin((uint8_t)((el >> (uint8_t)(tsh + 1)) * bw + ph)) - 128) * bob) >> 7));
    if (cv) {   // converge toward the letter target
        const sa_target_t *tgt = &SA_TARGETS[s % SA_NUM_TARGETS];
        sx = (int16_t)(sx + (((int32_t)(tgt->cx - sx) * cv) >> 8));
        sy = (int16_t)(sy + (((int32_t)(tgt->cy - sy) * cv) >> 8));
    }
    pt->sx    = sx;
    pt->sy    = sy;
    pt->thick = (hv & 1u) ? 2u : 1u;       // ~half are 2 px (brighter)
    // Trail length: 8..23 px at boot, 36..51 px in idle for a long dither-faded ghost
    // tail (a persistent framebuffer does not fit in RAM). The fade (255 - k*230/tlen)
    // scales with tlen.
    uint8_t base_tlen = (uint8_t)(8u + (hv >> 4));
    pt->tlen  = loop ? (uint8_t)(base_tlen + 28u) : base_tlen;
    return true;
}

// Spark `s` in the frame being rendered (the latched parameters).
static bool sa_spark_at(uint16_t s, sa_spark_pt_t *pt) {
    return sa_spark_eval(s, s_spk_el, s_spk_cv, s_spk_fade, s_loop, pt);
}

// Draw each comet that touches this keycap: head + trail extending LEFT, fading toward
// the tail. Local px (thumbs get a horizontal streak on their own panel). sa_set clips,
// so an over-inclusive cull is fine.
static void sa_plot_sparks(uint8_t *win, uint8_t stride, const sa_key_geom_t *g, bool rot,
                           int16_t cosv, int16_t sinv) {
    // Long idle trails: widen the cull margin so a tail still draws after its head left.
    const int16_t cull = s_loop ? (int16_t)(40 + 56) : (int16_t)(40 + SA_TRAIL_MAX);
    // uint16_t: SA_NSPARK may exceed 255, and a uint8_t counter would wrap forever.
    _Static_assert(SA_NSPARK <= UINT16_MAX, "SA_NSPARK exceeds the uint16_t spark loop counter range");
    for (uint16_t i = 0; i < SA_NSPARK; ++i) {
        sa_spark_pt_t sp;
        if (!sa_spark_at(i, &sp)) continue;
        int16_t ddx = (int16_t)(sp.sx - g->cx);
        int16_t ddy = (int16_t)(sp.sy - g->cy);
        if (ddx <= -cull || ddx >= cull || ddy <= -40 || ddy >= 40) continue;
        const bool    thick = (sp.thick == 2u);
        const uint8_t tlen  = sp.tlen;
        int16_t hx, hy;
        if (rot) {
            hx = (int16_t)(36 + ((ddx * cosv + ddy * sinv) >> 7));
            hy = (int16_t)(20 + ((-ddx * sinv + ddy * cosv) >> 7));
        } else {
            hx = (int16_t)(36 + ddx);
            hy = (int16_t)(20 + ddy);
        }
        sa_set(win, stride, hx, hy);         // bold 2×2 head
        sa_set(win, stride, hx + 1, hy);
        sa_set(win, stride, hx, hy + 1);
        sa_set(win, stride, hx + 1, hy + 1);
        if (thick) { sa_set(win, stride, hx, hy - 1); sa_set(win, stride, hx + 1, hy - 1); }   // taller, brighter head
        const uint16_t fade_step = 230u / tlen;   // invariant across the trail; hoist out of the loop
        for (uint8_t k = 1; k < tlen; ++k) {   // solid neck, then a fading tail
            if (k <= 5 || sa_noise((int16_t)(hx - k + 30), (int16_t)(hy + 12)) <
                          (uint8_t)(255u - (uint16_t)k * fade_step)) {
                sa_set(win, stride, (int16_t)(hx - k), hy);
                if (thick) sa_set(win, stride, (int16_t)(hx - k), hy + 1);   // 2 px tall trail
            }
        }
    }
}

// One star's pixels at `stage` 0..4 of its life (0 and 4 the bare pixel, 2 the peak).
// Shapes, small form -> full form:
//   0 plus        +      -> a plus with 2-px arms
//   1 cross       x      -> an eight-point star (x and + together)
//   2 diamond     +      -> the four points at distance 2, centre lit
//   3 turning     +      -> x (the small form rotates through the peak)
//   4 spike       +      -> a thin plus with 3-px arms, the centre ring dark
// The lit offsets of one star at `stage`, written to dx/dy (room for SA_STAR_MAX_PTS);
// returns how many (sa_star_shape reads it).
#define SA_STAR_MAX_PTS 9
static uint8_t sa_star_pts(uint8_t shape, uint8_t stage, int8_t *dx, int8_t *dy) {
    const uint8_t form = (stage == 2) ? 2 : (stage == 1 || stage == 3) ? 1 : 0;   // dot/small/full
    uint8_t n = 0;
#define SA_P(px, py) do { dx[n] = (int8_t)(px); dy[n] = (int8_t)(py); ++n; } while (0)
    SA_P(0, 0);
    if (form == 0) return n;
    const bool x_small = (shape == 1);
    if (form == 1) {
        if (x_small) { SA_P(-1, -1); SA_P(1, -1); SA_P(-1, 1); SA_P(1, 1); }
        else         { SA_P(-1, 0);  SA_P(1, 0);  SA_P(0, -1); SA_P(0, 1); }
        return n;
    }
    switch (shape) {
        case 0:
            for (int8_t d = 1; d <= 2; ++d) { SA_P(-d, 0); SA_P(d, 0); SA_P(0, -d); SA_P(0, d); }
            break;
        case 1:
            SA_P(-1, 0); SA_P(1, 0); SA_P(0, -1); SA_P(0, 1);
            SA_P(-1, -1); SA_P(1, -1); SA_P(-1, 1); SA_P(1, 1);
            break;
        case 2:
            SA_P(-2, 0); SA_P(2, 0); SA_P(0, -2); SA_P(0, 2);
            SA_P(-1, -1); SA_P(1, -1); SA_P(-1, 1); SA_P(1, 1);
            break;
        case 3:
            SA_P(-1, -1); SA_P(1, -1); SA_P(-1, 1); SA_P(1, 1);
            break;
        default:
            for (int8_t d = 2; d <= 3; ++d) { SA_P(-d, 0); SA_P(d, 0); SA_P(0, -d); SA_P(0, d); }
            break;
    }
#undef SA_P
    return n;
}

static void sa_star_shape(uint8_t *win, int16_t x, int16_t y, uint8_t shape, uint8_t stage) {
    int8_t dx[SA_STAR_MAX_PTS], dy[SA_STAR_MAX_PTS];
    const uint8_t n = sa_star_pts(shape, stage, dx, dy);
    for (uint8_t i = 0; i < n; ++i) sa_set(win, SA_STRIDE, (int16_t)(x + dx[i]), (int16_t)(y + dy[i]));
}

// The stars for one keycap, `fe` ms into the star window. Pure function of key index and
// time, so both halves and every frame agree without state.
static void sa_plot_stars(uint8_t *win, uint8_t idx, uint32_t fe) {
    for (uint8_t k = 0; k < SA_STAR_SLOTS; ++k) {
        const uint32_t seed = (uint32_t)idx * SA_STAR_SLOTS + k + 1u;
        if (sa_hash8(seed * 5u + 3u) >= SA_STAR_USE) continue;
        const uint32_t t0 = ((uint32_t)sa_hash8(seed * 7u + 1u) * (sa_star_window_ms() - SA_STAR_LIFE_MS)) / 255u;
        if (fe < t0 || fe >= t0 + SA_STAR_LIFE_MS) continue;
        const uint32_t age   = fe - t0;
        const int16_t  sx    = (int16_t)(4 + sa_hash8(seed * 11u + 5u) % (SCREEN_WIDTH - 8));
        const int16_t  sy    = (int16_t)(4 + sa_hash8(seed * 13u + 9u) % (SCREEN_HEIGHT - 8));
        const uint8_t  shape = (uint8_t)(sa_hash8(seed * 17u + 2u) % SA_STAR_SHAPES);
        sa_star_shape(win, sx, sy, shape, (uint8_t)((age * 5u) / SA_STAR_LIFE_MS));
    }
}

static void sa_render_frame(uint32_t el) {
    const bool left = is_left_side();
    const sa_key_geom_t *T = left ? SA_GEOM_LEFT : SA_GEOM_RIGHT;
    const uint16_t      *L = left ? SA_LETTER_LEFT : SA_LETTER_RIGHT;

    // phases / envelopes
    uint8_t tt   = el < SA_INTRO_MS ? (uint8_t)(((uint32_t)el * 256) / SA_INTRO_MS) : 255;
    uint8_t tp   = (uint8_t)(el >> 4);
    uint8_t tprg = (uint8_t)(el >> 5);
    int16_t cvi  = (int16_t)(((int32_t)tt - 55) * 255 / 75);        // converge over tt 55..130 (gather into the letter zones before they appear)
    uint8_t cv   = (uint8_t)(cvi < 0 ? 0 : (cvi > 255 ? 255 : cvi));
    uint8_t ring = (uint8_t)(255 - cv);                            // ripples fade as things converge
    bool letters = tt >= 130;                                     // letters form a bit earlier
    bool sparks  = (el < SA_INTRO_MS);
    // Letters dither IN over tt 130..165 (~0.7 s) out of the converging sparks.
    // 255 = fully formed.
    int16_t lii = (int16_t)(((int32_t)tt - 130) * 255 / 35);
    uint8_t letter_in = (uint8_t)(lii < 0 ? 0 : (lii > 255 ? 255 : lii));
    // Sparks wink out one by one over tt 130..255 (staggered per-spark in sa_build_sparks).
    int16_t sfi  = (int16_t)(((int32_t)tt - 130) * 255 / 125);
    uint8_t spark_fade = (uint8_t)(sfi < 0 ? 0 : (sfi > 255 ? 255 : sfi));
    // The background dissolves from the top of the hold over SA_BG_FADE_MS; the letters
    // dissolve later over SA_FADE_MS, when only they are lit.
    uint8_t bg_fade = 0, letter_fade = 0;
    if (el >= SA_BG_FADE_START_MS) {
        uint32_t b = ((el - SA_BG_FADE_START_MS) * 256) / SA_BG_FADE_MS;
        bg_fade = (uint8_t)(b > 255 ? 255 : b);
    }
    if (el >= SA_INTRO_MS + SA_HOLD_MS) {
        uint32_t lf = ((el - SA_INTRO_MS - SA_HOLD_MS) * 256) / SA_FADE_MS;
        letter_fade = (uint8_t)(lf > 255 ? 255 : lf);
    }
    // background plasma density scales down as bg_fade rises → the dots dissolve first
    uint16_t pgain = (uint16_t)((uint16_t)SA_PGAIN * (255 - bg_fade)) / 255;
    const int16_t cxr = SA_BOARD_W / 2;
    const int16_t cyr = (int16_t)((int32_t)SA_BOARD_H * 42 / 100);
    // Black tail: the fade is done; hold every keycap on black for SA_BLACK_MS.
    const bool black = el >= SA_INTRO_MS + SA_HOLD_MS + SA_FADE_MS;

    if (sparks) sa_build_sparks(el, cv, spark_fade);   // once per frame (key-independent)

    for (uint8_t idx = 0; idx < SA_NUM_KEYS; ++idx) {
        const sa_key_geom_t *g = &T[idx];
        if (!g->valid) continue;
        const bool rot = (g->ang != 0);                                // only the 4 thumbs
        int16_t cosv = (int16_t)sa_sin((uint8_t)(g->ang + 64)) - 128;   // cos * ~127
        int16_t sinv = (int16_t)sa_sin(g->ang) - 128;                   // sin * ~127

        sr_shift_out_buffer_latch(get_key_disp_bitmask(idx), get_disp_bitmask_size());
        kdisp_set_buffer(0x00);
        uint8_t *buf = get_scratch_buffer();

        // Black stage (and the welcome tail): nothing but the stars, still falling.
        if (black) {
            sa_plot_stars(buf + BUFFER_X, idx, el - SA_STAR_START_MS);
            kdisp_send_window();
            continue;
        }

        // Background on a 2x2 grid (sa_bg = 3 sines + ring is the expensive part); the
        // per-pixel noise compare keeps the fine dither. s_brow caches one block row.
        for (int16_t ly = 0; ly < SCREEN_HEIGHT; ++ly) {
            int16_t dy = (int16_t)(ly - 20);
            int16_t gy_flat = (int16_t)(g->cy + dy);   // fast path: no rotation
            const bool erow = !rot && ((ly & 1) == 0);  // even row of a 2x2 block → recompute
            for (int16_t lx = 0; lx < SCREEN_WIDTH; ++lx) {
                int16_t dx = (int16_t)(lx - 36);
                int16_t gx, gy;
                if (rot) {
                    gx = (int16_t)(g->cx + ((dx * cosv - dy * sinv) >> 7));
                    gy = (int16_t)(g->cy + ((dx * sinv + dy * cosv) >> 7));
                } else {
                    gx = (int16_t)(g->cx + dx);
                    gy = gy_flat;
                }
                uint8_t bgv;
                if (rot) {
                    bgv = sa_bg(gx, gy, tp, tprg, ring, pgain, cxr, cyr);   // full-res thumbs
                } else if (erow) {
                    bgv = (lx & 1) ? s_brow[lx - 1] : sa_bg(gx, gy, tp, tprg, ring, pgain, cxr, cyr);
                    s_brow[lx] = bgv;
                } else {
                    bgv = s_brow[lx];                                       // reuse the even row
                }
                // bgv == 0 never beats the noise threshold and is common: skip the lookup.
                if (bgv && bgv > sa_noise(gx, gy))
                    buf[(size_t)(ly >> 3) * SA_STRIDE + (BUFFER_X + lx)] |= (uint8_t)(1u << (ly & 7));
            }
        }

        if (sparks) sa_plot_sparks(buf + BUFFER_X, SA_STRIDE, g, rot, cosv, sinv);

        if (letters && L[idx]) {
            const GFXfont *const lf[1] = { poly_heavy_font() };
            uint32_t txt[2] = { L[idx], 0 };
            kdisp_write_gfx_text(lf, 1, 49, 38, txt);
        }

        if (letters && L[idx] && letter_in < 255) {   // dither the letters IN (reverse dissolve)
            for (int16_t ly = 0; ly < SCREEN_HEIGHT; ++ly)
                for (int16_t lx = 0; lx < SCREEN_WIDTH; ++lx)
                    if (sa_noise((int16_t)(lx + idx * 13), (int16_t)(ly + idx * 7)) >= letter_in)
                        buf[(size_t)(ly >> 3) * SA_STRIDE + (BUFFER_X + lx)] &= (uint8_t)~(1u << (ly & 7));
        }

        // Scanline glitch (see SA_LINE_CLEAR_SPREAD_MS): every SECOND line is wiped,
        // re-applied each frame. Per-key trip time from a hash; `idx + 1` because
        // sa_hash8(0) would fix key 0's position in the order.
        const uint32_t sl_at = SA_LINE_CLEAR_AT_MS +
                               ((uint32_t)sa_hash8((uint32_t)idx + 1u) * SA_LINE_CLEAR_SPREAD_MS) / 255u;
        if (el >= sl_at) {
            for (int16_t ly = 1; ly < SCREEN_HEIGHT; ly += 2)
                for (int16_t lx = 0; lx < SCREEN_WIDTH; ++lx)
                    buf[(size_t)(ly >> 3) * SA_STRIDE + (BUFFER_X + lx)] &= (uint8_t)~(1u << (ly & 7));
        }

        if (letter_fade) {   // dither-dissolve the letters (the only lit pixels left by now)
            for (int16_t ly = 0; ly < SCREEN_HEIGHT; ++ly)
                for (int16_t lx = 0; lx < SCREEN_WIDTH; ++lx)
                    if (sa_noise((int16_t)(lx + idx * 13), (int16_t)(ly + idx * 7)) < letter_fade)
                        buf[(size_t)(ly >> 3) * SA_STRIDE + (BUFFER_X + lx)] &= (uint8_t)~(1u << (ly & 7));
        }

        if (el >= SA_STAR_START_MS) sa_plot_stars(buf + BUFFER_X, idx, el - SA_STAR_START_MS);

        kdisp_send_window();   // 360 B (visible cols/pages) not the full 1024 B — faster SPI
    }
}

// The COMPUTE half of an idle keycap: the intro's opening look (comets over the
// plasma+ripple haze) held forever, with cv = 0 and no letters, fades, scanline or
// black tail. Time still advances, so lit pixels keep moving (anti-burn-in).
// Renders into `win` (see sa_set). No shift register, legend, SPI or console, so it
// runs on either core: core0 into the scratch buffer, core1 into its compact buffer.
// `brow` is the caller's 2x2-row cache, so the cores never share one.
// noinline: this frame is part of core1's measured stack budget (see docs/display/idle-styles.md).
static __attribute__((noinline)) void sa_idle_key_compute(const sa_key_geom_t *g, uint8_t *win,
                                                          uint8_t stride, uint8_t *brow) {
    const uint8_t  tp    = (uint8_t)(s_frame_el >> 4);
    const uint8_t  tprg  = (uint8_t)(s_frame_el >> 5);
    const uint8_t  ring  = 255;          // ripples always present (they expand via tprg)
    const uint16_t pgain = SA_PGAIN;     // constant faint haze — no background fade
    const int16_t  cxr   = SA_BOARD_W / 2;
    const int16_t  cyr   = (int16_t)((int32_t)SA_BOARD_H * 42 / 100);

    const bool rot = (g->ang != 0);
    int16_t cosv = (int16_t)sa_sin((uint8_t)(g->ang + 64)) - 128;
    int16_t sinv = (int16_t)sa_sin(g->ang) - 128;

    for (int16_t ly = 0; ly < SCREEN_HEIGHT; ++ly) {
        int16_t dy = (int16_t)(ly - 20);
        int16_t gy_flat = (int16_t)(g->cy + dy);
        // 2x2-coarsen the background for the ROTATED thumbs too (cuts their sa_bg calls
        // 4x). The boot intro keeps thumbs full-res; it owns the CPU.
        const bool erow = ((ly & 1) == 0);
        uint8_t *row = win + (size_t)(ly >> 3) * stride;
        const uint8_t bit = (uint8_t)(1u << (ly & 7));
        for (int16_t lx = 0; lx < SCREEN_WIDTH; ++lx) {
            int16_t dx = (int16_t)(lx - 36);
            int16_t gx, gy;
            if (rot) {
                gx = (int16_t)(g->cx + ((dx * cosv - dy * sinv) >> 7));
                gy = (int16_t)(g->cy + ((dx * sinv + dy * cosv) >> 7));
            } else {
                gx = (int16_t)(g->cx + dx);
                gy = gy_flat;
            }
            uint8_t bgv;
            if (erow) {
                bgv = (lx & 1) ? brow[lx - 1] : sa_bg(gx, gy, tp, tprg, ring, pgain, cxr, cyr);
                brow[lx] = bgv;
            } else {
                bgv = brow[lx];
            }
            // bgv == 0 never beats the noise threshold and is common: skip the lookup.
            if (bgv && bgv > sa_noise(gx, gy)) row[lx] |= bit;
        }
    }

    sa_plot_sparks(win, stride, g, rot, cosv, sinv);
}

// ONE idle keycap rendered on core0 (see sa_idle_key_compute). One keycap at a time
// lets the tick hand the main loop back mid-frame. FALLBACK path: normally core1
// computes the keycap and core0 only finishes it (sa_idle_key_finish).
static void sa_render_idle_key(uint8_t idx) {
    const sa_key_geom_t *T = is_left_side() ? SA_GEOM_LEFT : SA_GEOM_RIGHT;
    const sa_key_geom_t *g = &T[idx];
    if (!g->valid) return;

    sr_shift_out_buffer_latch(get_key_disp_bitmask(idx), get_disp_bitmask_size());
    kdisp_set_buffer(0x00);
    sa_idle_key_compute(g, get_scratch_buffer() + BUFFER_X, SA_STRIDE, s_brow);
    // Cut this key's resting legend out of the comet field (poly_keymap.c). No-op for
    // image legends.
    eden_idle_erase_legend(idx);
    kdisp_send_window();
}

// ---- the idle loop on core1 --------------------------------------------------
// The keycap COMPUTE (~93 % of ~4.3 ms) runs on core1. core0 copies the result, cuts the
// legend out (needs keymap and fonts) and pushes it over SPI (needs IRQs, masked on
// core1). TWO buffers, so core1 always has the next keycap queued: with one, core1
// waited for core0's next pass (~7 ms while the status panel flushes over I2C) and the
// frame was slower than on core0 alone.
// Anything that stops idle (firmware/font-pack write, overlay upload) ends the session
// first; DOOM takes core1 only as its own idle style. If core1 halts,
// SA_C1_TIMEOUT_MS falls back to core0. A session starts on core1 only once core1 has
// finished every job it was handed (sa_begin()).
#define SA_C1_BYTES      (SCREEN_WIDTH * (SCREEN_HEIGHT / 8))   // 360: the window, compact
#define SA_C1_SLOTS      2u
#define SA_C1_TIMEOUT_MS 100u
static uint8_t           s_c1_buf[SA_C1_SLOTS][SA_C1_BYTES];  // core1 writes a slot, core0 reads it once done
static uint8_t           s_c1_brow[SCREEN_WIDTH]; // core1's own 2x2-row cache
static volatile uint16_t s_c1_done;               // sequence number of the last finished job
static uint16_t          s_c1_seq;                // sequence number of the last dispatched job
// The jobs in flight, oldest first: slot s_c1_head, then the other one. Jobs finish in
// FIFO order, so the oldest is the only one worth waiting for.
static uint8_t           s_c1_head;
static uint8_t           s_c1_count;
static uint8_t           s_c1_idx[SA_C1_SLOTS];   // keycap in each slot's job
static uint16_t          s_c1_slot_seq[SA_C1_SLOTS];
static uint32_t          s_c1_sent_at[SA_C1_SLOTS];
static uint8_t           s_c1_next;               // next keycap to hand core1 this frame
static bool              s_c1_frame;              // the current frame renders on core1
static bool              s_c1_off;                // core0 renders: core1 timed out or still owes jobs

// Runs ON CORE1, from core1_entry(). `arg` = idx | left << 8 | slot << 9 | seq << 16. No console,
// no IRQs, and CORE1_STACK_SIZE of stack (docs/display/idle-styles.md has the measured budget).
void __attribute__((noinline)) startup_anim_core1_job(uint32_t arg) {
    const uint8_t idx  = (uint8_t)(arg & 0xFFu);
    const bool    left = ((arg >> 8) & 1u) != 0;
    uint8_t      *buf  = s_c1_buf[(arg >> 9) & 1u];
    memset(buf, 0, SA_C1_BYTES);
    if (idx < SA_NUM_KEYS) {
        const sa_key_geom_t *g = &(left ? SA_GEOM_LEFT : SA_GEOM_RIGHT)[idx];
        if (g->valid) sa_idle_key_compute(g, buf, SCREEN_WIDTH, s_c1_brow);
    }
    dmb();   // the pixels land before the sequence number
    s_c1_done = (uint16_t)(arg >> 16);
}

void startup_anim_core1_lost(void) {
    if (s_c1_frame && s_c1_count > 0) {
        // The same fallback as the job timeout in startup_anim_tick().
        s_c1_off    = true;
        s_c1_frame  = false;
        s_frame_idx = s_c1_idx[s_c1_head];
        s_c1_count  = 0;
    }
    s_c1_done = s_c1_seq;   // core1 is held in reset: core0 owns this word now
}

bool startup_anim_core1_owes(void) {
    dmb();
    return s_c1_done != s_c1_seq;
}

// The next keycap with a panel, from `from` on; SA_NUM_KEYS when there is none.
static uint8_t sa_next_key(uint8_t from) {
    const sa_key_geom_t *T = is_left_side() ? SA_GEOM_LEFT : SA_GEOM_RIGHT;
    while (from < SA_NUM_KEYS && !T[from].valid) ++from;
    return from;
}

// Hand core1 the frame's next keycaps until both slots hold a job.
static void sa_c1_fill(void) {
    while (s_c1_count < SA_C1_SLOTS && s_c1_next < SA_NUM_KEYS) {
        const uint8_t slot = (uint8_t)((s_c1_head + s_c1_count) % SA_C1_SLOTS);
        const uint8_t idx  = s_c1_next;
        s_c1_seq            = (uint16_t)(s_c1_seq + 1u);
        s_c1_idx[slot]      = idx;
        s_c1_slot_seq[slot] = s_c1_seq;
        s_c1_sent_at[slot]  = timer_read32();
        ++s_c1_count;
        s_c1_next = sa_next_key((uint8_t)(idx + 1u));
        core1_eden_key((uint32_t)idx | ((uint32_t)(is_left_side() ? 1u : 0u) << 8) |
                       ((uint32_t)slot << 9) | ((uint32_t)s_c1_seq << 16));
    }
}

// Has the job in `slot` finished? Sequence numbers are compared modulo 2^16.
static bool sa_c1_slot_done(uint8_t slot) {
    return (int16_t)(uint16_t)(s_c1_done - s_c1_slot_seq[slot]) >= 0;
}

// Finish a keycap core1 computed: copy it into the scratch window, so the slot is free
// again the moment this returns. The caller then cuts the legend and pushes it.
static void sa_c1_collect(uint8_t idx, const uint8_t *buf) {
    sr_shift_out_buffer_latch(get_key_disp_bitmask(idx), get_disp_bitmask_size());
    kdisp_set_buffer(0x00);
    uint8_t *scratch = get_scratch_buffer();
    for (uint8_t page = 0; page < SCREEN_HEIGHT / 8; ++page)
        memcpy(scratch + (size_t)page * SA_STRIDE + BUFFER_X, buf + (size_t)page * SCREEN_WIDTH, SCREEN_WIDTH);
}

// Shared start path for the one-shot (boot/KC_EDEN) and the looping idle screensaver.
// `contrast` is the OLED contrast register value (not local_state->contrast); the
// one-shot runs at full brightness, the loop at the active idle brightness.
static void sa_begin(bool loop, uint8_t contrast) {
    s_start      = timer_read32();
    s_active     = true;
    s_loop       = loop;
    s_next_log   = 0;
    s_last_frame = s_start - EDEN_IDLE_FRAME_MS;   // render the first idle frame at once
    s_frame_busy = false;                          // no half-rendered frame carried over
    s_frame_idx  = 0;
    s_frame_ms       = 0;   // don't report the PREVIOUS idle session's timings in the
    s_slice_worst_ms = 0;   // first log line of this one
    s_logged_frame   = false;
    s_frames_done    = 0;
    s_c1_frame       = false;
    // Use core1 only once it has finished every earlier job. Each job is two FIFO words
    // and the FIFO holds eight, so a stalled core1 would fill it within two sessions and
    // multicore_fifo_push_blocking() would stall the main loop. A core1 relaunch loses
    // jobs in flight; Eden then stays on core0 until the next boot.
    dmb();
    s_c1_off = s_c1_done != s_c1_seq;
    // Non-blocking progress trace on the HID console; the last line shows how far a
    // stuck half got. Only the USB half's console is readable: plug USB into the half
    // to diagnose, then press KC_EDEN.
    uprintf("Eden %s (left=%d, master=%d)\n", loop ? "loop start" : "start",
            (int)is_left_side(), (int)is_usb_host_side());
    // Only the OLED contrast register changes, not local_state->contrast; the user value
    // is restored after the fade (poly_keymap.c) or on wake for the loop.
    sr_shift_out_0_latch(NUM_SHIFT_REGISTERS);   // select all panels on this half
    kdisp_enable(true);
    kdisp_set_contrast(contrast);
}


// ---- geometry accessor (see startup_anim.h) -------------------------------
// The tutorial's ripple uses the same board space, so it asks here instead of including
// the geometry header again.
sa_geom_t startup_anim_key_geom(bool right, uint8_t idx) {
    sa_geom_t out = {0, 0, 0, 0, false, false};
    if (idx >= SA_NUM_KEYS) return out;
    const sa_key_geom_t *g = &(right ? SA_GEOM_RIGHT : SA_GEOM_LEFT)[idx];
    if (!g->valid) return out;
    out.cx    = g->cx;
    out.cy    = g->cy;
    out.rot   = (g->ang != 0);
    out.cosv  = (int16_t)sa_sin((uint8_t)(g->ang + 64)) - 128;
    out.sinv  = (int16_t)sa_sin(g->ang) - 128;
    out.valid = true;
    return out;
}
uint16_t startup_anim_board_w(void) { return SA_BOARD_W; }
uint16_t startup_anim_board_h(void) { return SA_BOARD_H; }

void startup_anim_start(void) { sa_begin(false, POLY_INTRO_CONTRAST); }

void startup_anim_start_loop(uint8_t contrast) {
    if (s_active && s_loop) return;              // already looping — don't restart mid-cycle
    sa_begin(true, contrast ? contrast : 1);
}

void startup_anim_set_tail(bool on) { s_tail = on; }

bool startup_anim_welcome(void) {
    if (!s_active || s_loop || !s_tail) return false;
    return timer_elapsed32(s_start) >= (uint32_t)(SA_INTRO_MS + SA_HOLD_MS + SA_FADE_MS);
}

bool startup_anim_take_welcome_said(void) {
    const bool said = s_tail_said;
    s_tail_said     = false;
    return said;
}

void startup_anim_stop(void) {
    // An interrupted show said no welcome, and the tail must not outlive it.
    s_tail      = false;
    s_tail_said = false;
    s_active = false;
    s_loop   = false;
    // Drop a partly rendered frame: resuming its slices later would paint comets over
    // the woken legends.
    s_frame_busy = false;
    s_frame_idx  = 0;
    s_c1_frame   = false;   // jobs still in flight finish into s_c1_buf and are ignored
    s_c1_count   = 0;
}

bool startup_anim_is_loop(void) { return s_active && s_loop; }

// Only a CORE0-rendered frame counts; with core1 computing, the status panel need not
// wait (status_idle.c).
bool startup_anim_frame_busy(void) { return s_active && s_loop && s_frame_busy && !s_c1_frame; }

bool startup_anim_idle_on_core1(void) {
    return s_active && s_loop && !s_c1_off && core1_eden_available();
}

bool startup_anim_active(void) { return s_active; }

// The one-shot show opens on the stock rainbow, which fades from full to off over
// tt 180..240 of the intro (~3.5 s to ~4.7 s), while POLYKYBD is written.
uint8_t startup_anim_rainbow_level(void) {
    if (!s_active || s_loop) return 0u;
    const uint32_t el   = timer_elapsed32(s_start);
    const uint32_t from = ((uint32_t)SA_INTRO_MS * 180u) / 256u;
    const uint32_t to   = ((uint32_t)SA_INTRO_MS * 240u) / 256u;
    if (el <= from) return 255u;
    if (el >= to) return 0u;
    return (uint8_t)(255u - ((el - from) * 255u) / (to - from));
}

void startup_anim_tick(void) {
    if (!s_active) return;
    uint32_t el = timer_elapsed32(s_start);
    if (s_loop) {
        // Idle screensaver: the comet field, a slice of keycaps per tick (see
        // EDEN_IDLE_SLICE_MS). Between frames, return until EDEN_IDLE_FRAME_MS has
        // elapsed since the last frame ENDED.
        if (!s_frame_busy) {
            if (timer_elapsed32(s_last_frame) < EDEN_IDLE_FRAME_MS) return;
            // Latch the frame's time and comet set ONCE, so every slice draws the same instant.
            s_frame_el  = el;
            sa_build_sparks(el, 0, 0);   // cv=0: no converge; spark_fade=0: none wink out
            s_frame_idx = 0;
            s_frame_ms  = 0;
            s_frame_busy = true;
            s_c1_frame   = startup_anim_idle_on_core1();
            if (s_c1_frame) {
                s_c1_head  = 0;
                s_c1_count = 0;
                s_c1_next  = sa_next_key(0);
                sa_c1_fill();
                if (s_c1_count == 0) s_frame_idx = SA_NUM_KEYS;   // no panels: the frame is done
            }
        }
        const uint32_t slice_start = timer_read32();
        if (s_c1_frame && s_frame_idx < SA_NUM_KEYS) {
            // core1 computes; core0 finishes every ready keycap and refills its slot at once.
            while (s_c1_count > 0 && sa_c1_slot_done(s_c1_head)) {
                const uint8_t slot = s_c1_head;
                const uint8_t cur  = s_c1_idx[slot];
                sa_c1_collect(cur, s_c1_buf[slot]);
                s_c1_head = (uint8_t)((s_c1_head + 1u) % SA_C1_SLOTS);
                --s_c1_count;
                sa_c1_fill();                         // core1 computes while we push this one
                eden_idle_erase_legend(cur);
                kdisp_send_window();
            }
            if (s_c1_count == 0) {
                s_frame_idx = SA_NUM_KEYS;            // every keycap of the frame is out
            } else if (timer_elapsed32(s_c1_sent_at[s_c1_head]) >= SA_C1_TIMEOUT_MS) {
                // core1 never answered: render the rest of the frame and session on core0.
                uprintf("Eden idle: core1 job for key %u timed out - rendering on core0\n", s_c1_idx[s_c1_head]);
                s_c1_off    = true;
                s_c1_frame  = false;
                s_frame_idx = s_c1_idx[s_c1_head];
                s_c1_count  = 0;
            }
        } else if (s_frame_idx < SA_NUM_KEYS) {
            // Render keycaps until the slice budget is spent (checked AFTER each key).
            do {
                sa_render_idle_key(s_frame_idx++);
            } while (s_frame_idx < SA_NUM_KEYS && timer_elapsed32(slice_start) < EDEN_IDLE_SLICE_MS);
        }
        const uint16_t slice_ms = (uint16_t)timer_elapsed32(slice_start);
        s_frame_ms += slice_ms;
        if (slice_ms > s_slice_worst_ms) s_slice_worst_ms = slice_ms;
        if (s_frame_idx >= SA_NUM_KEYS) {
            s_frame_busy = false;
            s_last_frame = timer_read32();   // gap timed from the END of the frame
            ++s_frames_done;
            // Report at frame END: the FIRST completed frame at once, then once a minute,
            // so a short idle session still logs timing. A change of core is reported at
            // once: falling back to core0 is the first sign core1 stopped answering.
            if (!s_logged_frame || el >= s_next_log || s_c1_frame != s_logged_c1) {
                // `frames` = rate since the last report. `frame` = CORE0 time only (render
                // on the core0 path; copy + legend + SPI per keycap on the core1 path).
                uprintf("Eden idle %lums (frame %ums, worst slice %ums, %u frames, %s)\n",
                        (unsigned long)el, s_frame_ms, s_slice_worst_ms, s_frames_done,
                        s_c1_frame ? "core1" : "core0");
#ifdef CORE1_STACK_HWM
                uprintf("Eden idle: core1 stack HWM %lu of %u B\n",
                        (unsigned long)core1_stack_high_water_mark(), (unsigned)CORE1_STACK_SIZE);
#endif
                s_next_log       = el + EDEN_IDLE_LOG_MS;
                s_logged_c1      = s_c1_frame;
                s_slice_worst_ms = 0;   // worst-since-the-last-report, not worst-ever
                s_frames_done    = 0;
                s_logged_frame   = true;
            }
        }
        return;
    }
    if (el >= sa_total_ms()) {
        s_active    = false;
        s_tail_said = s_tail;
        s_tail      = false;
        uprintf("Eden done (%lums%s)\n", (unsigned long)el, s_tail_said ? ", welcome said" : "");
        return;
    }
    // Progress line ~once/second BEFORE rendering, so a hang shows the elapsed ms reached.
    if (el >= s_next_log) {
        uprintf("Eden tick %lums\n", (unsigned long)el);
        s_next_log = el + 1000;
    }
    sa_render_frame(el);
}

// ---- the status panels' idle screen (status_idle.c) ------------------------
// The idle screen's plasma uses Eden's sine table and distance, so the board keeps one
// copy of each.

uint8_t startup_anim_sin(uint8_t t) { return sa_sin(t); }

uint16_t startup_anim_dist(int16_t a, int16_t b) { return sa_dist(a, b); }

#else  // ---- non-split72: no-op stubs ----
void startup_anim_start(void) {}
void startup_anim_start_loop(uint8_t contrast) { (void)contrast; }
void startup_anim_stop(void) {}
void startup_anim_set_tail(bool on) { (void)on; }
bool startup_anim_welcome(void) { return false; }
bool startup_anim_take_welcome_said(void) { return false; }
bool startup_anim_is_loop(void) { return false; }
bool startup_anim_idle_on_core1(void) { return false; }
void startup_anim_core1_job(uint32_t arg) { (void)arg; }
void startup_anim_core1_lost(void) {}
bool startup_anim_core1_owes(void) { return false; }
bool startup_anim_frame_busy(void) { return false; }
void startup_anim_tick(void) {}
bool startup_anim_active(void) { return false; }
sa_geom_t startup_anim_key_geom(bool right, uint8_t idx) { (void)right; (void)idx; sa_geom_t o = {0,0,0,0,false,false}; return o; }
uint16_t startup_anim_board_w(void) { return 0; }
uint16_t startup_anim_board_h(void) { return 0; }
#endif
