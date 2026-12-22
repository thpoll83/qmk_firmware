// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The composition table's loader and lookup. API: compose_table.h.
//
// ⚠️ The bundle is unsigned, file-controlled data: every field is read with memcpy (an
// unaligned wide load faults on the M0+) and every count is bounds-checked at load.

#include "compose_table.h"
#include "emoji_dict.h"     // EMJDICT_FLAG_DATA: a bundle without fonts
#include "fontpack.h"
#include "polymod_crc32.h"
#include <string.h>

#define TABLE_HEADER_SIZE 12u   // "Cmps", format, marks, pairs, 0
#define MARK_SIZE         6u    // mark, first pair, pairs
#define PAIR_SIZE         4u    // letter, character

static const uint8_t *s_marks;  // NULL: no table
static const uint8_t *s_pairs;
static uint16_t       s_nmark;

static uint16_t rd16(const uint8_t *p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

void compose_unload(void) {
    s_marks = NULL;
    s_pairs = NULL;
    s_nmark = 0;
}

bool compose_load_at(const uint8_t *base, uint32_t cap, uint16_t *out_ver) {
    compose_unload();
    if (out_ver) *out_ver = 0;
    if (!base || cap < sizeof(fontpack_header_t)) return false;

    fontpack_header_t h;
    memcpy(&h, base, sizeof(h));
    if (memcmp(h.magic, "PlyF", 4) != 0) return false;      // erased / not a bundle
    if (h.abi_version != EMOJI_DICT_ABI_VERSION || h.font_count != 0 || h.total_size > cap) return false;
    if (h.total_size == sizeof(h)) {                        // the wipe sentinel
        if (out_ver) *out_ver = (uint16_t)h.content_version;
        return true;
    }
    if (!(h.flags & EMJDICT_FLAG_DATA) || h.total_size < sizeof(h) + TABLE_HEADER_SIZE) return false;
    if (crc32_large(base + sizeof(h), h.total_size - sizeof(h), 0) != h.crc32) return false;

    const uint8_t *t = base + sizeof(h);
    if (memcmp(t, "Cmps", 4) != 0 || rd16(t + 4) != COMPOSE_FORMAT) return false;
    const uint16_t nmark = rd16(t + 6), npair = rd16(t + 8);
    if (h.total_size != sizeof(h) + TABLE_HEADER_SIZE + (uint32_t)MARK_SIZE * nmark + (uint32_t)PAIR_SIZE * npair) return false;
    const uint8_t *marks = t + TABLE_HEADER_SIZE;
    for (uint16_t i = 0; i < nmark; ++i) {
        const uint8_t *m = marks + (uint32_t)MARK_SIZE * i;
        if ((uint32_t)rd16(m + 2) + rd16(m + 4) > npair) return false;
    }
    s_marks = marks;
    s_pairs = marks + (uint32_t)MARK_SIZE * nmark;
    s_nmark = nmark;
    if (out_ver) *out_ver = (uint16_t)h.content_version;
    return true;
}

uint32_t compose_pair(uint32_t mark, uint32_t letter) {
    if (letter > 0xFFFFu) return 0;
    for (uint16_t i = 0; i < s_nmark; ++i) {
        const uint8_t *m = s_marks + (uint32_t)MARK_SIZE * i;
        if (rd16(m) != mark) continue;
        const uint8_t *pairs = s_pairs + (uint32_t)PAIR_SIZE * rd16(m + 2);
        uint16_t       lo = 0, hi = rd16(m + 4);
        while (lo < hi) {
            const uint16_t mid = (uint16_t)((lo + hi) / 2u);
            const uint16_t at  = rd16(pairs + (uint32_t)PAIR_SIZE * mid);
            if (at == letter) return rd16(pairs + (uint32_t)PAIR_SIZE * mid + 2u);
            if (at < letter) lo = (uint16_t)(mid + 1u); else hi = mid;
        }
        return 0;
    }
    return 0;
}
