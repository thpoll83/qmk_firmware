// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// First-run tutorial: the guided introduction after the Eden intro on a new board.
// Design and reasoning: docs/features/tutorial.md.
//
// split72 only (the ripple uses startup_anim_geom.h's board space); split42 gets
// no-op stubs, as Eden does.
//
// The tutorial renders nothing itself: the board draws through update_displays()
// (the tutorial only hides keys outside its lit set), the ripple is the focus
// service, and oled_task_user() draws the status panels. Keys are never swallowed
// for a whole frame, so a tap is always seen.
#pragma once
#include <stdbool.h>
#include <stddef.h>   // NULL, for the split42 stubs too
#include <stdint.h>

#include "base/tutorial_plan.h"   // TUT_SHIFT_STAGES, TUT_SLOT_*

// Begin. On the master `seed` varies the three letters; the slave ignores it and
// follows the synced state. No-op if already running.
void tutorial_start(uint32_t seed);

// Tear down and hand the keycaps back. Safe when not running.
void tutorial_stop(void);

// True while the tutorial is running: process_record_user() swallows keys and the
// idle fade is held off.
bool tutorial_active(void);

// Non-zero while the Shift chapter's reveal or a preview item's name is cascading in;
// the menu cascade takes it ahead of the menu signature. 0 otherwise.
uint32_t tutorial_cascade_signature(void);
// True while a language layout is shown (TUT_LANG_SHOW): the sparkles run.
bool tutorial_sparkle_live(void);

// ---- the two modes (see the architectural note in base/tutorial_plan.h) ----
// EXCLUSIVE: update_displays() stays out; no phase uses it now
// (tut_phase_is_exclusive() returns false). INTRO: every phase but TUT_DONE. The
// board renders normally; the tutorial hides keys outside its lit set and owns the
// status panels.
bool tutorial_exclusive(void);
bool tutorial_intro_mode(void);

// True while chapter 1 wants caps lock held in the LOCAL led_state snapshot (the host's
// lock state is never touched). ⚠️ Apply it right after the snapshot is read from the
// host in sync_and_refresh_displays(); anywhere else the next read erases it.
bool tutorial_caps_hold(void);

// Intro mode: should this matrix position be drawn at all? False = the keycap goes dark.
// Both halves answer from their own keymap, so it needs no sync.
bool tutorial_key_visible(uint8_t row, uint8_t col);

// Run the phase machine and the sync push; call every housekeeping pass while active.
void tutorial_tick(void);

// True once the tutorial has finished or been skipped; the caller then stamps the
// marker and calls tutorial_stop().
bool tutorial_finished(void);
// Whether that end came from the skip gesture rather than from completing the steps.
bool tutorial_was_skipped(void);

// A key was pressed, by packed slot (TUT_SLOT in tutorial_plan.h). True when it was
// the key asked for. Master only: the slave's presses arrive at the master's
// process_record over the split link.
bool tutorial_press(uint8_t slot);

// Chapters 2 and 3: the held key went down or up. `kind` is a tut_hold_kind_t
// (0 = Shift, 1 = layer key); `slot` is its display slot (TUT_SLOT_NONE if none),
// where the repaint wave starts. Master only; the slave learns via the ripple sync.
bool tutorial_hold(uint8_t kind, bool pressed, uint8_t slot);

// The key tour: a key was pressed, by slot. True when it is the key asked for: the
// caller lets this press AND its release act. False: the caller swallows it. Master only.
bool tutorial_tour_press(uint8_t slot);
// The tour step being asked for or just pressed, or -1 outside the tour; and whether it
// has been pressed (the dwell on its result).
int16_t tutorial_tour_step(void);
// The slot of that step's key, or TUT_SLOT_NONE.
uint8_t tutorial_tour_target(void);
// The slot of tour step `step` as THIS half knows it: on the slave, the key the master
// sent while that step was live (tut[5]), not the slave's own draw.
uint8_t tutorial_tour_slot(uint8_t step);
// Go back to waiting on tour step `step` (master; see tut_tour_rewind()).
void    tutorial_tour_rewind(uint8_t step);
bool    tutorial_tour_seen(void);

// End it now: the hold-Esc gesture, or a remote disable over HID.
void tutorial_skip(void);

// Chapter 3: the preview item the MASTER should show now, or -1 (always -1 on the slave).
int16_t tutorial_preview_index(void);
// The preview item being named or shown, as a row of tutorial_board.c's table (0xFF: none).
// Both halves answer: the master from its own state, the slave from the sync.
uint8_t tutorial_preview_entry(void);
// True while the board spells the next item's name (and during the wipe that replaces it).
bool tutorial_naming(void);
// For the key LEDs (features/anim/tutorial_rgb.c): the lesson's phase (0xFF when not running),
// and whether the next item's name alone is on the keys (TUT_LANG_NAME).
uint8_t tutorial_rgb_phase(void);
bool    tutorial_showing_name(void);
// The key the lesson is pulsing right now (TUT_SLOT packing), or TUT_SLOT_NONE.
uint8_t tutorial_pulsed_slot(void);
// Provided by tutorial_board.c: does this key carry a letter of the spelled name?
bool    tutorial_is_name_key(uint8_t row, uint8_t col);
// True where the wipe's ring has already turned this key into the new item.
bool tutorial_wipe_covers(uint8_t row, uint8_t col);
// True in the (postponed) layer chapter's hold phases — the only time a layer key may act.
bool tutorial_in_layer_chapter(void);
// True while the board spells how many layouts and scripts there are (TUT_LANG_MORE).
bool tutorial_telling_more(void);
// Which of the two: false = the layouts screen, true = the scripts screen.
bool tutorial_more_scripts(void);
// Draw a capital centred on the selected keycap buffer (the name's letters).
bool tutorial_draw_key_letter(uint32_t cp);

// The lesson's chrome, or NULL when it should show nothing: Esc reads "Hold to / skip...",
// and the mirrored top-right outer key shows the chapter ("2/3").
const uint32_t *tutorial_skip_label(void);
const uint32_t *tutorial_progress_label(void);

// ---- split sync -----------------------------------------------------------
// The master owns the step machine; the slave draws the keys on its own half, so it
// needs what is asked for and when a ripple started. Each half runs its own clock from
// receipt (no shared time base).
// [0] flags, [1] phase, [2] current slot, [3] ripple seq, [4] ripple origin,
// [5] how far the MASTER's ripple has run (tut_elapsed_encode); see the cross-half
// ripple clock in base/tutorial_plan.h.
#define TUTORIAL_SYNC_BYTES 6
// tut[0]'s flags (TUT_SYNC_ACTIVE / TUT_SYNC_ARMED / STEP field) and the
// tut_sync_word_stops() classifier are in base/tutorial_plan.h (unit-tested).
// Kept in step with poly_sync_t.tut[] by a static_assert in state.h.
void tutorial_sync_fill(uint8_t out[TUTORIAL_SYNC_BYTES]);
// Returns true when anything changed (the caller repaints).
bool tutorial_sync_apply(const uint8_t in[TUTORIAL_SYNC_BYTES]);
// True when the master has state the slave has not been told about yet.
bool tutorial_sync_pending(void);
// True when the incoming sync says the first-run experience is armed on the master;
// the split handler uses it to arm this half's post-intro hand-off.
bool tutorial_sync_says_armed(const uint8_t in[TUTORIAL_SYNC_BYTES]);
void tutorial_sync_sent(void);

// ---- status OLED ----------------------------------------------------------
// The line of prose for THIS HALF (0 = upper, 1 = lower), or NULL. ⚠️ Per half: the two
// panels read across the keyboard as one phrase. Resident-font ASCII only: at first
// boot the font pack may not be flashed.
const uint32_t *tutorial_line(uint8_t which);

// A single ICONS-FONT codepoint to draw after that line, or 0. ⚠️ Returned SEPARATELY:
// the status face (NotoSans_Regular_Small_15px7b) covers only 0x20..0x7E, and mixing
// faces in one array baseline-aligns the icon to its yAdvance (a 20 px drop). The
// caller draws each with its own single-font array.
uint32_t tutorial_line_icon(uint8_t which);

// A keycap LEGEND to draw after that line in a rounded frame, or NULL, where the legend
// is not a word (the Intl picker's Á»Æ). Drawn with the keycaps' font list; must be
// resident-font text (first boot).
const uint32_t *tutorial_line_key(uint8_t which);

// A press-and-hold icon to draw BEFORE that line, or 0, on every line that asks to hold
// a key. It alternates two frames on its own clock. A resident IconsFont glyph.
uint32_t tutorial_line_lead_icon(uint8_t which);

// ---- provided by keys_com/tutorial_board.c (it reads the keymap and the display map) ----
// Fill `out` with the packed slots of keys hosting a plain A-Z letter on the base
// layer, both halves, skipping keys with no OLED behind them. Returns the count.
uint8_t tutorial_collect_candidates(uint8_t *out, uint8_t max);
// The codepoint to draw on a slot's keycap, or 0 if it hosts no plain letter.
uint32_t tutorial_slot_letter(uint8_t slot);

// Fill `out` with the slots of the left and right Shift keys (TUT_SLOT_NONE if absent).
// Chapter 2 points at one at a time, so it needs the position.
void tutorial_shift_slots(uint8_t out[TUT_SHIFT_STAGES]);

// Does this keycode change layer? From QMK's keycode RANGES, not a list.
bool tutorial_is_layer_key(uint16_t kc);

// Draw the BOARD's own legend for `slot` into the selected, cleared panel buffer, as
// update_displays() would; the caller sends.
// ⚠️ Must reproduce the to_static_text() / render_key() PAIRING: a static-text legend
// draws nothing from render_key() alone. Only used on the base layer
// (tutorial_start clears the layer stack).
void tutorial_draw_board_legend(uint8_t slot);

// Park the user's default LAYOUT (def_layer) on _L0 for the lesson and restore it after.
// Called on BOTH halves from tutorial_start()/tutorial_stop(). Never persisted.
void tutorial_enter_base_layout(void);
void tutorial_restore_layout(void);

// Is (row, col) in this chapter's lit set? `layer_chapter` picks which: false = the
// letters plus both shifts, true = the letters plus the layer keys.
bool tutorial_key_in_chapter_set(uint8_t row, uint8_t col, bool layer_chapter);

// Does this matrix position resolve to `slot`?
bool tutorial_slot_matches(uint8_t slot, uint8_t row, uint8_t col);

// The packed display slot at a matrix position on THIS half, or TUT_SLOT_NONE.
uint8_t tutorial_slot_at(uint8_t row, uint8_t col);

// Is this one of the two chrome keys with a label to show right now (Esc, or the
// top-right outer key)? And draw that label into the selected, cleared buffer.
bool tutorial_is_chrome_key(uint8_t row, uint8_t col);
// Provided by tutorial_board.c: a menu's recents key (MRU entry or Preset/Clear) on the
// layer this key shows. The lesson keeps them dark.
bool tutorial_hides_recent(uint8_t row, uint8_t col);
void tutorial_draw_chrome(uint8_t row, uint8_t col);

// ---- chapter 3 (master side; the table is in keys_com/tutorial_board.c) ----
// Build the list of languages and glyph scripts this board can actually draw, and
// return how many. Called once at tutorial_start() on the master.
uint8_t tutorial_preview_prepare(void);
// The slot of the Lang key on the base layer, either half, or TUT_SLOT_NONE.
uint8_t tutorial_lang_slot(void);
// The status-panel name of the preview item being named or shown.
const uint32_t *tutorial_preview_name(void);
// The left panel's lead-in for that item ("How about", "You may speak", ...).
const uint32_t *tutorial_preview_phrase(void);
// Map a position in the renderable subset (master only) to its table row.
uint8_t tutorial_preview_table_row(uint8_t pos);

// ---- the key tour (tutorial_board.c resolves the keys from the keymap) ----
// Fill `out` with the tour's steps in order and return how many. Called on BOTH halves
// at tutorial_start(); `seed` picks the Intl letter and accent on the master (the slave
// is sent the keys).
uint8_t tutorial_tour_build(tut_tour_step_t out[TUT_TOUR_MAX], uint32_t seed);
// The status prose for a tour step, this half's half of the sentence; `seen` is the
// dwell after the press.
const uint32_t *tutorial_tour_line(uint8_t step, bool left, bool seen);
// The LEGEND of the key a tour step asks for when the words cannot name it, or NULL:
// on the Intl layer the Ctrl keycap reads Á»Æ (INTL_PICKER_LEGEND), so "Ctrl" points
// at nothing visible. Drawn in a keycap-shaped frame after the line.
const uint32_t *tutorial_tour_key(uint8_t step, bool left, bool seen);
// The emoji an emoji-tour step shows after its left status line, or 0. A pack glyph.
uint32_t tutorial_tour_emoji(uint8_t step);

// A chapter's LIT SET, as a bitmap over THIS HALF's display slots. TUT_SET_SHIFT = A-Z
// plus both shifts; TUT_SET_LAYER = letters plus the layer keys. ⚠️ One set for both
// chapters lit the layer keys in chapter 2. The renderer acts only on keys whose
// membership changes, so a swap costs about seven keys. Each half derives its own
// from its own keymap, so it is never in the split-sync bytes. `bytes` is the bitmap
// size; bits are (slot index) as tut_bit_get.




// The letter to confirm on THIS half's status panel, drawn large, or 0. Only the half
// not saying "Good" returns one.
uint32_t tutorial_big_letter(void);

// Compose that letter into the ALREADY-SELECTED scratch buffer, centred in a w x h
// window at column `ox`. False when there is nothing to draw. Here, not in the
// status composer, so the font-tier fallback has one copy.
bool tutorial_draw_big_letter(int8_t ox, uint8_t w, uint8_t h);
