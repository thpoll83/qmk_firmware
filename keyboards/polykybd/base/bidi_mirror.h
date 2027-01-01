// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Brackets of a language that is written from right to left. The key tables have the
// character that the key types. The text shows it mirrored: ) typed after a Hebrew word
// looks like (. The keycap draws what the text shows (font_lookup.h
// kdisp_set_mirror_brackets()). Pure, header-only, unit-tested
// (make test:polykybd_font_bbox).

#pragma once

#include <stdbool.h>
#include <stdint.h>

// The mirrored bracket, any other character unchanged.
static inline uint32_t bidi_mirror(uint32_t cp) {
    static const uint16_t pairs[] = {'(', ')', '[', ']', '{', '}', '<', '>', 0x00AB, 0x00BB, 0x2039, 0x203A, 0x27E8, 0x27E9, 0x2E28, 0x2E29};
    if (cp < '(' || cp > 0x2E29u) return cp;
    for (uint8_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
        if (pairs[i] == cp) return pairs[i ^ 1u];
    }
    return cp;
}

// A letter of Hebrew, Arabic, Syriac, Thaana, N'Ko, Rohingya, Adlam or a script of the past that is
// written from right to left (Avestan, Old Turkic, Old Hungarian), also as a presentation form.
static inline bool bidi_rtl_letter(uint32_t cp) {
    return (cp >= 0x0590u && cp <= 0x08FFu) || (cp >= 0xFB1Du && cp <= 0xFDFFu) || (cp >= 0xFE70u && cp <= 0xFEFEu) ||
           (cp >= 0x10B00u && cp <= 0x10B7Fu) || (cp >= 0x10C00u && cp <= 0x10D3Fu) || (cp >= 0x1E900u && cp <= 0x1E95Fu);
}
