// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The key event path: process_record_user() with the handlers it calls, in that
// order, and post_process_record_user(). It also has the state that only these use:
// the macOS GUI/Alt swap latch, the macro picker's pending press, the RGB adjust
// repeat and the held KC_IME strokes.

#include QMK_KEYBOARD_H

#include "print.h"
#include "debug.h"

#include "lib/system/state.h"
#include "lib/system/poly_util.h"         // poly_announce_bootloader()
#include "lib/fw_update/split_fw_up.h"    // fw_up_send_slave_reset()
#include "lib/drivers/fw_staging.h"       // the FW-2 confirm prompt
#include "base/update.h"                  // request_disp_refresh(), update_performed()
#include "base/tap_terms.h"               // auto_shift_ms_step()
#include "base/ime_key_plan.h"            // what KC_IME sends, per language and OS
#include "base/ime_held_slots.h"          // which KC_IME key holds which usage
#include "dev/diag/crash_test.h"
#include "doom/doom_mode.h"
#include "features/anim/startup_anim.h"
#include "features/anim/host_tutorial.h"
#include "features/anim/demo_mode.h"
#include "features/anim/tutorial.h"
#include "features/modes/mines_mode.h"
#include "features/modes/ai_mode.h"
#include "features/emoji/emoji_layer.h"
#include "polymod_os_actions.h"           // emit_os_action()
#include "poly_keymap.h"                  // display_wakeup()
#include "poly_macro.h"
#include "poly_macro_record.h"
#include "keys_com/layers.h"
#include "keycode_helper.h"
#include "latin_picker.h"
#include "ime_candidates.h"
#include "user_lang_type.h"           // what a user language's keys type (cmd 51 v52)
#include "poly_keymap_internal.h"

// The press the open picker is waiting to see released, so an answer is only ever
// taken from a press/release PAIR the picker itself observed.
#define POLY_PICK_NO_PRESS 0xFFu
static uint8_t s_pick_press_row = POLY_PICK_NO_PRESS;
static uint8_t s_pick_press_col = POLY_PICK_NO_PRESS;

// Per-key latch (bit0=LGUI, 1=RGUI, 2=LALT, 3=RALT) recording that the Apple
// GUI/Alt swap was applied on press, so release unregisters the same modifier even
// if the active OS changed while the key was held. See the swap block below.
static uint8_t s_apple_swap_latch = 0;

// ---- process_record_user() handlers ----------------------------------------------
// Called in this order. A handler returning true has decided the event, and
// process_record_user() returns at once (*ret where the handler has one, false for a
// swallowing handler, true for record_reset_keys()). False lets the event go on.

// Modes in which the board is the dialog or the game: crash-test chord, startup
// animation, confirm prompt, demo, first-run tutorial, mine sweeper and AI mode. Also
// feeds the host tutorial's key conditions, which never swallow.
static bool record_board_modes(uint16_t keycode, keyrecord_t* record, bool* ret) {
    // Test builds only (-e POLYKYBD_CRASH_TEST=yes): the crash chord, first so no mode
    // below can swallow it. An inline `return false` otherwise.
    if (crash_test_process_record(keycode, record->event.pressed)) {
        *ret = false;
        return true;
    }

    // Swallow every key during the one-shot Eden animation (both halves' keys pass
    // through the master here). The looping Eden screensaver is not swallowed: a key
    // press wakes the board (display_wakeup clears DISP_IDLE).
    if (startup_anim_active() && !startup_anim_is_loop()) {
        *ret = false;
        return true;
    }

    // The host tutorial's conditions (cmd 49, master only: only the master runs
    // process_record). It observes and never swallows.
    host_tutorial_note_key(record->event.key.row, record->event.key.col, keycode,
                           record->event.pressed);

    // ⚠️ The confirm prompt runs before the tutorial: both swallow every key, and the
    // prompt must never be unanswerable.
    // FW-2: while the unsigned-image prompt is up every key event is swallowed and
    // only the two prompt keys count. The slave's matrix arrives here too; the matrix
    // row says which half.
    if (fw_staging_awaiting_confirm() || doom_pack_confirm_pending()) {
        // Answer on the release: matrix_scan_kb inverts a keycap on press and restores
        // it on release, so acting on the press leaves the redrawn legend inverted.
        if (!record->event.pressed && record->event.key.col == FW_CONFIRM_COL) {
            // Route to whichever dialog is up. Both answer functions ignore a
            // call while they are not pending, so the pair is safe even in the
            // window where one has just resolved.
            if (record->event.key.row == FW_CONFIRM_ROW) {
                fw_staging_confirm_answer(true);    // left half  -> A / ACCEPT
                doom_pack_confirm_answer(true);
            } else if (record->event.key.row == FW_CONFIRM_ROW + MATRIX_ROWS_PER_SIDE) {
                fw_staging_confirm_answer(false);   // right half -> R / REJECT
                doom_pack_confirm_answer(false);
            }
        }
        *ret = false;
        return true;
    }

    // The showroom demo swallows every event (it draws its own Shift and owns the layer
    // stack). Holding Esc for DEMO_EXIT_HOLD_MS ends it; its release is swallowed too.
    // Below the confirm prompt (the demo stops itself for a firmware screen).
    if (demo_process_record(keycode, record)) {
        *ret = false;
        return true;
    }

    // The first-run tutorial swallows every key event and consumes it here, on the
    // press: an OSL layer re-dispatches a release-edge action up to three times.
    if (tutorial_active() && !poly_tutorial_tour_passes(record)) {
        *ret = poly_tutorial_record(record);
        return true;
    }

    // The idle mine sweeper swallows every key event. Holding Hyper or the AI key for
    // 1 s during an idle animation starts or resumes it (mines_mode.h); a tap only wakes.
    if (mines_active()) {
        *ret = !mines_process_record(keycode, record);
        return true;
    }
    // The mine sweeper's start gesture goes BEFORE AI mode: on the idle screen the
    // AI key (which replaced Hyper on the split72 layouts) starts the game, as Hyper
    // does, instead of turning AI mode on. Away from the idle screen it passes.
    if (mines_try_start(keycode, record)) {
        *ret = false;
        return true;
    }
    // AI mode (ai_mode.h): KC_AI turns the number row and ESC into the host's agent
    // cards. While it is on every key event is swallowed and answered there, except
    // the releases a held key or a modifier / layer key needs.
    if (ai_process_record(keycode, record)) {
        *ret = false;
        return true;
    }
    return false;
}

// Macro playback abort, the slot picker, the record key and the macro keycodes.
static bool record_macros(uint16_t keycode, keyrecord_t* record, bool* ret) {
    // Any press while a macro plays stops it, and the key then acts normally.
    if (poly_macro_active() && record->event.pressed) {
        poly_macro_abort();
    }

    // While the slot picker is open every key event is swallowed; only a macro key or
    // REC counts. Ahead of the KC_MACRO_REC and macro blocks below: picking arms a
    // recording instead of playing the macro, and `keycode` is already the base
    // layer's (opening the picker dropped OSL(_UL)). Answered on the release, as the
    // FW-2 prompt.
    if (poly_macro_rec_state() == POLY_REC_PICKING) {
        // ⚠️ A modifier falls through: Shift banks the row to M12..M15 and
        // poly_macro_banked_id() reads get_mods(), which moves only if process_action()
        // sees the event. A Shift held before the picker opened was dropped by
        // clear_keyboard() and must be pressed again.
        if (IS_MODIFIER_KEYCODE(keycode)) { *ret = true; return true; }

        // ⚠️ Act only on a release whose press this picker saw; otherwise the opening
        // REC tap's release would cancel the picker at once.
        if (record->event.pressed) {
            s_pick_press_row = record->event.key.row;
            s_pick_press_col = record->event.key.col;
        } else if (record->event.key.row == s_pick_press_row &&
                   record->event.key.col == s_pick_press_col) {
            s_pick_press_row = POLY_PICK_NO_PRESS;
            s_pick_press_col = POLY_PICK_NO_PRESS;
            const uint16_t ul = macro_picker_keycode_at(record->event.key.row,
                                                        record->event.key.col);
            if (ul >= QK_MACRO && ul <= QK_MACRO_MAX) {
                const uint8_t id = poly_macro_banked_id((uint8_t)(ul - QK_MACRO),
                                                        (get_mods() & MOD_MASK_SHIFT) != 0);
                if (id != POLY_MACRO_NONE) poly_macro_rec_pick(id);
            } else if (ul == KC_MACRO_REC) {
                poly_macro_rec_toggle();   // the picker's own way out
            }
        }
        *ret = false;
        return true;
    }

    // The record gesture, swallowed on the press: on an OSL() layer a release-edge
    // action fires up to three times (do_release_oneshot), which would discard the
    // recording.
    if (keycode == KC_MACRO_REC) {
        if (record->event.pressed) {
            // Release held keys before the mode changes: the picker swallows their
            // releases, so the host would auto-repeat them. Also keeps the modifier
            // that reached this key out of the recording.
            clear_keyboard();
            // This press is NOT seen by the picker block above (the state is still
            // IDLE here), so start the session with no pending press -- its release
            // must not be read as an answer.
            s_pick_press_row = POLY_PICK_NO_PRESS;
            s_pick_press_col = POLY_PICK_NO_PRESS;
            poly_macro_rec_toggle();
        }
        display_wakeup(record);
        *ret = false;
        return true;
    }

    // Macro keycodes, ours alone (VIA_ENABLE is unset), swallowed on the press: an OSL()
    // layer would replay a release-edge macro up to three times.
    if (keycode >= QK_MACRO && keycode <= QK_MACRO_MAX) {
        if (record->event.pressed) {
            // The live modifier state at the press, not the synced snapshot the legend
            // uses (same asymmetry as KC_GLYPH_SIZE_UP).
            const uint8_t id = poly_macro_banked_id((uint8_t)(keycode - QK_MACRO),
                                                    (get_mods() & MOD_MASK_SHIFT) != 0);
            if (id != POLY_MACRO_NONE) {
                // ⚠️ Release held keys before the macro types, or the Shift that reached
                // the second bank applies to every keystroke of the macro.
                clear_keyboard();
                poly_macro_start(id);
            }
        }
        display_wakeup(record);
        *ret = false;
        return true;
    }
    return false;
}

static void record_debug_log(uint16_t keycode, keyrecord_t* record) {
    // SECURITY: keystrokes must not go to the HID console in normal operation (any
    // local process can read it). Gated on debug_enable (DB_TOGG, physical access).
    if (debug_enable) {
        uint32_t t = get_time_since_last_update();
        if(record->event.pressed) {
            uprintf("wait %ld.%03ld\n", t/1000, t%1000);
            uprintf("press 0x%04x\n", keycode);
        } else {
            uprintf("wait %ld.%03ld\n", t/1000, t%1000);
            uprintf("release 0x%04x\n", keycode);
        }
    }
}

// macOS: swap the GUI and Alt keycodes (legend in keycode_helper) so the modifier row
// reads Ctrl-Option-Command, on both halves. Only the four basic modifier keycodes.
// The swap is latched per key at press (s_apple_swap_latch) and reused at release, so
// an OS change mid-hold cannot leave a stuck modifier.
// Returns true when it swallowed the event.
static bool record_apple_swap(uint16_t keycode, keyrecord_t* record) {
    uint8_t  bit = 0;
    uint16_t swapped = 0;
    switch (keycode) {
        case KC_LGUI: swapped = KC_LALT; bit = 1u << 0; break;
        case KC_RGUI: swapped = KC_RALT; bit = 1u << 1; break;
        case KC_LALT: swapped = KC_LGUI; bit = 1u << 2; break;
        case KC_RALT: swapped = KC_RGUI; bit = 1u << 3; break;
    }
    if (bit) {
        const uint8_t os = get_local_state()->active_os & POLY_OS_VALUE_MASK;
        const bool swap_now = record->event.pressed
            ? (os == POLY_OS_MACOS)
            : (s_apple_swap_latch & bit) != 0;
        if (swap_now) {
            if (record->event.pressed) { s_apple_swap_latch |= bit;            register_code(swapped); }
            else                       { s_apple_swap_latch &= (uint8_t)~bit;  unregister_code(swapped); }
            return true;
        }
    }
    return false;
}

// Keys acted on here and swallowed: the RGB adjust and preset keys, the line and word
// editing keys and the OS action keys. Returns true when it swallowed the event.
static bool record_action_keys(uint16_t keycode, keyrecord_t* record) {
    switch (keycode) {
#ifdef RGB_MATRIX_ENABLE
        case RM_VALU: case RM_VALD:
        case RM_HUEU: case RM_HUED:
        case RM_SATU: case RM_SATD:
        case RM_SPDU: case RM_SPDD:
            if (record->event.pressed) {
                rgb_adjust_key_down(keycode);
            } else {
                rgb_adjust_key_up();
            }
            return true;
        // The four effect presets (RGB_MODE_PLAIN/BREATHE/RAINBOW/SWIRL) are handled by
        // nothing in QMK on an RGB-matrix board, so map each to the closest effect
        // enabled on both variants (Swirl -> CYCLE_PINWHEEL; CYCLE_SPIRAL is split72
        // only). rgb_matrix_mode() persists like RM_NEXT and is a no-op while RGB is off.
        case RGB_M_P:  case RGB_M_B:
        case RGB_M_R:  case RGB_M_SW:
            if (record->event.pressed) {
                uint8_t mode = RGB_MATRIX_SOLID_COLOR;              // RGB_M_P  "Plan"
                if      (keycode == RGB_M_B)  mode = RGB_MATRIX_BREATHING;              // "Brth"
                else if (keycode == RGB_M_R)  mode = RGB_MATRIX_RAINBOW_MOVING_CHEVRON; // "Rnbw"
                else if (keycode == RGB_M_SW) mode = RGB_MATRIX_CYCLE_PINWHEEL;         // "Swrl"
                rgb_matrix_mode(mode);
                request_disp_refresh();
            }
            return true;
#endif
        case KC_CRSEL:
            if (record->event.pressed) { SEND_STRING(SS_TAP(X_HOME) SS_TAP(X_HOME) SS_LSFT(SS_TAP(X_END)) SS_TAP(X_BACKSPACE) SS_TAP(X_BACKSPACE) SS_TAP(X_DOWN)); }
            uprint("Delete Line.\n");
            return true;
        case KC_SELECT:
            if (record->event.pressed) { SEND_STRING(SS_LCTL(SS_TAP(X_LEFT) SS_LSFT(SS_TAP(X_RGHT)))); }
            uprint("Select Word.\n");
            return true;
        case KC_EXSEL:
            if (record->event.pressed) { SEND_STRING(SS_TAP(X_HOME) SS_LSFT(SS_TAP(X_END))); }
            uprint("Select Line.\n");
            return true;
        case KC_OS_ACTION_BASE ... KC_OS_ACTION_END - 1:
            // OS-semantic action key: the chord for the active OS (synced, so either
            // half). poly_os_action_column() folds the Linux desktops to the LINUX
            // column of the 6-wide chord table (poly_os.h).
            if (record->event.pressed) {
                emit_os_action((uint16_t)(keycode - KC_OS_ACTION_BASE),
                               poly_os_action_column(get_local_state()->active_os & POLY_OS_VALUE_MASK));
            }
            return true;
        case KC_OPER:
            if (record->event.pressed) {
                SEND_STRING( // Go to the end of the line and tap delete.
                    SS_TAP(X_END) SS_TAP(X_DEL)
                    SS_TAP(X_SPC) // In case this has joined two wormatrix toaend_string splhhhhds together, insert one space.
                    SS_LCTL(
                        // Go to the beginning of the next word.
                        SS_TAP(X_RGHT) SS_TAP(X_LEFT)
                        // Select back to the end of the previous word. This should select
                        // all spaces and tabs between the joined lines from indentation
                        // or trailing whitespace, including the space inserted earlier.
                        SS_LSFT(SS_TAP(X_LEFT) SS_TAP(X_RGHT))
                    )
                    SS_TAP(X_SPC) // Replace the selection with a single space.
                );
                uprint("Join Line.\n");
            }
            return true;
        default:
            break;
    }
    return false;
}

#ifdef AUTO_SHIFT_ENABLE
// The Auto Shift keycodes change the persisted setting (cmd 44), not only QMK's live
// state. Swallowed on both edges, acted on at the press, before process_auto_shift().
// AS_UP/AS_DOWN step 10 ms (the setting's grid). AS_RPT is left to QMK.
// Returns true when it swallowed the event.
static bool record_auto_shift(uint16_t keycode, keyrecord_t* record) {
    switch (keycode) {
        case AS_TOGG:
        case AS_ON:
        case AS_OFF:
        case AS_UP:
        case AS_DOWN:
            if (record->event.pressed) {
                if (keycode == AS_UP || keycode == AS_DOWN) {
                    set_poly_auto_shift_ms(auto_shift_ms_step(get_poly_auto_shift_ms(), keycode == AS_UP));
                } else {
                    set_poly_auto_shift(keycode == AS_ON || (keycode == AS_TOGG && !get_poly_auto_shift()));
                }
                request_disp_refresh();
            }
            return true;
        default:
            break;
    }
    return false;
}
#endif

// QK_BOOTLOADER and QK_REBOOT, on the press. Returns true when process_record_user()
// must return true, so that QMK's own handler resets the board.
static bool record_reset_keys(uint16_t keycode) {
    switch (keycode) {
        case QK_BOOTLOADER: {
            // Shared with the host-triggered bootloader HID command (hid_com.c case 23).
            poly_announce_bootloader();
            return true;
        }
        case QK_REBOOT: {
            uprintf("Reboot requested — rebooting both halves.\n");
            // Reboot the slave too: a master-only reset leaves the slave on stale state
            // and the master hangs on the boot splash. QMK resets the master right after
            // we return, so tell the slave now. fw_up_send_slave_reset() has the
            // hardened retry policy, as for CMD_FW_UP_APPLY.
            poly_reset_sync_t reboot_msg = { .crc32 = 0, .magic = POLY_RESET_MAGIC,
                                             .action = RESET_ACTION_REBOOT };
            uint8_t ack = fw_up_send_slave_reset(&reboot_msg);
            uprintf("Master: slave reboot ack=0x%02x\n", ack);
            return true;   // let QMK's QK_REBOOT handler reset the master
        }
        default:
            break;
    }
    return false;
}

// ---- KC_IME (base/ime_key_plan.h) ---------------------------------------------------
// The planner's usages are QMK basic keycodes; pin each name so a wrong hex value in
// the pure header cannot hide behind the tests, which only compare it with itself.
_Static_assert(IME_HID_K     == KC_K,               "IME_HID_K");
_Static_assert(IME_HID_CAPS  == KC_CAPS_LOCK,       "IME_HID_CAPS");
_Static_assert(IME_HID_SPACE == KC_SPACE,           "IME_HID_SPACE");
_Static_assert(IME_HID_NUBS  == KC_NONUS_BACKSLASH, "IME_HID_NUBS");
_Static_assert(IME_HID_INT2  == KC_INTERNATIONAL_2, "IME_HID_INT2");
_Static_assert(IME_HID_INT5  == KC_INTERNATIONAL_5, "IME_HID_INT5");
_Static_assert(IME_HID_LANG1 == KC_LANGUAGE_1,      "IME_HID_LANG1");
_Static_assert(IME_HID_LANG2 == KC_LANGUAGE_2,      "IME_HID_LANG2");
_Static_assert(IME_HID_RALT  == KC_RIGHT_ALT,       "IME_HID_RALT");
_Static_assert(IME_HID_RGUI  == KC_RIGHT_GUI,       "IME_HID_RGUI");
_Static_assert(IME_MOD_LCTL  == MOD_BIT(KC_LCTL),   "IME_MOD_LCTL");
_Static_assert(IME_MOD_LSFT  == MOD_BIT(KC_LSFT),   "IME_MOD_LSFT");
_Static_assert(IME_MOD_LALT  == MOD_BIT(KC_LALT),   "IME_MOD_LALT");
_Static_assert((int)IME_OS_WINDOWS == (int)POLY_OS_WINDOWS && (int)IME_OS_MACOS == (int)POLY_OS_MACOS &&
               (int)IME_OS_LINUX == (int)POLY_OS_LINUX && (int)IME_OS_ANDROID == (int)POLY_OS_ANDROID &&
               (int)IME_OS_LINUX_GNOME == (int)POLY_OS_LINUX_GNOME &&
               (int)IME_OS_LINUX_KDE == (int)POLY_OS_LINUX_KDE &&
               (int)IME_OS_LINUX_XFCE == (int)POLY_OS_LINUX_XFCE &&
               (int)IME_OS_LINUX_CINNAMON == (int)POLY_OS_LINUX_CINNAMON &&
               (int)IME_OS_LINUX_COSMIC == (int)POLY_OS_LINUX_COSMIC &&
               (int)IME_OS_LINUX_MATE == (int)POLY_OS_LINUX_MATE,
               "enum ime_os must equal enum poly_os");

// Held KC_IME strokes, per key position (base/ime_held_slots.h).
static ime_slots_t s_ime_held;
// The Japanese mode the key last selected (enum ime_ja_mode). RAM only: after a
// reboot the first press assumes "off" and goes to hiragana, which is right for a
// fresh login and costs one extra press otherwise.
static uint8_t s_ime_ja_mode = IME_JA_OFF;

// Whether the host report still carries `usage`. A modifier lives in the mods byte,
// every other key in the key array (is_key_pressed covers both 6KRO and NKRO).
static bool ime_usage_in_report(uint8_t usage) {
    if (usage >= KC_LEFT_CTRL && usage <= KC_RIGHT_GUI) {
        return (get_mods() & MOD_BIT(usage)) != 0;
    }
    return is_key_pressed(usage);
}
static void ime_press(uint8_t usage) { register_code(usage); }
static void ime_release(uint8_t usage) { unregister_code(usage); }
static void ime_tap(uint8_t usage) { tap_code(usage); }

static const ime_slot_io_t s_ime_io = {
    .key_down  = matrix_is_on,
    .in_report = ime_usage_in_report,
    .press     = ime_press,
    .release   = ime_release,
    .tap       = ime_tap,
};

static void ime_key_record(keyrecord_t* record) {
    if (!record->event.pressed) {
        ime_slots_release(&s_ime_held, record->event.key.row, record->event.key.col, &s_ime_io);
        return;
    }
    if (user_lang_type_ime_key()) return;   // the keyboard types Korean, Japanese or Chinese itself
    // Pending one-shot Shift counts as Shift: send_keyboard_report() adds it to this
    // stroke's report.
    const uint8_t shift_mods = (uint8_t)((get_mods() | get_oneshot_mods()) & MOD_MASK_SHIFT);
    const poly_sync_t* st = get_local_state();
    const ime_stroke_t s = ime_key_stroke(poly_ime_family(st->lang),
                                          st->active_os & POLY_OS_VALUE_MASK,
                                          shift_mods != 0,
                                          &s_ime_ja_mode);
    if (s.usage == 0) {
        return;
    }
    if (s.hold) {
        ime_slots_press(&s_ime_held, record->event.key.row, record->event.key.col, s.usage, &s_ime_io);
        return;
    }
    // A tap with a chord. Add and release only the modifiers not already down (the
    // user may hold Shift). drop_shift: lift the user's Shift (real and one-shot) for
    // this stroke and restore the real one, so the host sees exactly s.mods.
    const uint8_t lifted = s.drop_shift ? (uint8_t)(get_mods() & MOD_MASK_SHIFT) : 0;
    if (s.drop_shift) {
        del_oneshot_mods(MOD_MASK_SHIFT);
        if (lifted) del_mods(lifted);
    }
    const uint8_t add = (uint8_t)(s.mods & ~get_mods());
    if (add) register_mods(add);
    tap_code(s.usage);
    if (add) unregister_mods(add);
    if (lifted) {
        add_mods(lifted);
        send_keyboard_report();
    }
}

// Handles keypress events including unicode input, language modifications, and special commands.
bool process_record_user(uint16_t keycode, keyrecord_t* record) {
    // Before anything below can swallow this event: drop KC_IME holds that a
    // clear_keyboard() has already released (see ime_slots_forget_cleared).
    ime_slots_forget_cleared(&s_ime_held, &s_ime_io);
    user_lang_type_early(keycode, record, wake_press_is_dead());

    bool ret;
    if (record_board_modes(keycode, record, &ret)) {
        return ret;
    }
    if (record_macros(keycode, record, &ret)) {
        return ret;
    }

    // Doom easter egg: in game mode every key event is swallowed (fed to the
    // game, never the host); outside game mode this only advances the trigger
    // matcher. Inline no-op false unless built with POLYKYBD_DOOM.
    if (doom_process_record(keycode, record->event.pressed,
                            record->event.key.row, record->event.key.col)) {
        return false;
    }

    // The input-method key, swallowed on both edges (press sends or holds, release lets
    // go); a release-edge toggle would fire up to three times on an OSL() layer. After
    // the Doom hook, so a game swallows it.
    if (keycode == KC_IME) {
        ime_key_record(record);
        display_wakeup(record);
        return false;
    }

    record_debug_log(keycode, record);

    if (record_apple_swap(keycode, record)) {
        return false;
    }

    if (emj_process_keycode(keycode, record->event.pressed)) return false;

    if(process_unicodemap_poly(keycode, record)) {
        return  false;
    }

    if (record_action_keys(keycode, record)) {
        return false;
    }

    const bool addlang = get_highest_layer(get_local_layer()->layer)==_ADDLANG1;

    // Before the Intl picker, whose keys the candidates use.
    if (ime_candidates_record(record)) {
        return false;
    }

    // The Intl remap prompt, the remap key and the picker latch's release
    // (latin_picker.c). Before the settings gate, as when this code was inline here.
    bool intl_ret;
    if (latin_picker_record_early(keycode, record, addlang, &intl_ret)) {
        return intl_ret;
    }
    // A hidden settings key is blank, so it must also be inert: swallow both edges.
    // ⚠️ Must stay above record_reset_keys(), which handles QK_BOOTLOADER and QK_REBOOT;
    // a gate after it let the blank Restart key reboot the board. QK_DEBUG_TOGGLE is
    // left to process_action(); the other gated keycodes are handled later in
    // poly_custom_key_action().
    if (settings_more_hidden(keycode)) {
        return false;
    }

#ifdef AUTO_SHIFT_ENABLE
    // Before process_auto_shift() sees them (see record_auto_shift).
    if (record_auto_shift(keycode, record)) {
        return false;
    }
#endif

    if (record->event.pressed) {
        if (record_reset_keys(keycode)) {
            return true;
        }
        // The Intl letters, the picker latch and the open picker (latin_picker.c).
        if (latin_picker_record_pressed(keycode, addlang, &intl_ret)) {
            return intl_ret;
        }
    }

    // A PolyKybd settings/utility keycode: act and swallow here (see
    // poly_custom_key_action for why this gives one action per press).
    // ⚠️ Wake first and honour the verdict: a dead wake press (DEAD_KEY_ON_WAKEUP, past
    // get_turn_off_deadline_ms()) must be thrown away. Only presses can be rejected;
    // KC_LANG is the one press-edge case here.
    const bool wake_accepted = display_wakeup(record);
    if (wake_accepted && poly_custom_key_action(keycode, record)) {
        return false;
    }
    // A user language's own output. Last: every key above keeps its meaning. A press
    // that only woke the board types nothing.
    if (wake_accepted && user_lang_type_record(keycode, record)) {
        return false;
    }

    return wake_accepted;
}

// Post-processes keystrokes to handle display and state changes for various special keycodes.
void post_process_record_user(uint16_t keycode, keyrecord_t* record) {
    if (keycode == KC_CAPS_LOCK) {
        request_disp_refresh();
    }
    // Only real keycodes remain, which must reach process_action() and the host. The
    // three actions are idempotent repaints, so one-shot re-dispatches are harmless;
    // modifiers are not re-dispatched (IS_MODIFIER_KEYCODE).
    if (!record->event.pressed) {
        switch (keycode) {
        case KC_RIGHT_SHIFT:
        case KC_LEFT_SHIFT:
            request_disp_refresh();
            break;
        case KC_F1:case KC_F2:case KC_F3:case KC_F4:case KC_F5:case KC_F6:
        case KC_F7:case KC_F8:case KC_F9:case KC_F10:case KC_F11:case KC_F12:
            layer_off(_LL);
            break;
        default:
            break;
        }
    }
    else {
        switch (keycode)
        {
        case KC_RIGHT_SHIFT:
        case KC_LEFT_SHIFT:
            request_disp_refresh();
            break;
        case RM_NEXT:
        case RM_PREV:
            request_disp_refresh();
            break;
        default:
            break;
        }
    }

    // uprintf("Key 0x%04X, col/row: %u/%u, %s, time: %u, int: %d, cnt: %u\n",
    //     keycode, record->event.key.col, record->event.key.row, record->event.pressed ? "DN" : "UP",
    //     record->event.time, record->tap.interrupted ? 1 : 0, record->tap.count);

    update_performed();
};
