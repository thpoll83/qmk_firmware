// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Chinese input methods on the keyboard: which keys join the text that waits for the host's
// conversion (HID cmd 55). Pure, header-only, unit-tested (make test:polykybd_chinese_typing).
// Used by keys_com/user_lang_type.c.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// What the letters that wait are. The bits of cmd 55 op 0.
typedef enum {
    IME_SCRIPT_NONE    = 0,
    IME_SCRIPT_KANA    = 0x01,
    IME_SCRIPT_PINYIN  = 0x02, // zh-CN
    IME_SCRIPT_ZHUYIN  = 0x04, // zh-TW
    IME_SCRIPT_CANGJIE = 0x08, // zh-HK
} ime_script_t;
#define IME_SCRIPTS_CHINESE (IME_SCRIPT_PINYIN | IME_SCRIPT_ZHUYIN | IME_SCRIPT_CANGJIE)

static inline bool zhuyin_letter(uint32_t cp) {
    return cp >= 0x3105u && cp <= 0x3129u;
}

static inline bool zhuyin_tone(uint32_t cp) {
    return cp == 0x02C7u || cp == 0x02CAu || cp == 0x02CBu || cp == 0x02D9u;
}

// The Cangjie letter of the key A to Z (0..25), as the keycap shows it.
static inline uint32_t cangjie_letter(uint8_t key) {
    // 日 月 金 木 水 火 土 竹 戈 十 大 中 一 弓 人 心 手 口 尸 廿 山 女 田 難 卜 重
    static const uint16_t letters[26] = {
        0x65E5, 0x6708, 0x91D1, 0x6728, 0x6C34, 0x706B, 0x571F, 0x7AF9, 0x6208, 0x5341, 0x5927, 0x4E2D, 0x4E00,
        0x5F13, 0x4EBA, 0x5FC3, 0x624B, 0x53E3, 0x5C38, 0x5EFF, 0x5C71, 0x5973, 0x7530, 0x96E3, 0x535C, 0x91CD,
    };
    return letters[key];
}

// The character that joins the text, or 0. `cp` is what the keycap shows, ' ' for Space. `key` is
// 0..25 for A to Z without Shift. `last` is the last character that waits, 0 for none.
//   Pinyin   the small letters, and ' between two syllables (xi'an)
//   Zhuyin   the letters, then a tone. Space is the first tone, which has no mark
//   Cangjie  the letters of the keys A to Z
static inline uint32_t chinese_joins(ime_script_t script, uint8_t key, uint32_t cp, uint32_t last) {
    switch (script) {
        case IME_SCRIPT_PINYIN:  return (cp >= 'a' && cp <= 'z') || (cp == '\'' && last && last != '\'') ? cp : 0u;
        case IME_SCRIPT_ZHUYIN:  return zhuyin_letter(cp) || (last && zhuyin_tone(cp)) || (cp == ' ' && zhuyin_letter(last)) ? cp : 0u;
        case IME_SCRIPT_CANGJIE: return key < 26u ? cangjie_letter(key) : 0u;
        default:                 return 0;
    }
}

// Does a digit without Intl pick a candidate? The digits are no letters of these two.
static inline bool chinese_digits_pick(ime_script_t script) {
    return script == IME_SCRIPT_PINYIN || script == IME_SCRIPT_CANGJIE;
}

// The Chinese sign that the keyboard types where the keycap shows `cp`, or 0. Only Pinyin and
// Cangjie: in Zhuyin the keys of the signs are letters.
static inline uint32_t chinese_sign(ime_script_t script, uint32_t cp) {
    if (!chinese_digits_pick(script)) return 0;
    switch (cp) {
        case ',':  return 0xFF0Cu;
        case '.':  return 0x3002u;
        case '?':  return 0xFF1Fu;
        case '!':  return 0xFF01u;
        case ':':  return 0xFF1Au;
        case ';':  return 0xFF1Bu;
        case '(':  return 0xFF08u;
        case ')':  return 0xFF09u;
        case '\\': return 0x3001u;
        case '<':  return 0x300Au;
        case '>':  return 0x300Bu;
        // zh-HK has 【 】 on Shift of these two keys.
        case '[':  return script == IME_SCRIPT_PINYIN ? 0x3010u : 0u;
        case ']':  return script == IME_SCRIPT_PINYIN ? 0x3011u : 0u;
        default:   return 0;
    }
}

// The signs that stay Latin directly after a digit: 1.5, 1,000, 12:30.
static inline bool chinese_sign_in_number(uint32_t cp) {
    return cp == '.' || cp == ',' || cp == ':';
}

// On the status display, in a frame, while they do. Three characters of KANA_SMALL_LATIN.
#define CHINESE_NUMBER_MARK U"1.5"

// The legend while the keyboard types these signs: `legend`, or the Chinese sign where it looks
// different. The others are the same shape with more space (U+FF00 to U+FF5E).
static inline const uint32_t *chinese_sign_legend(ime_script_t script, const uint32_t *legend, bool after_digit) {
    static const uint32_t signs[][2] = {{0x3001u, 0}, {0x3002u, 0}, {0x300Au, 0}, {0x300Bu, 0}, {0x3010u, 0}, {0x3011u, 0}};
    if (!legend || !legend[0] || legend[1] || (after_digit && chinese_sign_in_number(legend[0]))) return legend;
    const uint32_t cp = chinese_sign(script, legend[0]);
    for (uint8_t i = 0; cp && i < sizeof(signs) / sizeof(signs[0]); i++) {
        if (signs[i][0] == cp) return signs[i];
    }
    return legend;
}

// How many of the last characters can still change: the syllable without a tone, or all letters
// of the other two. These blink.
static inline uint8_t chinese_open(const uint32_t *text, uint8_t n) {
    uint8_t open = 0;
    while (open < n && text[n - open - 1u] != ' ' && !zhuyin_tone(text[n - open - 1u])) open++;
    return open;
}
