// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// First-run tutorial renderer — see features/anim/tutorial.h and docs/features/tutorial.md.
#include "tutorial.h"
#include "focus_ring.h"
#include "keys_com/keycode_helper.h"   // LAYER_ONESHOT / LAYER_SWITCH — the notation screen names the real marks
#include "lang/named_glyphs.h" // ICON_SHIFT — the status line names the key by its own glyph

#if defined(KEYBOARD_polykybd_split72)

#include <stdint.h>
#include <stdlib.h>
#include "quantum.h"
#include "lib/drivers/disp_array.h"
#include "lib/drivers/shift_reg.h"
#include "base/tutorial_plan.h"
#include "lib/split_link/side.h"
#include "lib/split_link/bridge_helper.h"          // is_usb_host_side()
#include QMK_KEYBOARD_H             // get_key_disp_bitmask, NUM_SHIFT_REGISTERS
#include "startup_anim.h"           // sa_geom_t / startup_anim_key_geom

#include "base/fontpack.h"   // g_all_fonts / g_all_font_count
#include "lib/system/state.h"           // get_local_state()->contrast, for the pulse's full level

// The letter is drawn in the NORMAL keycap face one tier larger: the relocated
// `latinbig` glyphs (M = 0xF0000, see glyph_size_base[] in base/legend_plan.c; the two
// must agree). Not the 19 px UI face at 2x: that is the status-OLED face.
#define TUT_LETTER_TIER_BASE 0xF0000u
#define TUT_LETTER_TIER_L    0xF3000u   // the taller cut; only the status panel has room

#define TUT_NUM_KEYS 40                 // display slots per half (8 x 5, some phantom)
#define TUT_STRIDE   128                // scratch bytes per page row

// ---- state ----------------------------------------------------------------
static bool        s_active;
static tut_state_t s_st;
static uint8_t     s_slots[TUT_LETTERS];

static bool        s_sync_dirty;                    // master has news for the slave
static uint8_t     s_seen_seq;                      // last ripple seq this half armed on
// ⚠️ The push is RE-ARMED on a timer, not sent once per change. One lost send, or one
// that arrives while the slave is still in its own Eden, would leave that half out of
// the tutorial for good. There is no diff to re-fire, so the timer is the retry.
#define TUT_SYNC_REARM_MS 400u
static uint32_t    s_sync_at;                       // last push
// ⚠️ Deferred start. tutorial_sync_apply() runs in user_sync_poly_data_handler() (a
// ~20 ms split-transaction window), and tutorial_start() does SPI to every panel plus
// clear_keyboard(). Doing that in the handler makes the master time out. The handler
// only records the intent; tutorial_tick() acts on it (same fix as the font-pack COMMIT).
static bool        s_start_pending;
static uint8_t     s_logged_phase = 0xFFu;   // the step tutorial_tick() printed last; 0xFF = none
// The preview item's row in keys_com/tutorial_board.c's table, as sent to the SLAVE. Only
// the master builds the renderable subset, so the absolute row is sent; both halves hold
// the same const table.
static uint8_t     s_preview_tbl = 0xFFu;

// ---- small helpers --------------------------------------------------------

// Dither threshold: base/tutorial_plan.c (tut_dither). Phase classes: tutorial_plan.h.

// ---- drawing --------------------------------------------------------------

// Draw `cp` centred in a w x h window at buffer column `ox`, at the largest flashed
// tier in `tiers`. A tier is the relocation base of a bigger latin face; 0 = the glyph's
// own codepoint, the resident 27 px keycap face.
//
// ⚠️ TIERS, never a 2x upscale: kdisp_draw_glyph_double_at() doubles the stair-steps.
// The latinbig L and M cuts are real 39/33 px faces.
static bool tut_draw_letter_tiered(uint32_t cp, const uint32_t *tiers, uint8_t n_tiers,
                                   int8_t ox, uint8_t w, uint8_t h) {
    uint32_t        use = 0;
    const GFXfont  *of  = NULL;
    const GFXglyph *g   = NULL;
    for (uint8_t i = 0; i < n_tiers && g == NULL; ++i) {
        use = tiers[i] + cp;
        g   = kdisp_gfx_glyph_font(g_all_fonts, g_all_font_count, use, &of);
    }
    if (g == NULL) return false;
    // SINGLE-font array, so kdisp_write_gfx_char's baseline align is a no-op (as for the
    // flags' { &flag_font }). Centred from the measured box.
    const GFXfont *one[1] = {of};
    const uint32_t txt[2] = {use, 0};
    int8_t         x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    kdisp_gfx_text_bbox(one, 1, txt, &x0, &x1, &y0, &y1);
    kdisp_write_gfx_text(one, 1,
                         (int8_t)(ox + (w - (x1 - x0 + 1)) / 2 - x0),
                         (int8_t)((h - (y1 - y0 + 1)) / 2 - y0), txt);
    return true;
}

// ---- the pulse on the key to press ------------------------------------------
// ONE panel's contrast, re-written every TUT_PULSE_TICK_MS: update_displays() resets
// every key's contrast on each repaint. Each half pulses the keys on its own half; the
// phase and pulsed slot come from the ordinary sync.
#define TUT_PULSE_TICK_MS 30u
static uint8_t  s_pulse_idx = 0xFFu;    // this half's display index being pulsed
static uint32_t s_pulse_at;

// The pulse peaks at the tutorial's uniform level (set_displays()), or 0 while the
// panels are off, so a sleeping board never lights a key.
static uint8_t tut_normal_contrast(void) {
    return get_local_state()->contrast == DISP_OFF ? 0 : (uint8_t)POLY_INTRO_CONTRAST;
}

static void tut_panel_contrast(uint8_t idx, uint8_t level) {
    sr_shift_out_buffer_latch(get_key_disp_bitmask(idx), get_disp_bitmask_size());
    kdisp_set_contrast(level);
}

static void tutorial_pulse_stop(void) {
    if (s_pulse_idx == 0xFFu) return;
    tut_panel_contrast(s_pulse_idx, tut_normal_contrast());
    s_pulse_idx = 0xFFu;
}

static void tutorial_pulse_tick(uint32_t now) {
    const uint8_t slot = tut_pulse_slot(&s_st);
    const bool    mine = slot != TUT_SLOT_NONE && TUT_SLOT_RIGHT(slot) == !is_left_side();
    const uint8_t idx  = mine ? TUT_SLOT_IDX(slot) : 0xFFu;
    if (idx != s_pulse_idx) {
        tutorial_pulse_stop();          // hand the previous key its normal level back
        s_pulse_idx = idx;
        s_pulse_at  = now - TUT_PULSE_TICK_MS;
    }
    if (s_pulse_idx == 0xFFu || (uint32_t)(now - s_pulse_at) < TUT_PULSE_TICK_MS) return;
    s_pulse_at = now;
    // The split's shared clock, as for the key's LED (tutorial_rgb.c), so both pulse together.
    tut_panel_contrast(s_pulse_idx, tut_pulse_level(sync_timer_read32(), tut_normal_contrast()));
}

// The outermost key of display row `dr` on one half (lowest x left, highest x right).
// TUT_SLOT_NONE when the row has no panel; the wipe then uses the dark cut.
static uint8_t tut_corner_slot(bool right, uint8_t dr) {
    uint8_t best = TUT_SLOT_NONE;
    int16_t bx   = 0;
    for (uint8_t c = 0; c < 8u; ++c) {
        const uint8_t   idx = (uint8_t)(dr * 8u + c);
        const sa_geom_t g   = startup_anim_key_geom(right, idx);
        if (!g.valid) continue;
        if (best == TUT_SLOT_NONE || (right ? g.cx > bx : g.cx < bx)) {
            best = TUT_SLOT(right ? 1 : 0, idx);
            bx   = g.cx;
        }
    }
    return best;
}

// ---- lifecycle ------------------------------------------------------------

void tutorial_start(uint32_t seed) {
    if (s_active) return;

    for (uint8_t i = 0; i < TUT_LETTERS; ++i) s_slots[i] = TUT_SLOT_NONE;
    if (is_usb_host_side()) {
        // Only the master chooses (it sees both keymaps); the slave is told, since two
        // independent draws would disagree.
        uint8_t cand[TUT_NUM_KEYS * 2];
        const uint8_t n = tutorial_collect_candidates(cand, (uint8_t)sizeof(cand));
        if (tut_choose_slots(cand, n, seed, s_slots) < TUT_LETTERS) {
            uprintf("Tutorial: only %u letter keys - skipping\n", (unsigned)n);
            return;   // nothing sensible to teach; the caller stamps the marker
        }
        // Log which keys were picked, their half and glyph, to tell apart "letter on
        // the other half", "slot did not map back" and "glyph missing".
        for (uint8_t i = 0; i < TUT_LETTERS; ++i) {
            uprintf("Tutorial slot%u: %s idx=%u letter=%c(%u) cands=%u\n", i,
                    TUT_SLOT_RIGHT(s_slots[i]) ? "RIGHT" : "LEFT",
                    (unsigned)TUT_SLOT_IDX(s_slots[i]),
                    (char)tutorial_slot_letter(s_slots[i]),
                    (unsigned)tutorial_slot_letter(s_slots[i]), (unsigned)n);
        }
    }

    // ⚠️ Park the user's layout and teach on _L0, on BOTH halves: each resolves its own
    // keycaps through its own def_layer, and tut_hold()'s shift test must agree on the
    // half the key is on. One-sided, the status letter (keymaps[_BL]) and the keycap
    // (live layout) differed.
    uint8_t shifts[TUT_SHIFT_STAGES];
    tutorial_shift_slots(shifts);
    tutorial_enter_base_layout();
    tut_init(&s_st, s_slots, shifts, timer_read32());
    // Eden's tail already said the welcome: open on the first letter. A tail armed on a
    // show that has ended is dropped, so it cannot lengthen a later replay.
    const bool welcome_said = startup_anim_take_welcome_said();
    if (!startup_anim_active()) startup_anim_set_tail(false);
    if (welcome_said) tut_begin_at_letters(&s_st, timer_read32());
    // Chapter 3's inputs, from the fonts actually flashed, so a board without a font pack
    // skips the languages. Only the master's preview count matters (it owns the phase
    // machine). ⚠️ The Lang key's slot is needed on BOTH halves: the pulse runs on
    // whichever half owns the key.
    if (is_usb_host_side()) tut_set_chapter3(&s_st, tutorial_preview_prepare());
    // The wipe's four corners in turn order. Only the master's table is used.
    {
        const uint8_t corners[TUT_WIPE_CORNERS] = {
            tut_corner_slot(false, 0u), tut_corner_slot(true, 0u),
            tut_corner_slot(false, 4u), tut_corner_slot(true, 4u)};
        tut_set_wipe_origins(&s_st, corners);
    }
    // The key tour on BOTH halves: the pulse runs on the half that owns the key, and the
    // status prose names it. Only the step index crosses the link (tut[2]).
    {
        tut_tour_step_t tour[TUT_TOUR_MAX];
        const uint8_t   n = tutorial_tour_build(tour, seed);
        tut_set_tour(&s_st, tour, n);
        if (is_usb_host_side()) {
            uprintf("Tutorial chapter 3: %u preview item(s), tour %u key(s)\n",
                    (unsigned)s_st.n_preview, (unsigned)n);
        }
    }
    s_active     = true;
    s_logged_phase = 0xFFu;
    s_sync_dirty = is_usb_host_side();
    s_seen_seq   = s_st.ripple_seq;

    // Every key event is swallowed from here on, so release anything already held (else
    // it auto-repeats on the host). As in doom_begin(). MASTER ONLY: the slave sends no
    // reports.
    if (is_usb_host_side()) clear_keyboard();
    uprintf("Tutorial start (left=%d, master=%d)\n", (int)is_left_side(),
            (int)is_usb_host_side());
}

void tutorial_stop(void) {
    if (!s_active) return;
    tutorial_pulse_stop();
    s_active     = false;
    // Back to the user's layout with nothing held, on both halves.
    tutorial_restore_layout();

    // ⚠️ Hand the panels back in a KNOWN state. The tutorial writes them UNTRACKED, so
    // the dirty-window boxes in disp_array.c are stale and the first render could push a
    // delta against them (black and half-erased keys). Blank every panel on this half
    // and invalidate the boxes. Release anything the swallow left held (master only).
    if (is_usb_host_side()) clear_keyboard();

    sr_shift_out_0_latch(NUM_SHIFT_REGISTERS);   // all panels on this half
    kdisp_set_buffer(0x00);
    kdisp_send_window();
    kdisp_set_contrast(POLY_INTRO_CONTRAST);     // the finish edge's set_displays() then restores the user's level
    // ⚠️ This invalidate is THE fix. update_displays() does not run while the tutorial
    // owns the panels, so its `s_disp_render_active = false` branch never executes and
    // the next render skips the generic invalidate, streaming a stale sub-rectangle.
    // doom_slave_stop() forces the same call for the same reason.
    kdisp_invalidate_all_windows();
    // ⚠️ Stop any ripple in flight, or its next slice draws an arc over the legends.
    poly_focus_cancel();
}

bool tutorial_active(void)    { return s_active; }

// The Shift chapter's reveal, each preview item's name and the "more" screens' words come
// in with the menu cascade (menu_cascade.h). Phase and item index are in the signature,
// so every screen cascades afresh; both halves run it from their own clock.
uint32_t tutorial_cascade_signature(void) {
    if (!s_active) return 0u;
    if (s_st.phase == TUT_REVEAL) return 0x03000000u;
    if (s_st.phase == TUT_LANG_NAME || s_st.phase == TUT_LANG_MORE || s_st.phase == TUT_LANG_MORE2) {
        return 0x04000000u | ((uint32_t)s_st.phase << 8) | s_st.preview;
    }
    return 0u;
}

// A language layout is on the keys and still: the sparkles (features/anim/lang_sparkle.h) run.
bool tutorial_sparkle_live(void) {
    return s_active && s_st.phase == TUT_LANG_SHOW;
}
bool tutorial_exclusive(void) { return s_active && tut_phase_is_exclusive(s_st.phase); }
bool tutorial_intro_mode(void){ return s_active && tut_phase_is_intro(s_st.phase); }

// Chapter 1 asks for a CAPITAL, but the board letters keys in lower case. Caps is held
// in the LOCAL snapshot for those phases only; the host's lock state is never touched.
bool tutorial_caps_hold(void) {
    if (!s_active) return false;
    switch (s_st.phase) {
        case TUT_LETTER_IN:
        case TUT_LETTER_WAIT:
        case TUT_RIPPLE:
        case TUT_GAP:
            return true;
        default:
            return false;
    }
}

// Has the board-reveal front passed this key's centre? THIS half's clock and geometry,
// the same curve the focus ring draws, so a key lights as the ring crosses it.
static bool tut_reveal_reached(uint8_t row, uint8_t col) {
    const uint8_t slot = tutorial_slot_at(row, col);
    if (slot == TUT_SLOT_NONE || s_st.ripple_slot == TUT_SLOT_NONE) return false;
    const sa_geom_t k = startup_anim_key_geom(TUT_SLOT_RIGHT(slot), TUT_SLOT_IDX(slot));
    const sa_geom_t o = startup_anim_key_geom(TUT_SLOT_RIGHT(s_st.ripple_slot),
                                              TUT_SLOT_IDX(s_st.ripple_slot));
    if (!k.valid || !o.valid) return false;
    const int32_t  dx = (int32_t)k.cx - o.cx, dy = (int32_t)k.cy - o.cy;
    const uint32_t r  = tut_sweep_radius(tut_phase_progress(&s_st, timer_read32()));
    return (uint32_t)(dx * dx + dy * dy) <= r * r;
}

bool tutorial_key_visible(uint8_t row, uint8_t col) {
    if (!s_active) return true;
    // The two top outer keys are the lesson's chrome (Esc = how to leave, its mirror =
    // progress), so neither is hidden.
    if (s_st.phase != TUT_BLANK && tutorial_is_chrome_key(row, col)) return true;
    if (tutorial_hides_recent(row, col)) return false;   // the menus' recents row
    if (tut_phase_shows_all(s_st.phase)) return true;
    switch (s_st.phase) {
        case TUT_DONE:
            return true;
        // ⚠️ Keys the Shift chapter showed STAY lit; the front only adds keys (blinking
        // off and on looks like a fault).
        case TUT_BOARD_REVEAL:
            return tutorial_key_in_chapter_set(row, col, false) || tut_reveal_reached(row, col);
        // The wipe: a key shows the new item once the ring from its corner has passed it.
        case TUT_LANG_WIPE:
            return tut_reveal_reached(row, col);
        // The name's letters are chrome keys (above); everything else goes dark.
        case TUT_LANG_DARK:
        case TUT_LANG_NAME:
        case TUT_LANG_MORE:
        case TUT_LANG_MORE2:
            return false;
        // Chapter 1 opens on a dark board.
        case TUT_BLANK:
        case TUT_TEXT:
            return false;
        // Then exactly ONE key, drawn by the board; the focus ripple points at it.
        case TUT_LETTER_IN:
        case TUT_LETTER_WAIT:
        case TUT_RIPPLE:
        case TUT_GAP: {
            const uint8_t want = (s_st.phase == TUT_RIPPLE || s_st.phase == TUT_GAP)
                                     ? s_st.ripple_slot
                                     : tut_current_slot(&s_st);
            if (want == TUT_SLOT_NONE) return false;
            return tutorial_slot_matches(want, row, col);
        }
        default: {
            const bool layer_chapter =
                (s_st.phase == TUT_LAYER_WAIT || s_st.phase == TUT_LAYER_SWEEP ||
                 s_st.phase == TUT_LAYER_HELD || s_st.phase == TUT_NOTATION);
            return tutorial_key_in_chapter_set(row, col, layer_chapter);
        }
    }
}
bool tutorial_finished(void)  { return s_active && s_st.phase == TUT_DONE; }
bool tutorial_was_skipped(void) { return s_st.skipped; }

// ⚠️ ONE place arms the ring on this half, keyed off the sequence number the slave also
// watches. Three events raise a ripple (letter press, shift edge, chapter 2's timer);
// separate poly_focus_start() calls let one work on the slave but not the master.
// The reveal uses the BOARD-sized profile, back-dated by the time since `phase_start`,
// so the ring and tut_reveal_reached() share one clock.
static void tutorial_start_ring(uint8_t slot) {
    if (s_st.phase == TUT_BOARD_REVEAL) {
        poly_focus_start_sweep(slot, timer_elapsed32(s_st.phase_start), TUT_BOARD_REVEAL_MS);
    } else if (s_st.phase == TUT_LANG_WIPE) {
        poly_focus_start_sweep(slot, timer_elapsed32(s_st.phase_start), TUT_LANG_WIPE_MS);
    } else {
        poly_focus_start(slot);
    }
}

static void tutorial_arm_ring_if_new(void) {
    if (s_st.ripple_seq == s_seen_seq) return;
    s_seen_seq = s_st.ripple_seq;
    tutorial_start_ring(s_st.ripple_slot);
}

bool tutorial_press(uint8_t slot) {
    if (!s_active) return false;
    if (!tut_press(&s_st, slot, timer_read32())) return false;
    // The slave arms its own ring from the synced ripple_seq (tutorial_sync_apply), on
    // the master's clock.
    tutorial_arm_ring_if_new();
    s_sync_dirty = true;
    return true;
}

bool tutorial_hold(uint8_t kind, bool pressed, uint8_t slot) {
    if (!s_active || !is_usb_host_side()) return false;
    if (!tut_hold(&s_st, (tut_hold_kind_t)kind, pressed, slot, timer_read32())) return false;
    tutorial_arm_ring_if_new();
    s_sync_dirty = true;
    return true;
}

bool tutorial_tour_press(uint8_t slot) {
    if (!s_active || !is_usb_host_side()) return false;
    if (!tut_tour_press(&s_st, slot, timer_read32())) return false;
    s_sync_dirty = true;
    return true;
}

int16_t tutorial_tour_step(void) { return s_active ? tut_tour_index(&s_st) : -1; }
uint8_t tutorial_tour_slot(uint8_t step) {
    return (s_active && step < s_st.n_tour) ? s_st.tour[step] : TUT_SLOT_NONE;
}

uint8_t tutorial_tour_target(void) {
    const int16_t i = tutorial_tour_step();
    return i < 0 ? TUT_SLOT_NONE : s_st.tour[i];
}
bool    tutorial_tour_seen(void) { return s_active && s_st.phase == TUT_TOUR_SEEN; }

void tutorial_tour_rewind(uint8_t step) {
    if (!s_active || !is_usb_host_side()) return;
    const uint8_t before = s_st.tour_i;
    tut_tour_rewind(&s_st, step, timer_read32());
    if (s_st.tour_i != before) {
        uprintf("Tutorial: tour step %u needs its key held, back to step %u\n",
                (unsigned)before, (unsigned)s_st.tour_i);
        s_sync_dirty = true;
    }
}

void tutorial_skip(void) {
    if (!s_active) return;
    tut_skip(&s_st, timer_read32());
    s_sync_dirty = true;
}

// Step names for the console log, in tut_phase_t order (base/tutorial_plan.h).
// The rig's tutorial test (polykybd-ctnd station/first_run_tutorial.py) waits on them.
static const char *const k_tut_phase_names[] = {
    "BLANK",
    "TEXT",
    "LETTER_IN",
    "LETTER_WAIT",
    "RIPPLE",
    "GAP",
    "REVEAL",
    "SHIFT_WAIT",
    "SHIFT_SWEEP",
    "SHIFT_HELD",
    "SHIFT_AGAIN",
    "LAYER_WAIT",
    "LAYER_SWEEP",
    "LAYER_HELD",
    "NOTATION",
    "BOARD_REVEAL",
    "BOARD_SHOW",
    "LANG_INTRO",
    "LANG_DARK",
    "LANG_NAME",
    "LANG_WIPE",
    "LANG_SHOW",
    "LANG_MORE",
    "LANG_MORE2",
    "TOUR_WAIT",
    "TOUR_SEEN",
    "FINALE",
    "DONE",
};
_Static_assert(sizeof(k_tut_phase_names) / sizeof(k_tut_phase_names[0]) == TUT_DONE + 1,
               "k_tut_phase_names must list every tut_phase_t");

void tutorial_tick(void) {
    // Drain a start the split handler requested (it must not start it itself).
    if (s_start_pending) {
        s_start_pending = false;
        tutorial_start(0);
    }
    if (!s_active) return;
    const uint32_t now = timer_read32();

    // The master owns the step machine; the slave's phase arrives over the link.
    if (is_usb_host_side()) {
        if (tut_tick(&s_st, now)) s_sync_dirty = true;
        // One line per step change; press handlers change the step elsewhere, so the
        // line comes on the next pass.
        if (s_st.phase != s_logged_phase) {
            s_logged_phase = (uint8_t)s_st.phase;
            uprintf("Tutorial phase %s\n", k_tut_phase_names[s_st.phase]);
        }
        // Chapter 2's pointing ring is timer-driven, so the master arms it here.
        tutorial_arm_ring_if_new();
        // Re-offer the state even when unchanged, so a late half joins within a few hundred ms.
        if ((uint32_t)(now - s_sync_at) >= TUT_SYNC_REARM_MS) s_sync_dirty = true;
    }
    tutorial_pulse_tick(now);
    // Nothing is rendered here: the board draws via update_displays(), the ripple is the
    // focus service, and oled_task_user() draws the status panels.
}

int16_t tutorial_preview_index(void) {
    if (!s_active) return -1;
    return tut_preview_index(&s_st);
}

uint8_t tutorial_preview_entry(void) {
    if (!s_active) return 0xFFu;
    // The slave keeps no preview counter: it answers from the phase and the row it was sent.
    if (!is_usb_host_side()) {
        const uint8_t p = (s_st.phase == TUT_LANG_DARK) ? s_st.dark_next : s_st.phase;
        return (p == TUT_LANG_NAME || p == TUT_LANG_WIPE || p == TUT_LANG_SHOW) ? s_preview_tbl
                                                                                 : 0xFFu;
    }
    const int16_t pos = tut_preview_pos(&s_st);
    return pos < 0 ? 0xFFu : tutorial_preview_table_row((uint8_t)pos);
}

// For the key LEDs (tutorial_rgb.c), from the synced state so both halves agree: the
// phase, and whether the next item's name is on the keys.
uint8_t tutorial_rgb_phase(void) { return s_active ? (uint8_t)s_st.phase : 0xFFu; }
uint8_t tutorial_pulsed_slot(void) { return s_active ? tut_pulse_slot(&s_st) : TUT_SLOT_NONE; }
bool    tutorial_showing_name(void) { return s_active && s_st.phase == TUT_LANG_NAME; }

// The wipe keeps the name on the keys the ring has not reached yet.
bool tutorial_naming(void) {
    return s_active && (s_st.phase == TUT_LANG_NAME || s_st.phase == TUT_LANG_WIPE);
}
bool tutorial_wipe_covers(uint8_t row, uint8_t col) {
    return s_active && s_st.phase == TUT_LANG_WIPE && tut_reveal_reached(row, col);
}
bool tutorial_in_layer_chapter(void) {
    return s_active && (s_st.phase == TUT_LAYER_WAIT || s_st.phase == TUT_LAYER_SWEEP ||
                        s_st.phase == TUT_LAYER_HELD);
}
bool tutorial_telling_more(void) {
    return s_active && (s_st.phase == TUT_LANG_MORE || s_st.phase == TUT_LANG_MORE2);
}
bool tutorial_more_scripts(void) { return s_active && s_st.phase == TUT_LANG_MORE2; }

// A capital on a keycap, one tier larger when flashed, centred in the 72x40 window.
// Spells a preview item's name.
bool tutorial_draw_key_letter(uint32_t cp) {
    // ⚠️ The larger tier RELOCATES latin codepoints (0xF0000 + cp), so only a latin
    // capital may be looked up there; others would hit an unrelated glyph.
    static const uint32_t latin[]  = {TUT_LETTER_TIER_BASE, 0u};
    static const uint32_t native[] = {0u};
    // Digits too ("more" screen); the latinbig bundle has 0-9.
    const bool is_latin = (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9');
    return tut_draw_letter_tiered(cp, is_latin ? latin : native, is_latin ? 2 : 1,
                                  BUFFER_X, SCREEN_WIDTH, SCREEN_HEIGHT);
}

static bool tut_chrome_live(void) {
    return s_active && s_st.phase != TUT_BLANK && s_st.phase != TUT_DONE;
}

// The Esc keycap: "Hold to / skip...". ⚠️ Neither stock two-line stack fits: the top
// line has ascenders and the bottom a descender. Measured with the host's tools/oled_preview.py:
// MID_TWO_LINE clips 4 px at the top, MID_TWO_WORD 8 px at the bottom; lift 4 x 2 px /
// push 2 x 2 px clips none and leaves a 4 px gap.
const uint32_t *tutorial_skip_label(void) {
    if (!tut_chrome_live()) return NULL;
    return HINT_MID U"\f\f\f\f" U"Hold to" U"\r\v\x05\x05" U"skip...";
}

// The key mirroring Esc: progress, "3/10" (TUT_PROGRESS_STEPS even steps, not chapters).
const uint32_t *tutorial_progress_label(void) {
    static uint32_t buf[7];
    if (!tut_chrome_live()) return NULL;
    uint8_t       n = 0;
    const uint8_t p = tut_progress(&s_st);
    // The 19 px UI face, the size of Esc's text, so the progress is less prominent.
    buf[n++] = 0x16u;   // HINT_MID
    if (p >= 10u) buf[n++] = (uint32_t)('0' + p / 10u);
    buf[n++] = (uint32_t)('0' + p % 10u);
    buf[n++] = '/';
    if (TUT_PROGRESS_STEPS >= 10u) buf[n++] = (uint32_t)('0' + TUT_PROGRESS_STEPS / 10u);
    buf[n++] = (uint32_t)('0' + TUT_PROGRESS_STEPS % 10u);
    buf[n]   = 0;
    return buf;
}

// ---- split sync -----------------------------------------------------------

void tutorial_sync_fill(uint8_t out[TUTORIAL_SYNC_BYTES]) {
    // ⚠️ ARMED IS DROPPED when ACTIVE is published: the two are mutually exclusive.
    // Preserving it re-armed the slave on every sync, and a later Eden-only replay
    // started a lesson on the slave alone. The hand-off in poly_keymap.c also clears it,
    // but this keeps any future start path from publishing ARMED beside ACTIVE.
    out[0] = (uint8_t)((s_active ? TUT_SYNC_ACTIVE : 0u) |
                      ((uint8_t)(s_st.step << TUT_SYNC_STEP_SHIFT) & TUT_SYNC_STEP_MASK));
    out[1] = s_st.phase;
    // tut[2]: the lit letter in chapter 1, the preview item's table row while an item is
    // named or shown (the slave spells and titles it), the tour step during the tour.
    if (tut_tour_index(&s_st) >= 0) {
        out[2] = (uint8_t)tut_tour_index(&s_st);
    } else {
        out[2] = (tut_preview_pos(&s_st) >= 0) ? tutorial_preview_entry() : tut_current_slot(&s_st);
    }
    out[3] = s_st.ripple_seq;
    out[4] = s_st.ripple_slot;
    // How far OUR ripple has run, sent on every push so a lost frame delays the slave's
    // start instead of offsetting its wave. ⚠️ Both wave phases (chapter 2's sweep too).
    // The dark cut sends where it is going (the slave's status line needs the next
    // screen). The tour sends the key it asks for: the Intl letter and accent are random
    // on the master.
    if (tut_phase_is_wave(s_st.phase)) {
        out[5] = tut_elapsed_encode(timer_elapsed32(s_st.phase_start));
    } else if (s_st.phase == TUT_LANG_DARK) {
        out[5] = s_st.dark_next;
    } else if (tut_tour_index(&s_st) >= 0) {
        out[5] = s_st.tour[s_st.tour_i];
    } else {
        out[5] = 0u;
    }
}

bool tutorial_sync_says_armed(const uint8_t in[TUTORIAL_SYNC_BYTES]) {
    return (in[0] & TUT_SYNC_ARMED) != 0u;
}

bool tutorial_sync_apply(const uint8_t in[TUTORIAL_SYNC_BYTES]) {
    if (is_usb_host_side()) return false;              // master is authoritative
    // ⚠️ Test the ACTIVE bit, never `in[0] != 0`: tut[0] also carries ARMED for the
    // whole Eden intro.
    const bool want_active = (in[0] & TUT_SYNC_ACTIVE) != 0u;
    // ⚠️ Not `!want_active`: ARMED without ACTIVE means "not started yet", not stop.
    // tut_sync_word_stops() decides (base/tutorial_plan.h).
    if (!want_active && !tut_sync_word_stops(in[0])) return false;
    if (!want_active) {
        // ⚠️ Do NOT tutorial_stop() here: tutorial_finished() would go false and the
        // slave's housekeeping teardown (panel hand-back + repaint) would never run.
        // End the phase instead, so both halves use the same finish edge.
        // ⚠️ A STOP WORD CANCELS A PENDING START, BEFORE the !s_active early-out, or a
        // start armed by an earlier ACTIVE word runs a lesson on this half alone.
        s_start_pending = false;
        if (!s_active) return false;
        s_st.phase       = TUT_DONE;
        s_st.phase_start = timer_read32();
        return true;
    }
    if (!s_active) {
        // Not tutorial_start() (see s_start_pending); the next housekeeping pass starts it.
        s_start_pending = true;
        return true;
    }
    bool changed = false;

    // Each half runs its OWN clock from receipt; the MCUs share no time base.
    if (s_st.phase != in[1]) {
        s_st.phase       = in[1];
        s_st.phase_start = timer_read32();
        changed          = true;
    }
    // ⚠️ Sync the STEP too: the status panels are two halves of one sentence and the step
    // picks the words. The phase alone cannot: all three letters share two phases.
    const uint8_t step = (uint8_t)((in[0] & TUT_SYNC_STEP_MASK) >> TUT_SYNC_STEP_SHIFT);
    if (step < TUT_LETTERS && s_st.step != step) {
        s_st.step = step;
        changed   = true;
    }
    // The slave is told which key is lit (it holds no step list). ⚠️ Only in chapter 1:
    // tut[2] carries the preview row in chapter 3.
    if (in[1] <= TUT_GAP && s_st.step < TUT_LETTERS && s_st.slots[s_st.step] != in[2]) {
        s_st.slots[s_st.step] = in[2];
        changed               = true;
    }
    if (in[1] == TUT_LANG_DARK && s_st.dark_next != in[5]) {
        s_st.dark_next = in[5];
        changed        = true;
    }
    const uint8_t named = (in[1] == TUT_LANG_DARK) ? in[5] : in[1];
    if ((named == TUT_LANG_NAME || named == TUT_LANG_WIPE || named == TUT_LANG_SHOW) &&
        s_preview_tbl != in[2]) {
        s_preview_tbl = in[2];
        changed       = true;
    }
    if ((in[1] == TUT_TOUR_WAIT || in[1] == TUT_TOUR_SEEN) && in[2] < TUT_TOUR_MAX) {
        if (s_st.tour_i != in[2]) {
            s_st.tour_i = in[2];
            changed     = true;
        }
        if (s_st.tour[in[2]] != in[5]) {
            s_st.tour[in[2]] = in[5];
            changed          = true;
        }
    }
    // The shift stage is not sent; the second wait implies it. The progress keycap is on
    // the right half (usually the slave) and counts the two hands separately.
    if (in[1] == TUT_SHIFT_AGAIN) s_st.shift_stage = 1;
    if (in[3] != s_seen_seq) {
        s_seen_seq        = in[3];
        s_st.ripple_seq   = in[3];
        s_st.ripple_slot  = in[4];
        // ⚠️ The MASTER's phase byte, not a hardcoded TUT_RIPPLE: chapter 2's sweep bumps
        // the same sequence number, and forcing TUT_RIPPLE would drop the slave out of it.
        s_st.phase        = in[1];
        // ⚠️ Back-date by the master's ELAPSED (no shared time base needed); without it
        // the slave's wave trails by the sync latency, a visible step at the seam.
        s_st.phase_start  = timer_read32() - tut_elapsed_decode(in[5]);
        // Arm THIS half's focus ripple from the master's slot: the ripple has its own
        // clock and starts from now, so the master keeps sending its elapsed.
        // s_seen_seq was adopted above, so tutorial_arm_ring_if_new() stays a no-op here.
        tutorial_start_ring(in[4]);
        changed           = true;
    }
    return changed;
}

bool tutorial_sync_pending(void) { return s_sync_dirty; }
void tutorial_sync_sent(void)    { s_sync_dirty = false; s_sync_at = timer_read32(); }

// ---- status OLED prose ----------------------------------------------------
// Resident-font ASCII only: at first boot the font pack may not be flashed.
// ⚠️ The two panels are TWO HALVES OF ONE SENTENCE, never copies: the left opens the
// phrase and the right finishes it (like the firmware-apply screen's
// "⭯Applying" / "Firmware⭯"). `which` is the LINE within this half's panel; the HALF
// picks the words. Line 1 is unused except where a phase needs it.
const uint32_t *tutorial_line(uint8_t which) {
    // Before the lesson: Eden's welcome tail says the same opening words as TUT_TEXT.
    if (!s_active && which == 0 && startup_anim_welcome()) {
        return is_left_side() ? U"Welcome" : U"to PolyKybd";
    }
    // Line 1 is gated per phase (only TUT_NOTATION uses it); other cases return NULL.
    if (!s_active || which > 1) return NULL;
    if (which == 1 && s_st.phase != TUT_NOTATION) return NULL;
    const bool left = is_left_side();
    // The dark cut is for the KEYS; the status panels do not flicker with it.
    const uint8_t phase = (s_st.phase == TUT_LANG_DARK) ? s_st.dark_next : s_st.phase;
    switch (phase) {
        case TUT_BLANK:
            return NULL;
        case TUT_TEXT:
            return left ? U"Welcome" : U"to PolyKybd";
        case TUT_LETTER_IN:
        case TUT_LETTER_WAIT:
            if (s_st.step == 0) return left ? U"Press the" : U"lit key";
            if (s_st.step == 1) return left ? U"And now" : U"the next";
            return left ? U"One more" : U"and done";
        case TUT_RIPPLE:
        case TUT_GAP:
            // The LEFT panel shows the key large (tutorial_big_letter); the right says how it went.
            return left ? NULL : U"Good";
        case TUT_REVEAL:
        case TUT_SHIFT_WAIT:
            // The ring says WHICH shift. ⚠️ The ⇧ is not in this string: tutorial_line_icon().
            return left ? U"Press and hold" : U"SHIFT";
        case TUT_SHIFT_SWEEP:
        case TUT_SHIFT_HELD:
            // The second hand: ask rather than tell; "?" ends the sentence on the right.
            if (s_st.shift_stage == 1) return left ? U"Isn't that" : U"...nice?";
            return left ? U"All keys" : U"react...";
        case TUT_SHIFT_AGAIN:
            // "Try again", not "now the right one": naming a side would be a third place
            // that must agree with the keymap.
            return left ? U"Try again" : U"SHIFT";
        case TUT_LAYER_WAIT:
            return left ? U"Now hold" : U"Fn";
        case TUT_LAYER_SWEEP:
        case TUT_LAYER_HELD:
            // The LEFT panel draws the layer symbol large instead of a line.
            return left ? NULL : U"a whole layer";
        case TUT_BOARD_REVEAL:
            return left ? U"Every key" : U"is a screen";
        case TUT_BOARD_SHOW:
            return left ? U"72 screens," : U"one keyboard";
        case TUT_LANG_INTRO:
            return left ? U"It speaks" : U"your language";
        case TUT_LANG_NAME:
        case TUT_LANG_WIPE:
        case TUT_LANG_SHOW:
            // A question; the name finishes the sentence.
            return left ? tutorial_preview_phrase() : tutorial_preview_name();
        case TUT_LANG_MORE:
            return left ? U"...and many" : U"more layouts";
        case TUT_LANG_MORE2:
            return left ? U"...plus" : U"fun scripts";
        case TUT_TOUR_WAIT:
        case TUT_TOUR_SEEN: {
            const int16_t step = tut_tour_index(&s_st);
            return step < 0 ? NULL : tutorial_tour_line((uint8_t)step, left, phase == TUT_TOUR_SEEN);
        }
        case TUT_FINALE:
            return left ? U"You're" : U"ready!";
        case TUT_NOTATION:
            // ⚠️ FOUR short lines, two per panel, left to right then down: three marks
            // do not fit in one phrase.
            if (left)  return which == 0 ? U"Layer keys:" : U"no mark = hold";
            return which == 0 ? LAYER_ONESHOT U" = one press" : LAYER_SWITCH U" = stays on";
        default:
            return NULL;
    }
}

// The trailing icon for a line (ICONS font). Chapter 2's ⇧ matches the glyph on the key
// being pointed at.
uint32_t tutorial_line_icon(uint8_t which) {
    if (!s_active || which != 0) return 0;
    if (is_left_side()) {
        // An emoji after the emoji tour's left line.
        if (s_st.phase != TUT_TOUR_WAIT && s_st.phase != TUT_TOUR_SEEN) return 0;
        const int16_t step = tut_tour_index(&s_st);
        return step < 0 ? 0 : tutorial_tour_emoji((uint8_t)step);
    }
    switch (s_st.phase) {
        case TUT_REVEAL:
        case TUT_SHIFT_WAIT:
        case TUT_SHIFT_AGAIN:
            // From the ICON_SHIFT macro, not 0x90, so an icon-slot move cannot break it.
            return ICON_SHIFT[0];
        default:
            return 0;
    }
}

// The press-and-hold icon that LEADS a line, or 0: a key that presses itself, two
// frames alternating. Derived from the WORDS ("hold"), not a phase list. Exception: the
// notation screen's "no mark = hold" describes a mark and asks for nothing. 600 ms per
// frame looked like a flicker on hardware.
#define TUT_HOLD_FRAME_MS 1200u
uint32_t tutorial_line_lead_icon(uint8_t which) {
    if (!s_active || s_st.phase == TUT_NOTATION) return 0;
    const uint32_t *l = tutorial_line(which);
    if (l == NULL) return 0;
    for (; l[0] && l[1] && l[2] && l[3]; ++l) {
        if ((l[0] | 0x20u) == 'h' && l[1] == 'o' && l[2] == 'l' && l[3] == 'd') {
            return ((timer_read32() / TUT_HOLD_FRAME_MS) & 1u) ? ICON_HOLD_DOWN[0] : ICON_HOLD_UP[0];
        }
    }
    return 0;
}

// The keycap legend for the line (tour WAIT only; after the press the words name no key).
const uint32_t *tutorial_line_key(uint8_t which) {
    if (!s_active || which != 0 || s_st.phase != TUT_TOUR_WAIT) return NULL;
    const int16_t step = tut_tour_index(&s_st);
    return step < 0 ? NULL : tutorial_tour_key((uint8_t)step, is_left_side(), false);
}

// The status panel has 64 rows rather than the keycap's 40, so it can take the L cut.
bool tutorial_draw_big_letter(int8_t ox, uint8_t w, uint8_t h) {
    static const uint32_t tiers[] = {TUT_LETTER_TIER_L, TUT_LETTER_TIER_BASE, 0u};
    const uint32_t cp = tutorial_big_letter();
    if (cp == 0) return false;
    return tut_draw_letter_tiered(cp, tiers, 3, ox, w, h);
}

uint32_t tutorial_big_letter(void) {
    if (!s_active || !is_left_side()) return 0;
    if (s_st.phase != TUT_RIPPLE && s_st.phase != TUT_GAP) return 0;
    // ripple_slot, not the step's slot: it is the key actually pressed, it survives into
    // TUT_GAP, and the slave is told it, so both halves agree.
    if (s_st.ripple_slot == TUT_SLOT_NONE) return 0;
    return tutorial_slot_letter(s_st.ripple_slot);
}

#else   // ---- split42: no geometry table, so no tutorial (as with Eden) ----

void tutorial_start(uint32_t seed) { (void)seed; }
void tutorial_stop(void) {}
bool tutorial_active(void) { return false; }
uint32_t tutorial_cascade_signature(void) { return 0u; }
bool tutorial_sparkle_live(void) { return false; }
bool tutorial_exclusive(void) { return false; }
bool tutorial_intro_mode(void) { return false; }
bool tutorial_caps_hold(void) { return false; }
bool tutorial_key_visible(uint8_t row, uint8_t col) { (void)row; (void)col; return true; }
void tutorial_tick(void) {}
bool tutorial_finished(void) { return false; }
bool tutorial_was_skipped(void) { return false; }
bool tutorial_press(uint8_t slot) { (void)slot; return false; }
bool tutorial_hold(uint8_t kind, bool pressed, uint8_t slot) {
    (void)kind; (void)pressed; (void)slot; return false;
}

void tutorial_skip(void) {}
bool tutorial_tour_press(uint8_t slot) { (void)slot; return false; }
int16_t tutorial_tour_step(void) { return -1; }
void tutorial_tour_rewind(uint8_t step) { (void)step; }
uint8_t tutorial_tour_target(void) { return TUT_SLOT_NONE; }
uint8_t tutorial_tour_slot(uint8_t step) { (void)step; return TUT_SLOT_NONE; }
bool tutorial_tour_seen(void) { return false; }
int16_t tutorial_preview_index(void) { return -1; }
uint8_t tutorial_preview_entry(void) { return 0xFFu; }
bool tutorial_naming(void) { return false; }
uint8_t tutorial_rgb_phase(void) { return 0xFFu; }
uint8_t tutorial_pulsed_slot(void) { return 0xFFu; }
bool    tutorial_showing_name(void) { return false; }
bool tutorial_wipe_covers(uint8_t row, uint8_t col) { (void)row; (void)col; return false; }
bool tutorial_in_layer_chapter(void) { return false; }
bool tutorial_telling_more(void) { return false; }
bool tutorial_more_scripts(void) { return false; }
bool tutorial_draw_key_letter(uint32_t cp) { (void)cp; return false; }
const uint32_t *tutorial_skip_label(void) { return NULL; }
const uint32_t *tutorial_progress_label(void) { return NULL; }
void tutorial_sync_fill(uint8_t out[TUTORIAL_SYNC_BYTES]) {
    for (uint8_t i = 0; i < TUTORIAL_SYNC_BYTES; ++i) out[i] = 0;
}
bool tutorial_sync_apply(const uint8_t in[TUTORIAL_SYNC_BYTES]) { (void)in; return false; }
bool tutorial_sync_says_armed(const uint8_t in[TUTORIAL_SYNC_BYTES]) { (void)in; return false; }
bool tutorial_sync_pending(void) { return false; }
void tutorial_sync_sent(void) {}
const uint32_t *tutorial_line(uint8_t which) { (void)which; return NULL; }
uint32_t tutorial_line_icon(uint8_t which) { (void)which; return 0; }
const uint32_t *tutorial_line_key(uint8_t which) { (void)which; return NULL; }
uint32_t tutorial_line_lead_icon(uint8_t which) { (void)which; return 0; }
uint32_t tutorial_big_letter(void) { return 0; }
bool tutorial_draw_big_letter(int8_t ox, uint8_t w, uint8_t h) {
    (void)ox; (void)w; (void)h; return false;
}

#endif
