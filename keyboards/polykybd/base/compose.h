// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Dead keys that the keyboard composes itself (HID cmd 51 op 10, typing modes 2..4): the
// mark a dead key arms, the accent it types alone, and the marks that wait for a letter.
// A Greek polytonic dead key can arm two marks at once; its "mark" is its accent. So can a dead
// key of Chickasaw, Apache and Choctaw, whose two accents have no character of their own.
// Pure, header-only, unit-tested (make test:polykybd_compose). The pairs "mark + letter ->
// one character" are the font-pack bundle `compose` (base/compose_table.h). Used by
// keys_com/user_lang_type.c.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define COMPOSE_MARKS   2u          // ´ and ¨ before u: ǘ
#define COMPOSE_MAX_OUT 6u          // the accents of three dead keys, two code points each
#define COMPOSE_DK_FIRST 0x10004Eu  // DK_ACUTE, the first dead-key glyph (lang/lut/named_glyphs.yaml)

// In the order of the DK_* glyphs: the mark, the accent (docs/lang/dead-keys.md). The mark
// is a combining mark, or the accent again for a key that arms two (compose_two[]). 0xE001..
// stands for two marks without such an accent (0): alone they type the accents of both.
static const uint16_t compose_dead_keys[][2] = {
    {0x0301, 0x00B4}, {0x0300, 0x0060}, {0x0308, 0x00A8}, {0x0302, 0x005E}, {0x0303, 0x007E},
    {0x030A, 0x00B0}, {0x030C, 0x02C7}, {0x0306, 0x02D8}, {0x030B, 0x02DD}, {0x0328, 0x02DB},
    {0x0327, 0x00B8}, {0x0307, 0x02D9}, {0x0304, 0x00AF},
    {0x0342, 0x1FC0}, {0x0345, 0x037A}, {0x0313, 0x1FBF}, {0x0314, 0x1FFE},   // the Greek ones
    {0x1FCD, 0x1FCD}, {0x1FCE, 0x1FCE}, {0x1FCF, 0x1FCF}, {0x1FDD, 0x1FDD},
    {0x1FDE, 0x1FDE}, {0x1FDF, 0x1FDF}, {0x0385, 0x0385}, {0x1FED, 0x1FED},
    {0x0331, 0x005F}, {0xE001, 0}, {0xE002, 0}, {0xE003, 0}, {0xE004, 0}, {0xE005, 0},   // line below, ogonek
};
#define COMPOSE_DEAD_KEYS (sizeof(compose_dead_keys) / sizeof(compose_dead_keys[0]))

// The two combining marks of an accent that has two.
static const uint16_t compose_two[][3] = {
    {0x1FCD, 0x0313, 0x0300}, {0x1FCE, 0x0313, 0x0301}, {0x1FCF, 0x0313, 0x0342},   // psili
    {0x1FDD, 0x0314, 0x0300}, {0x1FDE, 0x0314, 0x0301}, {0x1FDF, 0x0314, 0x0342},   // dasia
    {0x0385, 0x0308, 0x0301}, {0x1FED, 0x0308, 0x0300},                             // dialytika
    {0xE001, 0x0331, 0x0301}, {0xE002, 0x0331, 0x0302},                             // line below
    {0xE003, 0x0328, 0x0301}, {0xE004, 0x0328, 0x0300}, {0xE005, 0x0328, 0x0304},   // ogonek
};
#define COMPOSE_TWO (sizeof(compose_two) / sizeof(compose_two[0]))

// The dead vowels of the Ethiopic layout of Linux: ኣ then ለ types ላ. The legend is the mark,
// and it is what the key types alone. u i a e ə o, then the vowels after a w: o i a e u.
static const uint16_t compose_vowels[] = {0x12A1, 0x12A2, 0x12A3, 0x12A4, 0x12A5, 0x12A6, 0x12B0, 0x12B2, 0x12B3, 0x12B4, 0x12B5};

static inline bool compose_is_vowel(uint32_t mark) {
    for (uint32_t i = 0; i < sizeof(compose_vowels) / sizeof(compose_vowels[0]); i++) {
        if (compose_vowels[i] == mark) return true;
    }
    return false;
}

// The mark of a dead key's legend: a DK_* glyph, the accent as a character or an Ethiopic
// vowel. 0: no accent. ⚠️ Only for a legend that is a dead key: other keys type ኣ.
static inline uint32_t compose_mark(uint32_t glyph) {
    if (compose_is_vowel(glyph)) return glyph;
    if (glyph >= COMPOSE_DK_FIRST && glyph < COMPOSE_DK_FIRST + COMPOSE_DEAD_KEYS) return compose_dead_keys[glyph - COMPOSE_DK_FIRST][0];
    for (uint32_t i = 0; i < COMPOSE_DEAD_KEYS; i++) {
        if (glyph && compose_dead_keys[i][1] == glyph) return compose_dead_keys[i][0];
    }
    return 0;
}

// The marks of the dead keys pressed so far, in that order.
typedef struct {
    uint32_t mark[COMPOSE_MARKS];
    uint8_t  n;
} compose_t;

// The character of a mark on a letter, or 0 (compose_pair() of base/compose_table.h).
typedef uint32_t (*compose_pair_fn)(uint32_t mark, uint32_t letter);

// The combining marks of a dead key's mark: 1 or 2.
static inline uint8_t compose_marks_of(uint32_t mark, uint32_t out[2]) {
    for (uint32_t i = 0; i < COMPOSE_TWO; i++) {
        if (compose_two[i][0] == mark) {
            out[0] = compose_two[i][1];
            out[1] = compose_two[i][2];
            return 2;
        }
    }
    out[0] = mark;
    return 1;
}

// The accent a mark types alone. A mark without one goes on a no-break space.
static inline uint8_t compose_accent(uint32_t mark, uint32_t *out) {
    if (compose_is_vowel(mark)) { out[0] = mark; return 1; }
    for (uint32_t i = 0; i < COMPOSE_DEAD_KEYS; i++) {
        if (compose_dead_keys[i][0] == mark && compose_dead_keys[i][1]) { out[0] = compose_dead_keys[i][1]; return 1; }
    }
    uint32_t two[2];
    if (compose_marks_of(mark, two) == 2u) {
        for (uint8_t k = 0; k < 2u; k++) {
            for (uint32_t i = 0; i < COMPOSE_DEAD_KEYS; i++) {
                if (compose_dead_keys[i][0] == two[k]) out[k] = compose_dead_keys[i][1];
            }
        }
        return 2;
    }
    out[0] = 0x00A0u;
    out[1] = mark;
    return 2;
}

// No letter took the marks: the accents to type. Nothing waits after this.
static inline uint8_t compose_flush(compose_t *c, uint32_t out[COMPOSE_MAX_OUT]) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < c->n; i++) n += compose_accent(c->mark[i], &out[n]);
    c->n = 0;
    return n;
}

// A dead key was pressed: the accents to type now, usually none. The same one twice types
// its accent twice, as on Windows. Vowels do not combine: a second one types what waits, and
// waits itself (ኣ ኡ ለ types ኣሉ).
static inline uint8_t compose_dead(compose_t *c, uint32_t mark, uint32_t out[COMPOSE_MAX_OUT]) {
    uint8_t n = 0;
    if (c->n > 0u && (compose_is_vowel(mark) || compose_is_vowel(c->mark[c->n - 1u]))) n = compose_flush(c, out);
    if (c->n > 0u && c->mark[c->n - 1u] == mark) {
        n = compose_flush(c, out);
        return (uint8_t)(n + compose_accent(mark, &out[n]));
    }
    if (c->n == COMPOSE_MARKS) n = compose_flush(c, out);
    c->mark[c->n++] = mark;
    return n;
}

// The one character the waiting marks form with `letter`; nothing waits after it. 0: they
// form none, and still wait. The marks go on the letter in any order (^ ´ e and ´ ^ e are
// both ế).
static inline uint32_t compose_letter(compose_t *c, uint32_t letter, compose_pair_fn pair) {
    uint32_t marks[2u * COMPOSE_MARKS];
    uint32_t with[1u << (2u * COMPOSE_MARKS)];   // the letter with each set of the marks, or 0
    uint8_t  n = 0;
    if (c->n == 0u) return 0;
    for (uint8_t i = 0; i < c->n; i++) n += compose_marks_of(c->mark[i], &marks[n]);
    with[0] = letter;
    for (uint32_t set = 1; set < (1u << n); set++) {
        with[set] = 0;
        for (uint8_t i = 0; i < n && with[set] == 0u; i++) {
            if (!(set & (1u << i))) continue;
            const uint32_t rest = with[set & ~(1u << i)];
            if (rest) with[set] = pair(marks[i], rest);
        }
    }
    const uint32_t cp = with[(1u << n) - 1u];
    if (cp) c->n = 0;
    return cp;
}

// The order in which marks go on a letter: ogonek, line below, the ones above.
static inline uint8_t compose_place(uint32_t mark) {
    return mark == 0x0328u ? 0u : mark == 0x0331u ? 1u : 2u;
}

#define COMPOSE_STACK_MAX 4u        // a letter and three marks; one press types no more

// A vowel with a line below or an ogonek that Unicode has no single character for: the
// closest character, then the other marks (a̱, á̱, ą́). Choctaw, Chickasaw and Apache write
// these, and their macOS layouts type the same. So does the one of Mvskoke, which has ē on a
// key: ę̄ and ē̂. Returns the number of code points in `out`, and
// nothing waits any more. 0 for every other letter and mark: call it after compose_letter().
static inline uint8_t compose_stack(compose_t *c, uint32_t letter, compose_pair_fn pair, uint32_t out[COMPOSE_STACK_MAX]) {
    uint32_t marks[2u * COMPOSE_MARKS];
    uint8_t  n = 0, typed = 1;
    bool     below = false;
    const uint32_t small  = letter | 0x20u;
    const bool     long_e = letter == 0x0112u || letter == 0x0113u;
    if (!long_e && small != 'a' && small != 'e' && small != 'i' && small != 'o' && small != 'u') return 0;
    for (uint8_t i = 0; i < c->n; i++) n += compose_marks_of(c->mark[i], &marks[n]);
    for (uint8_t i = 0; i < n; i++) below = below || compose_place(marks[i]) < 2u || (long_e && marks[i] == 0x0302u);
    if (!below) return 0;
    out[0] = letter;
    for (uint8_t place = 0; place < 3u; place++) {
        for (uint8_t i = 0; i < n; i++) {
            if (compose_place(marks[i]) != place) continue;
            const uint32_t cp = pair(marks[i], out[0]);
            if (cp) {
                out[0] = cp;
            } else {
                if (typed == COMPOSE_STACK_MAX) return 0;       // the accents are typed alone
                out[typed++] = marks[i];
            }
        }
    }
    c->n = 0;
    return typed;
}
