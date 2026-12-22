// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing what a user language's keys say: remaps as another key, Unicode through QMK's
// register_unicode() in the mode the host set (cmd 20). API: user_lang_type.h.

#include "user_lang_type.h"
#include "user_lang.h"
#include "base/user_lang_output.h"
#include "base/update.h"            // request_disp_refresh(), update_performed()
#include "lib/system/state.h"       // get_local_state()

_Static_assert(UOUT_MOD_SHIFT == MOD_BIT_LSHIFT && UOUT_MOD_ALTGR == MOD_BIT_RALT, "the stored bits are QMK's");
_Static_assert(KC_A == 4 && KC_SLASH - KC_A == ULANG_KEYS - 2, "a slot has KC_A..KC_SLASH, then KC_NONUS_BACKSLASH");

static uint8_t s_typing = UOUT_TYPE_KEYS;

// AltGr is held on the board and the computer has not been told. WinCompose uses right
// Alt as its compose key, so an AltGr press sent before a Unicode character starts a
// sequence that swallows it. AltGr is sent with the first key that needs it.
static bool s_altgr_waiting = false;

// Remapped keys that are down, so the release lets go of the key that was sent. One
// more at a time is typed as a tap.
#define HELD_REMAPS 6u
static struct { keypos_t pos; uint8_t keycode; } s_held[HELD_REMAPS];   // keycode 0: free

uint8_t user_lang_typing(void) {
    return s_typing;
}

bool user_lang_set_typing(uint8_t typing) {
    if (typing > UOUT_TYPE_ALL) return false;
    s_typing = typing;
    return true;
}

uint8_t user_lang_type_display_mods(void) {
    return s_altgr_waiting ? MOD_BIT_RALT : 0;
}

static void send_waiting_altgr(void) {
    if (s_altgr_waiting) {
        s_altgr_waiting = false;
        register_mods(MOD_BIT_RALT);
    }
}

// The legend row of a keycode, or ULANG_KEYS. A tap-hold key counts as its tap key.
static uint8_t key_row(uint16_t keycode, const keyrecord_t* record) {
    if (record->tap.count > 0) {
        if (IS_QK_MOD_TAP(keycode)) keycode = QK_MOD_TAP_GET_TAP_KEYCODE(keycode);
        if (IS_QK_LAYER_TAP(keycode)) keycode = QK_LAYER_TAP_GET_TAP_KEYCODE(keycode);
    }
    if (keycode >= KC_A && keycode <= KC_SLASH) return (uint8_t)(keycode - KC_A);
    return keycode == KC_NONUS_BACKSLASH ? ULANG_KEYS - 1u : ULANG_KEYS;
}

static void type_text(const uout_action_t* a) {
    const uint8_t held = get_mods();
    // The computer sees the modifiers released before the Unicode sequence starts:
    // clear_mods() alone sends nothing.
    clear_mods();
    clear_weak_mods();
    clear_oneshot_mods();
    send_keyboard_report();
    for (uint8_t i = 0; i < a->n; i++) register_unicode(a->text[i]);
    // Shift is down again for the mouse and the next key. A right Alt that was sent before
    // (a tap-hold key) goes out with the next key only: WinCompose would start a sequence.
    set_mods(held & (uint8_t)~MOD_BIT_RALT);
    send_keyboard_report();
    set_mods(held);
}

static void type_remap(const uout_action_t* a, uint8_t mods, keypos_t pos) {
    const uint8_t own  = MOD_MASK_SHIFT | MOD_BIT_RALT;
    uint8_t       want = mods & (uint8_t)~own;
    if (a->mods & UOUT_MOD_SHIFT) want |= (mods & MOD_MASK_SHIFT) ? (mods & MOD_MASK_SHIFT) : MOD_BIT_LSHIFT;
    if (a->mods & UOUT_MOD_ALTGR) want |= MOD_BIT_RALT;
    if (want == mods) {                    // held like any key: the computer repeats it
        for (uint8_t i = 0; i < HELD_REMAPS; i++) {
            if (s_held[i].keycode == 0) {
                s_held[i].pos     = pos;
                s_held[i].keycode = a->keycode;
                send_waiting_altgr();
                register_code(a->keycode);
                return;
            }
        }
    }
    // Other modifiers than the ones held: only for this one tap.
    const uint8_t held = get_mods();
    clear_weak_mods();
    clear_oneshot_mods();
    set_mods(want);
    send_keyboard_report();
    tap_code(a->keycode);
    set_mods(held);
    send_keyboard_report();
}

static bool release_remap(keypos_t pos) {
    for (uint8_t i = 0; i < HELD_REMAPS; i++) {
        if (s_held[i].keycode != 0 && s_held[i].pos.row == pos.row && s_held[i].pos.col == pos.col) {
            unregister_code(s_held[i].keycode);
            s_held[i].keycode = 0;
            return true;
        }
    }
    return false;
}

bool user_lang_type_record(uint16_t keycode, keyrecord_t* record) {
    if (!record->event.pressed) {
        if (keycode == KC_RIGHT_ALT && s_altgr_waiting) {
            s_altgr_waiting = false;
            unregister_mods(MOD_BIT_RALT);         // nothing changes when it was never sent
            return true;
        }
        return release_remap(record->event.key);
    }
    const uint8_t*  section;
    const uint32_t* legends;
    const bool active = s_typing != UOUT_TYPE_KEYS && user_lang_outputs(get_local_state()->lang, &section, &legends);
    if (keycode == KC_RIGHT_ALT) {
        if (!active || s_typing != UOUT_TYPE_ALL || get_unicode_input_mode() != UNICODE_MODE_WINCOMPOSE) return false;
        s_altgr_waiting = true;
        update_performed();
        return true;
    }
    if (IS_MODIFIER_KEYCODE(keycode)) return false;
    const uint8_t row = key_row(keycode, record);
    if (active && row < ULANG_KEYS) {
        const uint8_t mods = get_mods() | get_weak_mods() | get_oneshot_mods() | user_lang_type_display_mods();
        const uout_mods_t m = {
            .shift     = (mods & MOD_MASK_SHIFT) != 0,
            .altgr     = (mods & MOD_BIT_RALT) != 0,
            .command   = (mods & (MOD_MASK_CTRL | MOD_MASK_GUI | MOD_BIT_LALT)) != 0,
            .caps_lock = host_keyboard_led_state().caps_lock,
        };
        const uout_action_t a = uout_resolve(section, legends, row, m, s_typing);
        if (a.what != UOUT_DO_KEY) {
#ifdef AUTO_SHIFT_ENABLE
            // Auto Shift may still hold the letter pressed before this one. As for any
            // key press it sends that letter now, so the two keep their order.
            process_auto_shift(KC_NO, record);
#endif
            if (a.what == UOUT_DO_TEXT) {
                type_text(&a);
            } else {
                type_remap(&a, mods, record->event.key);
            }
            update_performed();
            return true;
        }
    }
    send_waiting_altgr();
    return false;
}
