// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Suspend, wake and shutdown: the boot splash's first step, the keycap contrast
// (set_displays()), the wake paths (key press, host "stop idle", USB resume), the USB
// suspend hook with its core1 hold and EEPROM flush, and the flush before every reset.

#include QMK_KEYBOARD_H

#include "print.h"
#include "usb_util.h"                        // usb_vbus_state(): the suspend-time power check

#include "keys_com/poly_keymap.h"            // kdisp_idle(), reset_idle_jitter(), sync_and_refresh_displays()
#include "keys_com/poly_keymap_internal.h"   // restore_suspended_overlays()
#include "lib/system/state.h"                // poly_sync_t, save_all_dirty()
#include "lib/system/poly_util.h"            // select_all_displays()
#include "lib/system/boot_diag.h"            // splash_progress()
#include "lib/drivers/disp_array.h"          // kdisp_enable(), kdisp_set_contrast()
#include "lib/drivers/crash_record.h"        // the watchdog, the phase breadcrumb
#include "lib/display/multicore_exec.h"      // core1_suspend_tick(), core1_resume()
#include "base/com.h"                        // STATUS_DISP_ON, DISP_IDLE, DISPLAY_OVERLAYS
#include "base/update.h"                     // the idle timer, request_disp_refresh()
#include "base/status_brightness.h"          // get_active_brightness()
#include "features/anim/startup_anim.h"      // startup_anim_stop(), POLY_INTRO_CONTRAST
#include "features/anim/tutorial.h"          // tutorial_active()
#include "features/modes/ai_mode.h"          // ai_reset_keys()
#include "doom/doom_mode.h"                  // doom_screensaver_stop()

#include "hardware/structs/usb.h"            // usb_hw: SOF_RD, INTE (the stuck-suspend watch)
#include "dev/diag/power_diag.h"              // no-op unless -e POLYKYBD_POWER_DIAG=yes

// Progressive boot splash (always on): one glyph per boot step, so a hung boot shows
// how far it got. splash_progress() and SPLASH_DONE are in boot_diag.c/.h.
// Displays the first glyph; later steps come from keyboard_post_init_user().
void show_splash_screen(void) {
    splash_progress(1);
}

static bool    s_shown_valid   = false;
static uint8_t s_shown_contrast = DISP_OFF;
static bool    s_shown_idle     = false;

bool displays_shown(uint8_t *contrast, bool *idle) {
    *contrast = s_shown_contrast;
    *idle     = s_shown_idle;
    return s_shown_valid;
}

// Configures all displays with contrast level; shows idle pulsating animation if enabled.
void set_displays(uint8_t contrast, bool idle) {
    // Record the request, before the tutorial override below: the synced contrast is
    // the user's level, and apply_state_diff() compares that against this record.
    s_shown_valid    = true;
    s_shown_contrast = contrast;
    s_shown_idle     = idle;
    // The tutorial keeps every keycap at POLY_INTRO_CONTRAST whatever brightness is set;
    // OFF (suspend) still turns them off. The finish edge calls this again to restore
    // the user's level.
    if (!idle && contrast != DISP_OFF && tutorial_active()) {
        contrast = (uint8_t)(POLY_INTRO_CONTRAST + 1u);   // this function stores level+1
    }
    if(idle) {
        kdisp_idle(contrast);
    } else {
        select_all_displays();
        if(contrast==DISP_OFF) {
            kdisp_enable(false);
        } else {
            kdisp_enable(true);
            kdisp_set_contrast(contrast - 1);
        }
    }
}

void poly_set_awake_state(poly_sync_t* local_state) {
    local_state->contrast = get_active_brightness();
    local_state->flags &= ~((uint8_t)DISP_IDLE);
    local_state->flags |= STATUS_DISP_ON;
    reset_idle_jitter();   // fresh, centred idle session next time
    restore_suspended_overlays(local_state);
}

// Wake from idle (or from a suspend that left the status display off) without a
// keypress: host "stop idle" (HID cmd 15) and the demo's end of an idle segment. One
// copy: DOOM attract runs with DISP_IDLE clear, and the pulsed contrast must be restored.
void poly_wake_from_idle(void) {
    poly_sync_t* local_state = access_local_state();
    doom_screensaver_stop();
    if ((local_state->flags & (STATUS_DISP_ON | DISP_IDLE)) == 0) {
        suspend_wakeup_init_kb();
        return;
    }
    if (local_state->flags & DISP_IDLE) {
        // Contrast is cycling 0-49 during pulsing; restore the active brightness
        // (host-auto value or user brightness) so display_wakeup() conditions don't
        // leave the display dark.
        local_state->contrast = get_active_brightness();
    }
    local_state->flags &= ~((uint8_t)DISP_IDLE);
    local_state->flags |= STATUS_DISP_ON;
    reset_idle_jitter();   // fresh, centred idle session next time
    request_disp_refresh();
    update_performed();
}

bool wake_press_is_dead(void) {
    const poly_sync_t* state = get_local_state();
    return state->contrast == DISP_OFF && (state->flags & DEAD_KEY_ON_WAKEUP) != 0 && get_time_since_last_update() > get_turn_off_deadline_ms();
}

// Disables keypress if displays are turned off/in idle mode; restores brightness on wakeup.
bool display_wakeup(keyrecord_t* record) {
    poly_sync_t* local_state = access_local_state();
    bool accept_keypress = true;
    if ((local_state->contrast==DISP_OFF || (local_state->flags & DISP_IDLE)!=0) && record->event.pressed) {
        accept_keypress = !wake_press_is_dead();
        // Stop the looping Eden idle screensaver immediately so update_displays() (no
        // longer blocked by startup_anim_active()) can repaint the woken legends.
        startup_anim_stop();
        uprint("Wake by keypress\n");
        poly_set_awake_state(local_state);
        update_performed();
        // Waking is the worst render stall (~107 ms in one pass, likely to swallow the
        // waking keystroke), so use the two-pass path (rows 0-2, matrix scan, rows 3-4).
        set_disp_refresh(START_FIRST_HALF);
    }

    return accept_keypress;
}


// Whether poly_suspend() switched the app overlays off. Images, usage and mapping stay
// in RAM, and the wake turns the flag back on, so an app that kept the focus gets its
// overlays back; the host re-sends overlays only on a focus change.
static bool overlays_off_by_suspend = false;

// The host turned the overlays off (cmd 12) while the board slept: the wake
// must not switch them back on.
void poly_forget_suspended_overlays(void) {
    overlays_off_by_suspend = false;
}

// Turns the overlays poly_suspend() turned off back on; true when it did. Called from
// both wake paths (poly_set_awake_state(), suspend_wakeup_init_kb()). Requests no
// refresh (display_wakeup() splits it). The slave gets the flag through the diff sync
// (OVERLAY_SYNCED_STATE_FLAGS).
bool restore_suspended_overlays(poly_sync_t* local_state) {
    if (!overlays_off_by_suspend) {
        return false;
    }
    overlays_off_by_suspend = false;
    local_state->overlay_flags = flag_on(local_state->overlay_flags, DISPLAY_OVERLAYS);
    // Ungated, like "Wake by keypress": the rig's only way to see the restore
    // (polykybd-ctnd station/hil_tests.py, test_overlays_back_after_suspend).
    uprint("Wake: overlays back on\n");
    return true;
}

// Clears overlay display flags, disables overlays and status display, sets contrast to OFF.
void poly_suspend(void) {
    // Stop the doom attract screensaver first, so it does not draw into panels being
    // switched off. No-op for a real game and on the slave.
    doom_screensaver_stop();
    startup_anim_stop();   // tear down the looping Eden idle screensaver on suspend
    poly_sync_t* local_state = access_local_state();
    if (test_flag(local_state->overlay_flags, DISPLAY_OVERLAYS)) {
        overlays_off_by_suspend = true;
    }
    local_state->overlay_flags = flag_off(local_state->overlay_flags, DISPLAY_OVERLAYS);
    local_state->flags &= ~((uint8_t)STATUS_DISP_ON) & ~((uint8_t)DISP_IDLE) & ~((uint8_t)IDLE_TRANSITION);// & ~((uint8_t)RGB_ON);
    local_state->contrast = DISP_OFF;
    reset_idle_jitter();
}

// ── The stuck-suspend watch ──────────────────────────────────────────
// QMK's suspend loop waits while USB_DRIVER.state == USB_SUSPENDED and this hook feeds
// the watchdog, so a missed resume or bus reset leaves the board dark for ever (seen
// behind a powered hub). The host sends SOF once per ms while the bus is active, and
// SOF_RD counts them without the interrupt. If the frame number advances for
// SUSPEND_STUCK_MS while the driver still says SUSPENDED, record a HALT (phase
// SUSPEND, arg = seconds suspended) and reboot.
// ⚠️ Reading SOF_RD clears a pending SOF interrupt, so the watch does not read it while
// the driver has the SOF interrupt enabled.
#define SUSPEND_STUCK_MS   2000u   // agreed with the maintainer, 2026-11-25
#define SUSPEND_GAP_MS      100u   // a longer gap between calls is a new suspend

static bool     s_sw_tracking;
static uint16_t s_sw_frame;
static uint32_t s_sw_moving_since;   // 0 = frame number not advancing
static uint32_t s_sw_suspend_start;
static uint32_t s_sw_last_call;

static void suspend_watch_reset(void) {
    s_sw_tracking = false;
}

static void suspend_watch_tick(void) {
    if (!is_keyboard_master()) {
        return;   // the slave has no USB of its own
    }
    uint32_t now = timer_read32();
    if (s_sw_tracking && TIMER_DIFF_32(now, s_sw_last_call) > SUSPEND_GAP_MS) {
        s_sw_tracking = false;   // the loop was left without a wakeup callback
    }
    s_sw_last_call = now;
    if (usb_hw->inte & USB_INTE_DEV_SOF_BITS) {
        s_sw_tracking = false;   // the ISR owns the SOF flag (see above)
        return;
    }
    uint16_t frame = (uint16_t)(usb_hw->sof_rd & USB_SOF_RD_BITS);
    if (!s_sw_tracking) {
        s_sw_tracking      = true;
        s_sw_frame         = frame;
        s_sw_moving_since  = 0;
        s_sw_suspend_start = now;
        return;
    }
    if (frame == s_sw_frame) {
        s_sw_moving_since = 0;   // bus idle: a sleeping host
        return;
    }
    s_sw_frame = frame;
    if (s_sw_moving_since == 0) {
        s_sw_moving_since = now ? now : 1;
        return;
    }
    if (TIMER_DIFF_32(now, s_sw_moving_since) < SUSPEND_STUCK_MS) {
        return;
    }
    uint32_t secs = TIMER_DIFF_32(now, s_sw_suspend_start) / 1000u;
    uprintf("suspend: host sends SOF for %lu ms but USB is still SUSPENDED after %lu s -- rebooting\n",
            (unsigned long)SUSPEND_STUCK_MS, (unsigned long)secs);
    crash_record_halt(secs > 0xFFFFu ? 0xFFFFu : (uint16_t)secs);
}

// Suspends keyboard: suspends power down, disables RGB, calls housekeeping, resets update timer.
void suspend_power_down_kb(void) {
    // QMK's suspend loop (protocol_pre_task) calls this every ~17 ms INSTEAD of
    // running housekeeping, so the watchdog has to be fed here too or a long
    // suspend would read as a hang.
    crash_watchdog_feed();
    (void)crash_phase_enter(CRASH_PHASE_SUSPEND, 0);
    power_diag_suspend_tick();   // test builds only (POLYKYBD_POWER_DIAG)
    suspend_watch_tick();
    // USB suspend fires on slave when master enters bootloader; skip to keep displays lit.
    if (get_local_state()->overlay_flags & BOOTLOADER_DISPLAY) {
        return;
    }
    // The host that set the agent keys is asleep or gone: no stale lights on wake.
    ai_reset_keys("usb suspend");
    poly_suspend();
    // After poly_suspend() stopped Eden: no new jobs reach core1, so what it still owes
    // either finishes within a few ms or is a stall (multicore_exec.h).
    core1_suspend_tick();
#ifdef RGB_MATRIX_ENABLE
    rgb_matrix_disable_noeeprom();
#endif
    sync_and_refresh_displays();
    // Flush dirty user state to EEPROM on suspend, on each half: the one routine save
    // point. Every block is dirty-gated, and the write comes after the final sync.
    // ⚠️ Only while USB still supplies power. A cut hub looks like a sleeping host, and
    // a flash write torn by power loss makes QMK's wear levelling clear the whole store
    // (settings, keymap). Skipping loses nothing: the dirty flags stay set for the
    // next flush. usb_vbus_state() reads GP24; the divider is tapped before the VSYS
    // Schottky (D2), so it drops within microseconds of a power cut.
    // ⚠️ Only on the USB half: the other half has no VBUS of its own (GP24 always low),
    // and without this clause it would never flush.
    if (!core1_suspend_flush_ready()) {
        // core1 may still run an Eden job from flash, and a flash write would wedge it
        // (multicore_exec.h). A later tick of this suspend flushes.
    } else if (is_keyboard_master() && !usb_vbus_state()) {
        // Seen on resume when a host cuts VBUS to sleep; when power really goes, the
        // console goes with it.
        uprintf("suspend: VBUS low — EEPROM flush deferred (a torn write clears the whole store)\n");
    } else {
        save_all_dirty();
    }
    suspend_power_down_user();
    disable_idle_tracking();
}

// Called by QMK before every reset (QK_REBOOT, QK_BOOTLOADER, the HID bootloader
// command, via shutdown_quantum). Flush dirty state here too, for resets without a
// suspend before them.
bool shutdown_user(bool jump_to_bootloader) {
    // ⚠️ Do not paint a "Restart" screen here: mcu_reset() follows within microseconds,
    // so it is not seen, and it adds SPI and ~26 ms of I2C to the reset path, where a
    // stall leaves a dead board (the watchdog is armed only at the end of post_init).
    // The slave's reboot_pending branch in housekeeping shows one, because it waits.
    save_all_dirty();
    // Disarm the watchdog before any deliberate reset / bootloader jump. Left
    // armed across a BOOTSEL entry it would reset the bootrom out from under a
    // UF2 copy, and a reboot it fired would be archived as a crash.
    crash_watchdog_stop();
    return true;
}


// Resumes keyboard on wakeup: restores display state, brightness, RGB settings, calls housekeeping.
void suspend_wakeup_init_kb(void) {
    suspend_watch_reset();
    // First, so the woken board decodes overlays on a fresh core1. A no-op unless the
    // suspend took the hold (multicore_exec.h).
    core1_resume();
    poly_sync_t* local_state = access_local_state();
    local_state->flags |= STATUS_DISP_ON;
    local_state->flags &= ~((uint8_t)DISP_IDLE);
    local_state->contrast = get_active_brightness();
    reset_idle_jitter();
    if (restore_suspended_overlays(local_state)) {
        request_disp_refresh();   // nothing else on this path repaints the keycaps
    }

    //rgb_matrix_reload_from_eeprom();
#ifdef RGB_MATRIX_ENABLE
    if(test_flag(local_state->flags, RGB_ON)) {
        rgb_matrix_enable_noeeprom();
    }
#endif

    update_performed();
    housekeeping_task_user();
    suspend_wakeup_init_user();
}
