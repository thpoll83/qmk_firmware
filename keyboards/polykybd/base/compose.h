// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Dead keys that the keyboard composes itself (HID cmd 51 op 10, typing modes 2..4): the
// mark a dead key arms, the accent it types alone, and the marks that wait for a letter.
// Pure, header-only, unit-tested (make test:polykybd_compose). The pairs "mark + letter ->
// one character" are the font-pack bundle `compose` (base/compose_table.h). Used by
// keys_com/user_lang_type.c.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define COMPOSE_MARKS   2u          // ´ and ¨ before u: ǘ
#define COMPOSE_MAX_OUT 6u          // the accents of three dead keys, two code points each
#define COMPOSE_DK_FIRST 0x10004Eu  // DK_ACUTE, the first dead-key glyph (lang/lut/named_glyphs.yaml)

// In the order of the DK_* glyphs: the combining mark, the accent (docs/lang/dead-keys.md).
static const uint16_t compose_dead_keys[][2] = {
    {0x0301, 0x00B4}, {0x0300, 0x0060}, {0x0308, 0x00A8}, {0x0302, 0x005E}, {0x0303, 0x007E},
    {0x030A, 0x00B0}, {0x030C, 0x02C7}, {0x0306, 0x02D8}, {0x030B, 0x02DD}, {0x0328, 0x02DB},
    {0x0327, 0x00B8}, {0x0307, 0x02D9}, {0x0304, 0x00AF},
};
#define COMPOSE_DEAD_KEYS (sizeof(compose_dead_keys) / sizeof(compose_dead_keys[0]))

// The mark of a dead key's legend: a DK_* glyph or the accent as a character. 0: no accent.
static inline uint32_t compose_mark(uint32_t glyph) {
    if (glyph >= COMPOSE_DK_FIRST && glyph < COMPOSE_DK_FIRST + COMPOSE_DEAD_KEYS) return compose_dead_keys[glyph - COMPOSE_DK_FIRST][0];
    for (uint32_t i = 0; i < COMPOSE_DEAD_KEYS; i++) {
        if (compose_dead_keys[i][1] == glyph) return compose_dead_keys[i][0];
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

// The accent a mark types alone. A mark without one goes on a no-break space.
static inline uint8_t compose_accent(uint32_t mark, uint32_t *out) {
    for (uint32_t i = 0; i < COMPOSE_DEAD_KEYS; i++) {
        if (compose_dead_keys[i][0] == mark) { out[0] = compose_dead_keys[i][1]; return 1; }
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
// its accent twice, as on Windows.
static inline uint8_t compose_dead(compose_t *c, uint32_t mark, uint32_t out[COMPOSE_MAX_OUT]) {
    uint8_t n = 0;
    if (c->n > 0u && c->mark[c->n - 1u] == mark) {
        n = compose_flush(c, out);
        return (uint8_t)(n + compose_accent(mark, &out[n]));
    }
    if (c->n == COMPOSE_MARKS) n = compose_flush(c, out);
    c->mark[c->n++] = mark;
    return n;
}

// The one character the waiting marks form with `letter`; nothing waits after it. 0: they
// form none, and still wait. Two marks go on the letter in either order (^ ´ e and ´ ^ e
// are both ế).
static inline uint32_t compose_letter(compose_t *c, uint32_t letter, compose_pair_fn pair) {
    uint32_t cp = 0;
    if (c->n == 1u) {
        cp = pair(c->mark[0], letter);
    } else if (c->n == 2u) {
        cp = pair(c->mark[1], letter);
        if (cp) cp = pair(c->mark[0], cp);
        if (!cp) {
            cp = pair(c->mark[0], letter);
            if (cp) cp = pair(c->mark[1], cp);
        }
    }
    if (cp) c->n = 0;
    return cp;
}
