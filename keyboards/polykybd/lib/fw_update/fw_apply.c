// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Keyboard side of a firmware apply: the step machine (one stage per housekeeping
// pass), the reboot path, the status-OLED firmware screens and the "board unusable"
// cue. Called from housekeeping_task_user().

#include QMK_KEYBOARD_H

#include "print.h"

#include "keys_com/poly_keymap.h"           // poly_fw_screen_t, set_displays()
#include "lib/drivers/fw_staging.h"         // the staging and apply state
#include "lib/system/poly_util.h"           // clear_all_displays()
#include "base/com.h"                        // DISP_IDLE, IDLE_TRANSITION
#include "lib/system/state.h"               // poly_sync_t, save_all_dirty()
#include "base/update.h"                    // request_disp_refresh()
#include "polymod_core1_owner.h"            // core1_hold() / core1_release()
#include "features/anim/demo_mode.h"        // demo_stop()
#include "features/anim/startup_anim.h"     // startup_anim_stop()
#include "doom/doom_mode.h"                 // doom_screensaver_stop()
#include "base/hand_stamp.h"                // poly_hand_flush_pending()

#include "lib/fw_update/fw_apply.h"

void oled_fw_apply_screen(void);   // oled_helper.c — firmware-apply status screen
void oled_fw_restart_screen(void); // oled_helper.c — "Restart Now" before mcu_reset()
void oled_fw_failed_screen(void);  // oled_helper.c — "Update FAILED", the apply was refused
#ifdef RGB_MATRIX_ENABLE
void rgb_matrix_update_pwm_buffers(void);
#endif

// Pushes the orange cue out now: on the apply path there is no next rgb_matrix_task().
// No-op without an RGB matrix (split42).
static void poly_flash_rgb_now(void) {
#ifdef RGB_MATRIX_ENABLE
    if (!rgb_matrix_is_enabled()) rgb_matrix_enable_noeeprom();
    rgb_matrix_set_color_all(24, 6, 0);      // same orange as the bootloader cue
    rgb_matrix_update_pwm_buffers();
#endif
}

// How long the failure notice (the one notice without a reboot) stays on screen.
#define POLY_FW_NOTICE_MS 5000

// The panel stays untouched this long after a firmware phase, so the gap to the next
// phase does not flash the status screen. Equal to FLASH_RGB_HOLD_MS (keys_com/rgb.c).
#define POLY_FW_HOLD_MS 2500

static uint16_t s_fw_notice_at = 0;
static bool     s_fw_notice_armed = false;
static uint16_t s_fw_phase_at   = 0;
static bool     s_fw_phase_seen = false;

// Why the last apply was refused; oled_fw_failed_screen() repaints from these.
static fw_apply_verdict_t s_fw_fail_why  = FW_APPLY_OK;
static uint32_t           s_fw_fail_size = 0;
static uint32_t           s_fw_fail_want = 0;
static uint32_t           s_fw_fail_got  = 0;

fw_apply_verdict_t poly_fw_failure_detail(uint32_t *size, uint32_t *want, uint32_t *got) {
    if (size) *size = s_fw_fail_size;
    if (want) *want = s_fw_fail_want;
    if (got)  *got  = s_fw_fail_got;
    return s_fw_fail_why;
}

// The live phase, in priority order.
// ⚠️ CONFIRM is tested first, from two sources: the master sets the synced
// poly_sync_t.fw_confirm one pass after fw_staging_awaiting_confirm(), and that pass
// showed the status screen.
static poly_fw_screen_t fw_screen_live(void) {
    if (get_local_state()->fw_confirm || fw_staging_awaiting_confirm()) return POLY_FW_SCREEN_CONFIRM;
    if (fw_staging_fw_up_active())                                      return POLY_FW_SCREEN_UPDATE;
    if (fw_staging_reboot_pending())                                    return POLY_FW_SCREEN_RESTART;
    if (fw_staging_commit_pending())                                    return POLY_FW_SCREEN_APPLY;
    return POLY_FW_SCREEN_NONE;
}

// ⚠️ Not stamped on fw_staging_confirm_in_progress(): it clears only at the next
// COMMIT, so a host that vanishes after A would freeze the confirm screen. The
// POLY_FW_HOLD_MS window covers that gap.
void fw_apply_screen_tick(void) {
    if (fw_screen_live() != POLY_FW_SCREEN_NONE) {
        s_fw_phase_at   = timer_read();
        s_fw_phase_seen = true;
    }
}

poly_fw_screen_t poly_fw_screen(void) {
    const poly_fw_screen_t live = fw_screen_live();
    if (live != POLY_FW_SCREEN_NONE) return live;
    // Latched: commit_pending is already clear when the refusal is raised.
    if (s_fw_notice_armed && timer_elapsed(s_fw_notice_at) < POLY_FW_NOTICE_MS) {
        return POLY_FW_SCREEN_FAILED;
    }
    s_fw_notice_armed = false;
    return POLY_FW_SCREEN_NONE;
}

bool poly_fw_hold_active(void) {
    if (!s_fw_phase_seen) return false;
    if (timer_elapsed(s_fw_phase_at) < POLY_FW_HOLD_MS) return true;
    s_fw_phase_seen = false;
    return false;
}

// The keycap half of the cue, without orange. For the slave's plain reboot: orange
// means "applying firmware", and the master's LEDs do not change on QK_REBOOT.
static void poly_board_blank_keycaps(void) {
    // Stop the other keycap writers first, or they paint the blank back (the idle
    // pulse writes through kdisp_idle()). Counterpart of poly_prepare_for_flash().
    demo_stop();
    doom_screensaver_stop();   // self-guards: only an active attract demo
    startup_anim_stop();       // looping Eden (and a one-shot mid-flight)
    poly_sync_t* local_state = access_local_state();
    local_state->flags &= ~((uint8_t)DISP_IDLE) & ~((uint8_t)IDLE_TRANSITION);
    clear_all_displays();
}

// Orange cue and blank keycaps, both pushed out now: the callers enter a blocking
// self-flash or a reset. clear_all_displays() is one broadcast write. Not for the
// staging transfer, where the board still types.
void poly_board_unusable_cue(void) {
    poly_board_blank_keycaps();
    poly_flash_rgb_now();
}

// A refused apply: record why, show it, and give the keycaps their legends back.
static void fw_apply_show_refusal(fw_apply_verdict_t why, uint32_t size, uint32_t want, uint32_t got) {
    s_fw_fail_why  = why;
    s_fw_fail_size = size;
    s_fw_fail_want = want;
    s_fw_fail_got  = got;
    oled_fw_failed_screen();
    s_fw_notice_at    = timer_read();
    s_fw_notice_armed = true;
    set_displays(get_local_state()->contrast, false);
    request_disp_refresh();
}

// True when a stage ran and the pass must end here.
bool fw_apply_tick(void) {
    // One stage per pass: the console only drains from the main loop, so each stage's
    // marker gets out before a call that may never return. And no stage may interleave
    // with the rest of housekeeping while core1 is locked out.
    // ⚠️ Function scope: a new BEGIN mid-sequence clears s_commit_pending, and the
    // else-branch below must reset this, or the next apply skips clear_keyboard() and
    // save_all_dirty().
    static uint8_t apply_step = 0;
    if (fw_staging_commit_pending()) {
        switch (apply_step) {
            case 0:
                // The matrix is never scanned again: a held key would auto-repeat on
                // the host until USB drops.
                clear_keyboard();
                poly_board_unusable_cue();
                // Flushed fully before the blocking self-flash; both halves. Its ~26 ms
                // of I2C also lets the clear_keyboard() report leave.
                oled_fw_apply_screen();
                uprintf("APPLY 1/4: keys cleared, RGB + keycaps blanked, OLED flushed\n");
                apply_step = 1;
                return true;
            case 1:
                // Save settings now: this path never runs shutdown_quantum.
                // ⚠️ Under the core1 lockout: it can force a wear-levelling erase, and a
                // core1 XIP fetch then stalls the bus.
                // ⚠️ Released before returning: the main loop may dispatch an overlay
                // to core1 with a blocking FIFO push, which hangs core0 if core1 is held.
                core1_hold();
                save_all_dirty();
                core1_release();
                uprintf("APPLY 2/4: EEPROM flushed with core1 held off\n");
                apply_step = 2;
                return true;
            case 2: {
                // Verify the staged bytes in flash, then return so the line goes out.
                uint32_t size = 0, want = 0, got = 0;
                // Out-params are untouched on FW_APPLY_NO_IMAGE.
                const fw_apply_verdict_t why = fw_staging_verify_staged_flash(&size, &want, &got);
                uprintf("APPLY 3/4: staged %lu B (%lu sectors) crc want=%08lx got=%08lx -> %s\n",
                        (unsigned long)size,
                        (unsigned long)((size + 4095u) / 4096u),
                        (unsigned long)want, (unsigned long)got,
                        why == FW_APPLY_OK      ? "OK"
                        : why == FW_APPLY_NO_IMAGE ? "NO IMAGE"
                                                   : "MISMATCH");
                if (why != FW_APPLY_OK) {
                    uprintf("APPLY: refusing to overwrite firmware from a bad staged image\n");
                    fw_staging_cancel_apply();
                    apply_step = 0;
                    // ⚠️ The one path that returns: undo the unusable cue.
                    fw_apply_show_refusal(why, size, want, got);
                    return true;
                }
                apply_step = 3;
                return true;
            }
            default:
                // ⚠️ fw_staging_do_apply() runs with IRQs off for seconds and resets from
                // inside, so nothing can be painted after this; the apply screen names
                // the reboot. If the 3/4 line is the last in the log, the copy did not
                // return.
                apply_step = 0;
                fw_staging_apply_and_reboot();
                // Only reached when the apply was refused. Restores the core1 service
                // in case a refusal ever follows the halt.
                (void)core1_restore_service();
                // Take the screen back, showing which refusal it was (~25 ms CRC).
                {
                    uint32_t size = 0, want = 0, got = 0;
                    fw_apply_verdict_t why = fw_staging_verify_staged_flash(&size, &want, &got);
                    if (why == FW_APPLY_OK) why = FW_APPLY_NO_IMAGE;
                    fw_apply_show_refusal(why, size, want, got);
                }
                break;
        }
    } else if (apply_step != 0) {
        // Disarmed part-way (a new BEGIN): the next apply starts at stage 0.
        uprintf("APPLY: disarmed at stage %u — sequence reset\n", (unsigned)apply_step);
        apply_step = 0;
    }
    if (fw_staging_reboot_pending()) {
        clear_keyboard();   // same as above: no further matrix scan before the reset
        // No orange here: a plain reboot is not an apply, and the master shows no cue.
        poly_board_blank_keycaps();
        // Flushed now: mcu_reset() below never returns.
        oled_fw_restart_screen();
        // A handedness change: the split handler only recorded it (~20 ms budget,
        // and this write can erase a sector).
        poly_hand_flush_pending();
        // ⚠️ Under the core1 lockout, like apply stage 1 (wear-levelling erase).
        // ⚠️ Release before mcu_reset(): the PSM FRCE_OFF bit survives a processor
        // reset, and the next boot's multicore_launch_core1() waits forever.
        core1_hold();
        save_all_dirty();   // persist before the full-chip reset — this path skips shutdown_quantum too
        core1_release();
        mcu_reset();   // QK_REBOOT slave path — clean full-chip reset; never returns
    }
    fw_staging_process_deferred();

    // The slave's deferred font-pack reload (~50 ms, too long for the split callback),
    // then a keycap refresh.
    if (fw_staging_process_fontpack_reload()) {
        request_disp_refresh();
    }
    return false;
}
