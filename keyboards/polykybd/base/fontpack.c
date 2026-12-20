// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Runtime loader for the "PlyF" external-flash font pack. Validates a pack image
// (magic / ABI / CRC32 / bounds), resolves its position-independent offsets into
// runtime GFXfont structs, and assembles g_all_fonts[] = resident ++ pack.
//
// SPLIT PACK (bundles): the pack is flashed as N independent PlyF "bundles" — one
// per script family — each living in a fixed, sector-aligned slot inside the
// fontpack window (the slot table is the generated fonts/generated/fontpack_layout.h).
// The firmware reads every slot's header at boot; the set of valid slot headers
// IS the directory (no separate directory sector to keep consistent). Each
// bundle's per-font record carries the font's GLOBAL ALL_FONTS index (the spare
// `reserved` u16), so the loader merges the fonts of all present bundles back into
// global priority order before appending them after the resident set.
//
// The format and the firmware contract are in base/fontpack.h. The build-side
// serializer/validator is fonts/fontpack.py.

#include "fontpack.h"
#include "icon_lib.h"
#include "emoji_dict.h"
#include "polymod_crc32.h"
#include <stddef.h>
#include <string.h>

#ifndef FONTPACK_HOST_TEST
#    include "quantum.h"
#    include "hardware/flash.h"                  // XIP_BASE
#    include "lib/drivers/fw_staging.h"          // FW_RESOURCE_OFFSET (flash map)
#    include "fonts/generated/fontpack_layout.h" // slot table (X-macro)
// The pack region occupies the start of the resource region (see fw_staging.h).
#    define FONTPACK_XIP_BASE ((const uint8_t *)(XIP_BASE + FW_RESOURCE_OFFSET))
#endif

// On the 32-bit target a font record IS a GFXfont (fontpack.h, FIXED LOAD
// ADDRESS): g_all_fonts points at the records in flash, and the loader keeps only
// where each loaded bundle's table starts. A 64-bit host build (unit tests, the
// fuzzer) has 8-byte pointers, so there the loader still builds GFXfont copies.
#if UINTPTR_MAX == 0xFFFFFFFFu
#    define FONTPACK_RECORDS_IN_PLACE 1
_Static_assert(sizeof(GFXfont) == sizeof(fontpack_font_t), "a font record must be a GFXfont");
_Static_assert(offsetof(GFXfont, bitmap) == offsetof(fontpack_font_t, bitmap_addr), "GFXfont.bitmap");
_Static_assert(offsetof(GFXfont, glyph) == offsetof(fontpack_font_t, glyph_addr), "GFXfont.glyph");
_Static_assert(offsetof(GFXfont, first) == offsetof(fontpack_font_t, first), "GFXfont.first");
_Static_assert(offsetof(GFXfont, last) == offsetof(fontpack_font_t, last), "GFXfont.last");
_Static_assert(offsetof(GFXfont, yAdvance) == offsetof(fontpack_font_t, yAdvance), "GFXfont.yAdvance");
#else
#    define FONTPACK_RECORDS_IN_PLACE 0
#endif

#if FONTPACK_RECORDS_IN_PLACE
// One entry per loaded bundle: its font table in flash. fontpack_load() loads at
// most one per slot of the layout, and fontpack_load_at() one after clearing.
#    if !defined(FONTPACK_BUNDLE_COUNT)
#        error "the in-place loader needs the slot table (fonts/generated/fontpack_layout.h)"
#    endif
#    define FONTPACK_MAX_SOURCES FONTPACK_BUNDLE_COUNT
typedef struct {
    const fontpack_font_t *tbl;
    uint8_t                n;
} fontpack_src_t;
static fontpack_src_t s_src[FONTPACK_MAX_SOURCES];
static uint8_t        s_src_count;
#else
static GFXfont  s_pack[FONTPACK_MAX_FONTS];      // GFXfonts built from all bundles
static uint16_t s_pack_gidx[FONTPACK_MAX_FONTS]; // each font's global ALL_FONTS index
#endif
static const GFXfont *s_all[FONTPACK_MAX_FONTS]; // resident ++ pack (pointers), assembled
static uint8_t        s_pack_count;              // total fonts loaded across all slots
static bool           s_loaded;                  // at least one valid (non-empty) bundle present

// Resident set remembered from the last assemble, so a pack (re)flash can
// reload + reassemble without the caller re-passing it.
static const GFXfont *const *s_resident;
static uint8_t               s_resident_n;

const GFXfont *const *g_all_fonts      = NULL;
uint8_t               g_all_font_count = 0;

// ── Bundle slot table (from the generated layout header) ─────────────────────
#ifndef FONTPACK_HOST_TEST
typedef struct {
    uint8_t  id;
    uint32_t offset;
    uint32_t size;
} fontpack_slot_t;
static const fontpack_slot_t s_slots[] = {
#    define X(name, idx, off, sz) {(idx), (off), (sz)},
    FONTPACK_BUNDLE_LIST
#    undef X
};
#    define FONTPACK_N_SLOTS (sizeof(s_slots) / sizeof(s_slots[0]))
#    if FONTPACK_RECORDS_IN_PLACE
_Static_assert(FONTPACK_N_SLOTS == FONTPACK_MAX_SOURCES, "one source per slot");
#    endif
static uint16_t s_slot_ver[FONTPACK_N_SLOTS]; // per-bundle content_version (0 if absent)
static bool     s_slot_present[FONTPACK_N_SLOTS];
#endif

// Validate the PlyF at `base` and APPEND its fonts (after the s_pack_count already loaded),
// recording each font's global ALL_FONTS index. `cap` (0 = no cap) bounds the pack
// to its slot so a corrupt total_size can't read past the slot into the next.
// *out_ver gets the content_version on success. Returns true for a valid pack
// (including the empty WIPE sentinel, which appends no fonts).
static bool validate_and_append(const uint8_t *base, uint32_t cap, uint16_t *out_ver) {
    if (out_ver) *out_ver = 0;
    if (!base) return false;

    const fontpack_header_t *h = (const fontpack_header_t *)base;
    if (h->magic[0] != FONTPACK_MAGIC0 || h->magic[1] != FONTPACK_MAGIC1 || h->magic[2] != FONTPACK_MAGIC2 || h->magic[3] != FONTPACK_MAGIC3) {
        return false; // erased flash / not a pack
    }
    if (h->abi_version != FONTPACK_ABI_VERSION) return false;
    if (cap && h->total_size > cap) return false; // overruns its slot

    // A deliberately-empty pack (font_count == 0, header only) is the WIPE
    // sentinel: a valid PlyF header with no fonts. It loads as "present but
    // empty" (appends nothing) so a `fontpack wipe` clears the slot via the
    // normal BEGIN/CHUNK/COMMIT flow without a bespoke erase command.
    if (h->font_count == 0) {
        if (h->total_size != sizeof(fontpack_header_t)) return false;
        if (out_ver) *out_ver = h->content_version;
        return true;
    }
    if (h->font_table_off != sizeof(fontpack_header_t)) return false;
    if (h->total_size <= sizeof(fontpack_header_t)) return false;
    if ((uint32_t)s_pack_count + h->font_count > FONTPACK_MAX_FONTS) return false;
    if ((uint32_t)h->font_table_off + (uint32_t)h->font_count * sizeof(fontpack_font_t) > h->total_size) {
        return false;
    }

    // Integrity: CRC32 over everything after the 32-byte header.
    if (crc32_large(base + sizeof(fontpack_header_t), h->total_size - sizeof(fontpack_header_t), 0) != h->crc32) {
        return false;
    }

#if FONTPACK_RECORDS_IN_PLACE
    // The records are used in place, so their addresses must be right for where
    // the pack is read from. A host build translates them instead (below).
    if ((uintptr_t)base != (uintptr_t)h->load_addr) return false;
    if (s_src_count >= FONTPACK_MAX_SOURCES) return false;
#endif

    const fontpack_font_t *tbl = (const fontpack_font_t *)(base + h->font_table_off);
    // Check every record before taking any, so a bad pack appends nothing.
    for (uint32_t i = 0; i < h->font_count; ++i) {
        // Offsets from the pack start. A record address below load_addr wraps to
        // a large value and fails the same bound as one past the end.
        uint32_t glyph_off  = tbl[i].glyph_addr - h->load_addr;
        uint32_t bitmap_off = tbl[i].bitmap_addr - h->load_addr;
        if (glyph_off >= h->total_size || bitmap_off >= h->total_size) {
            return false; // dangling address
        }
        // ⚠️ glyph_addr is FILE-CONTROLLED and is used as a PolyColGlyph*, whose
        // first member is a uint32_t (pack ABI 4) — so an address that is not
        // 4-byte aligned makes every glyph lookup an unaligned 32-bit read, which
        // is a HardFault on the M0+. A .plyf
        // rides the UNSIGNED resource transport (SECURITY_AUDIT.md FW-9 tail:
        // "the exposure is parser bugs"), and the pack lives in flash and is
        // re-loaded at boot, so a crafted misaligned address is a PERSISTENT fault loop
        // needing BOOTSEL to clear. Found by -Wcast-align (see rules.mk), which
        // is the whole argument for that flag. (load_addr is the slot start, so
        // the offset and the address have the same alignment; fontpack.py
        // 4-aligns every block.)
        if ((glyph_off & 3u) != 0u) {
            return false; // misaligned glyph array
        }
        // The glyph array is (last - first + 1) records long, all read on
        // lookup, so a truthful start with an oversized range still walks off
        // the end of the pack.
        if (tbl[i].last < tbl[i].first) {
            return false; // inverted range
        }
        {
            // Division, not multiplication: `count * sizeof(GFXglyph)` overflows
            // a uint32 for a hostile `last`. `total_size - glyph_off` cannot
            // underflow — glyph_off < total_size is checked above.
            //
            // ⚠️ COMPARE SPANS, NOT COUNTS. `last - first + 1` is itself a uint32
            // and wraps to ZERO for first=0, last=0xFFFFFFFF — which sails through
            // any `count > limit` test and then declares the font to cover EVERY
            // codepoint, so one lookup indexes megabytes past the pack. That is the
            // crafted-range OOB this whole block exists to stop, and the first
            // version of it had exactly that hole (caught in review of #264).
            // `span = last - first` cannot overflow, because last >= first is
            // already established.
            uint32_t span     = tbl[i].last - tbl[i].first;
            uint32_t capacity = (h->total_size - glyph_off) / sizeof(GFXglyph);
            if (capacity == 0u || span > capacity - 1u) {
                return false; // glyph array runs past the end of the pack
            }
        }
        // ⚠️ Every glyph's bitmap must lie inside the pack. bitmapOffset is a
        // uint32 since ABI 4, so a CRC-valid pack could name an offset like
        // 0x80000000, and the renderers would read unmapped memory (HardFault
        // on every render, persistent across boots). Subtraction-only bounds:
        // bitmap_off < total_size is checked above. An empty glyph reads nothing.
        {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
            const GFXglyph *g = (const GFXglyph *)(base + glyph_off); // 4-aligned, checked above
#pragma GCC diagnostic pop
            const uint32_t avail = h->total_size - bitmap_off;
            const uint32_t n     = tbl[i].last - tbl[i].first + 1u; // span < capacity, no wrap
            for (uint32_t k = 0; k < n; ++k) {
                const uint32_t w  = (uint8_t)g[k].width;
                const uint32_t cb = ((uint32_t)(uint8_t)g[k].height + 7u) >> 3;
                if (w == 0u || cb == 0u) continue;
                const uint32_t bo = g[k].bitmapOffset;
                if (bo > avail || w * cb > avail - bo) {
                    return false; // glyph bitmap runs past the end of the pack
                }
            }
        }
        // GFXfont reads only the low byte (int8_t yAdvance).
        if (tbl[i].yAdvance < -128 || tbl[i].yAdvance > 127) {
            return false;
        }
    }

#if FONTPACK_RECORDS_IN_PLACE
    s_src[s_src_count].tbl = tbl;
    s_src[s_src_count].n   = (uint8_t)h->font_count;
    s_src_count++;
    s_pack_count = (uint8_t)(s_pack_count + h->font_count);
#else
    for (uint32_t i = 0; i < h->font_count; ++i) {
        GFXfont *f = &s_pack[s_pack_count];
        // bitmap/glyph are non-const in GFXfont; we only ever read them.
        f->bitmap = (uint8_t *)(base + (tbl[i].bitmap_addr - h->load_addr));
        // -Wcast-align (rules.mk) is right that this widens alignment; the
        // 4-byte alignment check above is what makes it safe, and it is a RUNTIME
        // check because the offset is runtime data. Suppressed for this one
        // line, with that validation as the proof.
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wcast-align"
        f->glyph                  = (GFXglyph *)(base + (tbl[i].glyph_addr - h->load_addr));
#    pragma GCC diagnostic pop
        f->first                  = tbl[i].first;
        f->last                   = tbl[i].last;
        f->yAdvance               = (int8_t)tbl[i].yAdvance;
        s_pack_gidx[s_pack_count] = tbl[i].reserved; // global ALL_FONTS index
        s_pack_count++;
    }
#endif
    if (out_ver) *out_ver = h->content_version;
    return true;
}

// Drop every loaded font (before a reload).
static void pack_clear(void) {
    s_pack_count = 0;
    s_loaded     = false;
#if FONTPACK_RECORDS_IN_PLACE
    s_src_count = 0;
#endif
}

// Pack font i (0 .. s_pack_count) in load order, and its global ALL_FONTS index.
static const GFXfont *pack_font(uint8_t i) {
#if FONTPACK_RECORDS_IN_PLACE
    for (uint8_t s = 0; s < s_src_count; ++s) {
        if (i < s_src[s].n) {
            // The loader checked load_addr, so the record's addresses are right.
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wcast-align"
            return (const GFXfont *)(const void *)&s_src[s].tbl[i];
#    pragma GCC diagnostic pop
        }
        i = (uint8_t)(i - s_src[s].n);
    }
    return NULL; // not reached: i < s_pack_count
#else
    return &s_pack[i];
#endif
}

static uint16_t pack_gidx(uint8_t i) {
#if FONTPACK_RECORDS_IN_PLACE
    return ((const fontpack_font_t *)(const void *)pack_font(i))->reserved;
#else
    return s_pack_gidx[i];
#endif
}

bool fontpack_load_at(const uint8_t *base) {
    pack_clear();
    uint16_t ver = 0;
    bool     ok  = validate_and_append(base, 0, &ver);
    s_loaded     = ok;
    return ok;
}

void fontpack_assemble(const GFXfont *const *resident, uint8_t n_resident) {
#if FONTPACK_MAX_FONTS < 255 // a uint8_t cannot exceed 255
    if (n_resident > FONTPACK_MAX_FONTS) n_resident = FONTPACK_MAX_FONTS;
#endif
    s_resident   = resident;
    s_resident_n = n_resident;
    uint8_t k    = 0;
    for (uint8_t i = 0; i < n_resident; ++i)
        s_all[k++] = resident[i];

    // Merge all loaded bundle fonts back into global ALL_FONTS order (the bundles
    // were sliced out of one ordered list; their global indices interleave). A
    // small insertion sort on an index array keeps the records put.
    uint8_t order[FONTPACK_MAX_FONTS];
    for (uint8_t i = 0; i < s_pack_count; ++i)
        order[i] = i;
    // ⚠️ `j` must hold -1 .. FONTPACK_MAX_FONTS-1. As an int8_t it went negative
    // from i = 129 on, and `order[j + 1] = v` wrote below the array (a stack write
    // at boot from a flashed pack with more than 129 fonts; see dev/fuzz/).
    for (uint8_t i = 1; i < s_pack_count; ++i) {
        uint8_t  v  = order[i];
        uint16_t vg = pack_gidx(v);
        int16_t  j  = (int16_t)i - 1;
        while (j >= 0 && pack_gidx(order[j]) > vg) {
            order[j + 1] = order[j];
            --j;
        }
        order[j + 1] = v;
    }
    for (uint8_t i = 0; i < s_pack_count && k < FONTPACK_MAX_FONTS; ++i) {
        s_all[k++] = pack_font(order[i]);
    }
    g_all_fonts      = s_all;
    g_all_font_count = k;
}

bool fontpack_present(void) {
    return s_loaded;
}
uint8_t fontpack_font_count(void) {
    return s_pack_count;
}

#ifndef FONTPACK_HOST_TEST
// content_version of the most-recently-loaded bundle is not meaningful across
// slots; callers should use fontpack_bundle_version(). Kept for the legacy
// STATUS/COMMIT logs — returns the first present bundle's version (or 0).
uint16_t fontpack_content_version(void) {
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i)
        if (s_slot_present[i]) return s_slot_ver[i];
    return 0;
}

bool fontpack_slot(uint8_t id, uint32_t *offset, uint32_t *size) {
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i) {
        if (s_slots[i].id == id) {
            if (offset) *offset = s_slots[i].offset;
            if (size) *size = s_slots[i].size;
            return true;
        }
    }
    return false;
}

// Human-readable bundle name for the slot at flash offset `slot_off` (the on-screen
// "Updating fonts: <name>" label). Names come straight from the generated layout
// X-macro, so they can never drift from the slot table. Returns NULL for an unknown
// offset.
const char *fontpack_slot_name(uint32_t slot_off) {
#    define X(name, idx, off, sz) \
        if ((slot_off) == (off)) return #name;
    FONTPACK_BUNDLE_LIST
#    undef X
    return NULL;
}

// Did the slot at this flash offset load as a valid PlyF on the last fontpack_load()?
// True for a valid EMPTY (wiped) bundle too — so a wipe COMMIT reports success even
// when every bundle is now empty (when fontpack_present() is false). Used by the
// FONTPACK finalize to gate per-bundle, not on the whole pack.
bool fontpack_slot_present(uint32_t slot_off) {
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i)
        if (s_slots[i].offset == slot_off) return s_slot_present[i];
    return false;
}

uint8_t fontpack_bundle_count(void) {
    return (uint8_t)FONTPACK_N_SLOTS;
}
uint16_t fontpack_bundle_version(uint8_t id) {
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i)
        if (s_slots[i].id == id) return s_slot_present[i] ? s_slot_ver[i] : 0;
    return 0;
}
bool fontpack_bundle_present(uint8_t id) {
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i)
        if (s_slots[i].id == id) return s_slot_present[i];
    return false;
}

bool fontpack_load(void) {
    pack_clear();
    bool any = false;
    for (uint8_t i = 0; i < FONTPACK_N_SLOTS; ++i) {
        const uint8_t *base   = FONTPACK_XIP_BASE + s_slots[i].offset;
        uint16_t       ver    = 0;
        uint8_t        before = s_pack_count;
#    ifdef FONTPACK_ICONS_BUNDLE_ID
        // The icon library is a PlyI, validated by its own loader and never
        // appended to the font table: an icon id would otherwise sit in the
        // legend lookup next to ASCII (base/icon_lib.h).
        if (s_slots[i].id == FONTPACK_ICONS_BUNDLE_ID) {
            bool ok           = iconlib_load_at(base, s_slots[i].size, &ver);
            s_slot_present[i] = ok;
            s_slot_ver[i]     = ver;
            continue;
        }
#    endif
#    ifdef FONTPACK_EMOJIDICT_BUNDLE_ID
        // The emoji search dictionary: data, no fonts (base/emoji_dict.h).
        if (s_slots[i].id == FONTPACK_EMOJIDICT_BUNDLE_ID) {
            bool ok           = emjdict_load_at(base, s_slots[i].size, &ver);
            s_slot_present[i] = ok;
            s_slot_ver[i]     = ver;
            continue;
        }
#    endif
        bool ok           = validate_and_append(base, s_slots[i].size, &ver);
        s_slot_present[i] = ok;
        s_slot_ver[i]     = ver;
        // "present" (s_loaded) means at least one bundle carries fonts; an empty
        // WIPE sentinel is a valid-but-fontless slot and does not set it.
        any = any || (ok && s_pack_count > before);
    }
    s_loaded = any;
    return any;
}

void fontpack_init(const GFXfont *const *resident, uint8_t n_resident) {
    fontpack_load();
    fontpack_assemble(resident, n_resident);
}

void fontpack_reload(void) {
    fontpack_load();
    fontpack_assemble(s_resident, s_resident_n);
}
#endif
