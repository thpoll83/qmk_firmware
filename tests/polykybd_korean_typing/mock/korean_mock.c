// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What user_lang_type.c asks the rest of the firmware for: the active language, the legends
// of ko-KR, ja-JP, zh-CN, zh-TW, zh-HK and en-US, and no user language.

#include "korean_mock.h"
#include "keys_com/user_lang.h"
#include "keys_com/keycode_helper.h"
#include "keys_com/ime_candidates.h"
#include "base/ime_key_plan.h"
#include "base/update.h"
#include "lang/lang_lut.h"

poly_sync_t mock_state;
bool        mock_candidates;

const poly_sync_t* get_local_state(void) {
    return &mock_state;
}

// lang/lut/key_lut/007-ko-kr.yaml, KC_A..KC_Z.
static const uint32_t ko[26][2]       = {{0x1106}, {0x1172}, {0x110E}, {0x110B}, {0x1103}, {0x1105}, {0x1112}, {0x1169}, {0x1163}, {0x1165}, {0x1161}, {0x1175}, {0x1173}, {0x116E}, {0x1162}, {0x1166}, {0x1107}, {0x1100}, {0x1102}, {0x1109}, {0x1167}, {0x1111}, {0x110C}, {0x1110}, {0x116D}, {0x110F}};
static const uint32_t ko_shift[26][2] = {[KC_E - KC_A] = {0x1104}, [KC_O - KC_A] = {0x1164}, [KC_P - KC_A] = {0x1168}, [KC_Q - KC_A] = {0x1108}, [KC_R - KC_A] = {0x1101}, [KC_T - KC_A] = {0x110A}, [KC_W - KC_A] = {0x110D}};

// lang/lut/key_lut/050-zh-tw.yaml, KC_A..KC_Z and KC_1..KC_0.
static const uint16_t zhuyin[26]        = {0x3107, 0x3116, 0x310F, 0x310E, 0x310D, 0x3111, 0x3115, 0x3118, 0x311B, 0x3128, 0x311C, 0x3120, 0x3129, 0x3119, 0x311F, 0x3123, 0x3106, 0x3110, 0x310B, 0x3114, 0x3127, 0x3112, 0x310A, 0x310C, 0x3117, 0x3108};
static const uint16_t zhuyin_digits[10] = {0x3105, 0x3109, 0x02C7, 0x02CB, 0x3113, 0x02CA, 0x02D9, 0x311A, 0x311E, 0x3122};

const uint32_t* translate_keycode(poly_lang_t lang, uint16_t kc, bool shift, bool caps_lock) {
    static uint32_t   texts[2][2]; // the caller compares the legends with and without Shift
    static const char digits[] = "1234567890", signs[] = "!@#$%^&*()";
    uint32_t*         us = texts[shift];
    if (kc >= KC_A && kc <= KC_Z) {
        const uint8_t i = (uint8_t)(kc - KC_A);
        if (lang == LANG_KOKR) return (shift != caps_lock) && ko_shift[i][0] ? ko_shift[i] : ko[i];
        if (lang == LANG_ZHTW && !shift) {
            us[0] = zhuyin[i];
            return us;
        }
        if (lang == LANG_ZHHK && !shift) return U"\u2F47"; // a radical; the key decides, not this
        us[0] = (uint32_t)((shift != caps_lock ? 'A' : 'a') + i);
        return us;
    }
    if (kc >= KC_1 && kc <= KC_0) {
        if (lang == LANG_ZHTW && !shift) {
            us[0] = zhuyin_digits[kc - KC_1];
            return us;
        }
        us[0] = (uint32_t)(shift ? signs[kc - KC_1] : digits[kc - KC_1]);
        return us;
    }
    if (kc == KC_QUOTE) return shift ? U"\"" : U"'";
    if (kc == KC_COMMA) return lang == LANG_ZHTW && !shift ? U"\u311D" : shift ? U"<" : U",";
    if (kc == KC_DOT) return shift ? U">" : U".";
    if (kc == KC_SEMICOLON) return lang == LANG_KOKR || lang == LANG_JAJP ? NULL : shift ? U":" : U";";
    if (kc == KC_MINUS && lang == LANG_JAJP) return shift ? U"=" : U"-";
    if (kc == KC_RIGHT_BRACKET && lang == LANG_JAJP) return shift ? U"{" : U"[";
    return NULL;
}

const uint32_t* translate_keycode_altgr_hint(poly_lang_t lang, uint16_t kc, bool shift) {
    if (lang == LANG_JAJP && kc == KC_A && !shift) return U"\u3061";     // the kana of the key
    return lang == LANG_KOKR && kc == KC_1 && !shift ? U"\u1102" : NULL; // as on a user language
}
altgr_digits_t lang_altgr_digits(poly_lang_t lang) {
    return (altgr_digits_t){0, 0};
}
uint8_t lang_mark_text(uint32_t glyph, uint32_t out[UOUT_PRESS_TEXT]) {
    return 0;
}
bool lang_dead_level(poly_lang_t lang, uint8_t key, lang_dead_t level) {
    return false;
}

bool user_lang_outputs(poly_lang_t lang, const uint8_t** section, const uint32_t** legends) {
    return false;
}
poly_lang_t user_lang_base(poly_lang_t lang) {
    return LANG_NONE;
}

uint8_t poly_ime_family(poly_lang_t lang) {
    return lang == LANG_KOKR ? IME_FAMILY_KOREAN : lang == LANG_JAJP ? IME_FAMILY_JAPANESE_JIS : lang == LANG_JAUS ? IME_FAMILY_JAPANESE : 0xFF;
}
int8_t ime_candidate_key(uint8_t row, uint8_t col) {
    return mock_candidates && col < IME_CANDIDATES && row == 0 ? (int8_t)col : -1;
}
void update_performed(void) {}
void request_disp_refresh(void) {}
