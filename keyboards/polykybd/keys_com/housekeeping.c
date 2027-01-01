// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Phases of housekeeping_task_user() that need nothing private to poly_keymap.c: the
// macro-recorder and confirm-prompt state the slave mirrors, the LTR-559 telemetry and
// drive, the idle fade state machine, and the master-authoritative synced fields.

#include QMK_KEYBOARD_H

#include "print.h"

#include "keys_com/poly_keymap.h"            // poly_suspend()
#include "keys_com/poly_os.h"                // POLY_OS_AUTO_FLAG
#include "keys_com/poly_macro_record.h"      // the on-keyboard macro recorder
#include "keys_com/poly_keymap_internal.h"   // poly_apply_draw_script()
#include "keys_com/user_lang_type.h"         // user_lang_type_latin(), user_lang_type_makes_text()
#include "lib/system/state.h"                // poly_sync_t and the settings getters
#include "lib/split_link/bridge_helper.h"    // is_usb_host_side()
#include "lib/drivers/fw_staging.h"          // the unsigned-image confirmation
#include "base/com.h"                        // STATUS_DISP_ON, DISP_IDLE, IDLE_TRANSITION
#include "base/update.h"                     // the idle timer, request_disp_refresh()
#include "base/idle_style.h"                 // idle_style_desc()
#include "base/status_brightness.h"          // get_active_brightness()
#include "lib/drivers/helpers.h"             // PK_MAX
#include "features/anim/startup_anim.h"      // startup_anim_active()
#include "features/anim/tutorial.h"          // tutorial_active()
#include "doom/doom_mode.h"                  // the Doom game mode, screensaver and pack prompt

// The LTR-559 driver is the polykybd/polymod_ltr559 community module; see the note at
// the same include in poly_keymap.c.
#ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
#    include "polymod_ltr559.h"
#    define LTR559_LOG_MS 600000   // sensor telemetry log cadence: 10 min
#endif
#include "lib/peripherals/ltr559_policy.h"   // poly_ltr559_drive() (POLYKYBD_LTR559_DRIVE)


// On-keyboard macro recording. The master owns the gesture; the state is mirrored into
// the synced struct so the slave draws its half of the slot picker. Outside the
// !fw_up_active gate, like the FW-2 prompt, so the dialog can always be answered.
void macro_rec_sync_tick(void) {
    if (is_keyboard_master()) {
        poly_macro_rec_tick();
        poly_sync_t *rec_state = access_local_state();
        const uint8_t rs = (uint8_t)poly_macro_rec_state();
        const uint8_t rl = poly_macro_rec_slot();
        if (rec_state->rec_state != rs || rec_state->rec_slot != rl) {
            rec_state->rec_state = rs;
            rec_state->rec_slot  = rl;
            request_disp_refresh();
        }
        // Hold the idle countdown off during the gesture, as for the FW-2 prompt: idle
        // would dim the picker, and the waking key would be recorded.
        if (rs != (uint8_t)POLY_REC_IDLE) {
            update_performed();
        }
    }
}

// FW-2: drive the unsigned-image confirmation prompt. The master decides;
// poly_sync_t.fw_confirm is synced so both halves show the dialog. Outside the
// !fw_up_active gate: the prompt goes up at COMMIT, after fw_up_active is cleared.
// is_keyboard_master(), not is_usb_host_side(): fw_staging verifies the signature on
// is_keyboard_master() (which the HIL images override per side).
void fw_confirm_sync_tick(void) {
    if (is_keyboard_master()) {
        fw_staging_confirm_tick();
        // Which dialog is up. FW-2 (unsigned image) outranks FW-9 (unsigned pack); they
        // cannot really coincide (doom_session_start() refuses while the stager owns the link).
        const uint8_t want = fw_staging_awaiting_confirm() ? POLY_CONFIRM_FW_IMAGE
                           : doom_pack_confirm_pending()   ? POLY_CONFIRM_DOOM_PACK
                                                           : POLY_CONFIRM_NONE;
        // The slave never sees the keypress, so the master's answer travels with
        // the rest of the synced state (state.h explains why delegating it is
        // sound, and what stays local).
        access_local_state()->doom_pack_auth_crc = doom_pack_auth_crc();
        poly_sync_t *cfm_state = access_local_state();
        if (cfm_state->fw_confirm != want) {
            cfm_state->fw_confirm = want;
            if (want) {
                // Release keys still registered host-side before swallowing events, or
                // the host auto-repeats them for the whole prompt. Same as doom_begin().
                clear_keyboard();
            }
            request_disp_refresh();
        }
        // Hold the idle timer off while we are asking: the fade/pulse would dim
        // the prompt out from under the user (update_displays early-returns once
        // DISP_IDLE is set, so it would never be redrawn either).
        if (want) {
            update_performed();
        }
    }
}

void ltr559_housekeeping_tick(void) {
#ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
    // The module's housekeeping hook already polled the sensor this pass
    // (housekeeping_task_modules() runs first), on both halves.
    // Telemetry: only the half with the sensor logs, every LTR559_LOG_MS (10 min). This
    // rolls its own timer; if a third timed log appears, share one timer (readme.md
    // "Diagnostics" -> "Timed console logs").
    if (ltr559_available()) {
        static uint32_t s_ltr_log = 0;
        if (timer_elapsed32(s_ltr_log) >= LTR559_LOG_MS) {
            s_ltr_log = timer_read32();
            ltr559_reading_t r;
            ltr559_get_reading(&r);
            uprintf("LTR-559: lux=%u avg=%u prox=%u%s ch0=%u ch1=%u B=%u\n",
                    r.lux, ltr559_avg_lux(), r.prox, r.prox_sat ? " SAT" : "",
                    r.ch0, r.ch1, get_local_state()->contrast);
        }
    }
#    ifdef POLYKYBD_LTR559_DRIVE
    // Not while Eden or the tutorial owns the displays: the sensor pushes a fresh
    // contrast about twice a second and would dim the intro out from under itself.
    if (!startup_anim_active() && !tutorial_active()) {
        poly_ltr559_drive();   // master-side auto-brightness + idle-inhibit
    }
#    endif
#endif
}

void idle_fade_tick(void) {
    // The ONE-SHOT boot/KC_EDEN animation owns the whole idle pipeline; skip it.
    // The LOOPING Eden screensaver, however, still needs this block to run — it sets
    // DISP_IDLE, keeps contrast steady, and reaches the TURN_OFF suspend deadline.
    if(is_idle_tracking() && !(startup_anim_active() && !startup_anim_is_loop())) {
        //turn off displays
        // Full uint32 elapsed via timer_elapsed32 — no sign gate, so idle keeps
        // working past ~24.86 days of uptime (when timer_read32() sets bit 31).
        uint32_t elapsed_time_since_update = get_time_since_last_update();
        if (is_usb_host_side()) {
            poly_sync_t* local_state = access_local_state();
            uint8_t  contrast = local_state->contrast;
            uint8_t  flags = local_state->flags;

            flags |= STATUS_DISP_ON;
            flags &= ~((uint8_t)IDLE_TRANSITION);

            // The idle delay is a setting (enum poly_idle_timeout, HID cmd 40), read every
            // pass, so shortening it below the elapsed time idles on the next pass.
            const uint32_t idle_after_ms = get_idle_timeout_ms();
            if(elapsed_time_since_update > idle_after_ms && contrast >= MIN_BRIGHT && (flags & DISP_IDLE)==0) {
                int32_t time_after = elapsed_time_since_update - idle_after_ms;
                int16_t brightness = ((FADE_TRANSITION_TIME - time_after) * get_active_brightness()) / FADE_TRANSITION_TIME;

                //transition to pulsing mode
                if(brightness<=MIN_BRIGHT) {
                    // Log the configured style: pulse, jitter and a failed iddqd all take
                    // the pulse branch below.
                    const uint8_t            style = get_idle_style();
                    const idle_style_desc_t *desc  = idle_style_desc(style);
                    if (desc->enter == IDLE_ENTER_DOOM && doom_screensaver_start()) {
                        // Doom attract screensaver: no DISP_IDLE, IDLE_TRANSITION cleared
                        // (which restores brightness). doom_tick() holds last_update and
                        // hands over to the TURN_OFF suspend at its deadline.
                        contrast = get_active_brightness();
                        uprintf("Transition to idle [style=%s] - doom screensaver\n", desc->name);
                    } else if (desc->enter == IDLE_ENTER_STEADY) {
                        // A style that draws the keycaps itself (Eden): DISP_IDLE as for the
                        // pulse (wake-on-key, TURN_OFF and the slave's flag work), but a dim,
                        // steady contrast; the renderer moves its own pixels.
                        contrast = desc->steady_contrast;
                        flags |= DISP_IDLE;
                        uprintf("Transition to idle [style=%s] - %s screensaver\n", desc->name, desc->name);
                    } else {
                        contrast = DISP_OFF;
                        flags |= DISP_IDLE;
                        flags |= IDLE_TRANSITION;
                        // A DOOM style here means doom_screensaver_start() refused, and the
                        // pulse runs instead; log that.
                        uprintf("Transition to idle [style=%s] - pulsing%s\n", desc->name,
                                desc->enter == IDLE_ENTER_DOOM ? " (doom unavailable)" : "");
                    }
                } else if(brightness>FULL_BRIGHT) {
                    contrast = FULL_BRIGHT;
                    flags |= IDLE_TRANSITION;
                    uprint("Limiting brightness\n");
                } else{
                    contrast = brightness;
                    flags |= IDLE_TRANSITION;
                }
            } else if(elapsed_time_since_update > get_turn_off_deadline_ms()) {
                uprint("Turning off\n");
                poly_suspend();
                disable_idle_tracking();
                contrast = local_state->contrast;
                flags = local_state->flags;
            } else if((flags & DISP_IDLE)!=0) {
                const idle_style_desc_t *desc = idle_style_desc(get_idle_style());
                if (desc->enter == IDLE_ENTER_STEADY) {
                    // The style's renderer owns the visuals (Eden: eden_idle_tick());
                    // keep the panel DIM and steady and DON'T compute a pulse contrast
                    // (a per-pass contrast diff would call kdisp_idle() and fight it).
                    contrast = desc->steady_contrast;
                } else {
                    int32_t time_after = PK_MAX(elapsed_time_since_update - idle_after_ms - FADE_TRANSITION_TIME, 0)/300;
                    contrast = time_after%50;
                    // In JITTER style each key relocates its own legend independently as
                    // it pulses dark (kdisp_idle) — there is no shared per-cycle offset
                    // to compute here; only the pulse `contrast` drives both halves.
                }
            } else {
                flags &= ~((uint8_t)DISP_IDLE);
            }

            local_state->contrast = contrast;
            local_state->flags = flags;
            // Sync the active idle style so the slave jitters in lockstep with us.
            local_state->idle_style = get_idle_style();
        }
    }
}

void master_state_sync_tick(void) {
    // Refresh the synced active OS every pass, on the master only: it resolves pin, host
    // push and USB detection, and on the slave get_active_os() would overwrite the
    // synced value. The diff sync sends it only on change.
    if (is_usb_host_side()) {
        uint8_t os = (uint8_t)(get_active_os() | (get_os_auto_mode() ? POLY_OS_AUTO_FLAG : 0));
        if (access_local_state()->active_os != os) {
            access_local_state()->active_os = os;
            request_disp_refresh();   // OS or auto/pin mode changed -> re-render legends + icon
        }
        user_lang_type_task();
        const uint8_t typing = (user_lang_type_latin() ? TYPING_LATIN : 0u) | (user_lang_type_makes_text() ? TYPING_MAKES_TEXT : 0u) |
                               (user_lang_type_after_digit(true) ? TYPING_AFTER_DIGIT : 0u);
        if (access_local_state()->typing_flags != typing) {
            access_local_state()->typing_flags = typing;
            request_disp_refresh();   // Hangul or Latin letters, the legend of KC_IME or of the full stop
        }
        // Master-authoritative glyph script; the slave re-renders on the diff. During
        // the tutorial's chapter 3 the preview's script is used instead
        // (poly_apply_draw_script()); otherwise get_glyph_script().
        poly_apply_draw_script();
        // Master-authoritative keycap legend size, adopted + re-rendered by the
        // slave the same way.
        if (access_local_state()->glyph_size != get_glyph_size()) {
            access_local_state()->glyph_size = get_glyph_size();
            request_disp_refresh();   // size changed -> re-render every main legend
        }
        // Glyph-script placement (cmd 30 v26), adopted + re-rendered the same way.
        if (access_local_state()->glyph_place != get_glyph_place()) {
            access_local_state()->glyph_place = get_glyph_place();
            request_disp_refresh();
        }
        // Idle style and timeout, every pass, so the KC_IDLE_STYLE / KC_IDLE_TIMEOUT
        // legends on the SLAVE half follow a change made here. idle_fade_tick()
        // also writes idle_style, but only while idle tracking runs.
        if (access_local_state()->idle_style != get_idle_style() ||
            access_local_state()->idle_timeout != get_idle_timeout()) {
            access_local_state()->idle_style   = get_idle_style();
            access_local_state()->idle_timeout = get_idle_timeout();
            request_disp_refresh();   // re-render the two setting legends
        }
        // Doom game mode, synced so the slave shows only the game controls (and the
        // weapon pad). No master refresh: the game blitter owns its keycaps and
        // doom_exit() restores them. 2 = attract screensaver: no pad/ESC legends, every
        // keycap belongs to the mirror blitter.
        uint8_t doom_want = doom_mode_active() ? (doom_mode_screensaver() ? 2 : 1) : 0;
        if (access_local_state()->doom_ctl != doom_want) {
            // Breadcrumb: this is the value the next POLY sync carries to the
            // slave — "slave stayed in game mode" reports hinge on it.
            uprintf("doom ctl -> %u\n", doom_want);
        }
        access_local_state()->doom_ctl = doom_want;
        uint8_t wpn_owned = 0, wpn_ready = 0;
        if (access_local_state()->doom_ctl) {
            doom_weapon_state(&wpn_owned, &wpn_ready);
        }
        access_local_state()->doom_wpn_owned = wpn_owned;
        access_local_state()->doom_wpn_ready = wpn_ready;
    }
}
