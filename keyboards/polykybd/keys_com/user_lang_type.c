// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing what a user language's keys say: remaps as another key, Unicode through QMK's
// register_unicode() in the mode the host set (cmd 20). API: user_lang_type.h.

#include "user_lang_type.h"
#include "user_lang.h"
#include "base/user_lang_output.h"
#include "base/legend_typing.h"
#include "lang/lang_lut.h"
#include "base/ime_held_slots.h"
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
// more at a time than the table has slots is typed as a tap.
static ime_slots_t s_held;

// Keys whose press was typed here: their release is not for QMK, which would let go of
// the physical keycode while a remapped key still holds it.
static matrix_row_t s_typed[MATRIX_ROWS];

// A combo or an encoder has a position outside the matrix.
static bool in_matrix(uint8_t row, uint8_t col) {
    return row < MATRIX_ROWS && col < MATRIX_COLS;
}

static bool    held_key_down(uint8_t row, uint8_t col) { return in_matrix(row, col) && matrix_is_on(row, col); }
static bool    held_in_report(uint8_t usage) { return is_key_pressed(usage); }
static void    held_press(uint8_t usage) { register_code(usage); }
static void    held_release(uint8_t usage) { unregister_code(usage); }
static void    held_tap(uint8_t usage) { tap_code(usage); }

static const ime_slot_io_t s_held_io = {
    .key_down  = held_key_down,
    .in_report = held_in_report,
    .press     = held_press,
    .release   = held_release,
    .tap       = held_tap,
};

uint8_t user_lang_typing(void) {
    return s_typing;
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

bool user_lang_set_typing(uint8_t typing) {
    if (typing > UOUT_TYPE_LEGENDS) return false;
    if (typing < UOUT_TYPE_ALL) send_waiting_altgr();   // only the modes with Unicode keep it back
    s_typing = typing;
    return true;
}

void user_lang_type_early(uint16_t keycode, const keyrecord_t* record) {
    const uint8_t row = record->event.key.row, col = record->event.key.col;
    ime_slots_forget_cleared(&s_held, &s_held_io);
    if (record->event.pressed) {
        // A slot or a mark at this position is left from a release that was swallowed.
        ime_slots_release(&s_held, row, col, &s_held_io);
        if (in_matrix(row, col)) s_typed[row] &= (matrix_row_t) ~((matrix_row_t)1 << col);
    } else if (keycode == KC_RIGHT_ALT) {
        s_altgr_waiting = false;           // QMK's own release then changes nothing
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

// Languages the keycaps cannot type: the computer turns what is typed into the text. A
// user language behaves like the built-in one it overrides.
static bool needs_input_method(poly_lang_t lang) {
    if (user_lang_is_slot(lang)) lang = user_lang_base(lang);
    switch (lang) {
        case LANG_JAJP:
        case LANG_JAUS:
        case LANG_KOKR:
        case LANG_ZHCN:
        case LANG_ZHHK:
        case LANG_ZHTW: return true;
        default:        return false;
    }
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
    // The modifiers are down again for the mouse and the next key. With WinCompose a right
    // Alt that was sent before (a tap-hold key) goes out with the next key only: it would
    // start a sequence.
    set_mods(get_unicode_input_mode() == UNICODE_MODE_WINCOMPOSE ? held & (uint8_t)~MOD_BIT_RALT : held);
    send_keyboard_report();
    set_mods(held);
}

static void type_remap(const uout_action_t* a, uint8_t mods, keypos_t pos) {
    const uint8_t own  = MOD_MASK_SHIFT | MOD_BIT_RALT;
    uint8_t       want = mods & (uint8_t)~own;
    if (a->mods & UOUT_MOD_SHIFT) want |= (mods & MOD_MASK_SHIFT) ? (mods & MOD_MASK_SHIFT) : MOD_BIT_LSHIFT;
    if (a->mods & UOUT_MOD_ALTGR) want |= MOD_BIT_RALT;
    if (want == mods && in_matrix(pos.row, pos.col)) {   // held like any key: the computer repeats it
        send_waiting_altgr();
        ime_slots_press(&s_held, pos.row, pos.col, a->keycode, &s_held_io);
        return;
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

bool user_lang_type_record(uint16_t keycode, keyrecord_t* record) {
    if (!record->event.pressed) {
        const uint8_t row = record->event.key.row, col = record->event.key.col;
        if (!in_matrix(row, col) || !(s_typed[row] & ((matrix_row_t)1 << col))) return false;
        s_typed[row] &= (matrix_row_t) ~((matrix_row_t)1 << col);
        ime_slots_release(&s_held, row, col, &s_held_io);
        return true;
    }
    const uint8_t*  section;
    const uint32_t* legends;
    const poly_lang_t lang    = get_local_state()->lang;
    const bool        outputs = s_typing != UOUT_TYPE_KEYS && user_lang_outputs(lang, &section, &legends);
    const bool        active  = outputs || (s_typing >= UOUT_TYPE_LEGENDS_US && !needs_input_method(lang));
    if (keycode == KC_RIGHT_ALT) {
        if (!active || s_typing < UOUT_TYPE_ALL || get_unicode_input_mode() != UNICODE_MODE_WINCOMPOSE) return false;
        s_altgr_waiting = true;
        update_performed();
        return true;
    }
    if (IS_MODIFIER_KEYCODE(keycode)) return false;
    const uint8_t row = key_row(keycode, record);
    if (active && row < ULANG_KEYS) {
#ifdef CAPS_WORD_ENABLE
        // QMK asks Caps Word after this handler. It sets or clears its weak Shift here, so
        // the output is the capital the keycap shows; asked again for a key that goes on
        // to QMK, it does the same.
        if (is_caps_word_on()) process_caps_word(keycode, record);
#endif
        const uint8_t mods = get_mods() | get_weak_mods() | get_oneshot_mods() | user_lang_type_display_mods();
        const uout_mods_t m = {
            .shift     = (mods & MOD_MASK_SHIFT) != 0,
            .altgr     = (mods & MOD_BIT_RALT) != 0,
            .command   = (mods & (MOD_MASK_CTRL | MOD_MASK_GUI | MOD_BIT_LALT)) != 0,
            .caps_lock = host_keyboard_led_state().caps_lock,
        };
        uout_action_t a;
        if (outputs) {
            a = uout_resolve(section, legends, row, m, s_typing);
        } else {
            const uint8_t   kc     = row == ULANG_KEYS - 1u ? KC_NONUS_BACKSLASH : (uint8_t)(KC_A + row);
            const uint32_t* legend = m.altgr ? translate_keycode_only_altgr(lang, kc) : translate_keycode(lang, kc, m.shift, m.caps_lock);
            a = ltype_resolve(legend, translate_keycode(lang, kc, false, false), kc, m, s_typing, lang_mark_text);
        }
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
            if (in_matrix(record->event.key.row, record->event.key.col)) {
                s_typed[record->event.key.row] |= (matrix_row_t)1 << record->event.key.col;
            }
            update_performed();
            return true;
        }
    }
    send_waiting_altgr();
    return false;
}
