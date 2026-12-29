// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PolyKybd "Can it run Doom?" easter egg: game-mode infrastructure.
// Study: ../docs/archive/doom-feasibility.md; port state: ./README.md. Compiled
// only with POLYKYBD_DOOM (`qmk compile ... -e POLYKYBD_DOOM=yes`); the inline
// stubs below keep call sites free of #ifdefs.
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Unconditional on purpose: enum doom_pack_entry types doom_session_start(),
// which the MONOLITH flavour compiles too. CI does not build the pack flavour.
#include "doom_pack_gate.h"

#ifdef POLYKYBD_DOOM

// True while game mode owns the keycap displays and the borrowed overlay pool.
bool doom_mode_active(void);

// Attract screensaver (IDLE_STYLE_IDDQD): the idle pipeline calls this instead of
// the pulse. The game runs its attract demo with no chrome (doom_ctl = 2, so the
// slave strips its chrome too); the FIRST key press dismisses it. False when a
// session cannot start (fw staging, zone too small, game running); the caller
// then uses the pulse. doom_tick() ends it at doom_saver_max_ms() and suspends,
// where the pulse's turn-off (get_turn_off_deadline_ms()) would.
bool doom_screensaver_start(void);
// True while the active session is the screensaver (master side).
bool doom_mode_screensaver(void);
// Tear the screensaver down (no-op otherwise); poly_suspend() calls this so a
// host sleep does not leave the demo blitting into dark panels.
void doom_screensaver_stop(void);

// Typing IDDQD ARMS the KC_IDDQD utilities-layer key, which then shows "IDDQD"
// and starts the game when pressed. Master-local; armed until power-off.
bool doom_egg_armed(void);

// Position alias for the armed menu item: the EEPROM dynamic keymap has KC_NO at
// the menu position on provisioned keyboards, so while armed on the utilities
// layer KC_NO at [1,5] / [6,6] becomes KC_IDDQD. Used by doom_process_record and
// update_displays.
uint16_t doom_egg_menu_keycode(uint16_t keycode, uint8_t row, uint8_t col);

// Key-event hook, first in process_record_user. True when consumed: in game mode
// EVERY event is swallowed; otherwise it only feeds the trigger matcher. row/col
// are GLOBAL matrix coordinates (game mode aliases some positions, see below).
bool doom_process_record(uint16_t keycode, bool pressed, uint8_t row, uint8_t col);

// Position alias for game mode (also drives the slave-side pad rendering):
// KC_ESC for the top outer corner of either half, KC_1..KC_7 for the weapon
// pad cells (outer two columns of a half: inner col rows 0-3 = slots 1-4,
// outer col rows 1-3 = slots 5-7), KC_NO for everything else.
uint16_t doom_pad_keycode(uint8_t row, uint8_t col);

// Fixed positional control layout, independent of the base layer: cursor cluster
// on the slave's bottom outer four keys, use/enter beside it, fire/run/strafe/
// use/map pinned on the master; mirrored for a right master. KC_NO = keymap
// keycode passes through. Used by doom_process_record and the slave pad renderer.
uint16_t doom_ctl_keycode(uint8_t row, uint8_t col);

// Synced weapon state for the slave pad renderer (from poly_sync_t via the
// master): owned_mask bit N-1 = slot N owned, ready_slot = weapon in hand.
bool doom_weapon_state(uint8_t *owned_mask, uint8_t *ready_slot);

// Weapon-pad icon for a slot (kdisp_draw_bitmap layout, shareware pickup sprites),
// or NULL: the pad renders the digit.
const uint8_t *doom_weapon_icon(uint8_t slot, uint8_t *w, uint8_t *h);

// Frame/housekeeping tick (housekeeping_task_user). No-op while inactive.
void doom_tick(void);

// True when `cmd` is a HID command that writes the overlay pool or fragment
// context (frozen while the pool is game memory). The caller DROPS them without
// a reply, including the normally replied icon library fill; the host read times out.
bool doom_hid_frozen(uint8_t cmd);

// True for keys the slave-half control pad keeps lit while the game runs
// (poly_sync_t.doom_ctl + the update_displays filter): movement, fire/use,
// menu navigation, automap, weapon slots.
bool doom_key_is_control(uint16_t keycode);

// Arena layout in the borrowed pool (docs/archive/doom-feasibility.md "Game-mode
// RAM budget"). Valid only in game mode; I_ZoneBase hands the zone to Z_Init.
uint8_t *doom_arena_framebuffer(void);   // 320x200 8bpp frame, DOOM_FB_SIZE bytes
uint8_t *doom_arena_zone(int *size);     // the rest of the pool (engine zone memory)

// Consumer side of the core0->core1 input ring: qmk_shim's I_StartTic drains
// key events into D_PostEvent on the game core. Returns false when empty.
bool doom_pop_key_event(uint8_t *key, bool *pressed);

// Frame handoff (qmk_shim.c, over pico_sync semaphores that QMK units cannot
// include): non-blocking take of a completed frame, and the release that lets
// the game render the next.
bool doom_shim_take_frame(void);
void doom_shim_release_frame(void);

// Drain core1's buffered printf output to the console on core0 (doom_tick).
void doom_shim_drain_core1_log(void);

// Engine boot progress breadcrumb (qmk_shim.c) for the no-frame heartbeat:
// 1 zone, 2 I_InitGraphics, 3 pd_init done, 4 first input pump.
extern volatile uint8_t doom_shim_progress;

// Core0 peeks of core1 state for the stats line (doom_mode.c cannot include engine headers).
int doom_shim_gametic(void);
unsigned doom_shim_video_type(void);

// vpatch overlay compose (qmk_shim.c): menus/HUD/status bar over the view buffer.
// begin() once per consumed frame, then line() with a 320-byte 8bpp buffer for
// each scanline y = 0..199 in ASCENDING order.
void doom_shim_compose_begin(void);
void doom_shim_compose_line(uint8_t *line, unsigned y);

// Player vitals for the outer-column keycap HUD (qmk_shim.c): health, armor
// and the ready weapon's ammo (-1 for fist/chainsaw). False outside a level.
bool doom_shim_hud_stats(int *health, int *armor, int *ammo);

// Weapon-slot state (qmk_shim.c): owned_mask bit N-1 = number-key slot N
// owned, ready_slot = slot of the weapon in hand. False outside a level.
bool doom_shim_weapon_state(uint8_t *owned_mask, uint8_t *ready_slot);

// Slave lockstep mirror (doom_mirror.h). Role is set by doom_mode.c before core1
// launches. view-live: the drone's frame (automap / intermission / finale) owns
// the slave viewport. map-key: asks for a TAB injection (AM_Stop clears the
// automap on every level exit).
void doom_shim_set_role(bool master);
bool doom_shim_slave_view_live(void);
bool doom_shim_slave_wants_map_key(void);

// Slave core0: true while the drone is engaged; sent in the mirror ack byte
// (split_sync.c) so the master can re-offer a missed START.
bool doom_shim_mirror_engaged(void);

// True while the slave half's 5x5 viewport is owned by the mirror blitter —
// update_displays then leaves every non-pad key alone (doom_mode.c).
bool doom_slave_viewport_live(void);

// True while the blitter also owns the slave's bottom row: attract only; the map
// leaves that row to the pad legends.
bool doom_slave_bottom_row_live(void);

// True while this half's engine is in attract (title/demo, or a slave with no
// mirror). Drives the status-OLED scroll and the slave's attract blit.
bool doom_shim_attract_active(void);

// Status-OLED support (doom_mode.c over qmk_shim.c):
//  doom_status_face_render — the doomguy face on the 128x64 status OLED while
//  the master is in a level: 0 = no face (show the logo), 1 = face unchanged
//  (leave the panel alone), 2 = freshly rendered into buf1024 (write it).
//  doom_status_scroll — whether the logo should hardware-scroll (attract only).
int  doom_status_face_render(uint8_t *buf1024);
bool doom_status_scroll(void);

// Tall status-bar number glyphs decoded from the WHX (qmk_shim.c): glyph 0-9
// or DOOM_TALLNUM_MINUS into out8bpp (row-major w*h PLAYPAL indices; NULL =
// size probe only). False -> caller falls back to font digits.
#define DOOM_TALLNUM_MAX_W  16
#define DOOM_TALLNUM_MAX_H  24
#define DOOM_TALLNUM_MINUS  10
bool doom_shim_tallnum_glyph(uint8_t glyph, uint8_t *out8bpp, uint8_t *w, uint8_t *h);

// Small HUD-font glyph (STCFN), same contract: ch is ASCII 33..95 (uppercase;
// callers fold case). Used for the vitals word labels.
#define DOOM_HUFONT_MAX_W   12
#define DOOM_HUFONT_MAX_H   12
bool doom_shim_hufont_glyph(uint8_t ch, uint8_t *out8bpp, uint8_t *w, uint8_t *h);

// Fire symbol (reticle) for the pad's Ctrl keys, drawn into the CURRENTLY
// selected display's buffer; the caller selects, clears and sends (doom_blit.c).
void doom_render_fire_key(void);

// Use/open symbol (door) for the pad's Space key; same contract (doom_blit.c).
void doom_render_use_key(void);

// ESC exit-hint face ("hold" + "ESC" in the HUD font, legacy font pair without a
// WHX); same contract, used by both halves (doom_blit.c).
void doom_render_esc_key(void);

// Menu "Quit Game" pressed; doom_tick exits like the ESC hold (qmk_shim.c).
bool doom_shim_quit_requested(void);

// Readable menu mirror (qmk_shim.c). Master core0 samples the active menu (item
// vpatch handles + selection; 0 = nothing mirrorable); the slave renders tiles
// from its OWN WHX: column 0 the skull on the selected row, columns 1+ the item
// at 2x. doom_shim_drone_map_live gates the map's viewport frame.
int  doom_shim_menu_snapshot(uint16_t *items, int max_items, int *item_on);
bool doom_shim_menu_key_tile(uint8_t vr, uint8_t vc, uint8_t *tile360,
                             const uint8_t *luma256, bool skull_alt);
bool doom_shim_drone_map_live(void);

// Doomguy face for the status OLED (qmk_shim.c): current face index (-1 when
// not in a level) and the 2x-scaled render into a 128x64 page buffer.
int  doom_shim_face_index(void);
bool doom_shim_face_oled(uint8_t *oled_buf, const uint8_t *luma256);

// Sound->RGB counters (qmk_shim.c): S_StartSound counts player weapon fire vs
// world sounds; doom_rgb_task (doom_mode.c) edge-detects them into
// poly_sync_t.doom_rgb.
extern volatile uint32_t doom_shim_snd_fire, doom_shim_snd_world;

// Sound->RGB render hook (doom_mode.c) for rgb_matrix_indicators_kb: false = the
// cue owns this frame's LEDs, true = normal indicators. Inline pass-through
// without an RGB matrix.
// doom_rgb_override: the session switched on a matrix that the user has off. Still true
// after the exit clears doom_ctl, until the next doom_tick() switches it off again.
#ifdef RGB_MATRIX_ENABLE
bool doom_rgb_indicators(void);
bool doom_rgb_override(void);
#else
static inline bool doom_rgb_indicators(void) { return true; }
static inline bool doom_rgb_override(void) { return false; }
#endif

#ifdef POLYKYBD_DOOM_PACK
// ── DoomPack dispatch (docs/design/doom-pack.md §3) ──────────────────────────────
// In the pack flavour the engine is in the flashed PlyX pack and every
// doom_shim_* call goes through its export table. doom_pack() NEVER returns
// NULL: unloaded or refused, it returns a stub table of safe no-ops.
// Implemented in doom/doom_pack_load.c.
#include "doom_pack_abi.h"

const doom_pack_api_t *doom_pack(void);       // live table, or the stub
// Validate+init the flashed pack. `entry` decides what an UNSIGNED pack gets: a
// prompt on a deliberate entry, a refusal on the idle path (doom_pack_gate.h).
bool     doom_pack_load(uint8_t *pool, uint32_t pool_size, enum doom_pack_entry entry);
void     doom_pack_unload(void);              // back to the stub (session exit)
bool     doom_pack_loaded(void);
uint32_t doom_pack_arena_off(void);           // hdr.arena_off, 0 while unloaded

// ── FW-9 unsigned-pack prompt ───────────────────────────────────────────────
// Same physical-presence dialog as FW-2's unsigned image: poly_sync_t.fw_confirm
// carries the KIND, update_displays draws A/ACCEPT - R/REJECT, process_record_user
// swallows the rest. Separate state machine: FW-2's is driven by the host
// re-polling COMMIT, this one by a game entry.
void     doom_pack_confirm_arm(uint32_t image_crc);  // raise it (from the refused load)
bool     doom_pack_confirm_pending(void);            // the dialog is up
void     doom_pack_confirm_answer(bool accept);      // the physical answer; first one wins
void     doom_pack_confirm_tick(void);               // times it out; once per housekeeping pass
// One-shot: true once after an ACCEPT. The load runs on the matrix-scan loop and
// cannot wait, so housekeeping drives the retry.
bool     doom_pack_confirm_take_accepted(void);
// image_crc of the unsigned pack accepted on this (master) board this boot, or 0.
// Published to the slave as poly_sync_t.doom_pack_auth_crc, which NAMES the pack.
uint32_t doom_pack_auth_crc(void);
// Anything that rewrites the DOOMPACK slot drops the loader's refusal latch. The
// latch key is the image_crc, which excludes the signature trailer, so signing the
// same image does not change the key.
void     doom_pack_slot_rewritten(void);

// The declarations above document the signatures; the call sites expand to table calls.
#define doom_shim_take_frame()          (doom_pack()->take_frame())
#define doom_shim_release_frame()       (doom_pack()->release_frame())
#define doom_shim_drain_core1_log()     (doom_pack()->drain_core1_log())
#define doom_shim_gametic()             (doom_pack()->gametic())
#define doom_shim_video_type()          (doom_pack()->video_type())
#define doom_shim_compose_begin()       (doom_pack()->compose_begin())
#define doom_shim_compose_line(l, y)    (doom_pack()->compose_line((l), (y)))
#define doom_shim_hud_stats(h, a, m)    (doom_pack()->hud_stats((h), (a), (m)))
#define doom_shim_weapon_state(o, r)    (doom_pack()->weapon_state((o), (r)))
#define doom_shim_set_role(m)           (doom_pack()->set_role(m))
#define doom_shim_slave_view_live()     (doom_pack()->slave_view_live())
#define doom_shim_slave_wants_map_key() (doom_pack()->slave_wants_map_key())
#define doom_shim_mirror_engaged()      (doom_pack()->mirror_engaged())
#define doom_shim_attract_active()      (doom_pack()->attract_active())
#define doom_shim_quit_requested()      (doom_pack()->quit_requested())
#define doom_shim_drone_map_live()      (doom_pack()->drone_map_live())
#define doom_shim_tallnum_glyph(g, o, w, h) (doom_pack()->tallnum_glyph((g), (o), (w), (h)))
#define doom_shim_hufont_glyph(c, o, w, h)  (doom_pack()->hufont_glyph((c), (o), (w), (h)))
#define doom_shim_menu_snapshot(i, n, s)    (doom_pack()->menu_snapshot((i), (n), (s)))
#define doom_shim_menu_key_tile(r, c, t, l, a) (doom_pack()->menu_key_tile((r), (c), (t), (l), (a)))
#define doom_shim_face_index()          (doom_pack()->face_index())
#define doom_shim_face_oled(b, l)       (doom_pack()->face_oled((b), (l)))
#define doom_shim_progress              (*doom_pack()->progress)
#define doom_shim_snd_fire              (*doom_pack()->snd_fire)
#define doom_shim_snd_world             (*doom_pack()->snd_world)
#else  // !POLYKYBD_DOOM_PACK
// The monolith embeds the engine: no pack, nothing to authorise. Inline no-ops
// keep the ungated call sites in poly_keymap.c compiling.
static inline bool doom_pack_confirm_pending(void) { return false; }
static inline void doom_pack_confirm_answer(bool accept) { (void)accept; }
static inline void doom_pack_confirm_tick(void) {}
static inline bool doom_pack_confirm_take_accepted(void) { return false; }
static inline uint32_t doom_pack_auth_crc(void) { return 0; }
static inline void doom_pack_slot_rewritten(void) {}
#endif // POLYKYBD_DOOM_PACK

#else

static inline bool doom_mode_active(void) { return false; }
// No pack without the game compiled in, so nothing can ask to be authorised.
static inline bool doom_pack_confirm_pending(void) { return false; }
static inline void doom_pack_confirm_answer(bool accept) { (void)accept; }
static inline void doom_pack_confirm_tick(void) {}
static inline bool doom_pack_confirm_take_accepted(void) { return false; }
static inline uint32_t doom_pack_auth_crc(void) { return 0; }
static inline void doom_pack_slot_rewritten(void) {}
// No screensaver without the game: IDLE_STYLE_IDDQD falls back to the pulse.
static inline bool doom_screensaver_start(void) { return false; }
static inline bool doom_mode_screensaver(void) { return false; }
static inline void doom_screensaver_stop(void) {}
// Never armed without the game: KC_IDDQD renders blank and the alias passes
// every keycode through.
static inline bool doom_egg_armed(void) { return false; }
static inline uint16_t doom_egg_menu_keycode(uint16_t keycode, uint8_t row, uint8_t col) {
    (void)row; (void)col;
    return keycode;
}
static inline bool doom_process_record(uint16_t keycode, bool pressed, uint8_t row, uint8_t col) {
    (void)keycode; (void)pressed; (void)row; (void)col;
    return false;
}
static inline uint16_t doom_pad_keycode(uint8_t row, uint8_t col) {
    (void)row; (void)col;
    return 0; // KC_NO — no aliases without the game compiled in
}
static inline uint16_t doom_ctl_keycode(uint8_t row, uint8_t col) {
    (void)row; (void)col;
    return 0; // KC_NO
}
static inline bool doom_weapon_state(uint8_t *owned_mask, uint8_t *ready_slot) {
    (void)owned_mask; (void)ready_slot;
    return false;
}
static inline const uint8_t *doom_weapon_icon(uint8_t slot, uint8_t *w, uint8_t *h) {
    (void)slot; (void)w; (void)h;
    return NULL;
}
static inline void doom_tick(void) {}
static inline bool doom_hid_frozen(uint8_t cmd) { (void)cmd; return false; }
// Never queried when doom is compiled out (doom_ctl is never set), but the
// update_displays filter references it unconditionally.
static inline bool doom_key_is_control(uint16_t keycode) { (void)keycode; return true; }
static inline bool doom_slave_viewport_live(void) { return false; }
static inline bool doom_slave_bottom_row_live(void) { return false; }
static inline bool doom_shim_mirror_engaged(void) { return false; }
static inline void doom_render_fire_key(void) {}
static inline void doom_render_use_key(void) {}
static inline void doom_render_esc_key(void) {}
static inline int  doom_status_face_render(uint8_t *buf1024) { (void)buf1024; return 0; }
static inline bool doom_status_scroll(void) { return true; }
static inline bool doom_rgb_indicators(void) { return true; }
static inline bool doom_rgb_override(void) { return false; }

#endif
