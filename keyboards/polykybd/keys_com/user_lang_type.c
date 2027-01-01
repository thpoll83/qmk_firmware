// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing what a user language's keys say: remaps as another key, Unicode through QMK's
// register_unicode() in the mode the host set (cmd 20). Also the digits on AltGr that the
// computer's layout does not have (base/altgr_digit.h). API: user_lang_type.h.

#include "user_lang_type.h"
#include <string.h>
#include "user_lang.h"
#include "ime_candidates.h"
#include "ime_convert.h"
#include "keycode_helper.h"         // poly_ime_family()
#include "base/ime_key_plan.h"      // IME_FAMILY_*
#include "base/user_lang_output.h"
#include "base/legend_typing.h"
#include "base/altgr_digit.h"
#include "base/compose_table.h"
#include "lang/lang_lut.h"
#include "base/ime_held_slots.h"
#include "base/update.h"            // request_disp_refresh(), update_performed()
#include "lib/system/state.h"       // get_local_state()

_Static_assert(UOUT_MOD_SHIFT == MOD_BIT_LSHIFT && UOUT_MOD_ALTGR == MOD_BIT_RALT, "the stored bits are QMK's");
_Static_assert(COMPOSE_STACK_MAX <= UOUT_PRESS_TEXT, "one press types a letter with its marks");
_Static_assert(KC_A == 4 && KC_SLASH - KC_A == ULANG_KEYS - 2, "a slot has KC_A..KC_SLASH, then KC_NONUS_BACKSLASH");

static uint8_t s_typing = UOUT_TYPE_KEYS;

// AltGr is held on the board and the computer has not been told. AltGr is sent with the
// first key that needs it. Two reasons:
//   - WinCompose uses right Alt as its compose key, so an AltGr press sent before a Unicode
//     character starts a sequence that swallows it;
//   - on a Windows layout without AltGr (Thai) right Alt is Alt: with a keypad digit it
//     types a character code, and alone it opens the program's menu.
static bool s_altgr_waiting = false;
// The second reason, and nothing was typed yet: the release sends AltGr as a tap.
static bool s_altgr_alone = false;
// The AltGr key itself is down, not a tap-hold key with AltGr on hold.
static bool s_altgr_key = false;

// Remapped keys that are down, so the release lets go of the key that was sent. One
// more at a time than the table has slots is typed as a tap.
static ime_slots_t s_held;

// Keys whose press was typed here: their release is not for QMK, which would let go of
// the physical keycode while a remapped key still holds it.
static matrix_row_t s_typed[MATRIX_ROWS];
// The same for the last press of a combo or an encoder: its position is outside the matrix.
static keypos_t s_typed_outside;
static bool     s_outside_typed;

// The dead keys that wait for a letter, and the language they were pressed in.
static compose_t   s_dead;
static poly_lang_t s_dead_lang;

// Korean, Japanese and Chinese in modes 3 and 4: the text that is not typed yet, and what KC_IME
// chose for each of them. The letters of Chinese wait in s_kana too.
static hangul_t s_hangul;
static bool     s_hangul_latin;
static kana_t   s_kana;
static bool     s_kana_latin;
static bool     s_chinese_latin;
// The converted text that goes out before the text above, in UTF-16.
static uint16_t s_out[IME_TEXT_MAX];
static uint8_t  s_out_n, s_out_sent;
// Another number after each change of the kana that wait.
static uint8_t  s_text_serial;
// How many characters the last Space ended.
static uint8_t  s_space_n;
// The language the text that waits was typed in.
static poly_lang_t s_text_lang;
// The syllable that was typed last, for the status display. Empty after a key that went to
// the computer: the text before the cursor can be another one then.
static hangul_t s_hangul_done;
// When a key last changed the waiting text, and how long its open part is on and off: the
// rate of the cursor on the idle screens (SI_BLINK_MS).
#define WAIT_BLINK_MS 530u
static uint32_t s_wait_time;
// The last key typed a digit, and when; and the same before the key that is handled now. `settled`
// for the keycaps: each change redraws all of them (50 to 107 ms).
#define AFTER_DIGIT_SETTLED_MS 300u
static bool     s_after_digit, s_was_after_digit;
static uint32_t s_digit_time;
// The pause after each character of a Japanese text that is sent. One takes about 50 ms, in
// which no key is read. The debounce then has to see a key twice, 5 ms apart: without
// the pause it misses a tap that is shorter than two characters.
#define SEND_PAUSE_MS     10u
#define SEND_PAUSE_PASSES 3u
static uint32_t s_sent_time;
static uint8_t  s_sent_passes;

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

// Report the held modifiers, for the mouse and the next key. With WinCompose a right Alt that
// was sent before (a tap-hold key) goes out with the next key only: it would start a sequence.
static void report_held(uint8_t held) {
    set_mods(get_unicode_input_mode() == UNICODE_MODE_WINCOMPOSE ? held & (uint8_t)~MOD_BIT_RALT : held);
    send_keyboard_report();
    set_mods(held);
}

static void type_text(const uint32_t* text, uint8_t n) {
    const uint8_t held = get_mods();
    // The computer sees the modifiers released before the Unicode sequence starts:
    // clear_mods() alone sends nothing.
    clear_mods();
    clear_weak_mods();
    clear_oneshot_mods();
    send_keyboard_report();
    for (uint8_t i = 0; i < n; i++) register_unicode(text[i]);
    report_held(held);
}

// Text that ends because of another key, or goes out while the next one is typed: a one-shot
// Shift is for that key. (QMK asks Caps Word for its Shift again after this handler.)
static void type_waiting(uint32_t cp) {
    if (!cp) return;
    const uint8_t oneshot = get_oneshot_mods();
    type_text(&cp, 1);
    if (oneshot) set_oneshot_mods(oneshot);
}

static void type_syllable(uint32_t cp) {
    s_hangul_done = hangul_split(cp);
    type_waiting(cp);
}

// The next character of s_out, 0 when it is empty.
static uint32_t out_next(void) {
    if (s_out_sent >= s_out_n) return 0;
    const uint32_t unit = s_out[s_out_sent++];
    if ((unit & 0xFC00u) != 0xD800u || s_out_sent >= s_out_n) return unit;
    return 0x10000u + ((unit & 0x3FFu) << 10) + (s_out[s_out_sent++] & 0x3FFu);
}

// A Space or an Enter that was pressed while the host converted is in the text (kana_put()).
static void type_ended(uint32_t cp) {
    if (cp == ' ' || cp == '\r') {
        tap_code(cp == ' ' ? KC_SPACE : KC_ENTER);
    } else {
        type_waiting(cp);
    }
}

static void type_out(void) {
    for (uint32_t cp; (cp = out_next()) != 0u;) type_waiting(cp);
}

// Everything that has ended, now. The host's answer for it would come too late.
static void type_kana(void) {
    type_out();
    if (ime_convert_holds_text()) ime_convert_cancel();
    for (uint32_t cp; (cp = kana_next(&s_kana)) != 0u;) type_ended(cp);
}

void user_lang_type_end_text(void) {
    type_syllable(hangul_flush(&s_hangul));
    if (kana_waiting(&s_kana)) s_text_serial++;
    kana_end(&s_kana);
    type_kana();
}

uint8_t user_lang_type_text_serial(void) {
    return s_text_serial;
}

uint8_t user_lang_type_text(uint8_t first, uint16_t* out, uint8_t max, uint8_t* n) {
    // The text of a Space has ended; what was typed since is behind it.
    const bool    ended = ime_convert_holds_text();
    const uint8_t start = ended ? 0u : s_kana.sends;
    const uint8_t total = ended ? s_space_n : (uint8_t)(s_kana.n - s_kana.sends);
    *n                  = 0;
    while (*n < max && first + *n < total) {
        out[*n] = (uint16_t)kana_char_at(&s_kana, (uint8_t)(start + first + *n));
        (*n)++;
    }
    return total;
}

void user_lang_type_converted(bool space, uint8_t used, const uint16_t* text, uint8_t n) {
    if (!space) {
        type_kana();             // an Enter before these kana
    } else if (used > s_space_n) {
        used = s_space_n;
    }
    // Chinese: what the host did not convert waits for the next Space, unless a key was typed
    // behind it that is not part of it.
    const bool again = space && user_lang_type_script() != IME_SCRIPT_KANA && s_kana.sends == s_space_n;
    kana_skip(&s_kana, used);
    if (again) kana_wait_again(&s_kana);
    type_out();                  // the answer before this one
    memcpy(s_out, text, n * sizeof(s_out[0]));
    s_out_n    = n;
    s_out_sent = 0;
    s_text_serial++;
}

// Does the keyboard make the text of this language itself, whatever KC_IME chose? A user
// language with outputs of its own types those.
// Chinese needs the host: without it the keys go to the computer, for the input method there. A
// text that waits keeps the keyboard in charge, so that it is not split between the two.
typedef enum { MAKES_NONE, MAKES_HANGUL, MAKES_KANA, MAKES_CHINESE } makes_t;
static makes_t makes(poly_lang_t lang) {
    const uint8_t*  section;
    const uint32_t* legends;
    if (s_typing < UOUT_TYPE_LEGENDS_US || user_lang_outputs(lang, &section, &legends)) return MAKES_NONE;
    switch (poly_ime_family(lang)) {
        case IME_FAMILY_KOREAN:       return MAKES_HANGUL;
        case IME_FAMILY_JAPANESE:
        case IME_FAMILY_JAPANESE_JIS: return MAKES_KANA;
        default:                      break;
    }
    if (!(user_lang_type_script() & IME_SCRIPTS_CHINESE)) return MAKES_NONE;
    return ime_convert_host_there() || ime_convert_holds_text() || kana_waiting(&s_kana) ? MAKES_CHINESE : MAKES_NONE;
}

// The two that keep their text in s_kana.
static bool keeps_kana(makes_t made) {
    return made == MAKES_KANA || made == MAKES_CHINESE;
}

ime_script_t user_lang_type_script(void) {
    poly_lang_t lang = get_local_state()->lang;
    if (user_lang_is_slot(lang)) lang = user_lang_base(lang);
    switch (lang) {
        case LANG_JAJP:
        case LANG_JAUS: return IME_SCRIPT_KANA;
        case LANG_ZHCN: return IME_SCRIPT_PINYIN;
        case LANG_ZHTW: return IME_SCRIPT_ZHUYIN;
        case LANG_ZHHK: return IME_SCRIPT_CANGJIE;
        default:        return IME_SCRIPT_NONE;
    }
}

bool user_lang_type_digits_pick(void) {
    return makes(get_local_state()->lang) == MAKES_CHINESE && !s_chinese_latin && kana_waiting(&s_kana) && chinese_digits_pick(user_lang_type_script());
}

bool user_lang_type_after_digit(bool settled) {
    if (!s_after_digit || s_chinese_latin || makes(get_local_state()->lang) != MAKES_CHINESE || !chinese_digits_pick(user_lang_type_script())) return false;
    return !settled || timer_elapsed32(s_digit_time) >= AFTER_DIGIT_SETTLED_MS;
}

static void typed_digit(void) {
    s_after_digit = true;
    s_digit_time  = timer_read32();
}

// Another language, or a typing mode in which the keyboard does not make the text: what waits
// is forgotten (maintainer's rule, 2026-12-31). Text that has ended still goes out.
static void drop_after_switch(void) {
    const poly_lang_t lang  = get_local_state()->lang;
    const makes_t     now   = makes(lang);
    const bool        other = lang != s_text_lang;
    s_text_lang             = lang;
    if (other) s_after_digit = false;
    if (other || now != MAKES_HANGUL) {
        hangul_flush(&s_hangul);
        s_hangul_done = (hangul_t){0};
    }
    if (other || !keeps_kana(now)) {
        if (kana_waiting(&s_kana)) s_text_serial++;
        kana_drop(&s_kana);
        ime_convert_cancel();
    }
}

bool user_lang_set_typing(uint8_t typing) {
    if (typing > UOUT_TYPE_LEGENDS) return false;
    if (typing < UOUT_TYPE_ALL) {   // the modes with Unicode kept these back
        send_waiting_altgr();
        s_dead.n = 0;
    }
    s_typing = typing;
    drop_after_switch();
    return true;
}

void user_lang_type_task(void) {
    drop_after_switch();
    ime_convert_task();
    if (s_sent_passes) s_sent_passes--;
    if (s_sent_passes || timer_elapsed32(s_sent_time) < SEND_PAUSE_MS) return;
    uint32_t cp = out_next();
    if (cp) {
        type_waiting(cp);
    } else {
        if (ime_convert_holds_text() || !(cp = kana_next(&s_kana))) return;
        type_ended(cp);
    }
    s_sent_time   = timer_read32();
    s_sent_passes = SEND_PAUSE_PASSES;
}

bool user_lang_type_latin(void) {
    const makes_t made = makes(get_local_state()->lang);
    return (s_hangul_latin && made == MAKES_HANGUL) || (s_chinese_latin && made == MAKES_CHINESE);
}

bool user_lang_type_makes_text(void) {
    return makes(get_local_state()->lang) != MAKES_NONE;
}

bool user_lang_type_ime_key(void) {
    switch (makes(get_local_state()->lang)) {
        case MAKES_HANGUL:  s_hangul_latin = !s_hangul_latin; return true;
        case MAKES_KANA:    s_kana_latin = !s_kana_latin; return true;
        case MAKES_CHINESE: s_chinese_latin = !s_chinese_latin; return true;
        default:            return false;
    }
}

bool user_lang_type_syllable(uint32_t text[HANGUL_MAX_KEYS + 1]) {
    text[0] = 0;
    if (s_hangul_latin || makes(get_local_state()->lang) != MAKES_HANGUL) return false;
    text[hangul_keys(&s_hangul, text)] = 0;
    return true;
}

void user_lang_type_done(uint32_t text[HANGUL_MAX_KEYS + 1]) {
    text[hangul_keys(&s_hangul_done, text)] = 0;
}

bool user_lang_type_kana(uint32_t* text, uint8_t max, uint8_t* n, uint8_t* open) {
    *n = *open = 0;
    const makes_t made = makes(get_local_state()->lang);
    if (!keeps_kana(made) || (made == MAKES_KANA ? s_kana_latin : s_chinese_latin)) return false;
    *n = kana_tail(&s_kana, text, max, open);
    if (made == MAKES_CHINESE) *open = chinese_open(text, *n);
    return true;
}

bool user_lang_type_blink_on(void) {
    return ((timer_elapsed32(s_wait_time) / WAIT_BLINK_MS) & 1u) == 0u;
}

// A tap-hold key that was tapped counts as its tap key.
static uint16_t tapped_keycode(uint16_t keycode, const keyrecord_t* record) {
    if (record->tap.count > 0) {
        if (IS_QK_MOD_TAP(keycode)) return QK_MOD_TAP_GET_TAP_KEYCODE(keycode);
        if (IS_QK_LAYER_TAP(keycode)) return QK_LAYER_TAP_GET_TAP_KEYCODE(keycode);
    }
    return keycode;
}

// The legend row of a keycode, or ULANG_KEYS.
static uint8_t key_row(uint16_t keycode) {
    if (keycode >= KC_A && keycode <= KC_SLASH) return (uint8_t)(keycode - KC_A);
    return keycode == KC_NONUS_BACKSLASH ? ULANG_KEYS - 1u : ULANG_KEYS;
}

// The keys that open the language layer, turn its pages and choose a language.
static bool language_key(uint16_t keycode) {
    return keycode == KC_LANG || (keycode >= KC_LANG_CAT_BASE && keycode < KC_LANG_END) || (keycode >= KCL_ENUS && keycode < KCL_END);
}

// A press that does not end the waiting text by itself: Shift, a layer key, a candidate, a language key
// (drop_after_switch() follows when it chose another one), and a key with a legend or Enter,
// Esc, Backspace, Space, which user_lang_type_record() decides.
static bool keeps_text(uint16_t keycode, const keyrecord_t* record) {
    const uint16_t tapped = tapped_keycode(keycode, record);
    if (language_key(tapped) || ime_candidate_key(record->event.key.row, record->event.key.col) >= 0) return true;
    if (key_row(tapped) < ULANG_KEYS) return true;
    if (IS_MODIFIER_KEYCODE(tapped)) return (MOD_BIT(tapped) & MOD_MASK_SHIFT) != 0;
    // The five bits of a tap-hold key: 0x10 is the right side, the rest as in the report.
    if (IS_QK_MOD_TAP(tapped)) return (QK_MOD_TAP_GET_MODS(tapped) & 0x0Fu) == MOD_LSFT;
    if (IS_QK_ONE_SHOT_MOD(tapped)) return (QK_ONE_SHOT_MOD_GET_MODS(tapped) & 0x0Fu) == MOD_LSFT;
    if (IS_QK_LAYER_MOD(tapped)) return (QK_LAYER_MOD_GET_MODS(tapped) & 0x0Fu) == MOD_LSFT;
    return IS_QK_LAYER_TAP(tapped) || IS_QK_TO(tapped) || IS_QK_MOMENTARY(tapped) || IS_QK_DEF_LAYER(tapped) ||
           IS_QK_TOGGLE_LAYER(tapped) || IS_QK_ONE_SHOT_LAYER(tapped) || IS_QK_LAYER_TAP_TOGGLE(tapped);
}

// The keys that process_record_user() drops when the press only wakes the board. The others,
// an emoji for example, act before that decision.
static bool dropped_on_wake(uint16_t keycode) {
    return IS_QK_BASIC(keycode) || IS_QK_MODS(keycode) || IS_QK_MOD_TAP(keycode);
}

void user_lang_type_early(uint16_t keycode, const keyrecord_t* record, bool only_wakes) {
    const uint8_t row = record->event.key.row, col = record->event.key.col;
    ime_slots_forget_cleared(&s_held, &s_held_io);
    drop_after_switch();
    if (record->event.pressed) {
        // A slot or a mark at this position is left from a release that was swallowed.
        ime_slots_release(&s_held, row, col, &s_held_io);
        if (in_matrix(row, col)) s_typed[row] &= (matrix_row_t) ~((matrix_row_t)1 << col);
        // Before Ctrl, Alt or GUI goes out, and before an emoji or a macro types: each would
        // come before the text, and GUI released for it alone opens the start menu.
        const makes_t now = makes(get_local_state()->lang);
        if (!(only_wakes && dropped_on_wake(keycode))) {
            s_was_after_digit = s_after_digit;
            // Shift and the layer keys leave it: the colon is Shift + semicolon.
            if (!keeps_text(keycode, record) || key_row(tapped_keycode(keycode, record)) < ULANG_KEYS) s_after_digit = false;
            if (now == MAKES_NONE || !keeps_text(keycode, record)) {
                user_lang_type_end_text();
            } else if (!keeps_kana(now)) {
                type_kana();               // still on its way from before the language changed
            }
        }
    } else if (keycode == KC_RIGHT_ALT) {
        if (s_altgr_waiting && s_altgr_alone) tap_code(KC_RIGHT_ALT);
        s_altgr_waiting = false;           // QMK's own release then changes nothing
    }
    if (keycode == KC_RIGHT_ALT) s_altgr_key = record->event.pressed;
}

// Languages the keycaps cannot type: the computer turns what is typed into the text, when the
// host does not (MAKES_CHINESE). A user language behaves like the built-in one it overrides.
// Korean syllables and Japanese kana follow from the keys alone (polymod_hangul, polymod_kana).
static bool needs_input_method(poly_lang_t lang) {
    if (user_lang_is_slot(lang)) lang = user_lang_base(lang);
    switch (lang) {
        case LANG_ZHCN:
        case LANG_ZHHK:
        case LANG_ZHTW: return true;
        default:        return false;
    }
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

// A digit as the keypad key, or the character that moved to Shift + AltGr.
static void type_altgr_digit(const uout_action_t* a, uint8_t mods, keypos_t pos) {
    if (s_altgr_key && (get_mods() & MOD_BIT_RALT)) {
        // Sent before, for another key. It waits again: going down once more after the digit
        // and up with nothing in between, it would open the menu.
        del_mods(MOD_BIT_RALT);
        send_keyboard_report();
        s_altgr_waiting = true;
    }
    s_altgr_alone = false;
    const bool num_lock = altgr_digit_is_keypad(a->keycode) && !host_keyboard_led_state().num_lock;
    if (num_lock) tap_code(KC_NUM_LOCK);
    type_remap(a, mods, pos);
    if (num_lock) tap_code(KC_NUM_LOCK);
}

static void type_waiting_accents(void) {
    uint32_t      text[COMPOSE_MAX_OUT];
    const uint8_t n = compose_flush(&s_dead, text);
    if (n) type_text(text, n);
}

// A key without a legend while dead keys wait. True: the key does nothing else.
static bool end_dead(uint16_t keycode, bool command) {
    if (command) {                                  // a shortcut may act on the selection: type nothing
        s_dead.n = 0;
        return false;
    }
    if (keycode == KC_BACKSPACE || keycode == KC_ESCAPE) {
        s_dead.n = 0;
        return true;
    }
    if (keycode == KC_SPACE) {
        type_waiting_accents();
        return true;
    }
    if ((keycode >= KC_A && keycode <= KC_EXSEL) || IS_QK_MODS(keycode)) type_waiting_accents();
    return false;                                   // a layer key, a mouse key: they still wait
}

static bool typed_here(const keyrecord_t* record) {
    if (in_matrix(record->event.key.row, record->event.key.col)) {
        s_typed[record->event.key.row] |= (matrix_row_t)1 << record->event.key.col;
    } else {
        s_typed_outside = record->event.key;
        s_outside_typed = true;
    }
    update_performed();
    return true;
}

// A key press that the waiting text used up. The caller sends the report without its Shift.
static void keep_press(keyrecord_t* record) {
    s_wait_time = timer_read32();
#ifdef AUTO_SHIFT_ENABLE
    process_auto_shift(KC_NO, record);   // the key before this one goes first
#endif
    clear_oneshot_mods();
    clear_weak_mods();                   // Caps Word has sent its Shift for this key
}

bool user_lang_type_record(uint16_t keycode, keyrecord_t* record) {
    if (!record->event.pressed) {
        const uint8_t row = record->event.key.row, col = record->event.key.col;
        if (!in_matrix(row, col)) {
            const bool mine = s_outside_typed && s_typed_outside.row == row && s_typed_outside.col == col;
            if (mine) s_outside_typed = false;
            return mine;
        }
        if (!(s_typed[row] & ((matrix_row_t)1 << col))) return false;
        s_typed[row] &= (matrix_row_t) ~((matrix_row_t)1 << col);
        ime_slots_release(&s_held, row, col, &s_held_io);
        return true;
    }
    const uint8_t*  section;
    const uint32_t* legends;
    const poly_lang_t shown   = get_local_state()->lang;
    const makes_t     made    = makes(shown);
    const poly_lang_t lang    = (made == MAKES_HANGUL && s_hangul_latin) || (made == MAKES_CHINESE && s_chinese_latin) ? LANG_ENUS : shown;   // the legends of the keycaps
    const bool        outputs = s_typing != UOUT_TYPE_KEYS && user_lang_outputs(lang, &section, &legends);
    const bool        active  = outputs || (s_typing >= UOUT_TYPE_LEGENDS_US && (made == MAKES_CHINESE || !needs_input_method(lang)));
    // The computer's layout types this language: the digits it does not have.
    const altgr_digits_t none = {0, 0}, digits = active || lang >= NUM_LANG ? none : lang_altgr_digits(lang);
    if (keycode == KC_RIGHT_ALT) {
        const bool compose = active && s_typing >= UOUT_TYPE_ALL && get_unicode_input_mode() == UNICODE_MODE_WINCOMPOSE;
        if (!compose && !digits.digits) return false;
        s_altgr_waiting = true;
        s_altgr_alone   = !compose;
        update_performed();
        return true;
    }
    if (IS_MODIFIER_KEYCODE(keycode)) return false;
    if (!active || s_dead_lang != lang) s_dead.n = 0;
    s_dead_lang           = lang;
    const uint16_t tapped = tapped_keycode(keycode, record);
    const uint8_t  row    = key_row(tapped);
    if (made == MAKES_CHINESE && tapped >= KC_KP_1 && tapped <= KC_KP_0 && host_keyboard_led_state().num_lock) typed_digit();
    if (s_dead.n && (row == ULANG_KEYS || (tapped >= KC_ENTER && tapped <= KC_SPACE))) {
        const uint8_t mods = get_mods() | get_oneshot_mods();
        if (end_dead(tapped, (mods & (MOD_MASK_CTRL | MOD_MASK_GUI | MOD_BIT_LALT)) != 0)) return typed_here(record);
    }
    if ((active || digits.digits) && row < ULANG_KEYS) {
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
        const uint8_t   kc     = row == ULANG_KEYS - 1u ? KC_NONUS_BACKSLASH : (uint8_t)(KC_A + row);
        // What the keycap shows with these modifiers.
        const uint32_t* legend = m.altgr ? translate_keycode_altgr_hint(lang, kc, m.shift) : translate_keycode(lang, kc, m.shift, m.caps_lock);
        const bool      chinese                          = made == MAKES_CHINESE && !s_chinese_latin;
        uint32_t        sign_legend[UOUT_PRESS_TEXT + 1] = {0};
        if (chinese && !m.command && ltype_text(legend, m.altgr, m.shift, lang_mark_text, sign_legend) == 1u) {
            const bool     in_number = s_was_after_digit && chinese_sign_in_number(sign_legend[0]);
            const uint32_t cp        = in_number ? 0u : chinese_sign(user_lang_type_script(), sign_legend[0]);
            if (sign_legend[0] >= '0' && sign_legend[0] <= '9') typed_digit();
            if (cp) {
                sign_legend[0] = cp;
                legend         = sign_legend;
            }
        }
        uout_action_t   a;
        if (!active) {
            a = altgr_digit_resolve(digits, kc, m);
        } else if (outputs) {
            a = uout_resolve(section, legends, row, m, s_typing);
        } else {
            const lang_dead_t level = m.altgr ? (m.shift ? LANG_DEAD_SHIFT_ALTGR : LANG_DEAD_ALTGR)
                                              : (m.shift ? LANG_DEAD_SHIFT : LANG_DEAD_BASE);
            const bool        dead  = lang_dead_level(lang, row, level);
            a = ltype_resolve(legend, translate_keycode(lang, kc, false, false), kc, m, s_typing, dead, lang_mark_text);
        }
        if (chinese || (made == MAKES_KANA && !s_kana_latin)) {
            const kana_key_t key = m.command || m.altgr ? KANA_KEY_OTHER
                                   : tapped == KC_BACKSPACE ? KANA_KEY_BACKSPACE
                                   : tapped == KC_ESCAPE ? KANA_KEY_DROP
                                   : tapped == KC_ENTER || tapped == KC_SPACE ? KANA_KEY_END
                                   : row >= LTYPE_KEY_SPECIAL_FIRST && row <= LTYPE_KEY_SPECIAL_LAST ? KANA_KEY_OTHER
                                                                                                    : KANA_KEY_CHAR;
            // What the keycap shows, not the action: a letter can be a key press in mode 3.
            uint32_t           text[UOUT_PRESS_TEXT] = {0};
            const uint8_t      n = key == KANA_KEY_CHAR ? ltype_text(legend, false, m.shift, lang_mark_text, text) : 0u;
            const uint32_t     shown_cp = n == 1u ? text[0] : 0u;
            if (chinese) {
                const uint32_t last = kana_waiting(&s_kana) ? kana_char_at(&s_kana, (uint8_t)(s_kana.n - 1u)) : 0u;
                const bool     in   = key == KANA_KEY_CHAR || (key == KANA_KEY_END && tapped == KC_SPACE);
                const uint32_t cp   = in ? chinese_joins(user_lang_type_script(), m.shift ? 0xFFu : row, key == KANA_KEY_END ? ' ' : shown_cp, last) : 0u;
                if (cp) {
                    if (kana_join(&s_kana, cp)) s_text_serial++;   // a full text takes no more letters
                    keep_press(record);
                    report_held(get_mods());
                    return typed_here(record);
                }
            }
            // A sign behind Chinese text converts it, as Space does, and follows it.
            const bool sign = chinese && shown_cp != 0u && shown_cp <= 0xFFFFu;
            if (((key == KANA_KEY_END && tapped == KC_SPACE) || sign) && kana_waiting(&s_kana) && ime_convert_host_there()) {
                if (s_kana.sends) type_kana();        // an Enter just before
                kana_end(&s_kana);
                s_space_n = s_kana.n;
                ime_convert_ask(IME_ASK_SPACE, 0);
                if (sign) kana_put(&s_kana, shown_cp);
                s_text_serial++;
                keep_press(record);
                report_held(get_mods());
                return typed_here(record);
            }
            // The host still converts the text before this key, so the key joins the text.
            if (ime_convert_holds_text() && !kana_waiting(&s_kana)) {
                const uint32_t cp = key == KANA_KEY_END ? (tapped == KC_SPACE ? ' ' : '\r')
                                    : sign ? shown_cp
                                    : key == KANA_KEY_CHAR && n == 1u && text[0] > ' ' && text[0] <= '~' && !(text[0] >= 'a' && text[0] <= 'z') ? text[0]
                                                                                                                                              : 0u;
                if (cp && kana_put(&s_kana, cp)) {
                    keep_press(record);
                    report_held(get_mods());
                    return typed_here(record);
                }
            }
            const kana_press_t p = kana_press(&s_kana, chinese && key == KANA_KEY_CHAR ? KANA_KEY_OTHER : key, shown_cp);
            if (p.done) {
                s_text_serial++;
                keep_press(record);
                if (p.text) {
                    type_out();
                    type_text(&p.text, 1);
                } else {
                    report_held(get_mods());
                }
                return typed_here(record);
            }
            type_kana();
        }
        if (made == MAKES_HANGUL && !s_hangul_latin) {
            const uint32_t       jamo = a.what == UOUT_DO_TEXT && a.n == 1u ? a.text[0] : 0u;
            const hangul_press_t p    = hangul_press(&s_hangul, jamo, tapped == KC_BACKSPACE, m.command);
            if (p.done) {
                keep_press(record);
                if (p.text) {
                    s_hangul_done = hangul_split(p.text);
                    type_text(&p.text, 1);
                } else {
                    report_held(get_mods());
                }
                return typed_here(record);
            }
            type_syllable(p.text);
        }
        if (s_dead.n && a.what != UOUT_DO_DEAD) {
            // The letter is what the key types as Unicode, else what the keycap shows: the
            // computer's layout chooses the character of a remapped or plain key.
            uint32_t letter = a.text[0], shown[UOUT_PRESS_TEXT] = {0};
            uint8_t  n      = a.what == UOUT_DO_TEXT ? a.n : 0u;
            if (a.what != UOUT_DO_TEXT) {
                n      = ltype_text(legend, m.altgr, m.shift, lang_mark_text, shown);
                letter = shown[0];
            }
            const uint32_t cp = n == 1u && !m.command ? compose_letter(&s_dead, letter, compose_pair) : 0u;
            if (cp) {
                a.what    = UOUT_DO_TEXT;
                a.n       = 1;
                a.text[0] = cp;
            } else if (n == 1u && !m.command && (n = compose_stack(&s_dead, letter, compose_pair, a.text)) != 0u) {
                a.what = UOUT_DO_TEXT;
                a.n    = n;
            } else {
                end_dead(kc, m.command);
            }
        }
        if (a.what != UOUT_DO_KEY) {
#ifdef AUTO_SHIFT_ENABLE
            // Auto Shift may still hold the letter pressed before this one. As for any
            // key press it sends that letter now, so the two keep their order.
            process_auto_shift(KC_NO, record);
#endif
            if (a.what == UOUT_DO_TEXT) {
                type_text(a.text, a.n);
            } else if (a.what == UOUT_DO_DEAD) {
                uint32_t      text[COMPOSE_MAX_OUT];
                const uint8_t n = compose_dead(&s_dead, a.text[0], text);
                if (n) type_text(text, n);
                clear_oneshot_mods();
            } else if (!active) {
                type_altgr_digit(&a, mods, record->event.key);
            } else {
                type_remap(&a, mods, record->event.key);
            }
            return typed_here(record);
        }
    }
    send_waiting_altgr();
    return false;
}
