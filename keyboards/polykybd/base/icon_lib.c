// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// PlyI overlay icon library: validation, blit and the cmd 42 pair list. The
// format and contract are in icon_lib.h.
//
// Every header, record and glyph is copied out with memcpy rather than cast in
// place. The bundle is file-controlled data on the UNSIGNED resource transport,
// so an offset it names must never decide the alignment of a load: an unaligned
// wide access is a HardFault on the M0+ (see the glyph_off note in fontpack.c).

#include "icon_lib.h"
#include "fontpack.h"
#include "map_codec.h"
#include "polymod_crc32.h"
#include <string.h>

static const uint8_t  *s_base;
static uint32_t        s_total;
static uint8_t         s_n_records;
static uint16_t        s_count;
static bool            s_present;
static fontpack_font_t s_rec[ICONLIB_MAX_RECORDS];

void iconlib_unload(void) {
    s_base      = NULL;
    s_total     = 0;
    s_n_records = 0;
    s_count     = 0;
    s_present   = false;
}

bool iconlib_present(void) {
    return s_present;
}
uint16_t iconlib_count(void) {
    return s_count;
}

bool iconlib_load_at(const uint8_t *base, uint32_t cap, uint16_t *out_ver) {
    iconlib_unload();
    if (out_ver) *out_ver = 0;
    if (!base) return false;

    fontpack_header_t h;
    memcpy(&h, base, sizeof(h));
    if (memcmp(h.magic, "PlyI", 4) != 0) return false; // erased / not an icon bundle
    if (h.abi_version != FONTPACK_ABI_VERSION) return false;
    // PlyI records hold offsets from the bundle start, not addresses: the icons
    // are read through s_base, never used in place. load_addr is 0.
    if (h.load_addr != 0u) return false;
    if (cap && h.total_size > cap) return false;

    if (h.font_count == 0) { // the wipe sentinel: present, no icons
        if (h.total_size != sizeof(fontpack_header_t)) return false;
        s_present = true;
        if (out_ver) *out_ver = (uint16_t)h.content_version;
        return true;
    }
    if (h.font_table_off != sizeof(fontpack_header_t)) return false;
    if (h.font_count > ICONLIB_MAX_RECORDS) return false;
    if (h.total_size <= sizeof(fontpack_header_t)) return false;
    if (h.font_table_off + h.font_count * sizeof(fontpack_font_t) > h.total_size) return false;
    if (crc32_large(base + sizeof(fontpack_header_t), h.total_size - sizeof(fontpack_header_t), 0) != h.crc32) {
        return false;
    }

    uint32_t next = 0; // records are contiguous from id 0
    for (uint32_t i = 0; i < h.font_count; ++i) {
        fontpack_font_t r;
        memcpy(&r, base + h.font_table_off + i * sizeof(fontpack_font_t), sizeof(r));
        if (r.first != next || r.last < r.first || r.last > 0xFFFEu) return false;
        if (r.glyph_addr >= h.total_size || r.bitmap_addr >= h.total_size) return false;
        // Spans, not counts: see the #264 note in fontpack.c. last >= first holds.
        uint32_t span     = r.last - r.first;
        uint32_t capacity = (h.total_size - r.glyph_addr) / sizeof(GFXglyph);
        if (capacity == 0u || span > capacity - 1u) return false;
        s_rec[i] = r;
        next     = r.last + 1u;
    }
    s_base      = base;
    s_total     = h.total_size;
    s_n_records = (uint8_t)h.font_count;
    s_count     = (uint16_t)next;
    s_present   = true;
    if (out_ver) *out_ver = (uint16_t)h.content_version;
    return true;
}

// OR `n` bits from bit offset `s` of `src` into bit offset `d` of `dst`, both
// MSB-first. Up to 8 bits per step: each step fills the rest of one destination
// byte, from a 16-bit window of the source. A step reads the second source byte
// only when its bits reach into it, so the copy never reads past the last byte
// that holds one of the `n` bits (the bitmap may end at the end of the bundle).
// The caller cleared `dst`; this only sets bits. One step per destination byte
// touched, instead of one per pixel: a 27-pixel row is 4 or 5 steps.
static void or_bits(uint8_t *dst, uint32_t d, const uint8_t *src, uint32_t s, uint32_t n) {
    while (n) {
        const uint32_t dbit = d & 7u;
        const uint32_t sbit = s & 7u;
        uint32_t       k    = 8u - dbit;
        if (k > n) k = n;
        uint32_t win = (uint32_t)src[s >> 3] << 8;
        if (sbit + k > 8u) win |= src[(s >> 3) + 1u];
        const uint32_t v = (win >> (16u - sbit - k)) & ((1u << k) - 1u);
        dst[d >> 3] |= (uint8_t)(v << (8u - dbit - k));
        s += k;
        d += k;
        n -= k;
    }
}

bool iconlib_blit(uint16_t id, uint8_t *frame) {
    if (!s_base || !frame) return false;
    const fontpack_font_t *r = NULL;
    for (uint8_t i = 0; i < s_n_records; ++i) {
        if (id >= s_rec[i].first && id <= s_rec[i].last) {
            r = &s_rec[i];
            break;
        }
    }
    if (!r) return false;

    GFXglyph g;
    memcpy(&g, s_base + r->glyph_addr + (uint32_t)(id - r->first) * sizeof(GFXglyph), sizeof(g));
    // Signed int8 fields: a negative size or offset is a corrupt glyph, not a
    // large one, and must be refused before any arithmetic uses it.
    if (g.width <= 0 || g.height <= 0 || g.xOffset < 0 || g.yOffset < 0) return false;
    const uint32_t w = (uint32_t)g.width, hgt = (uint32_t)g.height;
    const uint32_t x0 = (uint32_t)g.xOffset, y0 = (uint32_t)g.yOffset;
    if (x0 + w > ICONLIB_FRAME_W || y0 + hgt > ICONLIB_FRAME_H) return false;
    const uint32_t nbytes = (w * hgt + 7u) / 8u;
    // bitmapOffset is a uint32 since ABI 4: check it before the addition, which
    // could otherwise wrap. bitmap_addr < s_total is checked at load.
    if (g.bitmapOffset > s_total - r->bitmap_addr) return false;
    const uint32_t start = r->bitmap_addr + g.bitmapOffset;
    if (nbytes > s_total - start) return false;

    const uint8_t *bits = s_base + start;
    memset(frame, 0, ICONLIB_FRAME_BYTES);
    uint32_t src = 0;
    for (uint32_t y = 0; y < hgt; ++y, src += w) {
        or_bits(frame, (y0 + y) * ICONLIB_FRAME_W + x0, bits, src, w);
    }
    return true;
}

uint8_t iconlib_fill_pairs(const uint8_t *buf, uint8_t bytes, uint8_t width, uint16_t n_slots, uint8_t *(*slot_ptr)(uint16_t slot)) {
    if (!buf || !slot_ptr || width < 8u || width > 16u) return 0;
    const uint16_t pairs = (uint16_t)(((uint16_t)bytes * 8u / width) / 2u);
    for (uint16_t p = 0; p < pairs; ++p) {
        uint16_t slot  = map_codec_read(buf, (uint16_t)(2u * p), width);
        uint16_t id    = map_codec_read(buf, (uint16_t)(2u * p + 1u), width);
        uint8_t *frame = (slot < n_slots) ? slot_ptr(slot) : NULL;
        if (!frame || !iconlib_blit(id, frame)) {
            return (uint8_t)p;
        }
    }
    return ICONLIB_FILL_OK;
}

bool iconlib_fill_allowed(uint16_t master_ver, bool slave_ver_known, uint16_t slave_ver) {
    return master_ver != 0u && slave_ver_known && slave_ver == master_ver;
}
