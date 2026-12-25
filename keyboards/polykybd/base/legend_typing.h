// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Typing a language from its keycap legends, for a computer without a layout for it (HID
// cmd 51 op 10, typing modes 3 and 4). Pure, header-only, unit-tested
// (make test:polykybd_legend_typing). Used by keys_com/user_lang_type.c, for the built-in
// languages and for user languages without stored outputs (base/user_lang_output.h).

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "base/user_lang_output.h"

#define LTYPE_KEY_SPECIAL_FIRST 36u     // KC_ENTER..KC_SPACE: rows without a character
#define LTYPE_KEY_SPECIAL_LAST  40u
#define LTYPE_KC_MINUS          0x2Du
#define LTYPE_KC_NONUS_BSLS     0x64u
#define LTYPE_DEAD_FIRST        COMPOSE_DK_FIRST   // the DK_* accents of a dead key
#define LTYPE_DEAD_LAST         (COMPOSE_DK_FIRST + COMPOSE_DEAD_KEYS - 1u)

// The characters a glyph stands for: a combining mark drawn on a dotted circle, a small
// letter, or letters joined into one sign, all of the keyboard's own font, or an Arabic
// ligature (U+FEFB is lam and alef). Returns how many there are, 0 for none.
// lang/lang_lut.c lang_mark_text().
typedef uint8_t (*ltype_mark_fn)(uint32_t glyph, uint32_t out[UOUT_PRESS_TEXT]);

// The US key of an ASCII character: its HID keycode and whether it needs Shift.
static inline bool ltype_us_key(uint32_t cp, uint8_t *keycode, bool *shift) {
    // Rows from KC_1 and from KC_MINUS; '\1' is KC_NONUS_HASH, a key US has not.
    static const char plain[]    = "1234567890\0-=[]\\\1;'`,./";
    static const char shifted[]  = "!@#$%^&*()\0_+{}|\1:\"~<>?";
    if (cp >= 'a' && cp <= 'z') { *keycode = (uint8_t)(cp - 'a' + 4u);  *shift = false; return true; }
    if (cp >= 'A' && cp <= 'Z') { *keycode = (uint8_t)(cp - 'A' + 4u);  *shift = true;  return true; }
    if (cp <= ' ' || cp > '~') return false;
    for (uint8_t i = 0; i < sizeof(plain) - 1u; i++) {
        if ((uint32_t)(uint8_t)plain[i] != cp && (uint32_t)(uint8_t)shifted[i] != cp) continue;
        *keycode = i < 10u ? (uint8_t)(0x1Eu + i) : (uint8_t)(LTYPE_KC_MINUS + i - 11u);
        *shift   = (uint32_t)(uint8_t)plain[i] != cp;
        return true;
    }
    return false;
}

static inline bool ltype_is(const uint32_t *text, uint8_t n, const char *want) {
    uint8_t i = 0;
    while (i < n && want[i] && text[i] == (uint32_t)(uint8_t)want[i]) i++;
    return i == n && !want[i];
}

// A keycap of a right-to-left language shows a bracket as the text shows it: the key that
// types ( has the legend ). Returns the character to type.
static inline uint32_t ltype_mirror(uint32_t cp) {
    static const uint16_t pairs[] = {'(', ')', '[', ']', '{', '}', '<', '>', 0x00AB, 0x00BB, 0x2039, 0x203A, 0x27E8, 0x27E9};
    for (uint8_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        if (pairs[i] == cp) return pairs[i ^ 1u];
    }
    return cp;
}

// A legend that shows nothing: the key types nothing. An empty string is no legend.
static inline bool ltype_blank(const uint32_t *legend) {
    if (!legend || !*legend) return false;
    bool space = false;
    for (; *legend; legend++) {
        if (*legend > ' ') return false;
        space |= *legend == ' ';
    }
    return space;
}

// A mark that belongs to the character before it. A legend with one in second place is one
// text, not AltGr and Shift + AltGr. lang/tests/typed_legends_test.py checks that every such
// legend is typed whole.
static inline bool ltype_combining(uint32_t cp) {
    return cp == 0x093Cu || cp == 0x09BCu || cp == 0x0A3Cu || cp == 0x0B3Cu ||       // the nuktas
           (cp >= 0x05B0u && cp <= 0x05BDu) || cp == 0x05C1u || cp == 0x05C2u ||     // Hebrew points
           (cp >= 0x064Bu && cp <= 0x0652u) ||                                       // Arabic vowel marks, shadda
           cp == 0x0F71u || cp == 0x0F72u || cp == 0x0F74u || cp == 0x0F80u ||       // Tibetan vowels
           (cp >= 0x0F90u && cp <= 0x0FBCu) || (cp >= 0x0300u && cp <= 0x036Fu);     // and subjoined letters
}

// The characters a legend stands for: 1..UOUT_PRESS_TEXT of them in `out`, 0 for none (an
// empty legend, a dead key, a glyph without a character).
//   - control characters only place the glyph; a space before the character does too
//   - a few legends are drawn with other characters than the key types
//   - an AltGr legend of two characters shows AltGr and Shift + AltGr. One of one
//     character is what the keycap shows with these modifiers (translate_keycode_altgr_hint())
//   - a key can type a whole word (Cherokee): letters outside ASCII are typed one after
//     another. Two signs are a label, such as the two accents of a Yoruba dead key
static inline uint8_t ltype_text(const uint32_t *legend, bool altgr, bool shift, ltype_mark_fn mark, uint32_t out[UOUT_PRESS_TEXT]) {
    static const struct { char drawn[6]; uint16_t text; } names[] = {
        {"ZWSP", 0x200B}, {"ZWNJ", 0x200C}, {"ZWJ", 0x200D}, {"LRM", 0x200E}, {"RLM", 0x200F}, {"--", 0x2014}, {",,", 0x201E}, {"\xB4\xB4", 0x201C}, {". . .", 0x2026},
    };
    if (!legend) return 0;
    uint32_t text[6];
    uint8_t  n = 0;
    for (; *legend; legend++) {
        if (*legend < 0x20u || (*legend == ' ' && n == 0u)) continue;
        if (n == 6u) return 0;
        text[n++] = *legend;
    }
    if (n == 0u) return 0;
    for (uint8_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (ltype_is(text, n, names[i].drawn)) {
            out[0] = names[i].text;
            return 1;
        }
    }
    const bool sequence = n > 1u && ltype_combining(text[1]);
    if (altgr && n > 1u && !sequence) {
        text[0] = shift ? text[n - 1u] : text[0];
        n       = 1;
    }
    uint8_t typed = 0;
    for (uint8_t i = 0; i < n; i++) {
        if (n > 1u && !sequence && text[i] < 0xC0u) return 0;      // a label, not a word a key types
        uint32_t part[UOUT_PRESS_TEXT] = {text[i]};
        uint8_t  parts                 = 1;
        if (text[i] >= LTYPE_DEAD_FIRST && text[i] <= LTYPE_DEAD_LAST) return 0;
        const bool own = text[i] >= 0xE000u && text[i] <= 0xF8FFu;
        if (own || (text[i] >= 0xFDF2u && text[i] <= 0xFEFCu)) {
            const uint8_t stands_for = mark(text[i], part);
            if (own && stands_for == 0u) return 0;
            if (stands_for) parts = stands_for;
        }
        for (uint8_t k = 0; k < parts; k++) {
            if (typed == UOUT_PRESS_TEXT || !uout_cp_typable(part[k])) return 0;
            out[typed++] = part[k];
        }
    }
    return typed;
}

// The mark a legend's accent arms (base/compose.h), or 0. The accent is the first glyph.
static inline uint32_t ltype_dead_mark(const uint32_t *legend) {
    if (!legend) return 0;
    while (*legend && *legend <= 0x20u) legend++;
    return compose_mark(*legend);
}

// What one press does. `legend` is the one the keycap shows with these modifiers, `plain`
// the one without any. `keycode` is the physical key (KC_A..KC_SLASH, KC_NONUS_BACKSLASH).
//   UOUT_TYPE_LEGENDS_US   the computer's layout is US English: ASCII as its US key, which
//                          repeats and works in every program, the rest as Unicode
//   UOUT_TYPE_LEGENDS      any other layout: everything as Unicode
// `dead`: this Shift, AltGr or Shift + AltGr legend is a dead key (lang_dead_level()). A
// DK_* legend always is one. A legend without an accent is typed: the keycaps of another OS
// can show another character there. `rtl`: the language is written from right to left.
static inline uout_action_t ltype_resolve(const uint32_t *legend, const uint32_t *plain, uint8_t keycode, uout_mods_t m,
                                          uint8_t typing, bool dead, bool rtl, ltype_mark_fn mark) {
    uout_action_t a = {UOUT_DO_KEY, 0, 0, 0, {0}};
    if (typing < UOUT_TYPE_LEGENDS_US || (keycode - 4u >= LTYPE_KEY_SPECIAL_FIRST && keycode - 4u <= LTYPE_KEY_SPECIAL_LAST)) return a;
    uint8_t kc;
    bool    shift;
    if (m.command) {
        // A shortcut takes the key that has the character on the US layout: Ctrl+Z is
        // where the keycap shows z. Shift stays as it is held. A character that needs
        // Shift there would change the shortcut, so it keeps the physical key; + is the
        // key of =, for Ctrl and +.
        if (typing != UOUT_TYPE_LEGENDS_US || m.altgr || ltype_text(plain, false, false, mark, a.text) != 1u) return a;
        if (rtl) a.text[0] = ltype_mirror(a.text[0]);
        if (!ltype_us_key(a.text[0] == '+' ? '=' : a.text[0], &kc, &shift) || shift || kc == keycode) return a;
        a.what    = UOUT_DO_REMAP;
        a.keycode = kc;
        a.mods    = m.shift ? UOUT_MOD_SHIFT : 0u;
        return a;
    }
    if (legend && (dead || (legend[0] >= LTYPE_DEAD_FIRST && legend[0] <= LTYPE_DEAD_LAST))) {
        a.text[0] = ltype_dead_mark(legend);
        if (a.text[0]) {
            a.n    = 1;
            a.what = UOUT_DO_DEAD;
            return a;
        }
    }
    a.n = ltype_text(legend, m.altgr, m.shift, mark, a.text);
    if (a.n == 0u) {
        if (ltype_blank(legend)) a.what = UOUT_DO_TEXT;
        return a;
    }
    for (uint8_t i = 0; rtl && i < a.n; i++) a.text[i] = ltype_mirror(a.text[i]);
    if (typing == UOUT_TYPE_LEGENDS_US && a.n == 1u && ltype_us_key(a.text[0], &kc, &shift)) {
        if (m.caps_lock && kc <= 0x1Du) shift = !shift;          // the computer's Caps Lock is on too
        if (kc == keycode && shift == m.shift && !m.altgr) return a;   // what the key sends anyway
        a.what    = UOUT_DO_REMAP;
        a.keycode = kc;
        a.mods    = shift ? UOUT_MOD_SHIFT : 0u;
        return a;
    }
    a.what = UOUT_DO_TEXT;
    return a;
}
