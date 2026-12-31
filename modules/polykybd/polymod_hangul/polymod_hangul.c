// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hangul syllables from jamo keys. API and rules: polymod_hangul.h, README.md.

#include "polymod_hangul.h"

#define L_COUNT 19u
#define V_COUNT 21u
#define T_COUNT 28u // the 27 finals and none

#define L_BASE 0x1100u        // conjoining initials, in the order of hangul_t.initial
#define V_BASE 0x1161u        // conjoining vowels, in the order of hangul_t.vowel
#define S_BASE 0xAC00u        // 가
#define COMPAT_V_BASE 0x314Fu // compatibility vowels, in the same order

// The initials as compatibility jamo: U+3100 + this.
static const uint8_t compat_initial[L_COUNT] = {
    0x31, 0x32, 0x34, 0x37, 0x38, 0x39, 0x41, 0x42, 0x43, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E,
};

// The final of each initial, 0 where there is none (ㄸ ㅃ ㅉ).
static const uint8_t final_of[L_COUNT] = {1, 2, 4, 7, 0, 8, 16, 17, 0, 19, 20, 21, 22, 0, 23, 24, 25, 26, 27};

// Two keys that make one jamo: {first, second, both}.
static const uint8_t vowel_pairs[][3] = {
    {9, 1, 10},   {9, 2, 11},  {9, 21, 12},  // ㅗ + ㅏ ㅐ ㅣ
    {14, 5, 15},  {14, 6, 16}, {14, 21, 17}, // ㅜ + ㅓ ㅔ ㅣ
    {19, 21, 20},                            // ㅡ + ㅣ
};
// {final, the initial of the second key, both}. The second key is an initial: it moves to
// the next syllable when a vowel follows.
static const uint8_t final_pairs[][3] = {
    {1, 10, 3},                                                                               // ㄱ + ㅅ
    {4, 13, 5},   {4, 19, 6},                                                                 // ㄴ + ㅈ ㅎ
    {8, 1, 9},    {8, 7, 10}, {8, 8, 11}, {8, 10, 12}, {8, 17, 13}, {8, 18, 14}, {8, 19, 15}, // ㄹ + ㄱ ㅁ ㅂ ㅅ ㅌ ㅍ ㅎ
    {17, 10, 18},                                                                             // ㅂ + ㅅ
};
#define VOWEL_PAIRS (sizeof(vowel_pairs) / sizeof(vowel_pairs[0]))
#define FINAL_PAIRS (sizeof(final_pairs) / sizeof(final_pairs[0]))

static uint8_t pair_join(const uint8_t (*pairs)[3], uint8_t n, uint8_t first, uint8_t second) {
    for (uint8_t i = 0; i < n; i++) {
        if (pairs[i][0] == first && pairs[i][1] == second) return pairs[i][2];
    }
    return 0;
}

// The pair that makes `both`, or a null pointer.
static const uint8_t *pair_of(const uint8_t (*pairs)[3], uint8_t n, uint8_t both) {
    for (uint8_t i = 0; i < n; i++) {
        if (pairs[i][2] == both) return pairs[i];
    }
    return (const uint8_t *)0;
}

static uint8_t initial_of_final(uint8_t final) {
    for (uint8_t i = 0; i < L_COUNT; i++) {
        if (final_of[i] == final) return (uint8_t)(i + 1u);
    }
    return 0;
}

// The initial or the vowel that a code point names, 0 for none.
static uint8_t as_initial(uint32_t cp) {
    if (cp >= L_BASE && cp < L_BASE + L_COUNT) return (uint8_t)(cp - L_BASE + 1u);
    for (uint8_t i = 0; i < L_COUNT; i++) {
        if (cp == 0x3100u + compat_initial[i]) return (uint8_t)(i + 1u);
    }
    return 0;
}

static uint8_t as_vowel(uint32_t cp) {
    if (cp >= V_BASE && cp < V_BASE + V_COUNT) return (uint8_t)(cp - V_BASE + 1u);
    if (cp >= COMPAT_V_BASE && cp < COMPAT_V_BASE + V_COUNT) return (uint8_t)(cp - COMPAT_V_BASE + 1u);
    return 0;
}

bool hangul_is_jamo(uint32_t cp) {
    return as_initial(cp) != 0u || as_vowel(cp) != 0u;
}

bool hangul_waiting(const hangul_t *h) {
    return h->initial != 0u || h->vowel != 0u;
}

uint32_t hangul_char(const hangul_t *h) {
    if (h->initial && h->vowel) {
        return S_BASE + ((h->initial - 1u) * V_COUNT + h->vowel - 1u) * T_COUNT + h->final;
    }
    if (h->initial) return 0x3100u + compat_initial[h->initial - 1u];
    return h->vowel ? COMPAT_V_BASE + h->vowel - 1u : 0u;
}

hangul_t hangul_split(uint32_t cp) {
    const uint32_t i = cp - S_BASE; // below 가 it wraps to a large number
    if (i >= L_COUNT * V_COUNT * T_COUNT) return (hangul_t){as_initial(cp), as_vowel(cp), 0};
    return (hangul_t){
        .initial = (uint8_t)(i / (V_COUNT * T_COUNT) + 1u),
        .vowel   = (uint8_t)(i / T_COUNT % V_COUNT + 1u),
        .final   = (uint8_t)(i % T_COUNT),
    };
}

uint32_t hangul_flush(hangul_t *h) {
    const uint32_t cp = hangul_char(h);
    *h                = (hangul_t){0, 0, 0};
    return cp;
}

static uint32_t type_vowel(hangul_t *h, uint8_t vowel) {
    if (h->final) {
        // The last consonant was the start of the next syllable: 한 + ㅏ is 하 나, 값 + ㅣ
        // is 갑 시.
        const uint8_t *pair = pair_of(final_pairs, FINAL_PAIRS, h->final);
        const uint8_t  next = pair ? pair[1] : initial_of_final(h->final);
        h->final            = pair ? pair[0] : 0u;
        const uint32_t cp   = hangul_flush(h);
        *h                  = (hangul_t){next, vowel, 0};
        return cp;
    }
    if (h->vowel) {
        const uint8_t both = pair_join(vowel_pairs, VOWEL_PAIRS, h->vowel, vowel);
        if (both) {
            h->vowel = both;
            return 0;
        }
        const uint32_t cp = hangul_flush(h);
        h->vowel          = vowel;
        return cp;
    }
    h->vowel = vowel;
    return 0;
}

static uint32_t type_consonant(hangul_t *h, uint8_t initial) {
    if (h->initial && h->vowel) {
        const uint8_t final = h->final ? pair_join(final_pairs, FINAL_PAIRS, h->final, initial) : final_of[initial - 1u];
        if (final) {
            h->final = final;
            return 0;
        }
    }
    const uint32_t cp = hangul_flush(h);
    h->initial        = initial;
    return cp;
}

uint32_t hangul_type(hangul_t *h, uint32_t jamo) {
    const uint8_t vowel = as_vowel(jamo);
    if (vowel) return type_vowel(h, vowel);
    const uint8_t initial = as_initial(jamo);
    return initial ? type_consonant(h, initial) : 0u;
}

bool hangul_backspace(hangul_t *h) {
    if (h->final) {
        const uint8_t *pair = pair_of(final_pairs, FINAL_PAIRS, h->final);
        h->final            = pair ? pair[0] : 0u;
    } else if (h->vowel) {
        const uint8_t *pair = pair_of(vowel_pairs, VOWEL_PAIRS, h->vowel);
        h->vowel            = pair ? pair[0] : 0u;
    } else if (h->initial) {
        h->initial = 0;
    } else {
        return false;
    }
    return true;
}

hangul_press_t hangul_press(hangul_t *h, uint32_t jamo, bool backspace, bool command) {
    hangul_press_t p = {0, false};
    if (!command && hangul_is_jamo(jamo)) {
        p.text = hangul_type(h, jamo);
        p.done = true;
    } else if (!command && backspace && hangul_backspace(h)) {
        p.done = true;
    } else {
        p.text = hangul_flush(h);
    }
    return p;
}

uint8_t hangul_keys(const hangul_t *h, uint32_t out[HANGUL_MAX_KEYS]) {
    uint8_t n = 0;
    if (h->initial) out[n++] = L_BASE + h->initial - 1u;
    if (h->vowel) {
        const uint8_t *pair = pair_of(vowel_pairs, VOWEL_PAIRS, h->vowel);
        out[n++]            = V_BASE + (pair ? pair[0] : h->vowel) - 1u;
        if (pair) out[n++] = V_BASE + pair[1] - 1u;
    }
    if (h->final) {
        const uint8_t *pair = pair_of(final_pairs, FINAL_PAIRS, h->final);
        out[n++]            = L_BASE + initial_of_final(pair ? pair[0] : h->final) - 1u;
        if (pair) out[n++] = L_BASE + pair[1] - 1u;
    }
    return n;
}
