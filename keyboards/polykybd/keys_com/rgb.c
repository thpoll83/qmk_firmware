// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The key-matrix LEDs: rgb_matrix_indicators_kb() picks what the LEDs show each frame
// (flash cue, Doom cue, the slave's display-off state, tutorial and AI mode; a
// bootloader entry keeps the running effect), flash_rgb_tick() drives the flash cue,
// the RM_* adjust keys repeat while held, and rgb_save_settings() stores the lights for
// the host. Only with RGB_MATRIX_ENABLE.

#include QMK_KEYBOARD_H

#include "keys_com/poly_keymap_internal.h"   // flash_rgb_tick(), rgb_adjust_key_down/up()
#include "lib/system/state.h"                // get_local_state()
#include "lib/drivers/fw_staging.h"          // fw_staging_commit_pending(), fw_staging_fw_up_active()
#include "base/com.h"                        // STATUS_DISP_ON
#include "base/rgb_save.h"                   // rgb_save_enabled()
#include "features/anim/tutorial_rgb.h"      // tutorial_rgb_paint()
#include "features/modes/ai_mode.h"          // ai_rgb_paint()
#include "doom/doom_mode.h"                  // doom_rgb_indicators()

#ifdef RGB_MATRIX_ENABLE

// Font-pack / firmware flash: the whole matrix breathes cyan so the user does not
// unplug. Only the per-frame LED buffer is written, so the previous effect returns
// afterwards. flash_rgb_tick() holds the cue briefly across gaps between bundles and
// turns RGB on (and off again) if it was off.
#define FLASH_RGB_HOLD_MS 2500
// The slave shows the cue this much later to match the master, whose LED task runs only
// about every 80 ms while it relays chunks. Measured on the HIL rig: master 47.6 to
// 60.2 ms behind. Re-measure if staging speed changes (the rig's phase check reports it).
#define FLASH_RGB_SLAVE_LAG_MS 50u
static bool     s_flash_rgb_active      = false;
static bool     s_flash_rgb_was_enabled = false;
static uint16_t s_flash_rgb_seen        = 0;
static uint16_t s_flash_rgb_first       = 0;      // when this episode's cue was first wanted
static bool     s_flash_rgb_first_set   = false;
static bool     s_flash_rgb_staging     = false;  // the episode began with staged chunks

// Continuously suppress RGB on the bridge when display is off.
// The split transport may re-enable RGB by copying master's rgb_matrix_config; this
// indicator callback runs every render cycle (before flush) and zeros the LED buffer,
// ensuring LEDs stay dark regardless of what the transport wrote to enable.
bool rgb_matrix_indicators_kb(void) {
    if (s_flash_rgb_active) {
        // The split's shared clock, so both halves breathe in step (each half's own
        // timer counts from its own boot). Apply and the FW-2 prompt stream no chunks,
        // so the slave needs no delay there.
        bool     cant_type = fw_staging_commit_pending() || get_local_state()->fw_confirm;
        uint32_t now       = sync_timer_read32();
        if (!is_keyboard_master() && !cant_type) now -= FLASH_RGB_SLAVE_LAG_MS;   // see the define
        uint8_t phase = (uint8_t)(now >> 3);                    // ~2 s cycle
        uint8_t tri   = phase < 128 ? phase : (uint8_t)(255 - phase);  // triangle breath 0..127..0
        uint8_t v     = 5 + (tri >> 2);                         // ~5..36 (half brightness — bright enough)
        if (cant_type) {
            // Applying the staged firmware → reboot imminent, you can't type → orange.
            // The FW-2 confirmation prompt joins it: while it is up every key except
            // A/R is swallowed, which is exactly the "can't type" state orange means.
            rgb_matrix_set_color_all(v, v >> 2, 0);            // breathing orange
        } else {
            // Staging a font pack OR firmware: the board still runs and you can keep
            // typing, so use the calm cyan/green-blue cue (orange is reserved for the
            // apply and the FW-2 prompt = "can't type" states).
            rgb_matrix_set_color_all(0, v, v);                 // breathing cyan
        }
        return false;
    }
    // Doom sound->RGB cue (doom_mode.c): while game mode runs, the matrix is
    // the game's "speaker" — yellow fire flash, blue world sounds, red base
    // as health degrades. False = it painted this frame. Inline pass-through
    // when the game isn't compiled in.
    if (!doom_rgb_indicators()) {
        return false;
    }
    if (!is_keyboard_master()) {
        if ((get_local_state()->flags & STATUS_DISP_ON) == 0) {
            rgb_matrix_set_color_all(0, 0, 0);
            return false;
        }
    }
    if (tutorial_rgb_paint()) return false;   // the first-run show and the lesson
    ai_rgb_paint();   // agent states on the number row; other LEDs keep the effect
    return rgb_matrix_indicators_user();
}

// Drive the flash RGB attention effect from the fw_up state (master + slave).
void flash_rgb_tick(void) {
    // Light the matrix while a flash stages, while an apply is pending (commit_pending:
    // the orange reboot cue), and during the FW-2 prompt (synced, both halves).
    // ⚠️ Staging lights the cue from the first written chunk, not from BEGIN: during
    // the erase the master's LED task hardly runs, so the halves started far apart.
    // Chunks flow only after both halves erased. The status OLED shows the update
    // screen from BEGIN.
    const bool staging = fw_staging_fw_up_active() && fw_staging_written();
    if (staging || fw_staging_commit_pending() || get_local_state()->fw_confirm) {
        s_flash_rgb_seen   = timer_read();
        if (!s_flash_rgb_first_set) {
            s_flash_rgb_first     = s_flash_rgb_seen;
            s_flash_rgb_first_set = true;
            s_flash_rgb_staging   = staging;
        }
    }
    // The slave starts and ends the cue FLASH_RGB_SLAVE_LAG_MS later, as it breathes
    // later. Only for an episode that began with staged chunks; a standalone apply or
    // prompt starts and ends on the same pass on both halves.
    const uint16_t lag  = (is_keyboard_master() || !s_flash_rgb_staging) ? 0 : FLASH_RGB_SLAVE_LAG_MS;
    const bool     held = s_flash_rgb_first_set &&
                          timer_elapsed(s_flash_rgb_seen) < FLASH_RGB_HOLD_MS + lag;
    if (!held) s_flash_rgb_first_set = false;   // the next episode starts afresh
    // Once on, the start is not checked again: timer_elapsed() wraps after 65 s,
    // and a staging takes longer than that.
    bool want = held && (s_flash_rgb_active || timer_elapsed(s_flash_rgb_first) >= lag);
    if (want && !s_flash_rgb_active) {
        s_flash_rgb_active      = true;
        s_flash_rgb_was_enabled = rgb_matrix_is_enabled();
        if (!s_flash_rgb_was_enabled) rgb_matrix_enable_noeeprom();
    } else if (!want && s_flash_rgb_active) {
        s_flash_rgb_active = false;
        if (!s_flash_rgb_was_enabled) rgb_matrix_disable_noeeprom();  // mode/color auto-restore
    }
}


#define RGB_REPEAT_INITIAL_DELAY_MS 400
#define RGB_REPEAT_RATE_MS          40

static uint16_t rgb_held_keycode        = KC_NO;
static deferred_token rgb_repeat_token  = INVALID_DEFERRED_TOKEN;

static void apply_rgb_adjust(uint16_t keycode) {
    switch (keycode) {
        case RM_VALU: rgb_matrix_increase_val_noeeprom();   break;
        case RM_VALD: rgb_matrix_decrease_val_noeeprom();   break;
        case RM_HUEU: rgb_matrix_increase_hue_noeeprom();   break;
        case RM_HUED: rgb_matrix_decrease_hue_noeeprom();   break;
        case RM_SATU: rgb_matrix_increase_sat_noeeprom();   break;
        case RM_SATD: rgb_matrix_decrease_sat_noeeprom();   break;
        case RM_SPDU: rgb_matrix_increase_speed_noeeprom(); break;
        case RM_SPDD: rgb_matrix_decrease_speed_noeeprom(); break;
        default: break;
    }
}

static uint32_t rgb_repeat_callback(uint32_t trigger_time, void* cb_arg) {
    if (rgb_held_keycode == KC_NO) return 0;
    apply_rgb_adjust(rgb_held_keycode);
    return RGB_REPEAT_RATE_MS;
}

// An RM_* adjust key went down: apply one step now and repeat while it is held.
void rgb_adjust_key_down(uint16_t keycode) {
    rgb_held_keycode = keycode;
    apply_rgb_adjust(keycode);
    rgb_repeat_token = defer_exec(RGB_REPEAT_INITIAL_DELAY_MS, rgb_repeat_callback, NULL);
}

// The RM_* adjust key went up: stop the repeat and save the result to EEPROM.
void rgb_adjust_key_up(void) {
    rgb_held_keycode = KC_NO;
    cancel_deferred_exec(rgb_repeat_token);
    rgb_repeat_token = INVALID_DEFERRED_TOKEN;
    eeconfig_update_rgb_matrix(&rgb_matrix_config);
}

// A save has stored an RGB_ON that the display sync has not applied yet.
static bool s_switch_stored = false;

// Store the current lights as the user's setting (protocol v57). `op`: enum poly_rgb_save.
// Refused while something else has the matrix (the flash cue, the tutorial, Doom): its
// values would be stored as the user's.
bool rgb_save_settings(uint8_t op) {
    if (op >= RGB_SAVE_COUNT) return false;
    if (s_flash_rgb_active || tutorial_rgb_owns() || get_local_state()->doom_ctl != 0 || doom_rgb_override()) return false;
    poly_sync_t* local_state = access_local_state();
    const bool on = rgb_save_enabled(op, rgb_matrix_is_enabled(),
                                     test_flag(local_state->flags, STATUS_DISP_ON),
                                     test_flag(local_state->flags, RGB_ON));
    rgb_config_t stored = rgb_matrix_config;
    stored.enable       = on;
    eeconfig_update_rgb_matrix(&stored);
    // The wake path and the toggle key read RGB_ON: without this, lights switched off
    // by the host come back when the displays wake.
    // Against the last synced state: a second save before the sync keeps the mark.
    s_switch_stored    = on != test_flag(get_global_state()->flags, RGB_ON);
    local_state->flags = set_flag(local_state->flags, RGB_ON, on);
    return true;
}

bool rgb_take_switch_stored(void) {
    const bool stored = s_switch_stored;
    s_switch_stored   = false;
    return stored;
}
#endif
