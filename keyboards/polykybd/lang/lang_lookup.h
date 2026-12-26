// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// The lookups in the compact legend tables (lang_compact.h). Included by lang_lut.c only,
// after its table types.
#pragma once

#include "lang/lang_compact.h"

static const uint32_t* compact_plane_cell(uint16_t lang, uint16_t row, uint8_t variant) {
    return legend_text[legend_group[legend_column[legend_column_of[lang]][row]][variant]];
}

// The first entry in [lo, hi) with (key & mask) >= key: the entries are sorted by key.
static uint16_t compact_first(const compact_legend_t* table, uint16_t lo, uint16_t hi, uint8_t mask, uint8_t key) {
    while (lo < hi) {
        const uint16_t mid = (uint16_t)((lo + hi) / 2);
        if ((table[mid].key & mask) < key) {
            lo = (uint16_t)(mid + 1);
        } else {
            hi = mid;
        }
    }
    return lo;
}

static const compact_legend_t* compact_find(const compact_legend_t* table, const uint16_t* start, uint16_t lang, uint8_t mask, uint8_t key, uint8_t os_bit) {
    const uint16_t end = start[lang + 1];
    for (uint16_t i = compact_first(table, start[lang], end, mask, key); i < end && (table[i].key & mask) == key; i++) {
        if (table[i].os_mask & os_bit) return &table[i];
    }
    return NULL;
}

static bool compact_os_legend(uint16_t lang, uint16_t row, uint8_t variant, uint8_t os_bit, const uint32_t** glyph) {
    const compact_legend_t* e = compact_find(compact_os, compact_os_start, lang, 0xFF, (uint8_t)(row << 2 | variant), os_bit);
    if (e == NULL) return false;
    *glyph = legend_text[e->text];
    return true;
}

static bool compact_shift_altgr(uint16_t lang, uint16_t row, uint8_t os_bit, const uint32_t** glyph, bool* at_rest) {
    const compact_legend_t* e = compact_find(compact_both, compact_both_start, lang, (uint8_t)~SHIFT_ALTGR_AT_REST, (uint8_t)row, os_bit);
    if (e == NULL) return false;
    *glyph   = legend_text[e->text];
    *at_rest = (e->key & SHIFT_ALTGR_AT_REST) != 0;
    return true;
}
