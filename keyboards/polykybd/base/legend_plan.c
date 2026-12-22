// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "legend_plan.h"

#include <stddef.h>

// The bigger faces are the same latin repertoire, so they cannot use the natural
// codepoints (the resident 27 px font is found first in g_all_fonts). fonts.yaml emits
// each tier at a fixed offset into private-use plane 15 (fontconvert -o), and the
// render path adds the same offset. ⚠️ Keep these bases equal to the `offset:` values of
// the fonts.yaml `latinbig` entries. The spacing (0x3000) is above the highest latin
// source codepoint (0x2116), so the tiers do not overlap.
static const uint32_t glyph_size_base[LEGEND_PLAN_SIZE_COUNT] = {
    [LEGEND_PLAN_SIZE_S] = 0u,          // the resident face, at its natural codepoints
    [LEGEND_PLAN_SIZE_M] = 0xF0000u,
    [LEGEND_PLAN_SIZE_L] = 0xF3000u,
};

// ⚠️ All or nothing: a partial hit would mix two faces (and two baselines) in one
// legend. Without the `latinbig` bundle, or for a non-latin legend, the small face is
// drawn.
bool legend_plan_remap(const legend_plan_env_t* env, uint8_t size, const uint32_t* text,
                       uint32_t* out, uint8_t out_cap) {
    if (size == LEGEND_PLAN_SIZE_S || size >= LEGEND_PLAN_SIZE_COUNT || text == NULL) return false;
    const uint32_t base = glyph_size_base[size];
    uint8_t n = 0;
    for (uint8_t i = 0; text[i] != 0; ++i) {
        // A control code is a display-list op, not a glyph. The five zero-argument
        // cursor nudges are dropped; every other op bails (HINT_MOVE / HINT_FRAME take
        // two argument codepoints, HINT_HALF/HINT_THIN rescale the next glyph). In the
        // language legends only the five nudges occur, always leading.
        // ⚠️ Dropped, not carried: the nudges were tuned for the small face's fixed
        // baseline, which the planner replaces; carrying them clipped the accents of
        // `é è à` at M/L. Dropping them is what lets AZERTY's `\f\f <letter>` number row
        // scale.
        if (text[i] < 0x20) {
            switch (text[i]) {
                case 0x05: case 0x06: case 0x08:
                case 0x0B: case 0x0C:
                    continue;                               // a small-face nudge
                default:
                    return false;
            }
        }
        // The glyph-count contract (GLYPH_SIZE_MAX_LEN) is enforced independently
        // of the caller's buffer: the firmware always passes a MAX_LEN+1 buffer,
        // where the two limits coincide, but the pure function must not let a
        // larger buffer relocate a longer legend than the header promises.
        if (n >= GLYPH_SIZE_MAX_LEN || n + 1 >= out_cap) return false;   // too long to relocate
        const uint32_t cp = base + text[i];
        if (!env->has_glyph(cp, env->ctx)) return false;
        out[n++] = cp;
    }
    if (n == 0) return false;                               // ops alone draw nothing
    out[n] = 0;
    return true;
}

// ⚠️ Order is load-bearing; see the header. E before W means W wins an over-wide
// glyph, N before S means S wins an over-tall one.
void legend_plan_clamp(const legend_plan_env_t* env, int8_t* x, int8_t* y,
                       int8_t xmin, int8_t xmax, int8_t ymin, int8_t ymax) {
    if (*x + xmax > env->win_x1) *x = (int8_t)(env->win_x1 - xmax);
    if (*x + xmin < env->win_x0) *x = (int8_t)(env->win_x0 - xmin);
    if (*y + ymin < 0)           *y = (int8_t)(-ymin);
    if (*y + ymax > env->win_y1) *y = (int8_t)(env->win_y1 - ymax);
}

void legend_plan_clamp_keep_top(const legend_plan_env_t* env, int8_t* x, int8_t* y,
                                int8_t xmin, int8_t xmax, int8_t ymin, int8_t ymax) {
    if (*x + xmax > env->win_x1) *x = (int8_t)(env->win_x1 - xmax);
    if (*x + xmin < env->win_x0) *x = (int8_t)(env->win_x0 - xmin);
    if (*y + ymax > env->win_y1) *y = (int8_t)(env->win_y1 - ymax);   // the bottom first,
    if (*y + ymin < 0)           *y = (int8_t)(-ymin);                // so the top wins
}

// Spend `need` px of shortfall on the two sides of one axis: split evenly when both
// sides have room, else the remaining side takes it. Both capped leaves the axis short.
static void widen_travel(int16_t* lo, int16_t* hi, int16_t want, int16_t lo_budget, int16_t hi_budget) {
    int16_t need = (int16_t)(want - (int16_t)(*hi - *lo));
    if (need <= 0) return;
    int16_t add_hi = (int16_t)((need + 1) / 2);
    if (add_hi > hi_budget) add_hi = hi_budget;
    int16_t add_lo = (int16_t)(need - add_hi);
    if (add_lo > lo_budget) add_lo = lo_budget;
    const int16_t residue = (int16_t)(need - add_hi - add_lo);
    if (residue > 0) {
        const int16_t room = (int16_t)(hi_budget - add_hi);
        add_hi = (int16_t)(add_hi + ((residue > room) ? room : residue));
    }
    *hi = (int16_t)(*hi + add_hi);
    *lo = (int16_t)(*lo - add_lo);
}

// ⚠️ The widening is gated on `hi >= lo`, i.e. on the legend FITTING. An over-size
// one (ink taller than the window) already clips at the edge legend_plan_clamp
// chose, and its range is inverted by exactly the overflow; widening that range
// does not open travel, it just relocates the clip to the opposite edge and pins
// it there. Leaving it alone keeps the documented "south edge wins" behaviour.
void legend_plan_idle_travel(const legend_plan_env_t* env,
                             int8_t ink_xmin, int8_t ink_xmax, int8_t ink_ymin, int8_t ink_ymax,
                             uint8_t overhang,
                             int8_t* dx_lo, int8_t* dx_hi, int8_t* dy_lo, int8_t* dy_hi) {
    int16_t xlo = (int16_t)((int16_t)env->win_x0 - ink_xmin);   // keep the left edge >= win_x0
    int16_t xhi = (int16_t)((int16_t)env->win_x1 - ink_xmax);   // keep the right edge on-screen
    int16_t ylo = (int16_t)(-(int16_t)ink_ymin);                // keep the top >= row 0
    int16_t yhi = (int16_t)((int16_t)env->win_y1 - ink_ymax);   // keep the bottom on-screen
    const int16_t over = (int16_t)overhang;
    if (over > 0) {
        if (xhi >= xlo) widen_travel(&xlo, &xhi, over, over, over);
        if (yhi >= ylo) widen_travel(&ylo, &yhi, over, 0, over);   // 0: no buffer north of row 0
    }
    *dx_lo = (int8_t)xlo; *dx_hi = (int8_t)xhi;
    *dy_lo = (int8_t)ylo; *dy_hi = (int8_t)yhi;
}

// Nominal baseline per size, so the cap top sits where the small face's does: cap
// 20 -> 21, 24 -> 25, 27 -> 28. The caller draws at the clamped baseline returned here.
static const int8_t glyph_size_baseline[LEGEND_PLAN_SIZE_COUNT] = {
    [LEGEND_PLAN_SIZE_S] = 21, [LEGEND_PLAN_SIZE_M] = 25, [LEGEND_PLAN_SIZE_L] = 28,
};

void legend_plan_main(const legend_plan_env_t* env, uint8_t size, const uint32_t* text,
                      int8_t small_x, int8_t small_y,
                      uint32_t* scratch, uint8_t scratch_cap, main_legend_t* out) {
    int8_t xmin = 0, xmax = 0;
    int8_t ymin = 0, ymax = 0;
    if (legend_plan_remap(env, size, text, scratch, scratch_cap)) {
        env->bbox(scratch, &xmin, &xmax, &ymin, &ymax, env->ctx);
        // Keep the language's horizontal origin (centring would take the shift
        // preview's space) and clamp both edges; a big glyph is up to 43 px wide.
        // The tier's nominal baseline, clamped so the ink stays on the panel.
        int8_t x = small_x;
        int8_t y = glyph_size_baseline[size];
        legend_plan_clamp(env, &x, &y, xmin, xmax, ymin, ymax);
        out->text = scratch;
        out->x = x; out->y = y;
        out->ink_min = (int8_t)(x + xmin);
        out->ink_max = (int8_t)(x + xmax);
        out->box_xmin = xmin; out->box_xmax = xmax;
        out->box_ymin = ymin; out->box_ymax = ymax;
        out->big = true;
        return;
    }
    env->bbox(text, &xmin, &xmax, &ymin, &ymax, env->ctx);
    // The small face keeps the language's origin and is clamped onto the panel like the
    // bigger tiers (a per-language offset can push some keys off the north or west edge).
    legend_plan_clamp(env, &small_x, &small_y, xmin, xmax, ymin, ymax);
    out->text = text;
    out->x = small_x; out->y = small_y;
    out->ink_min = (int8_t)(small_x + xmin);
    out->ink_max = (int8_t)(small_x + xmax);
    out->box_xmin = xmin; out->box_xmax = xmax;
    out->box_ymin = ymin; out->box_ymax = ymax;
    out->big = false;
}
