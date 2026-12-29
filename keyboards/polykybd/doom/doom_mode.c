// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Game-mode state machine for the Doom easter egg. Entering game mode borrows
// the 226,800 B `overlays[]` pool as game memory; leaving hands it back blank,
// as a fresh boot does, and the host re-pushes overlays
// (docs/archive/doom-feasibility.md "Challenge 2"). The master runs the game;
// the slave runs its own engine as a lockstep drone (doom_mirror.h), shows the
// automap, and keeps its outer columns as the ESC/weapon pad.
#include QMK_KEYBOARD_H

#include "doom_mode.h"
#include "polymod_core1_owner.h"
#include "doom_arena.h"
#include "doom_blit.h"
#include "doom_game.h"
#include "doom_mirror.h"
#include "doom_playpal_luma.h"

#include "lib/hid/hid_com.h"           // poly_mark_fresh_boot (host overlay-cache reset on exit)
#include "keys_com/keycode_helper.h"    // KC_IDDQD (the armed utilities-layer menu item)
#include "keys_com/layers.h"            // _UL (the egg menu position is utilities-layer-gated)
#include "lib/split_link/split_sync.h"        // sync_succeeded (mirror bridge sends)
#include "polymod_crc32.h"     // crc32_1byte (mirror message framing)
#include "transactions.h"      // USER_SYNC_OVERLAY_MAP_DATA (mirror rides it)

#include "lib/split_link/bridge_helper.h"
#include "lib/split_link/side.h"               // is_left_side() (HUD column selection)
#include "base/overlay.h"
#include "base/update.h"
#include "lib/drivers/fw_staging.h"
#include "polymod_core1.h"

#include "doomkeys.h"           // engine key codes (doom_translate_key)
#include "doom_weapon_icons.h"  // slave weapon-pad bitmaps (shareware sprites)
#include "keys_com/poly_keymap.h"

#ifdef POLYKYBD_DOOM

// Declared here: including doom/d_main.h would pull the engine headers into a
// QMK unit. pico/sem.h cannot be included either (ChibiOS also defines
// semaphore_t), so the frame semaphores are in qmk_shim.c.
#ifndef POLYKYBD_DOOM_PACK
extern void D_DoomMain(void);

// Linker symbols: pool base, end of the engine's zero-init statics (= arena
// base), pool end. Tiering: doom_arena.h.
extern uint8_t __doom_shared_base__[];
extern uint8_t __doom_shared_statics_end__[];
extern uint8_t __doom_shared_end__[];
#else
// DoomPack flavour (docs/design/doom-pack.md): the pool is base/overlay.c's
// array, and the statics/arena split comes from the pack header
// (doom_pack_arena_off()).
#define DOOM_POOL_BYTES ((uint32_t)NUM_OVERLAY_SLOTS * (72 * 40 / 8))
#endif

// The engine's view height (SCREENHEIGHT 200 - the 32 px vpatch status bar).
#define DOOM_VIEW_BUFFER_ROWS (DOOM_ARENA_FB_BYTES / 320)

// True when the engine runs on core1. False without a WHX: the fire demo runs.
static bool s_engine_running;

// Forward declaration for doom_engine_start's stack carve.
static uint8_t *s_fb;

static bool doom_whx_present(void) {
    // WHX is XIP-mapped at TINY_WAD_ADDR; magic "IWHX" (checked again in w_file_memory.c).
    const uint8_t *whx = (const uint8_t *)TINY_WAD_ADDR;
    return whx[0] == 'I' && whx[1] == 'W' && whx[2] == 'H' && whx[3] == 'X';
}

static void doom_core1_entry(void) {
    // Interrupts masked on core1, as in multicore_exec.c's core1_entry (the
    // Vector80/NMI hang). The semaphores wake via SEV/WFE, which PRIMASK does not block.
    __asm volatile("cpsid i" ::: "memory");
#ifdef POLYKYBD_DOOM_PACK
    doom_pack()->engine_main(); // never returns
#else
    D_DoomMain(); // never returns
#endif
    while (true) {}
}

// False when a flash holds core1 or is in progress; the caller backs out.
static bool doom_engine_start(void) {
    if (!doom_whx_present()) {
        printf("doom: no WHX at %p — running the fire demo instead\n", (void *)TINY_WAD_ADDR);
        s_engine_running = false;
        return true;
    }
#ifdef POLYKYBD_DOOM_PACK
    if (!doom_pack_loaded()) {
        // doom_session_start already refused and logged why.
        printf("doom: no usable engine pack — running the fire demo instead\n");
        s_engine_running = false;
        return true;
    }
#endif
    // Take core1 from the overlay-RLE service (idle in game mode) for the game,
    // with its stack at the tail of the pool.
    // ⚠️ Not while a flash holds core1 or is in progress. The pack signature
    // check is slow enough that the next doom-slot BEGIN can arrive during it
    // (rig, 2026-10-07: core1 faulted launched from the slot being erased).
    // core1_run() refuses while a hold is outstanding and its launch is bounded.
    if (fw_staging_fw_up_active()) {
        printf("doom: engine start refused — a flash is in progress\n");
        s_engine_running = false;
        return false;
    }
#ifdef POLYKYBD_DOOM_PACK
    // ⚠️ Casting to uint32_t* for a core1 stack pointer: an unaligned value
    // faults (qmk#258). These asserts prove alignment: the pool base is
    // 8-aligned by the ldscript and both offsets are multiples of 8 (AAPCS).
    // -Wcast-align does not cover the doom tree (excluded in rules.mk).
    _Static_assert(DOOM_POOL_BYTES % 8u == 0u,
                   "overlay pool size must keep the core1 stack 8-aligned");
    _Static_assert(DOOM_ARENA_STACK_BYTES % 8u == 0u,
                   "core1 stack size must keep its base 8-aligned (AAPCS)");
    uint32_t *stack_bottom = (uint32_t *)(s_fb + DOOM_POOL_BYTES - DOOM_ARENA_STACK_BYTES);
#else
    // uintptr_t: negative offsets from a zero-size linker symbol trip GCC's
    // array-bounds check.
    // ⚠️ Masked to 8: nothing else guarantees the alignment here; the stack base
    // inherits `.doom_shared`'s ALIGN (4 before #264 broke the AAPCS 8-byte
    // rule). Costs up to 4 bytes of the 4 KB stack.
    uintptr_t stack_top = ((uintptr_t)__doom_shared_end__ - DOOM_ARENA_STACK_BYTES)
                          & ~(uintptr_t)7u;
    uint32_t *stack_bottom = (uint32_t *)stack_top;
#endif
    if (!core1_run(doom_core1_entry, stack_bottom, DOOM_ARENA_STACK_BYTES)) {
        printf("doom: engine start refused — %s\n", core1_held() ? "core1 is held for a flash" : "core1 launch timed out");
        s_engine_running = false;
        return false;
    }
    s_engine_running = true;
    return true;
}

static void doom_engine_stop(void) {
    if (s_engine_running) {
        s_engine_running = false;
        // Kill the game mid-frame and hand core1 back to the overlay-RLE
        // service. The relaunch in core1_restore_service() is bounded and
        // retried (an unbounded one hung on exit). ⚠️ While a flash holds core1
        // it relaunches nothing (rig, 2026-10-07: a relaunch faulted on the
        // slot being erased); the last release restarts the service.
        const uint32_t t0   = timer_read32();
        const bool     ok   = core1_restore_service();
        const bool     held = core1_held();
        // The engine is gone. Every standalone vpatch decoder (ESC/label STCFN,
        // tall digits, menu tiles, face) gates on this; left stale, a render
        // after exit read zone tables in the zeroed pool and HardFaulted.
        // Clear it BEFORE the pool is handed back.
        doom_shim_progress = 0;
#ifdef POLYKYBD_DOOM_PACK
        // Back to the stub table: the pack's statics were in the pool, so
        // nothing may dispatch into it.
        doom_pack_unload();
#endif
        printf("doom: engine stopped, RLE core relaunch %s (%lu ms)\n",
               held ? "deferred to the last core1 release" : ok ? "ok" : "FAILED",
               (unsigned long)timer_elapsed32(t0));
    }
}

// ---------------------------------------------------------------------------
// Input: core0 (process_record) -> SPSC ring -> core1 (I_StartTic drains it
// into D_PostEvent via doom_pop_key_event). Entries: doom key | DOWN bit.
// ---------------------------------------------------------------------------

#define EVQ_LEN  32u // power of two
#define EVQ_DOWN 0x100u

static volatile uint16_t s_evq[EVQ_LEN];
static volatile uint8_t  s_evq_w, s_evq_r;

// QMK keycode -> doom key. W/S forward/back, A/D strafe (via ','/'.'), arrows
// turn/move, Ctrl fires, Space uses, Shift runs, Alt strafe-modifies. Other
// letters/digits reach the menus.
static uint16_t doom_translate_key(uint16_t kc) {
    switch (kc) {
        case KC_W:    return KEY_UPARROW;
        case KC_S:    return KEY_DOWNARROW;
        case KC_A:    return ',';
        case KC_D:    return '.';
        case KC_UP:   return KEY_UPARROW;
        case KC_DOWN: return KEY_DOWNARROW;
        case KC_LEFT: return KEY_LEFTARROW;
        case KC_RGHT: return KEY_RIGHTARROW;
        case KC_ENTER: return KEY_ENTER;
        case KC_ESC:  return KEY_ESCAPE;
        case KC_TAB:  return KEY_TAB;
        case KC_BSPC: return KEY_BACKSPACE;
        case KC_SPACE: return ' ';
        case KC_LCTL: case KC_RCTL: return KEY_RCTRL;
        case KC_LSFT: case KC_RSFT: return KEY_RSHIFT;
        case KC_LALT: case KC_RALT: return KEY_RALT;
        case KC_MINUS: return KEY_MINUS;
        case KC_EQUAL: return KEY_EQUALS;
        case KC_COMMA: return ',';
        case KC_DOT:   return '.';
        case KC_SLASH: return '/';
        default:
            if (kc >= KC_A && kc <= KC_Z) return (uint16_t)('a' + (kc - KC_A));
            if (kc >= KC_1 && kc <= KC_9) return (uint16_t)('1' + (kc - KC_1));
            if (kc == KC_0) return '0';
            return 0;
    }
}

// Keys the slave keeps lit as a control pad (poly_sync_t.doom_ctl). Narrower
// than doom_translate_key, which admits every letter/digit for menu typing.
// Weapons are selected on the pad's outer-column cells, not the number keys.
bool doom_key_is_control(uint16_t keycode) {
    switch (keycode) {
        case KC_W: case KC_A: case KC_S: case KC_D:
        case KC_UP: case KC_DOWN: case KC_LEFT: case KC_RGHT:
        case KC_ESC: case KC_ENTER: case KC_SPACE: case KC_TAB:
        case KC_LCTL: case KC_RCTL:
        case KC_LSFT: case KC_RSFT:
        case KC_LALT: case KC_RALT:
        case KC_Y: case KC_N:
            return true;
        default:
            return false;
    }
}

static void doom_push_key_event(uint16_t kc, bool pressed) {
    uint16_t key = doom_translate_key(kc);
    if (key == 0) {
        return;
    }
    uint8_t w = s_evq_w;
    if ((uint8_t)(w - s_evq_r) >= EVQ_LEN) {
        return; // full — drop (the game is stalled anyway)
    }
    s_evq[w % EVQ_LEN] = key | (pressed ? EVQ_DOWN : 0);
    __asm volatile("dmb" ::: "memory");
    s_evq_w = (uint8_t)(w + 1);
}

bool doom_pop_key_event(uint8_t *key, bool *pressed) {
    uint8_t r = s_evq_r;
    if (r == s_evq_w) {
        return false;
    }
    uint16_t e = s_evq[r % EVQ_LEN];
    __asm volatile("dmb" ::: "memory");
    s_evq_r = (uint8_t)(r + 1);
    *key     = (uint8_t)(e & 0xff);
    *pressed = (e & EVQ_DOWN) != 0;
    return true;
}

// Two-stage trigger: typing IDDQD (unmodified, master) only ARMS the egg, which
// shows "IDDQD" on the KC_IDDQD utilities-layer key; pressing that key starts
// the game. Typing the cheat swallows no keystrokes. Armed survives game exits
// and clears on power-off.
static const uint16_t TRIGGER_SEQ[]   = {KC_I, KC_D, KC_D, KC_Q, KC_D};
#define TRIGGER_LEN (sizeof(TRIGGER_SEQ) / sizeof(TRIGGER_SEQ[0]))
#define TRIGGER_TIMEOUT_MS 3000
// Exit: hold ESC this long while in game mode.
#define DOOM_EXIT_HOLD_MS 1500
// Frame pacing for the placeholder scene (~12 fps).
#define DOOM_FRAME_MS 80
// Attract screensaver: the demo runs for the window the idle pulse would have
// covered (fade end -> TURN_OFF suspend), then suspends like the pulse path.
//
// ⚠️ Computed at runtime: idle delay and turn-off are settings (HID cmd 40).
// get_turn_off_deadline_ms() keeps the deadline >= 1 s past the fade, but the
// values are unsigned (underflow = ~49-day window), so the guard stays.
//
// ⚠️ `spent` is the idle time at saver START (s_saver_entry_ms), not the
// current setting: both settings can change while the saver runs, and using
// the current idle delay ended the saver early (qmk#522).
static uint32_t s_saver_entry_ms;   // get_time_since_last_update() at saver entry

static uint32_t doom_saver_max_ms(void) {
    const uint32_t spent    = s_saver_entry_ms;
    const uint32_t deadline = get_turn_off_deadline_ms();
    return (spent < deadline) ? (deadline - spent) : 0u;
}

// poly_keymap.c's suspend path; the saver hands over to it to match the pulse's end state.

static bool     s_active;
static bool     s_screensaver;  // this session is the attract screensaver
static uint32_t s_saver_start;  // for the doom_saver_max_ms() deadline
static bool     s_egg_armed; // master-local; see the trigger comment above

// Screensaver anti-burn-in: the 5x4 block (bottom UI row dropped) moves every
// DOOM_SAVER_MOVE_MS, down 0/1 rows and 0..3 columns in from this half's outer
// edge. At inset 3 + row 1 its bottom row reaches the inner thumb key (upper
// rows have no panel there; see select_display_placed). Placement cycles
// deterministically (doom_saver_reroll); the halves run half a cycle apart.
#define DOOM_SAVER_MOVE_MS 15000
#define DOOM_SAVER_INSETS  4            // grid insets 0..3 (0 sweeps outer edge, 3 the inner thumb column)
#define DOOM_SAVER_STEPS   (2 * DOOM_SAVER_INSETS)  // 2 row offsets x 4 insets
static uint8_t  s_saver_row_off;    // 0 or 1
static uint8_t  s_saver_col_inset;  // 0..3 (grid columns slid inward; max 3 empty outer cols)
static uint32_t s_saver_move_at;
static uint8_t  s_saver_step;       // deterministic placement cursor

// Next placement, and blank the viewport so vacated keys do not keep a frame.
// Cycles through all 8 combinations so every reachable key, including both
// inner thumb keys, is covered (a random walk kept missing some). The halves
// start half a cycle apart.
static void doom_saver_reroll(void) {
    s_saver_row_off   = (uint8_t)(s_saver_step % 2u);            // 0 or 1
    s_saver_col_inset = (uint8_t)(s_saver_step / 2u);            // 0..4
    s_saver_step      = (uint8_t)((s_saver_step + 1u) % DOOM_SAVER_STEPS);
    s_saver_move_at   = timer_read32();
    doom_blit_blank_all();
}
static uint8_t  s_trigger_pos;
static uint32_t s_trigger_last;
static bool     s_esc_down;
static uint32_t s_esc_down_at;
static uint32_t s_last_frame;
static uint8_t *s_fb; // borrowed overlay pool; framebuffer = first 64,000 B

bool doom_mode_active(void) {
    return s_active;
}

bool doom_mode_screensaver(void) {
    return s_active && s_screensaver;
}

bool doom_egg_armed(void) {
    return s_egg_armed;
}

// The armed menu item is a matrix-POSITION alias: with DYNAMIC_KEYMAP the
// keymap is in EEPROM, so the compiled KC_IDDQD never reaches a provisioned
// keyboard. While armed on the utilities layer, the KC_NO at [1,5] left /
// [6,6] right is rewritten to KC_IDDQD for input and rendering. Master only.
uint16_t doom_egg_menu_keycode(uint16_t keycode, uint8_t row, uint8_t col) {
    if (keycode == KC_NO && s_egg_armed && is_usb_host_side() &&
        get_highest_layer(layer_state) == _UL &&
        ((row == 1 && col == 5) || (row == 6 && col == 6))) {
        return KC_IDDQD;
    }
    return keycode;
}

#ifdef POLYKYBD_DOOM_PACK
// Pack flavour: split from the loaded pack's header. 0 while unloaded, so the
// fire demo owns the pool from its base.
uint8_t *doom_arena_at(unsigned offset) {
    return s_active || s_fb ? s_fb + doom_pack_arena_off() + offset : NULL;
}

uint8_t *doom_arena_zone(int *size) {
    if (size) {
        *size = (int)(DOOM_POOL_BYTES - doom_pack_arena_off())
                - DOOM_ARENA_ZONE_OFF - DOOM_ARENA_STACK_BYTES;
    }
    return doom_arena_at(DOOM_ARENA_ZONE_OFF);
}
#else
uint8_t *doom_arena_at(unsigned offset) {
    return s_active || s_fb ? __doom_shared_statics_end__ + offset : NULL;
}

uint8_t *doom_arena_zone(int *size) {
    if (size) {
        *size = (int)(__doom_shared_end__ - __doom_shared_statics_end__)
                - DOOM_ARENA_ZONE_OFF - DOOM_ARENA_STACK_BYTES;
    }
    return doom_arena_at(DOOM_ARENA_ZONE_OFF);
}
#endif

uint8_t *doom_arena_framebuffer(void) {
    return doom_arena_at(DOOM_ARENA_FB_OFF);
}

static void doom_session_reset(void); // HUD + counters, defined by the HUD block
static void doom_mirror_session_reset(void); // master pump statics, mirror block
static void doom_rgb_session_reset(void);    // sound->RGB pulses (no-op sans RGB matrix)
static void doom_rgb_task(void);             // ditto, called every doom_tick on both halves

// Pool take + engine boot for the master's doom_enter and the slave's mirror.
// False when blocked (fw flash) or unviable; the caller retries or stays out.
static bool doom_session_start(enum doom_pack_entry entry) {
    // Never take the pool while the fw/font-pack stager owns the split link and flash.
    if (fw_staging_fw_up_active() || fw_staging_commit_pending()) {
        return false;
    }
    // The overlay pool becomes the game arena. The host re-sends overlays on
    // every app switch, so nothing is lost.
    s_fb = (uint8_t *)get_overlay_pool();
#ifdef POLYKYBD_DOOM_PACK
    // Zero the pool, then init the flashed pack: its crt0 re-runs (.data copy +
    // .bss zero in the pool), so every session starts from fresh statics. A
    // refused pack (already logged) leaves the stub table.
    memset(s_fb, 0, DOOM_POOL_BYTES);
    if (!doom_pack_load(s_fb, DOOM_POOL_BYTES, entry)) {
        // No valid pack: refuse the session. doom_screensaver_start() returns
        // false so the idle pipeline uses the next style, and the menu item is a
        // no-op. No fallback to the fire demo: it should show the real engine.
        s_fb = NULL;
        return false;
    }
#else
    // Zero the shared block: .doom_shared is not crt0-zeroed and holds the
    // engine's zero-init statics and the mirror mailbox.
    memset(__doom_shared_base__, 0, (size_t)(__doom_shared_end__ - __doom_shared_base__));
#endif
    // Refuse if the engine statics leave the zone unviable (the link only
    // guards the 226,800 B total).
    int zone_size = 0;
    (void)doom_arena_zone(&zone_size);
    if (zone_size < 40 * 1024) {
        printf("doom: zone too small (%d) — engine statics have outgrown the pool\n", zone_size);
        s_fb = NULL;
        return false;
    }
    doom_fire_init(doom_arena_framebuffer());
    s_evq_w = s_evq_r = 0;
    doom_session_reset();        // fresh HUD + frame/stats counters per entry
    doom_mirror_session_reset(); // fresh mirror-pump handshakes per entry
    doom_shim_set_role(is_usb_host_side());
    if (!doom_engine_start()) {
        // A flash started during the load: hand the pool back and report blocked.
#ifdef POLYKYBD_DOOM_PACK
        doom_pack_unload();
#endif
        s_fb = NULL;
        return false;
    }
    return true;
}

static void doom_exit(void); // defined below; doom_screensaver_stop tears down early

static bool doom_begin(bool screensaver) {
    // The screensaver runs unattended, so an unsigned pack is refused rather
    // than prompted (doom_pack_gate.h).
    const enum doom_pack_entry entry =
        screensaver ? DOOM_PACK_ENTRY_AUTOMATIC : DOOM_PACK_ENTRY_INTERACTIVE;
    if (s_active || !doom_session_start(entry)) {
        return false;
    }
    // Release anything still registered host-side; events are swallowed from here.
    clear_keyboard();

    s_active      = true;
    s_screensaver = screensaver;
    s_saver_start = timer_read32();
    s_saver_entry_ms = get_time_since_last_update();   // before update_performed()
    s_esc_down    = false;
    s_last_frame  = 0;
    update_performed();
    doom_blit_blank_all();
    if (screensaver) {
        // Phase the halves half a cycle apart, then pick the first placement.
        s_saver_step = is_left_side() ? 0 : (DOOM_SAVER_STEPS / 2);
        doom_saver_reroll();
    }
    return true;
}

static void doom_enter(void) {
    (void)doom_begin(false);
}

bool doom_screensaver_start(void) {
    if (!is_usb_host_side()) {
        return false; // the idle pipeline is master-only; so is the session
    }
    if (!doom_begin(true)) {
        return false;
    }
    printf("doom: attract screensaver up\n");
    return true;
}

void doom_screensaver_stop(void) {
    if (s_active && s_screensaver) {
        printf("doom: screensaver stopped (suspend)\n");
        doom_exit();
    }
}

static void doom_exit(void) {
    // Breadcrumbs around every teardown stage, to locate a stalled stage.
    printf("doom: exit begin\n");
    s_active      = false;
    s_screensaver = false;
    // Drop the synced pad flag NOW: housekeeping refreshes it only at the end
    // of its pass, and the repaint below would otherwise draw pad chrome (STCFN
    // ESC corner) against the torn-down engine.
    access_local_state()->doom_ctl = 0;
    access_local_state()->doom_rgb = 0; // lights out with the same sync
    doom_engine_stop();
#ifdef POLYKYBD_DOOM_PACK
    // Also covers the fire demo (pack loaded, engine never launched).
    doom_pack_unload();
#endif
    s_fb = NULL;
    // Hand the pool back as a fresh boot leaves it: blank, no usage bits, identity map.
    reset_overlay_pool();
    clear_display_has_overlay();
    reset_display_to_pool();
    reset_fragment_context();
    // Re-raise the GET_ID fresh-boot marker so the next reconnect probe (~1 s)
    // resets the host MRU cache and re-pushes overlays. Without it the keycaps
    // stay blank until an app switch. Harmless on the slave.
    poly_mark_fresh_boot();
    update_performed();
    // The blitter drew untracked full-window frames: force a full repaint.
    // Same as doom_slave_stop().
    doom_blit_invalidate_windows();
    request_disp_refresh();
    printf("doom: exit done\n");
}

// Position alias map (global matrix coords): the top outer corner is ESC; the
// outer two columns are the weapon pad (inner col rows 0-3 = slots 1-4, outer
// col rows 1-3 = slots 5-7). Outer/inner: left cols 0/1, right cols 7/6
// (see split72.c invert_display).
uint16_t doom_pad_keycode(uint8_t row, uint8_t col) {
#if defined(KEYBOARD_polykybd_split72)
    const bool    right = row >= MATRIX_ROWS_PER_SIDE;
    const uint8_t r     = right ? (uint8_t)(row - MATRIX_ROWS_PER_SIDE) : row;
    if (r > 3) {
        return KC_NO; // thumb row: viewport bottom, no aliases
    }
    const uint8_t outer = right ? 7 : 0;
    const uint8_t inner = right ? 6 : 1;
    if (col == outer) {
        return (r == 0) ? KC_ESC : (uint16_t)(KC_1 + 4 + (r - 1)); // slots 5-7
    }
    if (col == inner) {
        return (uint16_t)(KC_1 + r); // slots 1-4
    }
#else
    (void)row; (void)col;
#endif
    return KC_NO;
}

// Fixed positional control layout, the same on every base layer, so nothing
// is restored on exit. Slave bottom row: cursor cluster on its outer four keys
// (LEFT/UP/DOWN/RIGHT), big thumb = USE, inner bottom = ENTER. Master: fire/
// run/strafe/use/map on the Ctrl/Shift/Alt/Space/Tab positions. Mirrored for a
// right master: fire on its bottom outer key, where the reticle renders.
// KC_NO = keymap keycode passes through (menu typing, cheats).
uint16_t doom_ctl_keycode(uint8_t row, uint8_t col) {
#if defined(KEYBOARD_polykybd_split72)
    const bool    row_right   = row >= MATRIX_ROWS_PER_SIDE;
    const uint8_t r           = row_right ? (uint8_t)(row - MATRIX_ROWS_PER_SIDE) : row;
    // Valid on either half: master = USB side.
    const bool    master_left = is_usb_host_side() == is_left_side();
    const bool    on_slave    = row_right == master_left;
    const bool    bottom      = r == MATRIX_ROWS_PER_SIDE - 1;
    if (on_slave) {
        if (!bottom) {
            return KC_NO; // rows 0-3: ESC corner + weapon pad (doom_pad_keycode)
        }
        if (row_right) { // right-half slave (the tested master-left setup)
            switch (col) {
                case 1: return KC_ENTER;
                case 3: return KC_SPACE; // big thumb key: use/open
                case 4: return KC_LEFT;
                case 5: return KC_UP;
                case 6: return KC_DOWN;
                case 7: return KC_RIGHT;
            }
        } else {         // left-half slave (mirror), same reading order
            switch (col) {
                case 0: return KC_LEFT;
                case 1: return KC_UP;
                case 2: return KC_DOWN;
                case 3: return KC_RIGHT;
                case 4: return KC_SPACE; // big thumb key: use/open
                case 6: return KC_ENTER;
            }
        }
        return KC_NO;
    }
    if (!row_right) { // left-half master
        if (col == 0) {
            switch (r) {
                case 1: return KC_TAB;  // automap
                case 3: return KC_LSFT; // run
                case 4: return KC_LCTL; // fire (the reticle key)
            }
        } else if (bottom) {
            switch (col) {
                case 2: return KC_LALT;  // strafe
                case 4: return KC_SPACE; // use/open
                case 6: return KC_ENTER;
            }
        }
    } else {          // right-half master (mirror)
        if (bottom) {
            switch (col) {
                case 1: return KC_ENTER;
                case 3: return KC_SPACE; // use/open
                case 7: return KC_LCTL;  // fire (HUD-column bottom = reticle)
            }
        } else if (col == 7) {
            switch (r) {
                case 1: return KC_TAB;  // automap
                case 3: return KC_RSFT; // run
            }
        }
    }
#else
    (void)row; (void)col;
#endif
    return KC_NO;
}

bool doom_weapon_state(uint8_t *owned_mask, uint8_t *ready_slot) {
    return s_engine_running && doom_shim_weapon_state(owned_mask, ready_slot);
}

const uint8_t *doom_weapon_icon(uint8_t slot, uint8_t *w, uint8_t *h) {
    if (slot >= 8 || !DOOM_WPN_ICONS[slot].bmp) {
        return NULL;
    }
    *w = DOOM_WPN_ICONS[slot].w;
    *h = DOOM_WPN_ICONS[slot].h;
    return DOOM_WPN_ICONS[slot].bmp;
}

bool doom_process_record(uint16_t keycode, bool pressed, uint8_t row, uint8_t col) {
    if (!s_active) {
        // The armed menu item: starts the game once IDDQD was typed, inert and
        // blank before. Position alias first (see doom_egg_menu_keycode).
        // Both edges are always swallowed; it is never a real HID key.
        keycode = doom_egg_menu_keycode(keycode, row, col);
        if (keycode == KC_IDDQD) {
            if (pressed && s_egg_armed && is_usb_host_side()) {
                doom_enter();
            }
            return true;
        }
        // Trigger matcher, master only.
        if (!pressed || !is_usb_host_side()) {
            return false;
        }
        if (s_trigger_pos > 0 && timer_elapsed32(s_trigger_last) > TRIGGER_TIMEOUT_MS) {
            s_trigger_pos = 0;
        }
        if (keycode == TRIGGER_SEQ[s_trigger_pos]) {
            s_trigger_last = timer_read32();
            if (++s_trigger_pos == TRIGGER_LEN) {
                s_trigger_pos = 0;
                if (!s_egg_armed) {
                    s_egg_armed = true;
                    printf("doom: armed — IDDQD is now on the utilities layer\n");
                    request_disp_refresh(); // in case that layer is showing
                }
                // Not swallowed: the host receives the full word.
            }
        } else {
            // restart, allowing the mismatch to begin a new sequence (I-I-D…)
            s_trigger_pos = (keycode == TRIGGER_SEQ[0]) ? 1 : 0;
            s_trigger_last = timer_read32();
        }
        return false;
    }

    // Screensaver: the first key press dismisses it and PASSES THROUGH, like
    // the idle pulse's wake key. doom_exit() restores legends and re-arms the
    // idle timer; returning false lets display_wakeup() handle the wake.
    if (s_screensaver) {
        if (pressed) {
            printf("doom: screensaver dismissed\n");
            doom_exit();
        }
        return false;
    }

    // Game mode: swallow EVERYTHING. Position aliases first: the top outer
    // corners are ESC on both halves, and the slave pad cells select weapons.
    // The master's outer column has the vitals HUD, so it is not aliased.
    uint16_t pad     = doom_pad_keycode(row, col);
    bool     aliased = false;
    if (pad == KC_ESC) {
        keycode = KC_ESC;
    } else if (pad != KC_NO) {
        const bool from_slave = (row >= MATRIX_ROWS_PER_SIDE) == is_left_side();
        if (from_slave) {
            keycode = pad;
            aliased = true;
        }
    }
    // Fixed positional controls; never overlaps the pad aliases above.
    if (!aliased && pad != KC_ESC) {
        const uint16_t ctl = doom_ctl_keycode(row, col);
        if (ctl != KC_NO) {
            keycode = ctl;
        }
    }
    // ESC held long enough exits (checked in doom_tick); a tap reaches the game menu.
    if (keycode == KC_ESC) {
        s_esc_down    = pressed;
        s_esc_down_at = timer_read32();
    }
    if (s_engine_running) {
        // Number keys do not switch weapons; the slave pad cells do.
        if (!aliased && keycode >= KC_1 && keycode <= KC_7) {
            return true;
        }
        doom_push_key_event(keycode, pressed);
    }
    return true;
}

// Outer-column keycap HUD: player vitals on the outermost display column
// (left col 0, right col 6), rows 0-2, label over value. Redraws only on
// change and is throttled so ammo churn does not monopolise the display SPI
// (the status OLED logged "offset command failed" bursts). Blanks once when
// leaving a level.
#define DOOM_HUD_MIN_REDRAW_MS 300

static uint8_t doom_hud_disp_col(void) {
    return is_left_side() ? 0 : 6;
}

// Value as UTF-32 digits ('-' = weapon with no ammo type, fist/chainsaw).
static void doom_hud_format(uint32_t *out, int v) {
    unsigned n = 0;
    if (v < 0) {
        out[n++] = '-';
    } else {
        if (v > 999) {
            v = 999;
        }
        char d[4];
        int  len = 0;
        do {
            d[len++] = (char)('0' + (v % 10));
            v /= 10;
        } while (v);
        while (len) {
            out[n++] = (uint32_t)d[--len];
        }
    }
    out[n] = 0;
}

// File scope so doom_enter() can reset it; function statics leaked into re-entries.
static int      s_hud_hp, s_hud_ar, s_hud_am;
static bool     s_hud_shown;
static bool     s_hud_esc_drawn;
static uint32_t s_hud_drawn_at;
static uint32_t s_frames, s_hb_at, s_stats_at;

static void doom_session_reset(void) {
    s_hud_hp = s_hud_ar = s_hud_am = -9999;
    s_hud_shown     = false;
    s_hud_esc_drawn = false;
    s_hud_drawn_at  = 0;
    s_frames = s_hb_at = s_stats_at = 0;
    doom_rgb_session_reset();
}

static void doom_hud_tick(void) {
        // The exit hint owns the corner key all session; the alias makes it ESC.
    if (!s_hud_esc_drawn) {
        s_hud_esc_drawn = true;
        doom_blit_esc_key(0, doom_hud_disp_col());
        // Fire hint on the bottom outer key. ⚠️ The right half's BOTTOM row keeps
        // raw matrix columns (invert_display shifts rows 5-8 only), so its
        // outermost bottom display is col 7, not the HUD col 6.
        doom_blit_fire_key(MATRIX_ROWS_PER_SIDE - 1, is_left_side() ? 0 : 7);
    }
    int hp, ar, am;
    if (!doom_shim_hud_stats(&hp, &ar, &am)) {
        if (s_hud_shown) {
            s_hud_shown = false;
            s_hud_hp = s_hud_ar = s_hud_am = -9999;
            for (uint8_t r = 1; r <= 3; ++r) {
                doom_blit_blank_key(r, doom_hud_disp_col());
            }
        }
        return;
    }
    if (hp == s_hud_hp && ar == s_hud_ar && am == s_hud_am && s_hud_shown) {
        return;
    }
    if (s_hud_shown && timer_elapsed32(s_hud_drawn_at) < DOOM_HUD_MIN_REDRAW_MS) {
        return; // fresh values picked up on a later frame
    }
    s_hud_drawn_at = timer_read32();
    uint32_t value[8];
    // Values in the game's tall red status-bar digits; font digits only if the decode fails.
    if (hp != s_hud_hp || !s_hud_shown) {
        s_hud_hp = hp;
        if (!doom_blit_stat_num_key(1, doom_hud_disp_col(), U"Health", hp, DOOM_PLAYPAL_LUMA)) {
            doom_hud_format(value, hp);
            doom_blit_stat_key(1, doom_hud_disp_col(), U"Health", value);
        }
    }
    if (ar != s_hud_ar || !s_hud_shown) {
        s_hud_ar = ar;
        if (!doom_blit_stat_num_key(2, doom_hud_disp_col(), U"Armor", ar, DOOM_PLAYPAL_LUMA)) {
            doom_hud_format(value, ar);
            doom_blit_stat_key(2, doom_hud_disp_col(), U"Armor", value);
        }
    }
    if (am != s_hud_am || !s_hud_shown) {
        s_hud_am = am;
        if (!doom_blit_stat_num_key(3, doom_hud_disp_col(), U"Ammo", am, DOOM_PLAYPAL_LUMA)) {
            doom_hud_format(value, am);
            doom_blit_stat_key(3, doom_hud_disp_col(), U"Ammo", value);
        }
    }
    s_hud_shown = true;
}

// Viewport luma with a mild contrast gain (1.125x, saturating around mid-grey)
// for the master's 3D view only. Menus, the slave automap and HUD draws use
// the plain PLAYPAL table. 1.25x lost too much shadow detail: DOOM's palette is
// mostly below mid-grey. Built lazily, 256 B .bss.
#define DOOM_VIEW_CONTRAST_NUM 9
#define DOOM_VIEW_CONTRAST_DEN 8
static const uint8_t *doom_view_luma(void) {
    static uint8_t lut[256];
    static bool    built;
    if (!built) {
        for (int i = 0; i < 256; ++i) {
            const int v = 128 + (((int)DOOM_PLAYPAL_LUMA[i] - 128) * DOOM_VIEW_CONTRAST_NUM) / DOOM_VIEW_CONTRAST_DEN;
            lut[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        built = true;
    }
    return lut;
}

// Frame consume + diagnostics; each half pumps its own engine's frames.
static void doom_frame_pump(bool with_hud) {
    if (s_engine_running) {
        // The game blocks on display_frame_freed once a full frame ahead, so
        // the blit pace is the game's frame pace. Single view buffer: tearing accepted.
        if (doom_shim_take_frame()) {
            // Screensaver: drop the bottom canvas row and place the 5x4 block
            // at the anti-burn-in offset. Game mode: full 5x5, no offset.
            doom_blit_frame_engine(doom_view_luma(), s_screensaver, false,
                                   s_screensaver ? s_saver_row_off : 0,
                                   s_screensaver ? (int8_t)s_saver_col_inset : -1);
            doom_shim_release_frame();
            if (with_hud) {
                doom_hud_tick();
            }
            if (s_frames++ == 0) {
                printf("doom: first frame on the keycaps\n");
            }
        } else if (s_frames == 0) {
            // Boot heartbeat until the first frame arrives.
            if (s_hb_at == 0) {
                s_hb_at = timer_read32();
            } else if (timer_elapsed32(s_hb_at) > 2000) {
                s_hb_at = timer_read32();
                printf("doom: waiting for first frame (core1 progress=%u)\n", doom_shim_progress);
            }
        }
        // Periodic vitals: frames = blit pace (core0), gametic = simulation
        // (core1), vt = 3 DOUBLE in-level / 4 SINGLE full-screen / 5 WIPE.
        if (s_stats_at == 0) {
            s_stats_at = timer_read32();
        } else if (timer_elapsed32(s_stats_at) > 5000) {
            s_stats_at = timer_read32();
            printf("doom: stats frames=%lu gametic=%d vt=%u progress=%u\n",
                   (unsigned long)s_frames, doom_shim_gametic(),
                   doom_shim_video_type(), doom_shim_progress);
        }
        return;
    }

    // No WHX: fire demo.
    if (timer_elapsed32(s_last_frame) < DOOM_FRAME_MS) {
        return;
    }
    s_last_frame = timer_read32();
    doom_fire_step(doom_arena_framebuffer());
    doom_blit_frame(doom_arena_framebuffer(), DOOM_FB_HEIGHT, doom_fire_luma());
}

// ---------------------------------------------------------------------------
// Slave lockstep mirror (doom_mirror.h): master core0 sends the shim's TX ring
// and control outbox over the split bridge; the slave boots its engine on the
// synced doom_ctl flag and blits the drone's automap.
// ---------------------------------------------------------------------------

static uint32_t s_mir_ctl_seq_sent;      // last ctl_out_seq delivered to the slave
static uint32_t s_mir_backoff_at;        // bridge-failure send backoff
static bool     s_mir_dead_reported;     // tx_overflow logged + BREAK sent
static int      s_mir_menu_count;        // last menu snapshot delivered
static int      s_mir_menu_item_on;
static uint16_t s_mir_menu_items[DOOM_MIRROR_MENU_MAX_ITEMS];
// Self-healing START: each mirror ack carries the slave's engagement
// (SYNC_ACK_SIG = drone up). While a START is outstanding and the slave is not
// engaged, the master re-offers it; re-applying is idempotent.
static doom_mirror_msg_t s_mir_start_msg;      // last START sent, for re-offers
static bool     s_mir_start_outstanding;
static uint32_t s_mir_start_sent_at;
static bool     s_mir_slave_engaged;           // last acked engagement state
#define DOOM_MIRROR_START_REOFFER_MS 1500u

// Slave fire-flash timing (the timing-saga note): the slave flashes on its own
// drone's sound edges with no hold; the master delays its edges by DOOM_RGB_MASTER_FIRE_LAG_MS,
// because the drone's tics only run when a display frame turns (~0.1 s late).
// Do not retry: (1) flashing on BT_ATTACK receipt — weapons have a windup, so
// it led by 100-200 ms depending on the weapon; (2) a hold on the drone's
// edges — the drone never leads, so a hold only widens the gap.

static void doom_mirror_session_reset(void) {
    s_mir_ctl_seq_sent  = 0;
    s_mir_backoff_at    = 0;
    s_mir_dead_reported = false;
    s_mir_menu_count    = 0;
    s_mir_menu_item_on  = 0;
    memset(s_mir_menu_items, 0, sizeof(s_mir_menu_items));
    memset(&s_mir_start_msg, 0, sizeof(s_mir_start_msg));
    s_mir_start_outstanding = false;
    s_mir_start_sent_at     = 0;
    s_mir_slave_engaged     = false;
}

// The transaction table is full (32 ids), so mirror messages share
// USER_SYNC_OVERLAY_MAP_DATA, told apart by size (72 B vs 68 B map chunks /
// 37 B MRU snapshots). The overlay-map commands are frozen in game mode.
static bool doom_mirror_send(doom_mirror_msg_t *msg, uint8_t retries) {
    msg->crc32 = crc32_1byte(((uint8_t *)msg) + 4, sizeof(*msg) - 4, 0);
    const uint8_t ack = send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, msg, sizeof(*msg), retries);
    if (sync_succeeded(ack)) {
        // The ack byte carries the slave's mirror status (SYNC_ACK_SIG = drone
        // engaged). Log transitions; the slave's console is unreachable.
        const bool engaged = ack == SYNC_ACK_SIG;
        if (engaged != s_mir_slave_engaged) {
            s_mir_slave_engaged = engaged;
            printf("doom: slave mirror %s\n", engaged ? "engaged" : "not engaged");
            if (engaged) {
                s_mir_start_outstanding = false; // delivered — stop re-offering
            }
        }
        s_mir_backoff_at = 0;
        return true;
    }
    s_mir_backoff_at = timer_read32();
    return false;
}

// Master core0, once per housekeeping pass: at most ONE bridge transaction,
// control channel (START/BREAK, latest wins) first, then up to 7 ticcmds.
// tx_r advances only on a confirmed send, so few retries and a short backoff
// keep a dead bridge from stalling the main loop.
static void doom_mirror_master_pump(void) {
    if (!s_engine_running) {
        return;
    }
    doom_mirror_t *m = (doom_mirror_t *)doom_arena_at(DOOM_ARENA_MIRROR_OFF);
    if (!m) {
        return;
    }
    if (s_mir_backoff_at && timer_elapsed32(s_mir_backoff_at) < 250) {
        return;
    }
    doom_mirror_msg_t msg;
    const uint32_t seq = m->ctl_out_seq;
    if (seq != s_mir_ctl_seq_sent) {
        memset(&msg, 0, sizeof(msg));
        __asm volatile("dmb" ::: "memory");
        msg.kind  = m->ctl_out_kind;
        msg.tic   = m->ctl_out_tic;
        msg.skill = m->ctl_out_skill;
        msg.epi   = m->ctl_out_epi;
        msg.map   = m->ctl_out_map;
        __asm volatile("dmb" ::: "memory");
        if (m->ctl_out_seq != seq) {
            return; // core1 superseded it mid-read; send the newer one next pass
        }
        if (doom_mirror_send(&msg, 3)) {
            s_mir_ctl_seq_sent = seq;
            printf("doom: mirror ctl %u sent (tic=%lu)\n", msg.kind, (unsigned long)msg.tic);
            if (msg.kind == DOOM_MIRROR_MSG_START) {
                s_mir_start_msg         = msg;
                s_mir_start_outstanding = true;
                s_mir_start_sent_at     = timer_read32();
            } else {
                s_mir_start_outstanding = false; // BREAK supersedes any START
            }
        }
        return;
    }
    if (m->tx_overflow) {
        // The ring outlived the bridge (~2 s): lockstep is lost for this
        // session. One best-effort BREAK drops the slave to its pad.
        if (!s_mir_dead_reported) {
            s_mir_dead_reported = true;
            printf("doom: mirror tx overflow — mirror off for this session\n");
            memset(&msg, 0, sizeof(msg));
            msg.kind = DOOM_MIRROR_MSG_BREAK;
            (void)doom_mirror_send(&msg, 3);
        }
        return;
    }
    // Self-healing START: re-offer while the slave acks "not engaged".
    if (s_mir_start_outstanding && !s_mir_slave_engaged &&
        timer_elapsed32(s_mir_start_sent_at) > DOOM_MIRROR_START_REOFFER_MS) {
        s_mir_start_sent_at = timer_read32();
        printf("doom: re-offering mirror START (tic=%lu)\n",
               (unsigned long)s_mir_start_msg.tic);
        (void)doom_mirror_send(&s_mir_start_msg, 2);
        return;
    }
    // Menu mirror: send the menu snapshot when it changes. Changes are rare
    // next to the tic stream, so this never starves TICs.
    {
        uint16_t items[DOOM_MIRROR_MENU_MAX_ITEMS] = {0};
        int      item_on = 0;
        const int n = doom_shim_menu_snapshot(items, DOOM_MIRROR_MENU_MAX_ITEMS, &item_on);
        if (n != s_mir_menu_count || item_on != s_mir_menu_item_on ||
            (n > 0 && memcmp(items, s_mir_menu_items, sizeof(items)) != 0)) {
            memset(&msg, 0, sizeof(msg));
            msg.kind  = DOOM_MIRROR_MSG_MENU;
            msg.count = (uint8_t)n;
            msg.skill = (uint8_t)item_on;
            memcpy(msg.cmds, items, sizeof(items));
            if (doom_mirror_send(&msg, 2)) {
                s_mir_menu_count   = n;
                s_mir_menu_item_on = item_on;
                memcpy(s_mir_menu_items, items, sizeof(items));
            }
            return;
        }
    }
    const uint32_t r = m->tx_r;
    const uint32_t pending = m->tx_w - r;
    if (!pending) {
        return;
    }
    uint8_t k = pending > DOOM_MIRROR_MSG_MAX_CMDS ? DOOM_MIRROR_MSG_MAX_CMDS : (uint8_t)pending;
    memset(&msg, 0, sizeof(msg));
    msg.kind  = DOOM_MIRROR_MSG_TIC;
    msg.count = k;
    msg.tic   = r;
    for (uint8_t i = 0; i < k; ++i) {
        memcpy(msg.cmds[i], m->tx_cmds[(r + i) % DOOM_MIRROR_TX_LEN], DOOM_MIRROR_CMD_BYTES);
    }
    if (doom_mirror_send(&msg, 2)) {
        m->tx_r = r + k;
    }
}

// Slave game mode, driven by the synced doom_ctl flag: a rising edge boots this
// half's engine, a falling edge tears it down. The engine idles unseen through
// attract/menu (frames dropped); a mirrored START makes it a lockstep drone
// and the blitter shows the automap.
static bool     s_slave;        // mirror session up (pool + engine)
static bool     s_slave_blit;   // viewport currently owned by the blitter
static bool     s_slave_blit_bottom; // ...including the bottom row (attract only)
static uint32_t s_slave_tab_at; // automap re-toggle throttle
static bool     s_slave_menu;   // readable menu mirror currently shown
static uint32_t s_slave_menu_seq;   // last rendered snapshot seq
static uint32_t s_slave_skull_at;   // skull blink timer
static bool     s_slave_skull_alt;  // which skull frame is up

static void doom_slave_stop(void) {
    s_slave      = false;
    s_slave_blit = false;
    s_slave_blit_bottom = false;
    s_slave_menu = false;
    doom_engine_stop();
#ifdef POLYKYBD_DOOM_PACK
    doom_pack_unload(); // as in doom_exit — nothing may dispatch into the dead pack
#endif
    s_fb = NULL;
    // Same pool hand-back as doom_exit.
    reset_overlay_pool();
    clear_display_has_overlay();
    reset_display_to_pool();
    reset_fragment_context();
    // The slave never sets s_disp_render_active false (doom_mode_active() is
    // master-only), so update_displays() does not invalidate here. Force it, or
    // the repaint streams a stale sub-rectangle over the blitted panels.
    doom_blit_invalidate_windows();
    request_disp_refresh();
}

static void doom_slave_tick(void) {
    const bool want = get_local_state()->doom_ctl != 0;
    if (want && !s_slave) {
        // Without game data this half stays a control pad (flash the WHX like the master, README.md).
        if (!doom_whx_present() || !doom_session_start(DOOM_PACK_ENTRY_AUTOMATIC)) {
            return; // blocked (fw flash) -> retried while doom_ctl stays set
        }
        s_slave       = true;
        s_slave_blit  = false;
        s_slave_menu  = false;
        s_slave_tab_at = 0;
        printf("doom: slave mirror engine up\n");
        return;
    }
    if (!want) {
        if (s_slave) {
            doom_slave_stop();
        }
        return;
    }
    if (!s_engine_running) {
        return;
    }
    // The menu mirror outranks the attract/map blit but leaves the bottom row
    // to the pad (Enter/Space legends).
    doom_mirror_t *mbox = (doom_mirror_t *)doom_arena_at(DOOM_ARENA_MIRROR_OFF);
    const bool menu = mbox && mbox->menu_in_count > 0;
    const bool live = menu || doom_shim_slave_view_live();
    // Attract fills the whole 5x5; the map leaves the bottom row to the pad legends.
    const bool bottom = live && !menu && doom_shim_attract_active();
    if (bottom != s_slave_blit_bottom) {
        const bool fell = s_slave_blit_bottom && !bottom;
        s_slave_blit_bottom = bottom;
        if (fell && live) {
            // Bottom row was blitted untracked: force a full-window repaint, or
            // DOOM pixels stay on those keys.
            doom_blit_invalidate_windows();
            request_disp_refresh(); // attract -> map/menu: thumb legends return
        }
    }
    if (live != s_slave_blit) {
        s_slave_blit = live;
        if (!live) {
            // Invalidate the stale per-panel windows before the legend repaint.
            doom_blit_invalidate_windows();
            request_disp_refresh(); // hand the viewport back to the pad legends
        }
    }
    if (menu) {
        if (!s_slave_menu || mbox->menu_in_seq != s_slave_menu_seq) {
            s_slave_menu     = true;
            s_slave_menu_seq = mbox->menu_in_seq;
            s_slave_skull_at = timer_read32();
            doom_blit_menu(DOOM_PLAYPAL_LUMA, s_slave_skull_alt, true);
        } else if (timer_elapsed32(s_slave_skull_at) > 250) {
            // Local skull blink: the master's whichSkull is not mirrored.
            s_slave_skull_at  = timer_read32();
            s_slave_skull_alt = !s_slave_skull_alt;
            doom_blit_menu(DOOM_PLAYPAL_LUMA, s_slave_skull_alt, false);
        }
    } else {
        s_slave_menu = false;
    }
    // Screensaver (doom_ctl == 2): drop the bottom row and move the block like the master.
    const bool saver = get_local_state()->doom_ctl == 2;
    if (saver && (s_saver_move_at == 0 || timer_elapsed32(s_saver_move_at) > DOOM_SAVER_MOVE_MS)) {
        doom_saver_reroll();
    }
    // Consume frames even when not blitting, or the engine blocks and never sees a START.
    if (doom_shim_take_frame()) {
        if (s_slave_blit && !menu) {
            doom_blit_frame_engine(DOOM_PLAYPAL_LUMA,
                                   saver ? true : !s_slave_blit_bottom,
                                   doom_shim_drone_map_live(),
                                   saver ? s_saver_row_off : 0,
                                   saver ? (int8_t)s_saver_col_inset : -1);
        }
        doom_shim_release_frame();
        s_frames++;
    }
    // AM_Stop() runs on every level exit: re-toggle the automap.
    if (doom_shim_slave_wants_map_key() && timer_elapsed32(s_slave_tab_at) > 500) {
        s_slave_tab_at = timer_read32();
        doom_push_key_event(KC_TAB, true);
        doom_push_key_event(KC_TAB, false);
    }
    // Periodic vitals, as on the master.
    if (s_stats_at == 0) {
        s_stats_at = timer_read32();
    } else if (timer_elapsed32(s_stats_at) > 5000) {
        s_stats_at = timer_read32();
        printf("doom: slave stats frames=%lu gametic=%d live=%u vt=%u\n",
               (unsigned long)s_frames, doom_shim_gametic(),
               (unsigned)s_slave_blit, doom_shim_video_type());
    }
}

bool doom_slave_viewport_live(void) {
    return s_slave_blit;
}

bool doom_slave_bottom_row_live(void) {
    return s_slave_blit_bottom;
}

// ---------------------------------------------------------------------------
// Status OLED: the doomguy face while the master plays, and the logo's
// hardware scroll only in the attract phase.
// ---------------------------------------------------------------------------

static int s_face_drawn = -1;

int doom_status_face_render(uint8_t *buf1024) {
    // Master only; the slave keeps the logo.
    if (!s_active || !s_engine_running) {
        s_face_drawn = -1;
        return 0;
    }
    const int idx = doom_shim_face_index();
    if (idx < 0) {
        s_face_drawn = -1;
        return 0;
    }
    if (idx == s_face_drawn) {
        return 1; // the panel already shows this face
    }
    if (!doom_shim_face_oled(buf1024, DOOM_PLAYPAL_LUMA)) {
        s_face_drawn = -1;
        return 0;
    }
    s_face_drawn = idx;
    return 2;
}

bool doom_status_scroll(void) {
    if ((s_active || s_slave) && s_engine_running) {
        return doom_shim_attract_active();
    }
    // Game mode without an engine on this half: always-scrolling logo.
    return true;
}

// ---------------------------------------------------------------------------
// Sound -> RGB matrix: the master edge-detects the shim's sound counters into
// the synced doom_rgb byte (layout: state.h); both halves render it in
// rgb_matrix_indicators_kb. Yellow flash on player fire, blue on world sounds
// (suppressed during fire so they never blend green), red base growing with
// lost health. Peaks stay well under half drive.
// ---------------------------------------------------------------------------
#ifdef RGB_MATRIX_ENABLE

#define DOOM_RGB_FLASH_MS 180u
// Master fire-edge delay to match the slave's render lag (see the fire-flash
// timing note above doom_mirror_session_reset). 60 and 100 ms were too much on
// hardware; do not retune without a new field report.
#define DOOM_RGB_MASTER_FIRE_LAG_MS 20u

// Edge-detector state (only one half's compute runs per device).
static uint32_t s_rgb_fire_seen, s_rgb_world_seen;
static uint8_t  s_rgb_fire_pulse, s_rgb_world_pulse; // 1..3 while flashing, 0 idle
static uint32_t s_rgb_fire_at, s_rgb_world_at;
// Master fire edges within the lag window; a chaingun fires every ~57 ms.
#define DOOM_RGB_FIRE_Q 4u
static uint32_t s_rgb_fire_q[DOOM_RGB_FIRE_Q];
static uint8_t  s_rgb_fire_q_head, s_rgb_fire_q_len;
static uint8_t  s_rgb_last;       // last locally computed byte (this half's engine)
static bool     s_rgb_local_live; // this half's engine is a valid local source
static bool     s_rgb_forced_on;  // we woke a user-disabled matrix for the cue

static void doom_rgb_session_reset(void) {
    // The shim counters restart at 0 per engine launch; restart the detector too.
    s_rgb_fire_seen  = s_rgb_world_seen  = 0;
    s_rgb_fire_pulse = s_rgb_world_pulse = 0;
    s_rgb_fire_at    = s_rgb_world_at    = 0;
    s_rgb_last       = 0;
    s_rgb_local_live = false;
    s_rgb_fire_q_head = s_rgb_fire_q_len = 0;
}

// Sound counters + health -> doom_rgb byte (state.h). Runs on whichever half
// has a live engine: the master publishes it; the slave's drone plays the same
// sounds, so it derives its own instead of waiting for the bridge.
static uint8_t doom_rgb_compute(void) {
    const uint32_t now  = timer_read32();
    // Fire: the slave flashes on its drone's sound; the master queues its edges
    // for DOOM_RGB_MASTER_FIRE_LAG_MS (see the fire-flash timing note).
    const uint32_t fire = doom_shim_snd_fire;
    bool fire_edge = false;
    if (fire != s_rgb_fire_seen) {
        uint32_t delta = fire - s_rgb_fire_seen;
        s_rgb_fire_seen = fire;
        if (is_usb_host_side()) {
            for (; delta && s_rgb_fire_q_len < DOOM_RGB_FIRE_Q; delta--) {
                s_rgb_fire_q[(uint8_t)((s_rgb_fire_q_head + s_rgb_fire_q_len) % DOOM_RGB_FIRE_Q)] = now;
                s_rgb_fire_q_len++;
            }
        } else {
            fire_edge = true;
        }
    }
    if (s_rgb_fire_q_len && now - s_rgb_fire_q[s_rgb_fire_q_head] >= DOOM_RGB_MASTER_FIRE_LAG_MS) {
        s_rgb_fire_q_head = (uint8_t)((s_rgb_fire_q_head + 1u) % DOOM_RGB_FIRE_Q);
        s_rgb_fire_q_len--;
        fire_edge = true;
    }
    if (fire_edge) {
        s_rgb_fire_pulse = (uint8_t)(s_rgb_fire_pulse % 3u) + 1u;
        s_rgb_fire_at    = now;
    } else if (s_rgb_fire_pulse && now - s_rgb_fire_at > DOOM_RGB_FLASH_MS) {
        s_rgb_fire_pulse = 0;
    }
    const uint32_t world = doom_shim_snd_world;
    if (world != s_rgb_world_seen) {
        s_rgb_world_seen = world;
        // Fire outranks world: no blue pulse starts while yellow runs (no green mix).
        if (!s_rgb_fire_pulse) {
            s_rgb_world_pulse = (uint8_t)(s_rgb_world_pulse % 3u) + 1u;
            s_rgb_world_at    = now;
        }
    } else if (s_rgb_world_pulse && now - s_rgb_world_at > DOOM_RGB_FLASH_MS) {
        s_rgb_world_pulse = 0;
    }
    uint8_t rgb = 0;
    int hp, ar, am;
    if (doom_shim_hud_stats(&hp, &ar, &am)) {
        // Full health = dark; each ~7 hp lost adds one red step (0..15).
        const int lvl = hp >= 100 ? 0 : hp <= 0 ? 15 : ((100 - hp) * 15 + 50) / 100;
        rgb = (uint8_t)lvl;
    }
    return rgb | (uint8_t)(s_rgb_fire_pulse << 4) | (uint8_t)(s_rgb_world_pulse << 6);
}

static void doom_rgb_task(void) {
    // Only real gameplay drives the lights, not attract demos. Each half with a
    // live engine derives the cue itself (sampled in doom_rgb_indicators); the
    // master's byte is published for a pad-only slave.
    const bool live = s_engine_running && !doom_shim_attract_active() &&
                      (is_usb_host_side() ? s_active : s_slave);
    s_rgb_local_live = live;
    if (is_usb_host_side()) {
        access_local_state()->doom_rgb = live ? s_rgb_last : 0;
    }
    // Keep the matrix awake for the cue even with RGB off, like the fw-flash
    // breathing; enable_noeeprom persists nothing.
    const bool want = get_local_state()->doom_ctl != 0;
    if (want && !s_rgb_forced_on && !rgb_matrix_is_enabled()) {
        s_rgb_forced_on = true;
        rgb_matrix_enable_noeeprom();
    } else if (!want && s_rgb_forced_on) {
        s_rgb_forced_on = false;
        rgb_matrix_disable_noeeprom();
    }
}

bool doom_rgb_override(void) {
    return s_rgb_forced_on;
}

bool doom_rgb_indicators(void) {
    // Restart local fade clocks when the synced pulse counter moves, so re-fires re-arm.
    static uint8_t  s_last_fire, s_last_world;
    static uint32_t s_fire_at, s_world_at;
    static bool     s_fire_live, s_world_live;

    // A half with a live engine samples its own counters here at render rate,
    // so the flash starts with the sound. A pad-only slave renders the master's byte.
    if (s_rgb_local_live) {
        s_rgb_last = doom_rgb_compute();
    }
    const uint8_t rgb   = s_rgb_local_live ? s_rgb_last : get_local_state()->doom_rgb;
    const bool    ctl   = get_local_state()->doom_ctl != 0;
    const uint8_t fire  = (uint8_t)((rgb >> 4) & 3u);
    const uint8_t world = (uint8_t)((rgb >> 6) & 3u);
    if (fire != s_last_fire) {
        s_last_fire = fire;
        if (fire) {
            s_fire_live = true;
            s_fire_at   = timer_read32();
        }
    }
    if (world != s_last_world) {
        s_last_world = world;
        if (world) {
            s_world_live = true;
            s_world_at   = timer_read32();
        }
    }
    if (s_fire_live && timer_elapsed32(s_fire_at) >= DOOM_RGB_FLASH_MS) {
        s_fire_live = false;
    }
    if (s_world_live && timer_elapsed32(s_world_at) >= DOOM_RGB_FLASH_MS) {
        s_world_live = false;
    }
    if (!ctl && !s_fire_live && !s_world_live) {
        return true; // not ours — fall through to the normal indicators
    }
    // Steady red base from lost health; red caps at 18/255.
    uint8_t r = (uint8_t)(((rgb & 0x0Fu) * 5u) / 4u);
    uint8_t g = 0, b = 0;
    if (s_fire_live) {
        const uint32_t k = 255u - (timer_elapsed32(s_fire_at) * 255u) / DOOM_RGB_FLASH_MS;
        const uint8_t  fr = (uint8_t)((22u * k) / 255u); // muzzle-flash yellow,
        const uint8_t  fg = (uint8_t)((15u * k) / 255u); // fading out linearly
        if (fr > r) {
            r = fr;
        }
        g = fg;
    } else if (s_world_live) { // fire wins the frame: yellow never mixes to green
        b = (uint8_t)((25u * (255u - (timer_elapsed32(s_world_at) * 255u) / DOOM_RGB_FLASH_MS)) / 255u);
    }
    rgb_matrix_set_color_all(r, g, b);
    return false;
}

#else // !RGB_MATRIX_ENABLE (split42): the cue has no hardware; keep the seams

static void doom_rgb_session_reset(void) {}
static void doom_rgb_task(void) {}

#endif // RGB_MATRIX_ENABLE

void doom_tick(void) {
    // Relay core1's buffered printf output, also after exit.
    doom_shim_drain_core1_log();
    // Sound->RGB cue on both halves; fade-out and matrix restore run past session end.
    doom_rgb_task();
    if (!is_usb_host_side()) {
        doom_slave_tick();
        return;
    }
#ifdef POLYKYBD_DOOM_PACK
    // FW-9: age out the unsigned-pack prompt and re-enter once accepted. The
    // load cannot wait for the answer (it runs on the matrix-scan loop), so the
    // retry is here. take_accepted() is one-shot.
    doom_pack_confirm_tick();
    if (doom_pack_confirm_take_accepted() && !s_active) {
        doom_enter();
    }
#endif
    if (!s_active) {
        return;
    }
    if (s_esc_down && timer_elapsed32(s_esc_down_at) > DOOM_EXIT_HOLD_MS) {
        doom_exit();
        return;
    }
    if (doom_shim_quit_requested()) {
        // Menu "Quit Game" (I_Quit parked core1): same exit as the ESC hold.
        printf("doom: menu quit\n");
        doom_exit();
        return;
    }
    if (s_screensaver && timer_elapsed32(s_saver_start) > doom_saver_max_ms()) {
        // Saver window over: tear down and suspend like the pulse's turn-off
        // branch (doom_exit's fresh last_update is overridden back to idle-expired).
        printf("doom: screensaver deadline — suspending\n");
        doom_exit();
        poly_suspend();
        disable_idle_tracking();
        return;
    }
    if (s_screensaver && timer_elapsed32(s_saver_move_at) > DOOM_SAVER_MOVE_MS) {
        doom_saver_reroll();  // migrate the block (anti-burn-in), blanks vacated keys
    }
    // Hold off the idle pipeline; it must not repaint keycaps the blitter owns.
    update_performed();
    doom_mirror_master_pump(); // before the (slow) blit: keeps the tic stream fresh
    // Screensaver runs chrome-free: no ESC corner, no fire hint, no vitals HUD.
    doom_frame_pump(!s_screensaver);
}

bool doom_hid_frozen(uint8_t cmd) {
    if (!s_active) {
        return false;
    }
    switch (cmd) {
        case 10: // overlay segment            (0x0A)
        case 16: // RLE compressed overlay     (0x10)
        case 17: // RLE compressed overlay     (0x11)
        case 18: // start ROI overlay          (0x12)
        case 19: // ROI overlay data           (0x13)
        case 21: // overlay mapping            (0x15)
        case 33: // overlay mapping, sized      (0x21)
        case 41: // PRC overlays     (0x29)
            // ACKless bulk writes into the borrowed pool; dropped without a reply.
            return true;
        case 46: // AI card segment (0x2E)
            // Writes the pool too. Dropped without a reply; the host read times
            // out and counts a failed upload.
            return true;
        case 42: // icon library fill (0x2A)
            // Writes the pool too, and is REPLIED: dropped, the host times out
            // and falls back to bitmap uploads, which are frozen too.
            return true;
        default:
            return false;
    }
}

#endif // POLYKYBD_DOOM
