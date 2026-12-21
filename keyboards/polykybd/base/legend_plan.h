// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>

// The keycap main-legend size planner (HID cmd 34 / enum poly_glyph_size): the
// codepoint relocation into the latinbig tiers and the origin/baseline clamping. Pure,
// behind two callbacks, so it is unit-tested (make test:polykybd_legend_plan).
// key_render_helpers.c binds the callbacks to kdisp_gfx_glyph / kdisp_gfx_text_bbox.
// Size indices are the poly_glyph_size values; this header does not include state.h,
// and a _Static_assert keeps them equal.
#define LEGEND_PLAN_SIZE_S 0
#define LEGEND_PLAN_SIZE_M 1
#define LEGEND_PLAN_SIZE_L 2
#define LEGEND_PLAN_SIZE_COUNT 3

// Longest legend the size override will relocate. A main legend is normally ONE
// glyph; a couple of codepoints covers the composed forms, and anything longer is
// not the kind of thing that wants to be drawn large anyway.
#define GLYPH_SIZE_MAX_LEN 4

// Everything the planner needs from the outside world. `has_glyph` answers "can
// the assembled font set draw this codepoint"; `bbox` measures a NUL-terminated
// legend the way the draw lays it out (kdisp_gfx_text_bbox semantics: x/y are
// relative to the draw origin/baseline). `win_x0..win_x1` are the visible window
// columns and `win_y1` the last visible row (rows are 0..win_y1).
typedef struct {
    bool (*has_glyph)(uint32_t cp, void* ctx);
    void (*bbox)(const uint32_t* text, int8_t* xmin, int8_t* xmax, int8_t* ymin, int8_t* ymax, void* ctx);
    void*  ctx;
    int8_t win_x0;
    int8_t win_x1;
    int8_t win_y1;
} legend_plan_env_t;

// A planned main legend: what to draw, where, and how much room it takes.
typedef struct {
    const uint32_t* text;      // the legend, relocated to the bigger face when big
    int8_t x, y;               // draw origin (y is the baseline)
    int8_t ink_min, ink_max;   // leftmost / rightmost lit pixel, in buffer coords
    // The measured box RELATIVE to the origin, kept so a caller that MOVES the plan
    // (render_key's overlap stagger lifts a small base 6 px) can re-clamp it without
    // measuring the legend a second time.
    int8_t box_xmin, box_xmax, box_ymin, box_ymax;
    bool   big;                // a bigger face was selected
} main_legend_t;

// Slides a draw origin so a measured ink box lands inside the visible window.
// `x`/`y` are the draw origin (y = baseline), `xmin..ymax` the box relative to it.
// ⚠️ The one definition of "keep the ink on the panel" for every keycap element (main
// legend, Shift preview, AltGr hint). Do not re-inline an edge test at a call site.
// When ink is bigger than the window, the west edge and the south edge take priority
// (the right and the top clip).
void legend_plan_clamp(const legend_plan_env_t* env, int8_t* x, int8_t* y,
                       int8_t xmin, int8_t xmax, int8_t ymin, int8_t ymax);

// As legend_plan_clamp, but vertically the NORTH edge wins: an ink box taller than
// the window keeps its top and clips at the bottom. A cell asks for it with the
// HINT_TOP marker (named_glyphs.h, render_key.c cell_keeps_top) -- e.g. a stacked
// AltGr + Shift+AltGr hint whose upper glyph matters more than the lower one.
// A box that fits is placed exactly as legend_plan_clamp places it.
void legend_plan_clamp_keep_top(const legend_plan_env_t* env, int8_t* x, int8_t* y,
                                int8_t xmin, int8_t xmax, int8_t ymin, int8_t ymax);

// Anti-burn-in travel range for an idle legend: an inclusive offset range per axis to
// add to the draw origin (kdisp_set_draw_offset). `ink_*` is the absolute ink box at the
// clamped origin; the range keeps it on the panel. An axis with `lo` > `hi` has no
// range; the caller leaves it at 0. Derived per glyph, never a fixed +/-N.
// `overhang`: what a legend with no free space may borrow (a 40 px icon fills the
// window). It may hang that many px off an edge; the scratch buffer extends there and
// kdisp_send_window() sends only the window (disp_array.h BUFFER_SLACK_*).
//   * Only the shortfall is borrowed, up to `overhang`; a legend with room never clips.
//   * North is not available (BUFFER_SLACK_N is 0).
// An over-size legend (already clamped by legend_plan_clamp) gets an empty range.
void legend_plan_idle_travel(const legend_plan_env_t* env,
                             int8_t ink_xmin, int8_t ink_xmax, int8_t ink_ymin, int8_t ink_ymax,
                             uint8_t overhang,
                             int8_t* dx_lo, int8_t* dx_hi, int8_t* dy_lo, int8_t* dy_hi);

// Rewrites `text` into `out` at the requested size, returning false — leaving the
// caller on the normal face — if the size is S, the legend is too long, or ANY of
// its glyphs is missing at that size. All-or-nothing on purpose; see the comment
// on the implementation.
bool legend_plan_remap(const legend_plan_env_t* env, uint8_t size, const uint32_t* text,
                       uint32_t* out, uint8_t out_cap);

// Works out how a key's MAIN legend should be drawn at `size`, WITHOUT drawing it.
// `small_x`/`small_y` are the origin the small face has always used (the
// per-language offsets), taken verbatim when no bigger face applies. `scratch`
// must outlive the returned plan: it holds the relocated codepoints.
void legend_plan_main(const legend_plan_env_t* env, uint8_t size, const uint32_t* text,
                      int8_t small_x, int8_t small_y,
                      uint32_t* scratch, uint8_t scratch_cap, main_legend_t* out);
