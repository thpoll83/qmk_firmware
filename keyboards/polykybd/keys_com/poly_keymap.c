// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Shared keymap logic for every variant (split72, split42). Each variant's
// keymaps/default/keymap.c holds only data: keymaps[], encoder_map[], g_led_config.
// Variant differences come from QMK_KEYBOARD_H (the variant header: POLY_DISP_ROW_0/3,
// POLY_SPLASH_*) and #ifdef RGB_MATRIX_ENABLE / POINTING_DEVICE_ENABLE.
#include QMK_KEYBOARD_H

#include <hardware/flash.h>
#include "poly_keymap.h"   // our own exports — declarations checked against the definitions below
#include "lib/split_link/bridge_helper.h"
#include "dev/profiling/loop_profile.h"
#include "lib/fw_update/split_fw_up.h"
#include "lib/fw_update/fw_apply.h"   // fw_apply_tick(), fw_apply_screen_tick()
#ifdef POLYKYBD_BULK_PIPE
#    include "lib/hid/poly_pipe.h"
#endif
#include "uni.h"
#include "lib/split_link/side.h"
#include "lib/display/fill_overlay.h"
#include "lib/hid/mac_compose.h"   // mac_compose_set (protocol v38)
#include "lib/drivers/disp_array.h"
#include "lib/drivers/spi_helper.h"
#include "lib/drivers/shift_reg.h"
#include "fonts/gfx_used_fonts.h"
#include "base/fontpack.h"                // g_all_fonts/g_all_font_count + loader
#include "features/modes/midi_legend.h"                 // QK_MIDI_* legends from the synced MIDI settings
#include "base/ime_key_plan.h"           // what KC_IME sends, per language and OS

// Country flags are in the external-flash font pack (g_all_fonts); the label font
// stays resident as the no-pack fallback.
#include "fonts/nano_font.h"          // 10px label font under the flags
#include "fonts/util_font.h"         // mid (10px) utility-label font
#include "features/anim/demo_mode.h"              // the showroom demo loop (KC_DEMO)
#include "features/modes/mines_mode.h"                   // the idle-screen mine sweeper (hold Hyper while idle)
#include "features/modes/ai_mode.h"                      // AI mode: agent cards on the number row (KC_AI)
#include "features/anim/key_attention.h"            // cmd 47: the focus ripple on a key
#include "features/anim/host_tutorial.h"            // cmd 49: the host tutorial (text, spotlight, events)
#include "keys_com/regional_flags.h"                // cmd 54: regional flags, housekeeping
#include "ime_candidates.h"
#include "features/anim/focus_ring.h"                 // the reusable "point at this key" ripple
#include "features/anim/screen_fx.h"                  // screen_fx_overlay(): particles over the legends
#include "features/anim/menu_cascade.h"             // menu_cascade_hidden()
#include "features/anim/tutorial_rgb.h"             // the key LEDs during the show and the lesson
#include "lib/system/boot_diag.h"                    // emit_boot_banner(), splash_progress(), SPLASH_DONE
#include "lib/drivers/crash_record.h"            // crash_record_init(), the watchdog, the phase breadcrumb
#include "dev/diag/usb_stress.h"              // no-op unless -e POLYKYBD_USB_STRESS=yes
#include "dev/diag/power_diag.h"              // no-op unless -e POLYKYBD_POWER_DIAG=yes
#include "base/status_brightness.h"      // one brightness scale for keycaps + status OLED
#include "lib/split_link/slave_data.h"                   // slave_data_register(), slave_data_crash_pull_tick()

// The LTR-559 driver is the polymod_ltr559 community module; this file holds the
// PolyKybd policy on top of it (auto-brightness, idle-inhibit, telemetry).
#ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
#    include "polymod_ltr559.h"
#endif
#include "poly_macro_record.h"
#include "lang/lang_lut.h"
#include "poly_combos.h"
#include "user_lang.h"           // user language slots (cmd 51): codes, IME family, housekeeping
#include "lib/hid/hid_com.h"     // hid_usb_watch_tick() (HIL builds)
#include "keycode_helper.h"
#include "latin_picker.h"         // the Intl latin-variation picker and remap
#include "poly_keymap_internal.h"  // helpers shared with the files split out of this one
#include "doom/doom_mode.h"   // Doom easter egg (inline no-ops unless POLYKYBD_DOOM)
#include "lib/display/status_idle.h"          // the status panel's idle screen (split72 only)
#include "polymod_os_actions.h"
#include "features/emoji/emoji_layer.h"
#include "lang_layer.h"
#include <string.h>


// For fontpack_init() in board_init.c, which cannot include fonts/gfx_used_fonts.h.
const uint8_t resident_font_count = (uint8_t)RESIDENT_FONT_COUNT;
_Static_assert(RESIDENT_FONT_COUNT <= FONTPACK_MAX_RESIDENT,
               "raise FONTPACK_MAX_RESIDENT (base/fontpack.h): g_all_fonts would drop pack fonts");

// ⚠️ The KC_OS_* range and enum poly_os map by position onto polymod_os_actions' rows
// and columns. These asserts are the whole contract; every row is pinned because an
// insertion on one side would shift every action after it.
_Static_assert(KC_OS_COPY       - KC_OS_ACTION_BASE == OSA_COPY,       "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_CUT        - KC_OS_ACTION_BASE == OSA_CUT,        "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_PASTE      - KC_OS_ACTION_BASE == OSA_PASTE,      "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_UNDO       - KC_OS_ACTION_BASE == OSA_UNDO,       "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_REDO       - KC_OS_ACTION_BASE == OSA_REDO,       "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_SELALL     - KC_OS_ACTION_BASE == OSA_SELALL,     "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_FIND       - KC_OS_ACTION_BASE == OSA_FIND,       "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_LOCK       - KC_OS_ACTION_BASE == OSA_LOCK,       "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_SCRSHOT    - KC_OS_ACTION_BASE == OSA_SCRSHOT,    "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_SEARCH     - KC_OS_ACTION_BASE == OSA_SEARCH,     "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_APP_SWITCH - KC_OS_ACTION_BASE == OSA_APP_SWITCH, "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_WIN_SWITCH - KC_OS_ACTION_BASE == OSA_WIN_SWITCH, "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_EMOJI      - KC_OS_ACTION_BASE == OSA_EMOJI,      "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_WORD_LEFT  - KC_OS_ACTION_BASE == OSA_WORD_LEFT,  "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_WORD_RIGHT - KC_OS_ACTION_BASE == OSA_WORD_RIGHT, "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_LINE_HOME  - KC_OS_ACTION_BASE == OSA_LINE_HOME,  "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_LINE_END   - KC_OS_ACTION_BASE == OSA_LINE_END,   "KC_OS_* order must match enum polymod_os_action");
_Static_assert(KC_OS_ACTION_END - KC_OS_ACTION_BASE == OSA_ACTION_COUNT, "the KC_OS_* range and the chord table must be the same length");
// …and the six shared OS values, which is what makes poly_os_action_column()'s
// pass-through half correct (the GNOME/KDE refinements are folded, not shared).
_Static_assert((int)POLY_OS_UNKNOWN == (int)OSA_OS_UNKNOWN, "enum poly_os must match enum polymod_os_action_os");
_Static_assert((int)POLY_OS_WINDOWS == (int)OSA_OS_WINDOWS, "enum poly_os must match enum polymod_os_action_os");
_Static_assert((int)POLY_OS_MACOS   == (int)OSA_OS_MACOS,   "enum poly_os must match enum polymod_os_action_os");
_Static_assert((int)POLY_OS_LINUX   == (int)OSA_OS_LINUX,   "enum poly_os must match enum polymod_os_action_os");
_Static_assert((int)POLY_OS_ANDROID == (int)OSA_OS_ANDROID, "enum poly_os must match enum polymod_os_action_os");
_Static_assert((int)POLY_OS_IOS     == (int)OSA_OS_IOS,     "enum poly_os must match enum polymod_os_action_os");

_Static_assert(KC_L4 - KC_L0 == 4 && _L4 - _L0 == 4, "KC_L0 ... KC_L4 maps onto _L0.._L4 by offset");

/*[[[cog
import cog
import os
from textwrap import wrap
import os, sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(cog.inFile)), "../lang")))
import lang_table  # the YAML in lang/lut/, read like the old lang_lut.xlsx
wb = lang_table.load_workbook()
sheet = wb['key_lut']

languages = []
lang_index = 0
lang_key = sheet["B1"].value
while lang_key:
    lang_key = lang_key.replace("-", "")
    languages.append(lang_key)
    lang_index = lang_index + 1
    lang_key = sheet.cell(row = 1, column = 2 + lang_index*4).value
]]]*/
//[[[end]]]


static_assert(FLASH_PAGE_SIZE==256, "Flash page size changed");

// KCL_* and LANG_* come from the same ordered language list, so
// LANG_xx == (KCL_xx - KCL_ENUS). Asserted at both ends.
static_assert((int)LANG_DEDE == (int)(KCL_DEDE - KCL_ENUS), "KCL_/LANG_ enum order drift");
static_assert((int)(KCL_END - KCL_ENUS) == NUM_LANG, "KCL_ enum length != NUM_LANG");

uint16_t kcl_for_lang(poly_lang_t lang) {
    return (uint16_t)(KCL_ENUS + lang);
}

// The LANG index of a language keycode (KCL_ENUS + n), or -1.
int16_t kcl_lang_index(uint16_t keycode) {
    if (keycode >= KCL_ENUS && keycode < KCL_END) {
        return (int16_t)(keycode - KCL_ENUS);
    }
    return -1;
}

// The LANG index of a stored language keycode of firmware before protocol 47, or -1.
// Only the one-time moves of the keymap (board_init.c) and the combos (poly_combos.c)
// read these values.
int16_t kcl_old_lang_index(uint16_t keycode) {
    if (keycode >= KCL_OLD_FIRST && keycode < KCL_OLD_FIRST + KCL_OLD_COUNT) {
        return (int16_t)(keycode - KCL_OLD_FIRST);
    }
    if (keycode >= KCL_OLD_TAIL_FIRST && keycode <= 0x7FFFu) {
        const uint16_t lang = (uint16_t)(KCL_OLD_COUNT + (keycode - KCL_OLD_TAIL_FIRST));
        return lang < NUM_LANG ? (int16_t)lang : -1;
    }
    return -1;
}

// keymaps[] / encoder_map[] / g_led_config are defined in each variant's keymap.c
// (declaration in poly_keymap_internal.h). disp_row_* come from the variant header.
const struct display_info disp_row_0 = { POLY_DISP_ROW_0 };
const struct display_info disp_row_3 = { POLY_DISP_ROW_3 };


bool display_wakeup(keyrecord_t* record);
void update_displays(enum refresh_mode mode);
void set_displays(uint8_t contrast, bool idle);
void set_selected_displays(int8_t old_value, int8_t new_value);
void toggle_stagger(bool new_state);
void oled_update_buffer(void);
void poly_suspend(void);


// Initializes SPI hardware for display communication after hardware reset.
void early_hardware_init_post(void) {
    spi_hw_setup();
}

// Whether the previous update_displays() pass reached the keycap render. On the
// mode->render edge the dirty-window bboxes are invalidated so the mode's drawing is erased.
static bool s_disp_render_active = false;

// ---- the menu cascade's view of this file (features/anim/menu_cascade.h) ----------------
bool poly_render_live(void) { return s_disp_render_active; }

// What the language / emoji menu shows, or 0. Built from synced state only, so the
// slave computes the same value.
uint32_t poly_menu_signature(void) {
    const uint8_t top = get_highest_layer(get_local_layer()->layer);
    if (top == _LL) {
        return 0x01000000u | ((uint32_t)lang_active_region() << 8) | lang_active_page();
    }
    if (top == _EMJ) {
        // Search mode: the content rows are letters to type on, so they appear at once.
        if (emj_search_active()) return 0u;
        return 0x02000000u | ((uint32_t)emj_active_category() << 8) | emj_active_page();
    }
    return 0u;
}

// The level update_displays() gives a keycap: the tutorial's one uniform level while it
// runs, the user's brightness otherwise, 0 while the panels are off.
uint8_t poly_panel_full_contrast(void) {
    const uint8_t c = get_local_state()->contrast;
    if (c == DISP_OFF) return 0u;
    return tutorial_active() ? (uint8_t)POLY_INTRO_CONTRAST : (uint8_t)(c - 1u);
}

// Status OLED contrast: dark while idling, otherwise the keycaps' contrast mapped onto
// this panel's range (base/status_brightness.h).
//
// ⚠️ Uses the synced local_state->contrast, not get_active_brightness(): on the slave
// g_user_brightness is updated only on an edge in split_sync.c that is skipped when the
// sync also carries DISP_IDLE or IDLE_TRANSITION, so the slave panel stayed at full.
// The idle pulse and Eden keep DISP_IDLE set, so `idle` covers them.
uint8_t status_oled_level(bool idle) {
    // ⚠️ The tutorial owns the panel level; otherwise a contrast change during the lesson
    // drops the panel to the user's level (max OLED_BRIGHTNESS, 60).
    if (tutorial_active() || startup_anim_welcome()) return (uint8_t)POLY_INTRO_STATUS_BRIGHT;
    return idle ? POLY_STATUS_IDLE_BRIGHT : poly_status_brightness(get_local_state()->contrast);
}

// The modifier that, with Intl (_ADDLANG1), opens the variation picker on the number
// row (LATIN_PICKER_MOD, poly_keymap_internal.h).
// ⚠️ Not Alt: the picker swallows the keys, so the host sees a bare Alt tap, which
// moves Windows focus to the menu bar.


// Sets layer state variable tracking the active keyboard layer.

layer_state_t layer_state_set_user(layer_state_t state) {
    access_local_layer()->layer = state;
    if(get_highest_layer(state) != _SL) {
        // Leaving settings re-hides the advanced keys, so QK_BOOT needs a deliberate
        // reveal on every visit.
        access_local_state()->settings_more = 0;
    }
    if(get_highest_layer(state) != _EMJ) {
        // Leaving the emoji layer drops the search query, so the next visit starts
        // with an empty search (the chosen mode stays).
        emj_search_on_layer_exit();
    }
    if(get_highest_layer(state) != _ADDLANG1) {
        // Leaving Intl closes the picker; else the latched Ctrl stays registered.
        latin_picker_latch_release();
        // Reset the page always: the user may hold Ctrl and page without our latch.
        latin_picker_reset_page();
        // Same reason: an abandoned remap would otherwise still be showing its
        // "pick a key" prompt on the next visit to the layer.
        latin_remap_cancel();
    }
    return state;
}

// Drop to the default layer and render it once before a flash blocks the main loop,
// so typing gives plain characters and the keycaps are legible. Called from the HID
// BEGIN handlers before fw_up activates (which freezes display updates).
void poly_prepare_for_flash(void) {
    // Exit idle first, in every form, unconditionally: housekeeping freezes the idle
    // ticks during the flash, so idle cannot end by itself.
    //   * DOOM attract runs with DISP_IDLE clear and swallows keys; screensaver only,
    //     never an active game (as in poly_force_wake()/poly_suspend()).
    //   * Eden sets DISP_IDLE, but update_displays() also returns early while
    //     startup_anim_active().
    // Mirrors display_wakeup() / poly_force_wake(). The showroom demo stops first.
    demo_stop();               // no-op unless it runs (master only)
    doom_screensaver_stop();   // self-guards: only an active attract demo
    startup_anim_stop();       // looping Eden (and a one-shot mid-flight)
    poly_sync_t* local_state = access_local_state();
    // A flash the host starts while the board is suspended wakes the panels
    // here, not through poly_set_awake_state(): bring the overlays back too.
    restore_suspended_overlays(local_state);
    local_state->flags &= ~((uint8_t)DISP_IDLE) & ~((uint8_t)IDLE_TRANSITION);
    local_state->flags |= STATUS_DISP_ON;
    local_state->contrast = get_active_brightness();
    reset_idle_jitter();       // fresh centred legends, not jittered offsets
    // Restart the idle countdown (a host command is activity). Unconditional: an awake
    // board near its timeout would otherwise fade out during the transfer.
    update_performed();
    // ⚠️ layer_reset_to(def_layer), not layer_clear(): layer_clear() falls back to QMK's
    // saved default layer, not the Poly def_layer, and the slave kept that after the flash.
    layer_reset_to(access_local_layer()->def_layer);
    // A screen effect stops too: the flash freezes its tick, and its particles would
    // stay on the keycaps for the whole transfer. Before the redraw below.
    screen_fx_stop_for_flash();
    request_disp_refresh();
    // Bridge layer and state to the slave and render, before fw_up freezes display sync.
    sync_and_refresh_displays();
}

// The LTR-559 auto-brightness + idle-inhibit policy is in ltr559_policy.c.



void housekeeping_task_user(void) {
    // Optional loop-timing probe (no-op unless POLYKYBD_LOOP_PROFILE). At the very
    // top so it measures the FULL previous iteration — matrix scan, HID, bridge.
    loop_profile_tick();
    // ⚠️ The watchdog is fed only here and in suspend_power_down_kb(): a main loop that
    // stops reaching housekeeping is the hang the crash record catches. The LOOP tag
    // closes the phase the previous pass left open.
    crash_watchdog_feed();
    (void)crash_phase_enter(CRASH_PHASE_LOOP, 0);
    usb_stress_task();   // test builds only (POLYKYBD_USB_STRESS)
    power_diag_hk_tick(); // test builds only (POLYKYBD_POWER_DIAG)
#ifdef RGB_MATRIX_ENABLE
    flash_rgb_tick();   // light the matrix while a font-pack/firmware flash runs
    tutorial_rgb_tick(); // …and own it through the first-run show and the lesson
#endif
    fw_apply_screen_tick();   // ...and keep the status OLED on the matching firmware screen

    boot_banner_housekeeping_tick();   // re-emit the boot banner for a late console
#ifdef POLYKYBD_BULK_PIPE
    poly_pipe_task();                  // drop a pipe frame the host abandoned mid-way
#endif
    slave_data_crash_pull_tick();      // master: fetch + print the slave's crash record once per link-up

    // At most one macro step per pass, outside every fw_up/idle gate: a macro is typing.
    poly_macro_tick();

    // At most one macro label to the slave per pass (each bridge may retry). Not while
    // an apply is armed: the slave is about to reboot and each bridge would stall.
    if (is_keyboard_master() && !fw_staging_commit_pending()) {
        poly_macro_label_sync_tick();
    }

    // Firmware apply steps, reboot, deferred staging and the slave's font-pack reload
    // (lib/fw_update/fw_apply.c). True = a stage ran; this pass ends.
    if (fw_apply_tick()) {
        return;
    }

    // Macro recording and the FW-2 / FW-9 prompt (housekeeping.c), outside the
    // !fw_up_active gate so the dialog can always be drawn and answered.
    macro_rec_sync_tick();
    fw_confirm_sync_tick();

    // Hold the idle countdown off during every firmware phase (poly_fw_screen() covers
    // staging, apply and the signing prompt) and the tutorial. idle_fade_tick() is not
    // behind the !fw_up_active gate, so a long flash would otherwise darken the keycaps.
    if (fw_staging_fw_up_active() || poly_fw_screen() != POLY_FW_SCREEN_NONE ||
        tutorial_active()) {
        update_performed();
    }

    // During fw_up skip EEPROM saves (~100 ms IRQ-off) and the display refresh (slave
    // SPI ~50-100 ms, master retries); both starve the split UART.
    if (!fw_staging_fw_up_active()) {
        // The only housekeeping write: the one-shot store request.
        save_all_if_requested();
        // Doom frame tick, before the display sync so the idle pipeline below does
        // not fight the game blitter.
        doom_tick();
        // Showroom demo, before the display sync (a new segment goes out this pass) and
        // before the idle block.
        demo_tick();
        // Idle mine sweeper: holds idle off while it runs; returns the board on hide or
        // after 2 min untouched. Before the idle block.
        if (is_keyboard_master()) mines_tick();
        // AI mode's latch timeout (ai_mode.h).
        if (is_keyboard_master()) ai_mode_tick();
        // A demo segment may show another language: set it before the render, or the
        // board is drawn once in the previous language. Idempotent.
        if (is_usb_host_side() && demo_active()) poly_apply_draw_script();
        // Looping Eden screensaver (IDLE_STYLE_EDEN). housekeeping_display_tick()
        // handles the one-shot boot/KC_EDEN animation.
#if defined(KEYBOARD_polykybd_split72)
        // Before eden_idle_tick(), so Eden waits for the panel flush.
        status_idle_task();
#endif
        eden_idle_tick();
        // An Eden replay the split handler recorded (it may not start one itself).
        split_sync_drain_anim_replay();
        // A keymap reset the split handler recorded (too slow to run there).
        split_sync_drain_keymap_reset();
        // Combos / tap dances the master sent: this half's flash write (cmd 48).
        poly_combos_drain_pending();
        // User language slots (cmd 51): the other half's flash writes, the master's
        // copy to it and its periodic check.
        user_lang_tick();
        // HIL builds: console lines when the raw HID reply endpoint changes state.
        hid_usb_watch_tick();
        // Eden, the chapter 1 tutorial, or the normal sync and render.
        housekeeping_display_tick();
        // The host tutorial (cmd 49): a staged report on the slave, the relay, the
        // watchdog and the layer conditions on the master, the end of a reveal.
        host_tutorial_tick();
        // Regional flags (cmd 54): the slave applies a mask the master sent, the
        // master sends its mask after a change and every 30 s.
        regional_flags_tick();
        // The candidates of the host's text conversion (cmd 55): the relay and their end.
        ime_candidates_tick();
        // The host's key attention request (cmd 47) first, then an agent that waits
        // (ai_mode.h): both run the focus ripple, one at a time.
        key_attention_tick();
        ai_attention_tick();
        // Advance the focus ripple, if one is live. Self-gating and bounded to
        // POLY_FOCUS_SLICE_MS, so an idle keyboard pays a single boolean test.
        poly_focus_tick();
        // Pending overlay-mapping repair, master only, bounded per tick.
        if (is_usb_host_side()) {
            overlay_map_repair_tick();
            // Read the slave's bundle versions for the GET_ID 'V' block (v20).
            // Self-gating: one RPC at boot and after a font-pack COMMIT.
            fw_up_slave_versions_tick();
            // Resend the stored keymap after a keymap write the slave did not
            // acknowledge. One frame per pass; returns at once when none is pending.
            keymap_relay_tick();
        }
#ifdef POLY_SPLIT_HEARTBEAT_EXPERIMENT
        // split42 experiment: pull the slave every cycle over USER_SYNC_SLAVE_DATA, to
        // test whether the link needs a frequent pull (as SPLIT_POINTING_ENABLE gave).
        // Works -> add a heartbeat to the transport; breaks -> the cause is structural.
        if (is_usb_host_side()) {
            uint8_t kind     = 0;          // SLAVE_DATA_SENSOR
            uint8_t reply[4] = {0};        // >= sizeof(ltr559_sync_t)
            (void)transaction_rpc_exec(USER_SYNC_SLAVE_DATA, sizeof(kind), &kind, sizeof(reply), reply);
        }
#endif
        ltr559_housekeeping_tick();   // LTR-559 telemetry and auto-brightness (housekeeping.c)
    } else {
        // A screen effect cannot run during the transfer: stop it and wipe its keys.
        screen_fx_flash_tick();
    }
    idle_fade_tick();           // the idle fade state machine (housekeeping.c)
    master_state_sync_tick();   // the master-authoritative synced fields (housekeeping.c)
}


// The function layer of a base layout (only `_FL`), or 0 for a layer with none.
layer_state_t get_function_layer(layer_state_t def_layer) {
    switch (def_layer) {
        case _L0:
        case _L1:
        case _L2:
        case _L3:
        case _L4:
            return _FL;
        default:
            return 0;

    }
}


// "xx-YY" for a language index, from the cog table inside to_static_text().
const uint32_t* poly_lang_code(poly_lang_t lang) {
    if(user_lang_is_slot(lang)) return user_lang_code_text(lang);   // U"" for an empty slot
    if(lang >= NUM_LANG) return U"";
    const led_t none = {0};
    return to_static_text(kcl_for_lang(lang), none);
}

// The settings keys hidden until KC_SETTINGS_MORE.
// ⚠️ Keyed on the keycode, not a position, and checked in both to_static_text() and
// process_record_user(): a blank key must not fire (QK_BOOTLOADER and QK_REBOOT are
// here). Each keycode is mapped at most once per keymap, on _SL; recheck
// settings_more_hidden() if one is mapped elsewhere.
static bool settings_key_is_gated(uint16_t keycode) {
    switch (keycode) {
        case KC_IDLE_STYLE:
        case KC_IDLE_TIMEOUT:
        case KC_GLYPH_SCRIPT:
        case LBL_TEXT:
        case KC_TOGMODS:
        case KC_TOGTEXT:
        case QK_BOOTLOADER:
        case QK_REBOOT:
        case QK_DEBUG_TOGGLE:
        case KC_DEADKEY:
        case KC_EDEN:
        case KC_DEMO:
        case KC_DEMO_KEYS:
            return true;
        default:
            return false;
    }
}

// True while the gated keys must stay blank and inert.
//
// ⚠️ Deliberately not gated on _SL being active: get_local_layer() is the synced
// snapshot and lags a layer change, so a render in that window would draw the hidden
// keys and _SL usually gets no later refresh.
bool settings_more_hidden(uint16_t keycode) {
    return settings_key_is_gated(keycode) && get_local_state()->settings_more == 0;
}

const uint32_t* to_static_text(uint16_t keycode, led_t state) {

    const uint32_t *emj = emj_display_text(keycode);
    if (emj != NULL) return emj;

    // MIDI keys show live values from the synced settings (only the master runs
    // process_midi).
#ifdef MIDI_ENABLE
    const uint32_t *midi = midi_legend(keycode, get_local_state()->midi_cfg);
    if (midi != NULL) return midi;
#endif

    const uint32_t *lng = lang_display_text(keycode);
    if (lng != NULL) return lng;

    const uint32_t* emoji = keycode_to_emoji(keycode);
    if(emoji!=NULL) {
        return emoji;
    }

    keycode = poly_mt_tap(keycode);

    const poly_sync_t* local_state = get_local_state();
#ifndef ENABLE_NUMLOCK_FOR_OSX
    if(local_state->unicode_mode == UNICODE_MODE_MACOS && keycode >= KC_NUM_LOCK && keycode <=KC_KP_DOT) {
        switch(keycode) {
            case KC_NUM_LOCK: return U"";
            case KC_KP_7:     return U"7";
            case KC_KP_8:     return U"8";
            case KC_KP_9:     return U"9";
            case KC_KP_4:     return U"4";
            case KC_KP_5:     return U"5";
            case KC_KP_6:     return U"6";
            case KC_KP_1:     return U"1";
            case KC_KP_2:     return U"2";
            case KC_KP_3:     return U"3";
            case KC_KP_0:     return U"0";
            case KC_KP_DOT:   return U".";
            default: break;
        }
    }
#endif

    // On the Intl layer Ctrl is LATIN_PICKER_MOD and gets its own legend. Checked
    // before keycode_to_static_text(), which would return the normal Ctrl glyph.
    if ((keycode == KC_LEFT_CTRL || keycode == KC_RIGHT_CTRL) &&
        get_highest_layer(get_local_layer()->layer) == _ADDLANG1) {
        return INTL_PICKER_LEGEND;
    }

    // Blank the hidden settings keys. ⚠️ Return an empty string, not NULL: NULL sends
    // update_displays() on to render_key(), which draws chrome around nothing.
    if (settings_more_hidden(keycode)) {
        return U"";
    }

    const poly_layer_t* local_layer = get_local_layer();
    // A few layouts type a sign with the space bar: Khmer U+17D2 on Windows, Persian a
    // zero-width non-joiner with Shift. The language table has a row for those; the
    // others inherit the space icon of en-US.
    if (keycode == KC_SPACE) {
        const uint32_t* sign = translate_keycode(local_state->lang, KC_SPACE, (local_layer->mods & MOD_MASK_SHIFT) != 0, state.caps_lock);
        if (sign != NULL && sign[0] != ICON_SPACE[0]) return sign;
    }

    const uint32_t* text = keycode_to_static_text(keycode, state, local_state->flags);
    if(text!=NULL) {
        return text;
    }

    switch (keycode) {
        case QK_UNICODE_MODE_MACOS:         return local_state->unicode_mode == UNICODE_MODE_MACOS ? U"Mac\r\v" ICON_SWITCH_ON : U"Mac\r\v" ICON_SWITCH_OFF;
        case QK_UNICODE_MODE_LINUX:         return local_state->unicode_mode == UNICODE_MODE_LINUX ? U"Lnx\r\v" ICON_SWITCH_ON : U"Lnx\r\v" ICON_SWITCH_OFF;
        case QK_UNICODE_MODE_WINDOWS:       return local_state->unicode_mode == UNICODE_MODE_WINDOWS ? U"Win\r\v" ICON_SWITCH_ON : U"Win\r\v" ICON_SWITCH_OFF;
        case QK_UNICODE_MODE_BSD:           return local_state->unicode_mode == UNICODE_MODE_BSD ? U"BSD\r\v" ICON_SWITCH_ON : U"BSD\r\v" ICON_SWITCH_OFF;
        case QK_UNICODE_MODE_WINCOMPOSE:    return local_state->unicode_mode == UNICODE_MODE_WINCOMPOSE ? U"WinC\r\v" ICON_SWITCH_ON : U"WinC\r\v" ICON_SWITCH_OFF;
        case QK_UNICODE_MODE_EMACS:         return local_state->unicode_mode == UNICODE_MODE_EMACS ? U"Emcs\r\v" ICON_SWITCH_ON : U"Emcs\r\v" ICON_SWITCH_OFF;
        case KC_L0:                         return local_layer->def_layer == _L0 ? MID_WORD_OVER_ICON("Qwerty", ICON_SWITCH_ON)
                                                                                          : MID_WORD_OVER_ICON("Qwerty", ICON_SWITCH_OFF);
        case KC_L1:                         return local_layer->def_layer == _L1 ? MID_WORD_OVER_ICON("Stag!", ICON_SWITCH_ON)
                                                                                          : MID_WORD_OVER_ICON("Stag!", ICON_SWITCH_OFF);
        case KC_L2:                         return local_layer->def_layer == _L2 ? MID_WORD_OVER_ICON("Colemk", ICON_SWITCH_ON)
                                                                                          : MID_WORD_OVER_ICON("Colemk", ICON_SWITCH_OFF);
        case KC_L3:                         return local_layer->def_layer == _L3 ? MID_WORD_OVER_ICON("Neo", ICON_SWITCH_ON)
                                                                                          : MID_WORD_OVER_ICON("Neo", ICON_SWITCH_OFF);
        case KC_L4:                         return local_layer->def_layer == _L4 ? MID_WORD_OVER_ICON("Workm", ICON_SWITCH_ON)
                                                                                          : MID_WORD_OVER_ICON("Workm", ICON_SWITCH_OFF);
        // Doom easter-egg menu item: blank until typing IDDQD arms it
        // (doom_mode.c; always blank in non-doom builds via the stub).
        case KC_IDDQD:                      return doom_egg_armed() ? U"IDDQD" : U"";

        // The input-method key in Korean / Japanese / Chinese wording; only reached on ko-KR /
        // ja-JP, and on the zh layouts while the keyboard types Chinese (elsewhere
        // display_keycode_at() substitutes ime_key_stand_in()). On ja-JP it follows Shift (Shift+tap selects katakana). Here, not in
        // keycode_to_static_text(): Shift must come from the synced poly_layer_t.mods,
        // or the slave never shows カナ.
        case KC_IME:
            // Only reached when ime_key_stand_in() gave no plain key: ja-US, ja-JP on macOS,
            // and both when the keyboard makes the kana (TYPING_MAKES_TEXT), which has no
            // katakana. Elsewhere ja-JP draws as Caps Lock.
            if (poly_ime_family(local_state->lang) == IME_FAMILY_JAPANESE ||
                poly_ime_family(local_state->lang) == IME_FAMILY_JAPANESE_JIS) {
                const bool katakana = (local_layer->mods & MOD_MASK_SHIFT) != 0 && (local_state->typing_flags & TYPING_MAKES_TEXT) == 0;
                return katakana ? ICON_KATAKANA : ICON_EISU_KANA;
            }
            if (poly_ime_family(local_state->lang) != IME_FAMILY_KOREAN) {
                return ICON_ZHONG_YING;     // the keyboard makes Chinese
            }
            return ICON_HAN_YEONG;          // last: the host's tools/lang_demo.py reads it here

        // The legend-size key shows the increase/decrease icon and the current tier.
        // Shift reverses the step (poly_custom_key_action reads the same modifier).
        // ⚠️ Here, not in keycode_to_static_text(), which only gets `led_t`: size
        // (poly_sync_t) and mods (poly_layer_t) must be the synced values on the slave.
        case KC_GLYPH_SIZE_UP: {
            const bool     shifted = (local_layer->mods & MOD_MASK_SHIFT) != 0;
            const uint8_t  size    = local_state->glyph_size < GLYPH_SIZE_COUNT
                                         ? local_state->glyph_size : GLYPH_SIZE_S;
            static const uint32_t* const legend[2][GLYPH_SIZE_COUNT] = {
                { GLYPH_SIZE_LEGEND(ICON_FONT_BIGGER,  U"1"),
                  GLYPH_SIZE_LEGEND(ICON_FONT_BIGGER,  U"2"),
                  GLYPH_SIZE_LEGEND(ICON_FONT_BIGGER,  U"3") },
                { GLYPH_SIZE_LEGEND(ICON_FONT_SMALLER, U"1"),
                  GLYPH_SIZE_LEGEND(ICON_FONT_SMALLER, U"2"),
                  GLYPH_SIZE_LEGEND(ICON_FONT_SMALLER, U"3") },
            };
            return legend[shifted ? 1 : 0][size];
        }

        // The macro-record key shows what it will do next, from the synced
        // poly_sync_t.rec_state (same reason as KC_GLYPH_SIZE_UP). The mid face is
        // resident, so it renders without a font pack.
        case KC_MACRO_REC:
            return local_state->rec_state == POLY_REC_RECORDING ? MID_TWO_LINE("STOP", "macro")
                                                                : MID_TWO_LINE("REC", "macro");

        // Language keycodes: the tag without its script ("de-DE", "haw-US"), as a user
        // slot shows it (ulang_tag_text). A second layout of a language has a label of
        // its own ("trf-TR"; lang_sets.py KEY_LABELS). render_lang_flag_key() draws flag and frame.
        case KCL_ENUS ... KCL_END - 1: {
            static const uint32_t* const lang_code[NUM_LANG] = {
                /*[[[cog
                import lang_sets
                _tags = lang_sets.tags_of()
                assert len(_tags) == len(languages), "lang_sets.json tags != key_lut languages"
                for _code, _tag in zip(languages, _tags):
                    _m = lang_sets.TAG_RE.fullmatch(_tag)
                    assert _m and _m.group(3) == _code[2:], (_code, _tag)
                    cog.outl(f'U"{lang_sets.key_label(_code, _tag)}",')
                ]]]*/
                U"en-US",
                U"de-DE",
                U"fr-FR",
                U"es-ES",
                U"pt-PT",
                U"it-IT",
                U"tr-TR",
                U"ko-KR",
                U"ja-JP",
                U"ar-SA",
                U"el-GR",
                U"uk-UA",
                U"ru-RU",
                U"be-BY",
                U"kk-KZ",
                U"bg-BG",
                U"pl-PL",
                U"ro-RO",
                U"zh-CN",
                U"nl-NL",
                U"he-IL",
                U"sv-SE",
                U"fi-FI",
                U"nn-NO",
                U"da-DK",
                U"hu-HU",
                U"cs-CZ",
                U"hr-HR",
                U"sk-SK",
                U"lt-LT",
                U"lv-LV",
                U"et-EE",
                U"pt-BR",
                U"sr-RS",
                U"mk-MK",
                U"fa-IR",
                U"hi-IN",
                U"mr-IN",
                U"ne-NP",
                U"mn-MN",
                U"ur-PK",
                U"en-GB",
                U"es-MX",
                U"de-CH",
                U"fr-BE",
                U"fr-CA",
                U"th-TH",
                U"bn-IN",
                U"te-IN",
                U"ta-IN",
                U"zh-TW",
                U"ka-GE",
                U"hy-AM",
                U"id-ID",
                U"az-AZ",
                U"is-IS",
                U"vi-VN",
                U"zh-HK",
                U"en-AU",
                U"en-NZ",
                U"mi-NZ",
                U"sm-WS",
                U"fj-FJ",
                U"tl-PH",
                U"haw-US",
                U"en-ZA",
                U"af-ZA",
                U"ar-EG",
                U"sw-KE",
                U"am-ET",
                U"yo-NG",
                U"en-NG",
                U"ar-MA",
                U"ar-IQ",
                U"ku-IQ",
                U"ms-MY",
                U"uz-UZ",
                U"en-CA",
                U"es-AR",
                U"en-PG",
                U"ty-PF",
                U"es-CO",
                U"es-PE",
                U"es-VE",
                U"es-CL",
                U"es-EC",
                U"es-GT",
                U"es-DO",
                U"es-BO",
                U"es-PY",
                U"es-CR",
                U"es-SV",
                U"es-HN",
                U"es-PA",
                U"es-UY",
                U"es-NI",
                U"de-AT",
                U"nl-BE",
                U"ca-ES",
                U"en-IE",
                U"bs-BA",
                U"fr-CH",
                U"sl-SI",
                U"fo-FO",
                U"ar-AE",
                U"ar-SY",
                U"ar-JO",
                U"ar-LB",
                U"ar-YE",
                U"ar-KW",
                U"ar-OM",
                U"ar-PS",
                U"ar-QA",
                U"ar-BH",
                U"ar-DZ",
                U"ar-SD",
                U"ar-TN",
                U"ar-LY",
                U"fr-CD",
                U"fr-CI",
                U"fr-CM",
                U"fr-SN",
                U"fr-MG",
                U"en-GH",
                U"en-UG",
                U"en-ZM",
                U"sw-TZ",
                U"pt-AO",
                U"pt-MZ",
                U"bn-BD",
                U"en-IN",
                U"en-PK",
                U"en-PH",
                U"en-SG",
                U"en-LK",
                U"ky-KG",
                U"tg-TJ",
                U"en-GU",
                U"en-SB",
                U"en-VU",
                U"en-FM",
                U"fr-NC",
                U"to-TO",
                U"eu-ES",
                U"gl-ES",
                U"rm-CH",
                U"cy-GB",
                U"ga-IE",
                U"mt-MT",
                U"lb-LU",
                U"se-NO",
                U"gn-PY",
                U"qu-PE",
                U"ay-BO",
                U"nv-US",
                U"nah-MX",
                U"ps-AF",
                U"iu-CA",
                U"cr-CA",
                U"chr-US",
                U"ja-US",
                U"sq-AL",
                U"br-FR",
                U"ro-MD",
                U"nb-NO",
                U"tk-TM",
                U"tt-RU",
                U"ba-RU",
                U"ku-TR",
                U"ha-NG",
                U"ig-NG",
                U"zu-ZA",
                U"xh-ZA",
                U"so-SO",
                U"wo-SN",
                U"rw-RW",
                U"jv-ID",
                U"su-ID",
                U"gu-IN",
                U"pa-IN",
                U"as-IN",
                U"ti-ER",
                U"ti-ET",
                U"sd-PK",
                U"ug-CN",
                U"ks-IN",
                U"yi-IL",
                U"kn-IN",
                U"ml-IN",
                U"or-IN",
                U"si-LK",
                U"km-KH",
                U"lo-LA",
                U"my-MM",
                U"bo-CN",
                U"dz-BT",
                U"dv-MV",
                U"zgh-MA",
                U"nqo-GN",
                U"kl-GL",
                U"gd-GB",
                U"se-SE",
                U"se-FI",
                U"ak-GH",
                U"ee-GH",
                U"ff-GH",
                U"ki-KE",
                U"tn-BW",
                U"bm-ML",
                U"kab-DZ",
                U"om-ET",
                U"mg-MG",
                U"ny-MW",
                U"sn-ZW",
                U"rn-BI",
                U"st-LS",
                U"lg-UG",
                U"ln-CD",
                U"tpi-PG",
                U"bi-VU",
                U"ch-GU",
                U"mh-MH",
                U"rar-CK",
                U"cnr-ME",
                U"oc-FR",
                U"dsb-DE",
                U"csb-PL",
                U"szl-PL",
                U"ast-ES",
                U"fur-IT",
                U"scn-IT",
                U"crh-UA",
                U"cv-RU",
                U"os-RU",
                U"fy-NL",
                U"co-FR",
                U"sc-IT",
                U"wa-BE",
                U"kw-GB",
                U"gv-IM",
                U"pol-PL",
                U"srl-RS",
                U"trf-TR",
                U"bgp-BG",
                U"elp-GR",
                U"iul-CA",
                U"uga",
                U"peo",
                U"gem",
                U"got",
                U"sga",
                U"mn-CN",
                U"jvj-ID",
                U"ff-GN",
                U"uzc-UZ",
                U"syr-SY",
                U"sat-IN",
                U"fa-AF",
                U"sah-RU",
                U"azc-AZ",
                U"osa-US",
                U"mni-IN",
                U"msj-MY",
                U"bsc-BA",
                U"nso-ZA",
                U"smj-SE",
                U"sma-SE",
                U"smn-FI",
                U"sms-FI",
                U"sa-IN",
                U"kok-IN",
                U"brx-IN",
                U"doi-IN",
                U"mai-IN",
                U"kv-RU",
                U"chm-RU",
                U"xal-RU",
                U"udm-RU",
                U"inh-RU",
                U"ab-GE",
                U"az-IR",
                U"ht-HT",
                U"cho-US",
                U"cic-US",
                U"mus-US",
                U"apw-US",
                U"nez-US",
                U"lut-US",
                U"mic-CA",
                U"pqm-CA",
                U"sad-IN",
                U"ksd-IN",
                U"sd-IN",
                U"mnb-IN",
                U"gag-MD",
                U"rsk-RS",
                U"sgs-LT",
                U"eo-001",
                U"sje-SE",
                U"sju-SE",
                U"sjd-RU",
                U"uz-AF",
                U"mnw-MM",
                U"rhg-MM",
                U"shn-MM",
                U"lis-CN",
                U"tdd-CN",
                U"khb-CN",
                U"srb-IN",
                U"hmn-US",
                U"nnp-IN",
                U"smj-NO",
                U"bug-ID",
                U"rej-ID",
                U"fil-PH",
                U"mid-IQ",
                U"som-SO",
                U"mnc-CN",
                U"sjo-CN",
                U"xal-CN",
                U"cnc-ME",
                U"iut-CA",
                U"iuk-CA",
                U"kut-CA",
                U"shs-CA",
                U"crd-US",
                U"ats-US",
                U"cst-US",
                U"hch-MX",
                U"lld-IT",
                U"ovd-SE",
                U"crh-RO",
                U"fox-TW",
                U"xsy-TW",
                U"cvl-RU",
                U"bel-BY",
                U"idp-ID",
                U"gac-IE",
                U"chu",
                U"glag",
                U"cop",
                U"ota",
                U"ave",
                U"otk",
                U"hung",
                U"ett",
                U"geok",
                U"phag",
                U"modi",
                U"vith",
                U"fr-TG",
                U"tzm-DZ",
                U"gaa-GH",
                U"avn-GH",
                U"rif-MA",
                U"bai-CM",
                U"mul-CM",
                //[[[end]]]
            };
            return lang_code[keycode - KCL_ENUS];
        }
        default:
            return NULL;
    }
}


// Glyph-script override blocks. Each script's glyphs are in a dense PUA block
// (fonts.yaml `-F<base>` relocation), disjoint from the flags bundle at 0xE000+ and
// from each other: letters a..z at base+0..25, digits 1..0 at base+26..35 when
// `digits` is true (else the normal numeral is drawn).
// The table is indexed by `enum poly_glyph_script`; keep it in sync with state.h.
typedef struct { uint32_t base; bool digits; } glyph_script_block_t;
static const glyph_script_block_t glyph_script_blocks[GLYPH_SCRIPT_COUNT] = {
    [GLYPH_STD]      = { 0u,      false },
    [GLYPH_TENGWAR]  = { 0xE800u, true  },
    [GLYPH_RUNES]    = { 0xE840u, false },
    [GLYPH_AUREBESH] = { 0xE880u, false },
    [GLYPH_SGA]      = { 0xE8C0u, true  },
    [GLYPH_CIRTH]    = { 0xE900u, false },
    [GLYPH_IBMVGA]   = { 0xE940u, true  },
    [GLYPH_C64]      = { 0xE980u, true  },
    [GLYPH_AMIGA]    = { 0xE9C0u, true  },
    [GLYPH_APL]      = { 0xEA00u, true  },
    [GLYPH_BRAILLE]  = { 0xEA40u, true  },
    [GLYPH_C64KEYS]  = { 0xEA80u, true  },
};

// The dense mapping relies on the USB-HID keycodes being contiguous
// (KC_A..KC_Z, and KC_1..KC_0 with 0 last); guard that against any future change.
_Static_assert(KC_Z - KC_A == 25, "KC_A..KC_Z must be contiguous for the glyph-script map");
_Static_assert(KC_0 - KC_1 == 9,  "KC_1..KC_0 must be contiguous for the glyph-script map");

// The override codepoint for a key under the active glyph script, or 0 (normal
// legend). Only plain letters and digits are overridden.
uint32_t glyph_script_codepoint(uint8_t script, uint16_t keycode) {
    if (script == GLYPH_STD || script >= GLYPH_SCRIPT_COUNT) return 0;
    const glyph_script_block_t blk = glyph_script_blocks[script];
    if (keycode >= KC_A && keycode <= KC_Z) return blk.base + (uint32_t)(keycode - KC_A);
    // KC_1..KC_0 are contiguous (1 first, 0 last) -> dense indices 26..35.
    if (blk.digits && keycode >= KC_1 && keycode <= KC_0) return blk.base + 26u + (uint32_t)(keycode - KC_1);
    return 0;
}


// Per-key "was dark on the previous kdisp_idle() pass" latch, so a key moves at most
// once per dark phase. Cleared by reset_idle_jitter() on every wake/suspend path.
static uint8_t s_idle_was_dark[MATRIX_ROWS_PER_SIDE][MATRIX_COLS];
// Per-key dark-phase counter: a key moves on every IDLE_JITTER_PERIOD-th dark phase,
// starting with the first.
static uint8_t s_idle_episode[MATRIX_ROWS_PER_SIDE][MATRIX_COLS];
// Rolling seed for the per-key offset hash — bumped on every relocation so each lands
// somewhere new (no per-key PRNG state to keep).
static uint16_t s_idle_roll = 0;

void reset_idle_jitter(void) {
    memset(s_idle_was_dark, 0, sizeof(s_idle_was_dark));
    memset(s_idle_episode, 0, sizeof(s_idle_episode));
}

// ── Keycap-OLED selection strategy (update_displays / kdisp_idle) ─────────────
//   * Default (split72): walk one 0-bit through the shift-register chain, one shift
//     per column. Valid only because each matrix row fills an 8-bit register.
//   * split42 (POLY_DISP_SELECT_BY_TABLE): 6 columns use only 6 bits per register, so
//     each key is selected from key_display[], the table keypress-invert uses.
#if defined(POLY_DISP_SELECT_BY_TABLE)
#  define POLY_DISP_SEED(bm)     ((void)(bm))
#  define POLY_DISP_SELECT(idx)  sr_shift_out_buffer_latch(get_key_disp_bitmask(idx), get_disp_bitmask_size())
#  define POLY_DISP_ADVANCE()    ((void)0)
#else
#  define POLY_DISP_SEED(bm)     sr_shift_out_buffer_latch((bm), sizeof(struct display_info))
#  define POLY_DISP_SELECT(idx)  ((void)(idx))
#  define POLY_DISP_ADVANCE()    sr_shift_once_latch()
#endif

// Updates all display based on current layer and modifiers.
// Global variables: keymaps
void update_displays(enum refresh_mode mode) {
    // Doom easter egg: while game mode owns the keycaps, the blitter is the
    // only writer — a legend re-render here would tear the game frame.
    if (doom_mode_active()) {
        s_disp_render_active = false;
        return;
    }
    // Same for the one-time startup animation: while it owns the keycaps, its
    // procedural blitter is the only writer.
    if (startup_anim_active()) {
        s_disp_render_active = false;
        return;
    }
    // ⚠️ Also during apply / imminent reset: poly_board_unusable_cue() blanked the
    // keycaps on purpose, and the apply sequence returns between stages, so a render
    // here would paint the legends back. s_disp_render_active = false makes a refused
    // apply invalidate every bbox on the next awake pass.
    if (fw_staging_board_is_flashing()) {
        s_disp_render_active = false;
        return;
    }
    // ⚠️ Only while the tutorial is exclusive (chapter 1, its own blitter). From
    // chapter 2 the board renders normally through this function (base/tutorial_plan.h).
    if (tutorial_exclusive()) {
        s_disp_render_active = false;
        return;
    }
    const poly_sync_t* local_state = get_local_state();
    const bool idle = (local_state->flags & DISP_IDLE) != 0;
    // While idle, kdisp_idle() owns the panels (pulse, jitter); a full render here
    // would fight it. The panels already hold the last awake render.
    if(idle || local_state->contrast<=DISP_OFF) {
        s_disp_render_active = false;
        return;
    }

    // First render after a mode (idle / Eden / DOOM) drew untracked: invalidate every bbox.
    if (!s_disp_render_active) {
        kdisp_invalidate_all_windows();
        s_disp_render_active = true;
    }

    //uint8_t layer = get_highest_layer(layer_state);
    const poly_layer_t* local_layer = get_local_layer();

    const led_t state = local_layer->led_state;
    const uint8_t mods = local_layer->mods;
    const bool capital_case = ((mods & MOD_MASK_SHIFT) != 0) || state.caps_lock;
    const bool display_overlays = test_flag(local_state->overlay_flags, DISPLAY_OVERLAYS);
    const bool add_lang = get_highest_layer(local_layer->layer) == _ADDLANG1;
    // The latched Intl picker shows as an inverted Ctrl key. Rendered inverted, not
    // kdisp_invert()ed: matrix_scan_kb toggles that on every press. Gated on the synced
    // mods (poly_layer_t), so the slave inverts its Ctrl too.
    const bool picker_open = add_lang && ((mods & LATIN_PICKER_MOD) != 0);
    // The letter-remap prompt latches on a tap, so its key is inverted too.
    const bool remap_open = add_lang && (local_layer->remap_mode != LATIN_REMAP_OFF);
    //the left side has an offset of 0, the right side an offset of MATRIX_ROWS_PER_SIDE
    const uint8_t offset = is_left_side() ? 0 : MATRIX_ROWS_PER_SIDE;
    uint8_t start_row = 0;

    //select first display (and later on shift that 0 till the end)
    if (mode == START_SECOND_HALF) {
        POLY_DISP_SEED(disp_row_3.bitmask);
        start_row = 3;
    }
    else {
        POLY_DISP_SEED(disp_row_0.bitmask);
    }

    const uint8_t max_rows = mode == START_FIRST_HALF ? 3 : MATRIX_ROWS_PER_SIDE;

#if !defined(POLY_DISP_SELECT_BY_TABLE)
    uint8_t skip = 0;
#endif
    // Start (or restart) the displayed-slot set for this full render; the two-pass
    // path (START_SECOND_HALF) keeps accumulating into the set the first pass began.
    if (mode != START_SECOND_HALF) {
        clear_displayed_slots();
    }
    for (uint8_t r = start_row; r < max_rows; ++r) {
        for (uint8_t c = 0; c < MATRIX_COLS; ++c) {
            // Boot only: breadcrumb + watchdog feed for the final handoff render
            // (see boot_diag.h). A bool test per key at every other time.
            boot_render_mark(r, c);
            // ⚠️ Display index, not LAYOUT_TO_INDEX(r, c): on split72's right half they
            // differ, and the bbox must be tracked per panel (key_display_index(), split72.h).
            uint8_t  disp_idx = key_display_index((uint8_t)(r + offset), c);

            //since MATRIX_COLS==8 we don't need to shift multiple times at the end of the row
            //except there was a leading and missing physical key (KC_NO on base layer)
            uint16_t keycode = keymaps[_BL][r + offset][c];
            if (keycode == KC_NO) {
#if defined(POLY_DISP_SELECT_BY_TABLE)
                continue;   // no OLED behind an absent key; table-select needs no gap shift
#else
                skip++;
#endif
            }
            else {
                if (disp_idx != 255) {
                    POLY_DISP_SELECT(disp_idx);
                    kdisp_track_panel(disp_idx);   // dirty-window: send only this keycap's changed rect
                    keycode = display_keycode_at(local_layer, r + offset, c);
                    // Doom egg menu item at the armed utilities-layer position
                    // (doom_mode.h; no-op otherwise).
                    keycode = doom_egg_menu_keycode(keycode, (uint8_t)(r + offset), c);
                    kdisp_enable(true);
                    // The tutorial's one uniform level (see set_displays()).
                    kdisp_set_contrast(tutorial_active() ? (uint8_t)POLY_INTRO_CONTRAST
                                                         : (uint8_t)(local_state->contrast - 1));
                    // Doom control pad (slave only; the master returns early while the
                    // game runs): outer columns are ESC + weapon slots, control keys
                    // keep their legends, the rest go dark.
                    bool doom_handled = false;
                    // FW-2: an unsigned image waits for a physical yes/no. Every keycap
                    // goes dark except this half's prompt key. Checked first.
                    if (local_state->fw_confirm) {
                        if (r == FW_CONFIRM_ROW && c == FW_CONFIRM_COL) {
                            render_fw_confirm_key(is_left_side());
                        } else {
                            kdisp_set_buffer(0x00);
                        }
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (mines_active()) {
                        // Idle mine sweeper, drawn from the synced board on both halves.
                        mines_render_key((uint8_t)(r + offset), c);
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (ai_render_key((uint8_t)(r + offset), c)) {
                        // AI mode: number row = the host's agent cards, ESC = pager,
                        // from synced state. The focus ripple composites on top.
                        if (poly_focus_active()) {
                            const sa_geom_t fg = startup_anim_key_geom(!is_left_side(), disp_idx);
                            poly_focus_overlay(disp_idx, &fg);
                        }
                        screen_fx_overlay(disp_idx);   // particles on top, or they blink
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (tutorial_intro_mode() &&
                               tutorial_is_chrome_key((uint8_t)(r + offset), c)) {
                        // Tutorial chrome: "Hold to / skip..." on Esc, the chapter at the
                        // top-right outer edge. Preview letters cascade in
                        // (features/anim/menu_cascade.h) and stay dark until their turn.
                        kdisp_set_buffer(0x00);
                        if (!menu_cascade_hidden((uint8_t)(r + offset), c)) {
                            tutorial_draw_chrome((uint8_t)(r + offset), c);
                        }
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (tutorial_intro_mode() &&
                               !tutorial_key_visible((uint8_t)(r + offset), c)) {
                        // Tutorial intro mode: visible keys fall through to the normal
                        // legend path; the rest go dark. Each half answers
                        // tutorial_key_visible() from its own state.
                        kdisp_set_buffer(0x00);
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (host_tutorial_key_hidden((uint8_t)(r + offset), c)) {
                        // Host tutorial spotlight (cmd 49): keys outside the host's mask
                        // are dark (they still act); a reveal lights keys as the front
                        // passes. Each half uses its own copy of the report.
                        kdisp_set_buffer(0x00);
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (menu_cascade_hidden((uint8_t)(r + offset), c)) {
                        // Menu rows cascade in (features/anim/menu_cascade.h), per half.
                        kdisp_set_buffer(0x00);
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (ime_candidates_render((uint8_t)(r + offset), c, keycode, state, mods)) {
                        // A candidate of the host's text conversion, alone or beside the digit.
                        if (poly_focus_active()) {
                            const sa_geom_t fg = startup_anim_key_geom(!is_left_side(), disp_idx);
                            poly_focus_overlay(disp_idx, &fg);
                        }
                        screen_fx_overlay(disp_idx);
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (local_state->rec_state == POLY_REC_PICKING) {
                        // Macro slot picker: everything dark except the macro keys, which
                        // show their captions; from synced state. Resolved against _UL
                        // with macro_picker_keycode_at() (the key-event path's resolver):
                        // the live stack is already back on the base layer.
                        const uint16_t ul = macro_picker_keycode_at((uint8_t)(r + offset), c);
                        kdisp_set_buffer(0x00);
                        if (ul >= QK_MACRO && ul <= QK_MACRO_MAX) {
                            const uint8_t id = poly_macro_banked_id(
                                (uint8_t)(ul - QK_MACRO),
                                (local_layer->mods & MOD_MASK_SHIFT) != 0);
                            if (id != POLY_MACRO_NONE) {
                                render_macro_picker_key(id, id == local_state->rec_slot);
                            }
                        } else if (ul == KC_MACRO_REC) {
                            render_macro_rec_cancel_key();
                        }
                        kdisp_send_window();
                        doom_handled = true;
                    } else if (local_state->doom_ctl == 2) {
                        // Attract screensaver: no chrome; the mirror blitter owns every
                        // key while its view is live, and keys stay dark until then.
                        if (r < MATRIX_ROWS_PER_SIDE - 1 ? doom_slave_viewport_live()
                                                         : doom_slave_bottom_row_live()) {
                            doom_handled = true;
                        } else {
                            kdisp_set_buffer(0x00);
                            kdisp_send_window();
                            doom_handled = true;
                        }
                    } else if (local_state->doom_ctl) {
                        uint16_t pad = doom_pad_keycode((uint8_t)(r + offset), c);
                        // Fixed positional controls: cursor / use / enter legends at
                        // their pad positions, matching doom_process_record.
                        {
                            uint16_t ctl = doom_ctl_keycode((uint8_t)(r + offset), c);
                            if (ctl != KC_NO) {
                                keycode = ctl;
                            }
                        }
                        if (pad == KC_NO &&
                            (r < MATRIX_ROWS_PER_SIDE - 1 ? doom_slave_viewport_live()
                                                          : doom_slave_bottom_row_live())) {
                            // The mirror blitter owns the non-pad keys while its view is
                            // live. The bottom row is its only in full-viewport attract.
                            doom_handled = true;
                        } else if (pad >= KC_1 && pad <= KC_7) {
                            uint8_t slot = (uint8_t)(pad - KC_1); // 0-based
                            kdisp_set_buffer(0x00);
                            if (local_state->doom_wpn_owned & (uint8_t)(1u << slot)) {
                                // Sprite + slot digit; a bottom bar marks the weapon in
                                // hand. Unowned slots stay dark.
                                uint8_t  iw = 0, ih = 0;
                                const uint8_t *icon = doom_weapon_icon((uint8_t)(slot + 1), &iw, &ih);
                                uint32_t digit[2] = {(uint32_t)('1' + slot), 0};
                                if (icon) {
                                    kdisp_write_gfx_text(mid_fonts, 1, BUFFER_X + 1, 12, digit);
                                    kdisp_draw_bitmap((int8_t)(BUFFER_X + (SCREEN_WIDTH - iw) / 2),
                                                      (int8_t)((SCREEN_HEIGHT - ih) / 2 + 3),
                                                      icon, (int8_t)iw, (int8_t)ih);
                                } else {
                                    draw_legend_cx(digit, 23);
                                }
                                if (local_state->doom_wpn_ready == slot + 1) {
                                    static const uint8_t ready_bar[18] = {
                                        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                    }; // 72x2 solid underline
                                    kdisp_draw_bitmap(BUFFER_X, SCREEN_HEIGHT - 2, ready_bar, 72, 2);
                                }
                            }
                            kdisp_send_window();
                            doom_handled = true;
                        } else if (pad == KC_ESC) {
                            // The shared exit-hint face — byte-identical to
                            // the master's HUD corner key (field rd 18).
                            doom_render_esc_key();
                            kdisp_send_window();
                            doom_handled = true;
                        } else if (keycode == KC_LCTL || keycode == KC_RCTL) {
                            // Ctrl fires in DOOM — show a crosshair reticle
                            // instead of the plain Ctrl legend (field rd 16).
                            kdisp_set_buffer(0x00);
                            doom_render_fire_key();
                            kdisp_send_window();
                            doom_handled = true;
                        } else if (keycode == KC_SPACE) {
                            // Space is DOOM's use/open — a door symbol
                            // instead of the space legend (field rd 17).
                            kdisp_set_buffer(0x00);
                            doom_render_use_key();
                            kdisp_send_window();
                            doom_handled = true;
                        } else if (!doom_key_is_control(keycode)) {
                            kdisp_set_buffer(0x00);
                            kdisp_send_window();
                            doom_handled = true;
                        }
                    }
                    if (doom_handled) {
                        // rendered above
                    } else if(keycode!=KC_TRNS) {
                        // The language menu's bespoke keys; see render_menu_key().
                        kdisp_set_buffer(0x00);
                        if (render_menu_key(keycode, state, local_state->lang)) {
                            kdisp_send_window();
                        } else {
                        const uint32_t* text = to_static_text(keycode, state);
                        // ⚠️ render_key() blanks for the remap prompt only when there is
                        // no static text, so drop the text here. The remap key itself
                        // stays visible (inverted) as the way out.
                        if(remap_open && keycode != KC_LAT_REMAP &&
                           !(keycode >= KC_A && keycode <= KC_Z)) {
                            text = NULL;
                        }
                        // Ctrl while the picker is armed: white ground, legend erased.
                        // ⚠️ The plotter flags are static; reset them below.
                        const bool invert_key = (picker_open &&
                                                 (keycode == KC_LEFT_CTRL || keycode == KC_RIGHT_CTRL)) ||
                                                (remap_open && keycode == KC_LAT_REMAP);
                        kdisp_set_buffer(invert_key ? 0xFF : 0x00);
                        if(invert_key) {
                            kdisp_set_gfx_erase(true);
                        }
                        // Draw the tab frame / row bar FIRST, then the emoji glyph with
                        // courtyard clearing so the icon punches a clean margin through it.
                        emj_draw_tab_indicator(keycode);
                        emj_draw_tab_bottom(keycode);
                        draw_mru_top_bar(keycode);
                        if(text==NULL) {
                            if(!render_key(keycode, state, mods) && (keycode&QK_UNICODEMAP_PAIR)==QK_UNICODEMAP_PAIR){
                                uint16_t chr = capital_case ? QK_UNICODEMAP_PAIR_GET_SHIFTED_INDEX(keycode) : QK_UNICODEMAP_PAIR_GET_UNSHIFTED_INDEX(keycode);
                                kdisp_write_gfx_char(g_all_fonts, g_all_font_count, BUFFER_X, 23, unicode_map[chr], 0);
                            }
                        } else if (r == MATRIX_ROWS_PER_SIDE - 1 &&
                                   !(display_overlays && !add_lang && !tutorial_active() &&
                                     (overlay_present(keycode, mods) ||
                                      (!settings_more_hidden(keycode) &&
                                       key_overlay_present((uint8_t)(r + offset), c))))) {
                            // Bottom row: legend centred, unless an app overlay is drawn
                            // on the key; then top-left like the other rows.
                            draw_legend_cx_cy(text, 23, invert_key ? 0 : KDISP_CY_DEFAULT);
                        } else {
                            kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, 23, text,
                                                    invert_key ? 0 : KDISP_CY_DEFAULT);
                        }
                        text = NULL;
                        // ⚠️ No overlays on the Intl layer or during the tutorial: the
                        // legend is the payload, and both arms below would paint the
                        // Ctrl view over it. The guard must wrap both arms; folding it
                        // into the first condition lets the else paint the hints.
                        if(!add_lang && !tutorial_active()) {
                            if(display_overlays) {
                                // v40: the key's own image where its keycode has none,
                                // then the built-in hints. A hidden settings key stays blank.
                                if(!copy_overlay_to_buffer(keycode, mods) &&
                                   (settings_more_hidden(keycode) ||
                                    !copy_key_overlay_to_buffer((uint8_t)(r + offset), c))) {
                                    text = keycode_to_disp_overlay(keycode); //fallback to hardcoded
                                }
                            } else {
                                text = keycode_to_disp_overlay(keycode); //this should maybe go away - or setting?
                            }
                        }
                        if(text) {
                            // The hint string encodes frames, half-scale composites and
                            // signs inline (\x0E-\x12 ops in kdisp_write_gfx_text_cy).
                            kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, 23, text, KDISP_CY_DEFAULT);
                        }
                        if(invert_key) {
                            kdisp_set_gfx_erase(false);
                        }
                        // ⚠️ The focus ripple composites last, on top of the legend.
                        if (poly_focus_active()) {
                            const sa_geom_t fg = startup_anim_key_geom(!is_left_side(), disp_idx);
                            poly_focus_overlay(disp_idx, &fg);
                        }
                        screen_fx_overlay(disp_idx);   // particles on top, or they blink
                        kdisp_send_window();
                        }
                    }
                }
                POLY_DISP_ADVANCE();
            }

        }
#if !defined(POLY_DISP_SELECT_BY_TABLE)
        for (;skip > 0;skip--) {
            sr_shift_once_latch();
        }
#endif
    }
    kdisp_set_draw_offset(0, 0);   // clear the jitter offset so non-idle renders stay centred
}

// Converts brightness level 0-7 to pulsating contrast value for idle display animation.
uint8_t to_brightness(uint8_t b) {
    switch(b) {
        case 23: case 24: case 25: case 26: case 27: return 7;
        case 22: case 28: return 6;
        case 21: case 29: return 5;
        case 20: case 30: return 4;
        case 19: case 31: return 3;
        case 18: case 32: return 2;
        case 1: case 7: return 1;
        case 2: case 6: return 3;
        case 3: case 4: case 5: return 5;
        default: return 0;
    }
}

// Idle pulse for all keycaps. In JITTER style, when a key's pulse goes dark its legend
// is redrawn at a random offset (clamped to the glyph), so the move is not seen. Each
// half moves only its own keys; only the s_idle_was_dark latch is stored.
void kdisp_idle(uint8_t contrast) {
    // Eden owns the keycaps (eden_idle_tick); do not pulse them, and leave the panels
    // at Eden's brightness.
    const idle_style_desc_t *style = idle_style_desc(get_local_state()->idle_style);
    if (style->owns_keycaps) {
        return;
    }
    uint8_t offset = is_left_side() ? 0 : MATRIX_ROWS_PER_SIDE;
#if !defined(POLY_DISP_SELECT_BY_TABLE)
    uint8_t skip = 0;
#endif
    const bool jitter = style->jitter;
    const poly_layer_t* local_layer = get_local_layer();
    const led_t led_state = local_layer->led_state;
    POLY_DISP_SEED(disp_row_0.bitmask);

    //uint8_t idx = 0;
    for (uint8_t r = 0; r < MATRIX_ROWS_PER_SIDE; ++r) {
        for (uint8_t c = 0; c < MATRIX_COLS; ++c) {
            // Display space, as in update_displays() above (see the note there).
            uint8_t  disp_idx = key_display_index((uint8_t)(r + offset), c);

            // base_kc drives the physical-layout skip and the pulse phase; the moved
            // legend comes from the active layer to match the awake render.
            uint16_t base_kc = keymaps[_BL][r + offset][c];
            if (base_kc == KC_NO) {
#if defined(POLY_DISP_SELECT_BY_TABLE)
                continue;   // no OLED behind an absent key; table-select needs no gap shift
#else
                skip++;
#endif
            } else {
                if (disp_idx != 255) {
                    POLY_DISP_SELECT(disp_idx);
                    uint8_t idle_brightness = to_brightness((contrast+(c%3+r)*base_kc+offset+r)%50);
                    if(idle_brightness==0) {
                        // Lit -> dark edge in JITTER style: switch the panel off first,
                        // then write the moved frame, or it flashes at the old spot.
                        // Legend from display_keycode_at() (active layer).
                        bool dark_edge = !s_idle_was_dark[r][c];
                        s_idle_was_dark[r][c] = 1;
                        kdisp_enable(false);
                        // Only relocate every IDLE_JITTER_PERIOD-th dark episode, so the
                        // legend drifts slowly rather than on every ~7.5 s dark valley.
                        if(jitter && dark_edge && (s_idle_episode[r][c]++ % IDLE_JITTER_PERIOD) == 0) {
                            uint16_t kc = display_keycode_at(local_layer, r + offset, c);
                            if(kc != KC_TRNS) {
                                render_idle_key(kc, led_state, s_idle_roll++);
                            }
                        }
                    } else {
                        s_idle_was_dark[r][c] = 0;
                        kdisp_enable(true);
                        kdisp_set_contrast(idle_brightness-1);
                    }
                }
                POLY_DISP_ADVANCE();
            }

        }
#if !defined(POLY_DISP_SELECT_BY_TABLE)
        for (;skip > 0;skip--) {
            sr_shift_once_latch();
        }
#endif
    }
}

// ---- KC_IME (base/ime_key_plan.h) ---------------------------------------------------
// KC_IME's language family, called by ime_key_record() in record.c. ⚠️ It stays in
// this file because PolyKybdHost parses it here.
uint8_t poly_ime_family(poly_lang_t lang) {
    // A user slot behaves like the built-in it overrides; one with a new code has no
    // family (the default below).
    if (user_lang_is_slot(lang)) lang = user_lang_base(lang);
    switch (lang) {
        case LANG_KOKR: return IME_FAMILY_KOREAN;
        // ja-JP assumes the JIS OS layout, whose Caps key is 英数; ja-US, the same
        // keycaps on the 101-key layout, has no such key and keeps the IME cycle.
        case LANG_JAJP: return IME_FAMILY_JAPANESE_JIS;
        case LANG_JAUS: return IME_FAMILY_JAPANESE;
        // ANSI English layouts: NUBS only repeats Backslash there, so the key becomes a
        // right-hand Alt. An explicit list: ISO layouts with a real <> key also have a
        // NULL NUBS cell in lang_lut.
        case LANG_ENUS:
        case LANG_ENCA:
        case LANG_ENAU:
        case LANG_ENNZ:
        case LANG_ENIN:
        case LANG_ENPH:
        case LANG_ENSG: return IME_FAMILY_RALT;
        default:        return IME_FAMILY_NONE;
    }
}


// QMK's callback from set_unicode_input_mode() / unicode_input_mode_init() / the cycle
// keys. It only mirrors the mode into synced state for the language-layer keycaps.
// ⚠️ Never call it to change the mode: it does not touch unicode_config.input_mode.
// Use set_unicode_input_mode() (hid_com.c case 20).
void unicode_input_mode_set_user(uint8_t unicode_mode) {
    // Every mode change ends MacCompose; cmd 20 value 6 sets it again AFTER
    // applying the macOS mode (hid_com.c).
    mac_compose_set(false);
    access_local_state()->unicode_mode = unicode_mode;
    request_disp_refresh();
}

#ifdef OS_DETECTION_ENABLE
// QMK OS detection (master only), the low-priority source for auto mode: applies only
// in auto mode and until the host pushes an OS. QMK reports Android and ChromeOS as
// OS_LINUX, so Android needs a manual pin (set_user_os).
bool process_detected_host_os_kb(os_variant_t os) {
    if (!process_detected_host_os_user(os)) {
        return false;
    }
    switch (os) {
        case OS_WINDOWS: set_detected_os(POLY_OS_WINDOWS); break;
        case OS_MACOS:   set_detected_os(POLY_OS_MACOS);   break;
        case OS_IOS:     set_detected_os(POLY_OS_MACOS);   break;  // iOS folded into macOS
        case OS_LINUX:   set_detected_os(POLY_OS_LINUX);   break;
        case OS_UNSURE:                                    break;  // keep current
    }
    return true;
}
#endif

