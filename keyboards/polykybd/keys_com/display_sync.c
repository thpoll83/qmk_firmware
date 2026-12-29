// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The per-pass display sync and the choice of who draws the keycaps. The master pushes
// the synced state, MRU lists, latin table, layer state and last key to the slave;
// both halves apply a state change and start or continue a keycap refresh. Also the
// Eden idle loop and the hand-off from Eden to the first-run tutorial.

#include QMK_KEYBOARD_H

#include "print.h"
#include "debug.h"
#include "oled_driver.h"
#include <transactions.h>   // the USER_SYNC_* transaction ids
#include "split_util.h"   // is_transport_connected() — gate the boot layer-resync one-shot

#include "keys_com/poly_keymap.h"            // update_displays(), set_displays()
#include "keys_com/poly_keymap_internal.h"   // the tutorial calls, status_oled_level()
#include "keys_com/layers.h"                 // _NL
#include "keys_com/lang_layer.h"             // lang_pack_state()
#include "keys_com/mru.h"                    // the MRU push
#include "lib/system/state.h"                // poly_sync_t, poly_layer_t, get_active_brightness()
#include "lib/split_link/bridge_helper.h"    // send_to_bridge(), differ(), is_usb_host_side()
#include "lib/split_link/split_sync.h"       // mru_sync_t
#include "lib/display/status_idle.h"         // status_idle_holds_bus() (split72 only)
#include "polymod_core1_owner.h"             // core1_hold(), core1_release()
#include "base/com.h"                        // the flag helpers
#include "base/update.h"                     // the refresh mode, the overlay burst
#include "base/idle_style.h"                 // IDLE_STYLE_EDEN, EDEN_IDLE_BRIGHTNESS
#include "base/tutorial_plan.h"              // TUT_SYNC_ARMED
#include "dev/profiling/loop_profile.h"
#ifdef POLYKYBD_LOOP_PROFILE
#    include "hardware/structs/timer.h"   // timer_hw->timerawl — raw 1 MHz us counter
#endif
#include "features/anim/startup_anim.h"
#include "features/anim/tutorial.h"
#include "keys_com/user_lang_type.h"         // user_lang_type_display_mods()
#include "features/anim/demo_mode.h"         // demo_display_mods()
#include "features/anim/menu_cascade.h"      // menu_cascade_tick()
#include "features/anim/lang_sparkle.h"      // lang_sparkle_tick()
#include "features/anim/screen_fx.h"        // screen_fx_tick()
#include "features/emoji/emoji_layer.h"      // emj_active_category(), emj_search_export()
#include "features/modes/midi_legend.h"      // midi_cfg_pack()

#ifdef RGB_MATRIX_ENABLE
// Forward-declare this helper function
void rgb_matrix_update_pwm_buffers(void);
#endif

// In-call retries for the periodic master->slave pushes. Each failed attempt costs a
// full UART timeout (SPLIT_MAX_CONNECTION_ERRORS is raised), so keep it small; it
// covers one transient glitch, which the diff re-fire does not (see the
// USER_SYNC_POLY_DATA send site).
#define PERIODIC_SYNC_RETRIES 3

// The latin table has no local/global diff, so it has its own pending flag:
// latin_publish() tries at once and sync_and_refresh_displays() re-sends until acked.
static bool     s_latin_sync_pending = false;
static uint32_t s_latin_sync_last_try;

// A re-send costs up to `retries` blocking UART attempts on the main loop, so a link
// that answers but keeps failing must not be retried on every housekeeping pass.
#define LATIN_SYNC_RETRY_MS 500

static void latin_sync_send(uint8_t retries) {
    const latin_sync_t* table = get_global_latin_table();
    s_latin_sync_last_try = timer_read32();
    uint8_t ack = send_to_bridge(USER_SYNC_LATIN_EX_DATA, (void*)table, sizeof(*table), retries);
    if (sync_succeeded(ack)) {
        s_latin_sync_pending = false;
    } else {
        uprintf("USER_SYNC_LATIN_EX_DATA failed to send (ack=0x%02x), will retry\n", ack);
    }
}

void latin_publish(void) {
    s_latin_sync_pending = true;
    latin_sync_send(10);
}

// Force the master to push the layer state to the slave after boot, even without a
// diff: each half loads its own default layer, so a stale slave would otherwise stay
// stale. Cleared on the first acked push or after FORCE_LAYER_RESYNC_TRIES failed tries
// (poly_keymap_internal.h): right after a reboot the slave may not ack yet, and an
// unbounded retry stalled the host's first HID queries. board_init.c re-arms both.
bool g_force_layer_resync = true;
uint8_t g_force_resync_tries = FORCE_LAYER_RESYNC_TRIES;

// Freeze the slave's displays while the bootloader message is up. The LEDs keep
// the mirrored effect. True = the slave is frozen and sync_and_refresh_displays()
// does nothing else.
static bool slave_bootloader_freeze(void) {
    return !is_usb_host_side() && (get_local_state()->overlay_flags & BOOTLOADER_DISPLAY);
}

// Master: copy the master-side values into the local synced state. Returns the
// local flags.
static uint8_t master_fill_local_state(uint8_t global_flags) {
    uint8_t local_flags = set_flag(get_local_state()->flags, DBG_ON, debug_enable);
    access_local_state()->flags = local_flags;

    const bool back_from_idle_transition = flag_turned_on(local_flags, global_flags, IDLE_TRANSITION);
    if (back_from_idle_transition) {
        access_local_state()->contrast = get_active_brightness();
    }

    access_local_state()->emj_category = emj_active_category();
    access_local_state()->emj_page     = emj_active_page();
    {
        poly_sync_t *ls = access_local_state();
        emj_search_export(&ls->emj_search[0], &ls->emj_search[1], &ls->emj_search[2], ls->emj_query);
    }
    access_local_state()->lang_page    = lang_pack_state();
    access_local_state()->user_lang_mask = lang_user_mask_candidate();
    access_local_state()->user_lang_page = lang_user_page();
#ifdef MIDI_ENABLE
    access_local_state()->midi_cfg     = midi_cfg_pack(midi_config.octave, midi_config.transpose,
                                                       midi_config.velocity, midi_config.channel);
#endif
    return local_flags;
}

// Master: push the synced state when it differs from the last synced copy. Returns
// true only when there was a diff AND the slave acked it.
static bool master_push_state(void) {
    // After a failed send the slave may hold the state although its answer was lost: send
    // again even when local equals global (lang_user_sync_uncertain()), while connected,
    // so an unplugged half does not cost a failed send on every pass.
    bool state_diff = differ(get_local_state(), get_global_state(), sizeof(poly_sync_t)) ||
                      (lang_user_sync_uncertain() && is_transport_connected());
    if ( state_diff ) {
        // Few in-call retries: the diff re-fire only delivers state that persists, and a
        // transient (a briefly held layer) that reverts before the next successful sync
        // is lost. With SPLIT_MAX_CONNECTION_ERRORS at 200 a failed attempt costs ~40 ms,
        // so the stall is bounded to ~PERIODIC_SYNC_RETRIES x 40 ms.
        if(!sync_succeeded(send_to_bridge(USER_SYNC_POLY_DATA, (void *)access_local_state(), sizeof(poly_sync_t), PERIODIC_SYNC_RETRIES))) {
            // Failed: clear state_diff so apply_state_diff() skips copy_global_state();
            // global stays != local and the send fires again next pass.
            state_diff = false;
            lang_user_sync_failed();
            uprint("USER_SYNC_POLY_DATA failed to send\n");
        } else {
            lang_user_sync_delivered();
        }
    }
    return state_diff;
}

// Master: the pushes that carry their own pending flag, the MRU lists and the
// latin table.
static void master_push_mru_and_latin(void) {
    // Push the MRU recents to the slave only when they changed, so both
    // halves render the top row identically.
    if (mru_sync_pending()) {
        mru_sync_t mru_msg;
        mru_emoji_pack(mru_msg.emoji);
        mru_lang_pack(mru_msg.lang, mru_msg.lang_hi);
        // Multiplexed onto the overlay-map transaction id (distinct payload
        // size) to stay within QMK's 32-transaction limit. Only the packed
        // bytes are sent (MRU_SYNC_BYTES), not the struct's crc tail padding.
        uint8_t mru_ack = send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, &mru_msg, MRU_SYNC_BYTES, PERIODIC_SYNC_RETRIES);
        if (sync_succeeded(mru_ack)) {
            mru_clear_sync_pending();
        } else {
            uprint("USER_SYNC_MRU_DATA failed to send\n");
        }
    }

    if (s_latin_sync_pending && timer_elapsed32(s_latin_sync_last_try) >= LATIN_SYNC_RETRY_MS) {
        latin_sync_send(PERIODIC_SYNC_RETRIES);
    }
}

// Master: copy the lock state and the modifiers into the local layer snapshot.
static void master_fill_local_layer(void) {
    access_local_layer()->led_state = host_keyboard_led_state();
    // ⚠️ The tutorial forces caps on in the local snapshot for chapter 1, and it must be
    // here: the line above re-reads the host's lock state every pass, before
    // update_displays() runs (run_refresh(), later in this pass). The host's caps lock
    // is untouched.
    if (tutorial_caps_hold()) access_local_layer()->led_state.caps_lock = true;
#ifdef CAPS_WORD_ENABLE
    // Caps Word shifts the letters, as Caps Lock does, so the legends show capitals
    // while it is on. Display only: the host's Caps Lock is untouched. The slave
    // gets it through the same synced led_state.
    if (is_caps_word_on()) access_local_layer()->led_state.caps_lock = true;
#endif
    // The same for Num Lock on the Num layer, so the keypad shows numbers during the
    // lesson. Display only; the lesson swallows the keypad presses.
    if (tutorial_active() && get_highest_layer(access_local_layer()->layer) == _NL) {
        access_local_layer()->led_state.num_lock = true;
    }
    // The demo's Shift is display-only: OR'd into the snapshot the renderer and the
    // slave read, never registered, so nothing reaches the host.
    access_local_layer()->mods = get_mods() | demo_display_mods() | user_lang_type_display_mods();
}

// Master: push the layer state on a diff, or for the bounded boot resync. Returns
// true only when the layer state was sent and acked.
static bool master_push_layer(void) {
    bool layer_diff = differ(get_local_layer(), get_global_layer(), sizeof(poly_layer_t));
    // Force a layer push after boot even without a diff (see g_force_layer_resync):
    // only while the transport is connected, with a bounded number of tries.
    bool force_resync = g_force_layer_resync && is_transport_connected();
    if ( layer_diff || force_resync ) {
        bool sent = sync_succeeded(send_to_bridge(USER_SYNC_LAYER_DATA, (void *)access_local_layer(), sizeof(poly_layer_t), PERIODIC_SYNC_RETRIES));
        if (force_resync) {
            // Clear on success, else burn one try; give up once the budget is
            // spent (a genuinely-stale slave is then corrected by the next real
            // layer diff). Bounded so a slow-ACK link can't spin indefinitely.
            if (sent) {
                g_force_layer_resync = false;
            } else if (g_force_resync_tries == 0 || --g_force_resync_tries == 0) {
                g_force_layer_resync = false;
            }
        }
        if (sent) {
            layer_diff = true;             // ensure global advances (copy_global_layer in sync_and_refresh_displays())
        } else {
            layer_diff = false; // failed: skip copy_global_layer() in sync_and_refresh_displays() so a real diff
                                // persists and the send re-fires next pass
            uprint("USER_SYNC_LAYER_DATA failed to send\n");
        }
    }
    return layer_diff;
}

// Master: push the last latin key on a diff.
static void master_push_last_latin(void) {
    if ( differ(get_local_last_latin(), get_global_last_latin(), sizeof(poly_last_t)) ) {
        if(sync_succeeded(send_to_bridge(USER_SYNC_LASTKEY_DATA, access_local_last_latin(), sizeof(poly_last_t), PERIODIC_SYNC_RETRIES))) {
            copy_global_last_latin(get_local_last_latin());
        } else {
            // if failed to sync, do not consider it a diff and try again later
            uprint("USER_SYNC_LASTKEY_DATA failed to send\n");
        }
    }
}

// Both halves: act on a synced state change (status OLED, RGB, contrast), then
// advance the global copy and request a refresh.
// Whether the last switch below left the status panel (and RGB) on. On at boot:
// post_init seeds STATUS_DISP_ON and brings the panel up.
static bool s_status_shown_on = true;

static void apply_state_diff(uint8_t local_flags, uint8_t global_flags) {
    const bool in_idle_mode = (local_flags & DISP_IDLE) != 0;

    // ⚠️ Compare against what the panels show (displays_shown()), not the last synced
    // copy: that copy starts as zeros, so a first frame saying "contrast 0, flags 0"
    // (the master suspended before its first sync: USB power, no host) was no change
    // and both halves stayed lit.
    uint8_t    shown_contrast;
    bool       shown_idle;
    const bool shown = displays_shown(&shown_contrast, &shown_idle);
    const bool idle_changed         = shown ? (in_idle_mode != shown_idle)
                                            : has_flag_changed(local_flags, global_flags, DISP_IDLE);
    const bool contrast_changed     = shown ? (get_local_state()->contrast != shown_contrast)
                                            : (get_local_state()->contrast != get_global_state()->contrast);
    const bool status_disp_on       = test_flag(local_flags, STATUS_DISP_ON);
    const bool status_disp_changed  = status_disp_on != s_status_shown_on;

    // ⚠️ Restore the status panel on contrast_changed as well as idle_changed: the
    // housekeeping idle block sets STATUS_DISP_ON every pass, so status_disp_changed
    // never fires across idle->wake and the panel stayed at contrast 0.
    if(idle_changed || contrast_changed) {
        if(status_disp_on) {
            oled_set_brightness(status_oled_level(in_idle_mode));
        }
    }

    if(status_disp_changed) {
        s_status_shown_on = status_disp_on;
        if(status_disp_on) {
            oled_set_brightness(status_oled_level(in_idle_mode));
#ifdef RGB_MATRIX_ENABLE
            if(test_flag(local_flags, RGB_ON)) {
                rgb_matrix_enable_noeeprom();
            }
#endif
        } else {
            oled_off();
#ifdef RGB_MATRIX_ENABLE
            rgb_matrix_set_color_all(0, 0, 0);
            rgb_matrix_update_pwm_buffers();
            rgb_matrix_disable_noeeprom();
#endif
        }
    }

#ifdef RGB_MATRIX_ENABLE
    const bool switch_stored = rgb_take_switch_stored();
    if(has_flag_changed(local_flags, global_flags, RGB_ON)) {
        if (test_flag(local_flags, RGB_ON)) {
            switch_stored ? rgb_matrix_enable_noeeprom() : rgb_matrix_enable();
        } else {
            switch_stored ? rgb_matrix_disable_noeeprom() : rgb_matrix_disable();
        }
    }
#endif

    // Overlay action flags are dispatched and cleared at their entry points (hid_com.c
    // case 11 on the master, user_sync_poly_data_handler on the slave).

    if (contrast_changed || idle_changed) {
        set_displays(get_local_state()->contrast, in_idle_mode);
    }
    copy_global_state(get_local_state());   // advance global only on a synced change (see send site)
    request_disp_refresh();
}

// Overlay-burst coalescing: while a program-switch burst is arriving, hold a fresh
// render until the first of OVERLAY_COALESCE_QUIET_MS quiet, _FLUSH_COUNT overlays or
// _MAX_MS (config.h). A render in progress (START_SECOND_HALF) always finishes;
// non-overlay refreshes pass through. The state sync already ran this pass.
// True = hold the render this pass.
static bool overlay_burst_hold(enum refresh_mode refresh) {
    static bool     s_holding    = false;
    static uint32_t s_hold_since = 0;
    if (refresh == ALL_AT_ONCE || refresh == START_FIRST_HALF) {
        bool settled = overlay_activity_elapsed() >= OVERLAY_COALESCE_QUIET_MS;
        bool enough  = overlay_pending_count()   >= OVERLAY_COALESCE_FLUSH_COUNT;
        if (!settled && !enough) {
            if (!s_holding) { s_holding = true; s_hold_since = timer_read32(); }
            if (timer_elapsed32(s_hold_since) < OVERLAY_COALESCE_MAX_MS) {
                return true;   // hold the render; g_refresh stays pending for a later pass
            }
        }
        // Committing to a fresh render now: reset the hold + consume the pending
        // overlays so the next FLUSH_COUNT is counted from here (chunked progress).
        s_holding = false;
        clear_overlay_pending();
        // A request from here on (core1, or the split thread on the slave) must
        // survive the end of this render. See begin_disp_refresh() in update.h.
        begin_disp_refresh();
    }
    return false;
}

// Start or continue the keycap refresh: the first half, the second half, or all at once.
static void run_refresh(enum refresh_mode refresh) {
    if (refresh == START_FIRST_HALF) {
#ifdef POLYKYBD_LOOP_PROFILE
        uint32_t _lp_r0 = timer_hw->timerawl;
#endif
        update_displays(START_FIRST_HALF);
#ifdef POLYKYBD_LOOP_PROFILE
        loop_profile_add_render_us(timer_hw->timerawl - _lp_r0);
#endif
        set_disp_refresh(START_SECOND_HALF);
    }
    else if (refresh == START_SECOND_HALF || refresh == ALL_AT_ONCE) {
#ifdef POLYKYBD_LOOP_PROFILE
        uint32_t _lp_r0 = timer_hw->timerawl;
#endif
        update_displays(refresh);
#ifdef POLYKYBD_LOOP_PROFILE
        loop_profile_add_render_us(timer_hw->timerawl - _lp_r0);
#endif
        finish_disp_refresh();
    }
}

void sync_and_refresh_displays(void) {
    if (slave_bootloader_freeze()) {
        return;
    }

    bool layer_diff = false;
    bool state_diff = false;

    uint8_t local_flags;
    uint8_t global_flags = get_global_state()->flags;

    if (is_usb_host_side()) {

        local_flags = master_fill_local_state(global_flags);
        state_diff = master_push_state();
        master_push_mru_and_latin();
        master_fill_local_layer();
        layer_diff = master_push_layer();
        master_push_last_latin();
    } else {
        layer_diff = differ(get_local_layer(), get_global_layer(), sizeof(poly_layer_t));
        state_diff = differ(get_local_state(), get_global_state(), sizeof(poly_sync_t));

        local_flags = get_local_state()->flags;
    }

    if(state_diff) {
        apply_state_diff(local_flags, global_flags);
    }

    if(layer_diff) {
        copy_global_layer(get_local_layer());   // advance global only on a synced change (see send site)
        request_disp_refresh();
    }

    enum refresh_mode refresh = get_refresh_mode();

    if (overlay_burst_hold(refresh)) {
        return;
    }

    run_refresh(refresh);
}

// EDEN_IDLE_BRIGHTNESS is in base/idle_style.h.

// Eden screensaver driver (IDLE_STYLE_EDEN), every pass on both halves. Each half
// derives `want` from synced state (DISP_IDLE + idle_style) and draws its own keycaps
// on its own timer. The one-shot boot/KC_EDEN animation is not disturbed: `want`
// needs DISP_IDLE, and a running one-shot is skipped. On wake the flag clears
// (display_wakeup / poly_suspend) and the keycaps return to update_displays.
void eden_idle_tick(void) {
    const poly_sync_t* ls = get_local_state();
    const bool one_shot = startup_anim_active() && !startup_anim_is_loop();
    const bool want = (ls->idle_style == IDLE_STYLE_EDEN) &&
                      ((ls->flags & DISP_IDLE) != 0) && !one_shot;
    if (want) {
        if (!startup_anim_is_loop()) {
            startup_anim_start_loop(EDEN_IDLE_BRIGHTNESS);   // dim glow, both halves
        }
#if defined(KEYBOARD_polykybd_split72)
        // On the core0 fallback path, start no new keycap frame while the status idle
        // frame is still going out over I2C (status_idle.c). With core1, no turn-taking.
        if (!startup_anim_idle_on_core1() && !startup_anim_frame_busy() && status_idle_holds_bus()) return;
#endif
        startup_anim_tick();
    } else if (startup_anim_is_loop()) {
        // Loop ended: request a refresh on this half. The slave has no display_wakeup of
        // its own and would keep the last Eden frame.
        startup_anim_stop();
        request_disp_refresh();
    }
}

// Armed when the first-run experience starts, so Eden's finishing edge knows to hand
// off to the tutorial rather than stamping the marker itself.
static bool     s_tutorial_armed  = false;

// Arm the post-intro hand-off on this half, and (on the master) publish the intent on
// the sync so the slave arms its own.
// ⚠️ Like eden_idle_tick(), each half derives the state it acts on; the only message
// is a level bit on every sync. A single edge message, the slave's only trigger on
// the KC_EDEN path, could be lost and leave the slave dark.
void arm_tutorial_after_intro(void) {
    s_tutorial_armed = true;
    poly_tutorial_skip_reset();
    poly_tutorial_forget_passes();
    // A level bit, on every sync during Eden. ⚠️ tutorial_sync_fill() preserves it, so it
    // is cleared with the rest of the word in poly_tutorial_finish_if_done().
    access_local_state()->tut[0] |= TUT_SYNC_ARMED;
    // Eden says the welcome in its tail (startup_anim.c, SA_TAIL_MS). A plain flag: this
    // also runs on the slave's split-protocol thread, where nothing may touch the panels.
    startup_anim_set_tail(true);
}

// Called from the split handler on the slave when the master's sync says the first-run
// experience is armed. Idempotent, and deliberately NOT tutorial_start(): the slave
// starts the tutorial from its own Eden finish edge, exactly as a cold boot does.
void poly_arm_tutorial_after_intro(void) {
    if (!s_tutorial_armed) arm_tutorial_after_intro();
}

// Who draws the keycaps this pass: the ONE-SHOT boot/KC_EDEN animation, the chapter 1
// tutorial, or the normal path. In this file with s_tutorial_armed, which the Eden
// finish edge reads.
void housekeeping_display_tick(void) {
    // One-shot startup animation: render a frame while active (each half its own
    // keycaps). On the finish edge, persist the marker and request a refresh. The
    // looping screensaver is eden_idle_tick()'s and must not run the finish edge here.
    if (startup_anim_active() && !startup_anim_is_loop()) {
        // Render THIS half's frame first — the keycap animation must never wait on
        // the split link (the boot-time link is flaky; blocking here left the master
        // stuck on the splash with dark keycaps).
        startup_anim_tick();
        // Deliver the replay nonce to the slave (HID cmd 31 or a KC_EDEN re-arm), only
        // while the transport is up. sync_and_refresh_displays() is skipped while Eden
        // runs, so this is the only carrier. Retried each pass until it is delivered; a
        // no-op on a slave already animating.
        static bool s_anim_synced = false;
        if (!s_anim_synced && is_usb_host_side() && is_transport_connected()) {
            // Classify the ack via sync_succeeded() — never bool-test send_to_bridge()
            // directly (every return is non-zero). Only latch on a genuine success so a
            // failed send stays eligible for retry on a later pass.
            uint8_t ack = send_to_bridge(USER_SYNC_POLY_DATA, (void *)access_local_state(), sizeof(poly_sync_t), 3);
            if (sync_succeeded(ack)) {
                s_anim_synced = true;
            }
        }
        if (!startup_anim_active()) {   // just finished this pass
            s_anim_synced = false;      // re-arm for the next replay (KC_EDEN / HID)
            // Hand off to the tutorial instead of stamping the marker: the marker means
            // "the tutorial was seen", and RESET Eden would otherwise re-stamp it.
            if (s_tutorial_armed) {
                s_tutorial_armed = false;
                poly_tutorial_skip_reset();
                // ⚠️ Clear the synced level here too, on both halves:
                // tutorial_sync_fill() preserves it, the no-lesson branch below never
                // reaches the teardown, and a later Eden replay would re-arm the slave alone.
                access_local_state()->tut[0] &= (uint8_t)~TUT_SYNC_ARMED;
                // The layer stack AND the default layout are parked inside
                // tutorial_start() -> tutorial_enter_base_layout(), so both halves
                // do it rather than only the one that owns this arm site.
                tutorial_start(timer_read32());
                poly_tutorial_publish_active();
                if (!tutorial_active()) {                        // nothing to teach
                    core1_hold();            // see the teardown
                    mark_boot_intro_done();
                    core1_release();
                }
            }
            // Restore the user's brightness, redraw the legends and resume normal sync,
            // unless the tutorial took the keycaps over.
            if (!tutorial_active()) {
                set_displays(get_local_state()->contrast, false);
                request_disp_refresh();
                sync_and_refresh_displays();
            }
        }
        // While Eden plays it owns the displays: skip sync_and_refresh_displays(), whose
        // set_displays() would change the contrast, and the boot layer resync.
    } else if (tutorial_exclusive()) {
        // ⚠️ Chapter 1 only. From chapter 2 the tutorial uses the normal path below
        // (mods, layer sync, render) on both halves (base/tutorial_plan.h). The renderer
        // is sliced (a few ms per pass) so the matrix is scanned mid-frame.
        tutorial_tick();
        poly_tutorial_push_sync();
        poly_tutorial_finish_if_done();
    } else {
        // INTRO mode rides the normal path: the board renders itself, and the
        // tutorial only advances its own phase machine and keeps the other half in
        // step. tutorial_tick() does NOT touch a panel outside chapter 1.
        if (tutorial_active()) {
            tutorial_tick();
            // The preview for the phase just entered, before anything draws or is
            // pushed (see poly_apply_draw_script()).
            if (is_usb_host_side()) poly_apply_draw_script();
            poly_tutorial_skip_if_held();
            poly_tutorial_push_sync();
            poly_tutorial_finish_if_done();
        }
        sync_and_refresh_displays();
        // After the render, so a change it just drew has already started the cascade.
        menu_cascade_tick();
        lang_sparkle_tick();   // the language preview's twinkles; self-gating
        screen_fx_tick();      // cmd 52 effects over the keycaps; self-gating
    }
}
