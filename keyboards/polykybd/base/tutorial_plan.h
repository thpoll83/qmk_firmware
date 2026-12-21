// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
//
// Pure timeline / step logic for the first-run tutorial (docs/features/tutorial.md):
// phase transitions, fade curve, ripple envelope, letter selection. No quantum.h,
// display or EEPROM, so it is unit-tested. Firmware binding: features/anim/tutorial.c.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// ---- timeline (ms) --------------------------------------------------------
#define TUT_BLANK_MS      600u   // after Eden: everything dark and still
#define TUT_TEXT_MS      2600u   // status line up, keycaps still dark. ⚠️ This is the
                                 // FIRST thing a new keyboard says and it spans both
                                 // panels, so it is read, not glanced at — 900 ms was
                                 // gone before the second half had been taken in.
#define TUT_LETTER_IN_MS  500u   // a letter fades in (contrast 0 -> full)
// ---- the ripple, in BOARD UNITS (1 unit ~= 1 display pixel; a keycap is 72 x 40) --
// The ripple is a thick ring that dissolves within a couple of key widths. The dissolve
// is defined over the radius (tut_ripple_density()), not over time: what the eye judges
// is the ink left at a given radius. Tune the constants below as a dial; the shape
// itself was settled on hardware. The drawn radius equals the constant.
#define TUT_RIPPLE_R0      5u    // the struck key: a small solid dot
// Ring thickness TAPERS as the wave spreads — fat at the strike, settling to its
// nominal width by full reach. ⚠️ A 5-unit ring cannot SHOW a dither at all: half its
// pixels gone reads as a dotted line, not a fading band. Both ends stay well clear of
// that.
#define TUT_RING_W0       13u    // at the strike
#define TUT_RING_W        11u    // at full reach
#define TUT_RIPPLE_SOLID_R 74u   // fully solid out to here (~1 key width)
#define TUT_RIPPLE_MAX_R  205u   // gone by here: a 131-unit (~1.8 key) dissolve
#define TUT_RIPPLE_MS   2200u    // the ring's whole life, ~792 ms per key width

#define TUT_GAP_MS       1000u   // stillness before the next letter fades in (700 read as rushed)

// ---- chapter 2 ------------------------------------------------------------
#define TUT_REVEAL_MS    1400u   // the lit set emerging out of the dark
#define TUT_SHIFT_HELD_MS 2600u  // ⚠️ a DWELL, not a requirement to keep holding: the
                                 // chapter ends on the clock, so a user who taps Shift
                                 // and lets go still sees the board change and change
                                 // back rather than being told they did it wrong.

// ---- the chapter 2/3 REPAINT FRONT ----------------------------------------
// ⚠️ Not the letter ripple's radius: the ripple is a small splash (TUT_RIPPLE_MAX_R),
// and a repaint front that small left most keycaps with stale legends. The front must
// cross the whole board: 1792 clears the corner-to-corner diagonal
// (hypot(1673, 563) ~= 1765) from any key, and it is fast because a modifier must feel
// immediate.
#define TUT_SWEEP_MAX_R 1792u
#define TUT_SWEEP_MS     700u

// ---- chapter 3 ------------------------------------------------------------
#define TUT_LAYER_HELD_MS 2500u  // a beat longer than Shift's: a whole layer is more to
                                 // read than a row of capitals.
#define TUT_NOTATION_MS   5000u  // three marks to take in, on the status panels only —
                                 // the keycaps are back on the base layer behind it, so
                                 // the contrast with what was just held is still fresh.
// ---- the POINTING ring ----------------------------------------------------
// In chapter 1 the ring confirms a press (one shot). In chapter 2 it points at a key the
// user has not found yet, so a pointing wait re-fires it on this period.
#define TUT_POINT_PERIOD_MS 3000u

// ---- chapter 3: the board reveal, then languages and scripts -------------------
// The reveal: a wavefront leaves the Shift the user just held and lights every key it
// passes with its own legend. Same geometry as the sweep (TUT_SWEEP_MAX_R), slow on
// purpose.
#define TUT_BOARD_REVEAL_MS 2400u
#define TUT_BOARD_SHOW_MS   2800u   // "72 screens" — the whole board, still
#define TUT_LANG_INTRO_MS   2600u
// One language or script on screen. ⚠️ Long enough to READ a whole board of unfamiliar
// glyphs; the repaint itself takes ~110 ms per half, so most of this is looking. 2200 ms
// "passes too fast — humans need a moment to read the language and then see the keys"
// (hardware); doubled with the name below.
#define TUT_LANG_ITEM_MS    4400u
// Before each item the board goes dark and spells the item's NAME on the keys, Latin on
// one half and the language's own script on the other, so the reader knows what they
// are about to look at.
#define TUT_LANG_NAME_MS    3000u   // 2000 left too little time to read the name (hardware)
// After the last item: the board says how many more there are — two screens, the
// layouts first and then the scripts, each a number on one half and the word on the
// other, in the heavy splash face.
#define TUT_LANG_MORE_MS    2600u
// Before each name, board of glyphs and "more" screen, every key goes dark for this
// long: a cut, not a fade, so consecutive boards do not blur. The repaint to dark takes
// ~110 ms per half, so this is near the shortest visible value.
#define TUT_DARK_MS          200u
// The WIPE: after a name, a ring sweeps in from a corner (rotating TL, TR, BL, BR) and
// every key it passes changes to the new layout. Same board-scale ring as the reveal,
// on its own shorter clock.
#define TUT_LANG_WIPE_MS    1650u
#define TUT_WIPE_CORNERS       4u
#define TUT_FINALE_MS       3000u

// ---- the KEY TOUR: the language menu, then the emoji menu -------------------
// After the languages the lesson asks for real keys one at a time: Lang, each region
// tab, back to base, the emoji key, a few category tabs, base again, then hold Fn, hold
// Num, and the Intl chapter (hold, hold + tap Ctrl, pick a letter, pick its accent,
// hold + press the letter); about 23 steps. Each is a wait with no timeout, pointed at
// by the ring and the pulse; the press acts for real, then the board dwells. The caller
// resolves the keys and hands them in (tut_set_tour).
#define TUT_TOUR_MAX      28u
#define TUT_TOUR_SEEN_MS 1600u   // looking at what the press did before the next key

// One step of the tour, as the caller resolves it. `dwell_100ms` is how long
// TUT_TOUR_SEEN holds after the press (0 = TUT_TOUR_SEEN_MS): a held layer wants
// longer to look at, and a step that only arms the next one (hold Intl, THEN tap Ctrl)
// wants almost none. `progress` is the step's value on the progress keycap (0 = 8).
typedef struct {
    uint8_t slot;
    uint8_t dwell_100ms;
    uint8_t progress;
} tut_tour_step_t;

// The preview list is a board-side table (it knows which fonts are flashed). This file
// only counts through it, so the cap is the one thing it has to know.
#define TUT_PREVIEW_MAX 16u

// The progress keycap counts in TUT_PROGRESS_STEPS even steps, NOT in chapters: three
// chapters read as a counter that barely moves ("we need more steps — divide in 10").
#define TUT_PROGRESS_STEPS 10u

// ---- the PULSE on the key to press ----------------------------------------
// The key the lesson is waiting for breathes: its panel's contrast eases between a low
// floor and full over TUT_PULSE_PERIOD_MS, so it can be found at a glance.
#define TUT_PULSE_PERIOD_MS 1400u
#define TUT_PULSE_FLOOR     24u      // of 255: dim, never off (an OFF key reads as broken)

#define TUT_SKIP_HOLD_MS 1000u   // hold Esc this long to skip

#define TUT_LETTERS 3            // step 1 asks for three keys

// A chosen key: side (0 = left, 1 = right) packed above the display index 0..39.
#define TUT_SLOT(side, idx) ((uint8_t)(((side) ? 0x80u : 0u) | ((idx) & 0x3Fu)))
#define TUT_SLOT_RIGHT(s)   (((s) & 0x80u) != 0u)
#define TUT_SLOT_IDX(s)     ((uint8_t)((s) & 0x3Fu))
#define TUT_SLOT_NONE       0xFFu

typedef enum {
    TUT_BLANK = 0,      // dark, settling out of Eden
    TUT_TEXT,           // status line up, keycaps dark
    // ---- chapter 1: three letters ----
    TUT_LETTER_IN,      // current letter fading in
    TUT_LETTER_WAIT,    // lit, waiting for the press (no timeout)
    TUT_RIPPLE,         // ripple expanding, letter settling out
    TUT_GAP,            // stillness between letters
    // ---- chapter 2: shift, ONCE PER HAND ----
    TUT_REVEAL,         // the lit set paints, contrast ramps up
    TUT_SHIFT_WAIT,     // "Press and hold SHIFT" — no timeout; asks for the LEFT one
    TUT_SHIFT_SWEEP,    // the repaint wave crossing the board
    TUT_SHIFT_HELD,     // "All keys react..." — dwells, so a TAP still shows it
    TUT_SHIFT_AGAIN,    // "Try again" — the SECOND wait, asking for the RIGHT shift
    // ---- chapter 3: a layer, and the notation on the keycaps ----
    TUT_LAYER_WAIT,     // "Now hold Fn" — no timeout
    TUT_LAYER_SWEEP,    // the same repaint wave, a different payload
    TUT_LAYER_HELD,     // the layer's legends, status showing which layer
    TUT_NOTATION,       // status only: what the marks on a layer key mean
    // ---- chapter 3: the board reveal, languages and scripts ----
    TUT_BOARD_REVEAL,   // a wave from the last Shift lights every key it passes
    TUT_BOARD_SHOW,     // the whole board, still: "72 screens"
    TUT_LANG_INTRO,     // "It speaks your language"
    TUT_LANG_DARK,      // every key dark for TUT_DARK_MS, then `dark_next`
    TUT_LANG_NAME,      // board dark, the next item's name spelled across the middle row
    TUT_LANG_WIPE,      // a ring from a corner turns each key it passes into the item
    TUT_LANG_SHOW,      // one preview item on screen; re-entered once per item
    TUT_LANG_MORE,      // "160 | LAYOUTS" on the keys: there are many more
    TUT_LANG_MORE2,     // "10 FUN | SCRIPTS"
    // ---- the key tour: the language menu, then the emoji menu ----
    TUT_TOUR_WAIT,      // the ring and the pulse on tour[tour_i]; no timeout
    TUT_TOUR_SEEN,      // it was pressed and acted; the board shows the result
    TUT_FINALE,         // "You're ready!"
    TUT_DONE,           // finished or skipped — the caller tears down
} tut_phase_t;

// ---- the two halves of the tutorial ---------------------------------------
// EXCLUSIVE: the tutorial owns the panels. INTRO: the board runs normally
// (update_displays(), sync, mods, layers, both halves) and the tutorial only hides the
// keys outside its lit set and owns the status panels.
// ⚠️ A mode that wants the board to behave normally must let it: re-implementing the
// render path for the tutorial produced a bug in every copy.
// Nothing is exclusive any more: the ripple is a focus service over the normal legends
// (features/anim/focus_ring.h), and chapter 1 has a lit set of one key. The predicate
// stays as the seam for a future chapter that needs the panels.
// ---- the split sync word's flag byte (tut[0]) -----------------------------
// tut[0] is a bitfield. ARMED ("start the tutorial when the intro ends") is carried for
// the whole of Eden, so the slave has a local trigger instead of one 0->1 edge.
#define TUT_SYNC_ACTIVE 0x01u   // the tutorial itself is running
#define TUT_SYNC_ARMED  0x02u   // armed: start it when the intro finishes
// The step is in tut[0]'s spare bits (TUT_LETTERS is 3), so the slave's status panel
// shows the same step as the master's.
#define TUT_SYNC_STEP_SHIFT 2u
#define TUT_SYNC_STEP_MASK  0x0Cu

// Does this flag byte tell a half already running the tutorial to stop?
// ⚠️ ARMED without ACTIVE means "not started yet", never "stop": the master pushes ARMED
// for the whole of its Eden while a faster half may already run the lesson. Treating it
// as stop ended that half's lesson and stamped the boot-intro marker.
static inline bool tut_sync_word_stops(uint8_t w0) {
    if ((w0 & TUT_SYNC_ACTIVE) != 0u) return false;
    return (w0 & TUT_SYNC_ARMED) == 0u;
}

static inline bool tut_phase_is_exclusive(uint8_t p) {
    (void)p;
    return false;
}

// Every phase but TUT_DONE: the real renderer draws, the tutorial hides what the current
// chapter is not asking you to look at.
static inline bool tut_phase_is_intro(uint8_t p) {
    return p != TUT_DONE;
}

// The wave phases: chapter 1's ripple and the chapter-3 board reveal. Both carry the
// master's elapsed time over the link (tutorial_sync_fill), so the slave's wave starts
// where the master's already is rather than trailing it by the sync latency.
static inline bool tut_phase_is_wave(uint8_t p) {
    return p == TUT_RIPPLE || p == TUT_BOARD_REVEAL || p == TUT_LANG_WIPE;
}

// Every phase from the reveal on shows the WHOLE board — only the reveal itself is
// still deciding key by key.
// The dark cut, the name and the two "more" screens are the exceptions: they darken the
// board (around the words they spell, for the last three).
static inline bool tut_phase_shows_all(uint8_t p) {
    return p >= TUT_BOARD_SHOW && p < TUT_DONE && p != TUT_LANG_DARK && p != TUT_LANG_NAME &&
           p != TUT_LANG_WIPE && p != TUT_LANG_MORE && p != TUT_LANG_MORE2;
}



// The two shift keys, in the order chapter 2 asks for them.
#define TUT_SHIFT_STAGES 2

typedef struct {
    uint8_t  phase;             // tut_phase_t
    uint8_t  step;              // 0..TUT_LETTERS-1
    uint32_t phase_start;       // ms stamp of the current phase
    uint8_t  slots[TUT_LETTERS];// chosen keys, in the order they are asked for
    // ⚠️ The shift keys are RESOLVED FROM THE KEYMAP and handed in, not derived here:
    // this file knows nothing about matrices or keycodes, and chapter 2 has to point a
    // ring at a specific key rather than accept whichever shift is nearest.
    uint8_t  shift_slots[TUT_SHIFT_STAGES];   // [0] = left hand, [1] = right hand
    uint8_t  shift_stage;       // which of the two chapter 2 is on
    uint32_t point_at;          // ms stamp of the last pointing-ring fire
    uint8_t  ripple_seq;        // bumped per accepted press; the slave starts on receipt
    uint8_t  ripple_slot;       // where the live ripple came from
    // ---- chapter 3 (set by tut_set_chapter3; defaults to "none") ----
    uint8_t  n_preview;         // how many preview items this board can render
    uint8_t  preview;           // which one TUT_LANG_SHOW is on
    uint8_t  dark_next;         // the phase TUT_LANG_DARK hands over to
    uint8_t  wipe_origin[TUT_WIPE_CORNERS]; // TUT_LANG_WIPE's ring, by item; NONE = dark cut
    // ---- the key tour (set by tut_set_tour; defaults to empty) ----
    uint8_t  tour[TUT_TOUR_MAX];      // the keys to press, in order
    uint8_t  tour_dwell[TUT_TOUR_MAX];// TUT_TOUR_SEEN per step, 100 ms units (0 = default)
    uint8_t  tour_prog[TUT_TOUR_MAX]; // the progress keycap's value per step
    uint8_t  n_tour;
    uint8_t  tour_i;                  // the step being asked for / just pressed
    bool     hold_on;           // is the chapter's held key down right now
    bool     skipped;           // DONE was reached by the skip gesture, not by finishing
} tut_state_t;

// Reset to the start of the tutorial. `slots` is copied verbatim; pass what
// tut_choose_slots() produced. `shift_slots` is {left, right} — the keymap positions
// chapter 2 points at and accepts, TUT_SLOT_NONE for one this board does not have.
void tut_init(tut_state_t *st, const uint8_t slots[TUT_LETTERS],
              const uint8_t shift_slots[TUT_SHIFT_STAGES], uint32_t now);

// Start at the first letter, skipping TUT_BLANK and TUT_TEXT. For a lesson whose
// welcome was already said by the tail of the Eden intro (startup_anim.c), where the
// stars keep falling on a dark board until the letter selection begins.
void tut_begin_at_letters(tut_state_t *st, uint32_t now);

// The keys TUT_LANG_WIPE's ring starts from, in turn: item i uses corner i % 4. A corner
// of TUT_SLOT_NONE keeps the dark cut for that item. nullptr clears all four.
void tut_set_wipe_origins(tut_state_t *st, const uint8_t corners[TUT_WIPE_CORNERS]);

// Chapter 3's input, resolved from the flashed fonts by the caller: how many
// languages/scripts can actually be drawn (0 skips straight from the board reveal to the
// key tour, which is what a board with no font pack gets).
void tut_set_chapter3(tut_state_t *st, uint8_t n_preview);

// The key tour, resolved from the keymap by the caller: `n` steps in the order they are
// asked for (capped at TUT_TOUR_MAX). n = 0 skips the tour.
void tut_set_tour(tut_state_t *st, const tut_tour_step_t *steps, uint8_t n);

// Go back to waiting on `step` (no-op past the end). For a sequence that only works
// while a key is HELD — the Intl picker closes the moment Intl is let go — the caller
// rewinds to the step that asks for the hold again rather than leaving the user facing
// a key that can no longer do what the lesson says.
void tut_tour_rewind(tut_state_t *st, uint8_t step, uint32_t now);

// The tour step being asked for (TUT_TOUR_WAIT) or just pressed (TUT_TOUR_SEEN), or -1.
int16_t tut_tour_index(const tut_state_t *st);

// A key was pressed during the tour. True if it was the one being asked for: the state
// moves to TUT_TOUR_SEEN and the caller lets the press ACT. False: nothing happens, and
// the caller swallows it.
bool tut_tour_press(tut_state_t *st, uint8_t slot, uint32_t now);

// Progress 1..TUT_PROGRESS_STEPS for the progress keycap: the opening, the letters, the
// Shifts, the reveal, the languages, then each tour step's own value (tut_tour_step_t),
// and the close.
uint8_t tut_progress(const tut_state_t *st);

// The key that should PULSE right now — the one the lesson is waiting for — or
// TUT_SLOT_NONE: the lit letter while it waits, and whatever the pointing ring circles.
uint8_t tut_pulse_slot(const tut_state_t *st);

// The pulse's contrast at time `t_ms` for a panel whose normal contrast is `full`: eased
// (smoothstep) between TUT_PULSE_FLOOR/255 of `full` and `full`, period TUT_PULSE_PERIOD_MS.
uint8_t tut_pulse_level(uint32_t t_ms, uint8_t full);

// The preview item to APPLY to the board right now, or -1 outside TUT_LANG_SHOW.
int16_t tut_preview_index(const tut_state_t *st);
// The item the chapter is ON — being named (TUT_LANG_NAME), shown (TUT_LANG_SHOW), or
// about to be either (the dark cut before them) — or -1 elsewhere.
int16_t tut_preview_pos(const tut_state_t *st);

// Advance the timed phases. Returns true when the phase changed (the caller then
// repaints / pushes state to the other half). Never leaves TUT_LETTER_WAIT — only a
// press does.
bool tut_tick(tut_state_t *st, uint32_t now);

// A key was pressed. Returns true if it was the key being asked for (which starts the
// ripple); false means "not the one" and by design nothing at all should happen.
bool tut_press(tut_state_t *st, uint8_t slot, uint32_t now);

// The chapter's key went down or came up at `slot` (TUT_SLOT_NONE when the owning half
// is not the one asking). `kind` says which key, so a stray Shift in the layer chapter
// (or Fn in the shift chapter) is ignored. Returns true when the state moved (a new
// repaint wave is due).
// Neither edge raises a ring: in this chapter the ring points, and stops once the key is
// held. One function for both chapters; only the phases and prose differ.
typedef enum { TUT_HOLD_SHIFT = 0, TUT_HOLD_LAYER } tut_hold_kind_t;
bool tut_hold(tut_state_t *st, tut_hold_kind_t kind, bool pressed, uint8_t slot,
              uint32_t now);

// Force the end (the skip gesture, or a remote disable).
void tut_skip(tut_state_t *st, uint32_t now);

// The key currently being asked for, or TUT_SLOT_NONE outside the letter phases.
uint8_t tut_current_slot(const tut_state_t *st);

// The key the POINTING ring should be circling right now, or TUT_SLOT_NONE when this
// phase is not pointing at anything. Chapter 2's two waits only — chapter 1's ring is a
// confirmation struck by the press, not a pointer (see TUT_POINT_PERIOD_MS).
uint8_t tut_point_slot(const tut_state_t *st);

// 0..255 through the current phase; 255 for a phase with no duration.
uint8_t tut_phase_progress(const tut_state_t *st, uint32_t now);

// ---- curves ---------------------------------------------------------------

// Fade-in contrast for the lit letter: eased, so it emerges rather than ramps.
// p 0..255 -> OLED contrast 0..255.
uint8_t tut_fade_contrast(uint8_t p);

// Eased travel 0..255: how far along its journey the wavefront is at progress p.
// Ease-OUT, so it is quick off the key and slows as it goes — a struck surface, not a
// constant-speed circle. THE shared curve: radius and density both read it.
uint8_t tut_ripple_travel(uint8_t p);

// Ripple radius in BOARD units (the SA_GEOM space) at progress p: TUT_RIPPLE_R0 at
// the strike, TUT_RIPPLE_MAX_R at the end. It does NOT run off the board any more —
// the ring dies of its own dissolve instead, which is what "fades out" means.
uint16_t tut_ripple_radius(uint8_t p);

// The chapter-2/3 repaint front's radius in board units at progress p: 0 at the press,
// TUT_SWEEP_MAX_R at the end, on the SAME eased travel curve the ripple uses — quick off
// the key and slowing, so most of the board has already caught up early.
uint16_t tut_sweep_radius(uint8_t p);

// Ring thickness in board units at progress p: TUT_RING_W0 at the strike, easing down to
// TUT_RING_W at full reach. A wave that spreads gets thinner; starting fat also gives the
// dither more rows to erode near the key, where the ring is most closely looked at.
uint8_t tut_ring_width(uint8_t p);

// Ripple ink density 0..255, fed to the ordered dither. ⚠️ A pure function of the
// RADIUS, not of p: that is the whole fix. Solid to TUT_RIPPLE_SOLID_R, then falling
// QUADRATICALLY so it sheds pixels fastest early — a linear ramp over the same
// distance still looks solid for the first third.
uint8_t tut_ripple_density(uint8_t p);
// ---- cross-half ripple clock ----------------------------------------------
// The MCUs share no time base, so the master sends how far its ripple has run and the
// slave starts there (else its wave lags at the seam). One byte at 16 ms a unit spans
// 4.08 s, past TUT_RIPPLE_MS; the step is under one frame.
#define TUT_SYNC_TICK_MS 16u

// ---- ring geometry --------------------------------------------------------
// Compare squared distances against squared bounds (computed once per frame): exact,
// no sqrt. ⚠️ Do not go back to an octagonal minimax approximation; its ~4 % error made
// the ring visibly polygonal.
typedef struct {
    uint32_t outer2;   // r^2:        outside this is beyond the wavefront
    uint32_t inner2;   // (r-w)^2:    inside this is the hole (0 while r <= w, i.e. a disc)
} tut_ring_t;

// Square the two bounds of a ring of outer radius `outer` and thickness `width`.
tut_ring_t tut_ring_bounds(uint16_t outer, uint16_t width);

// Is (dx, dy) — offset from the ripple's centre, in board units — inside the band?
// Inline because it runs per pixel of every key the ring crosses; ONE definition, shared
// by the pixel loop and the per-key cull so the two cannot disagree about the shape.
static inline bool tut_ring_hit(const tut_ring_t *b, int32_t dx, int32_t dy) {
    const uint32_t d2 = (uint32_t)(dx * dx) + (uint32_t)(dy * dy);
    return d2 <= b->outer2 && d2 >= b->inner2;
}

// ---- the dither field -----------------------------------------------------
// Per-position threshold 0..255 the ring's density is compared against: a hash of the
// board position, so the grain is aperiodic across keycaps and static (a pixel that went
// dark stays dark, which reads as erosion). Not a per-keycap Bayer matrix (looked
// uniform), and not error diffusion (the renderer draws one rotated keycap at a time,
// time-sliced, so error cannot flow across keycap edges).
uint8_t tut_dither(int16_t x, int16_t y);

// ms -> sync units (saturating) and back. Pure, so the codec is pinned by the suite
// rather than by a hardware round.
uint8_t  tut_elapsed_encode(uint32_t ms);
uint32_t tut_elapsed_decode(uint8_t units);

// ---- letter selection -----------------------------------------------------

// Choose TUT_LETTERS distinct keys from `cand` (packed slots), forcing at least one
// on each half when both are represented — the ripple crossing the split is the point.
// Deterministic in `seed`. Returns the number chosen (< TUT_LETTERS only when the
// candidate list is too small, which the caller must treat as "no tutorial").
uint8_t tut_choose_slots(const uint8_t *cand, uint8_t n_cand, uint32_t seed,
                         uint8_t out[TUT_LETTERS]);
