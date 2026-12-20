// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41): the stored format and its
// validation. Header-only and pure (no QMK headers), so it is unit-tested on the
// host (make test:polykybd_user_lang_store). The flash sectors, the lookup and the
// copy to the other half are in keys_com/user_lang.c.
//
// A slot is one 4 KB flash sector at FW_USER_LANG_OFFSET + slot * 4096 (top of the
// staging region, below the combo store), read in place (XIP): no RAM copy.
//   page 0 (256 B)   ulang_header_t, then 0xFF
//   pages 1..14      the legends: ULANG_KEYS x ULANG_VARIANTS cells, each
//                    ULANG_CELL_WORDS little-endian uint32 codepoints, 0-terminated
// The magic and the CRCs are programmed LAST, so an interrupted write leaves no valid
// header and the slot reads as empty.
//
// A cell is up to three codepoints (a letter and up to two combining marks) and a 0.
// An all-zero cell is an empty legend: the lookup then falls back to en-US, as an
// empty cell of a built-in language does. Codepoints below U+0020 are refused: in
// the built-in tables they are legend placement codes (disp_array.c), not text.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
#    define ULANG_STATIC_ASSERT static_assert
#else
#    define ULANG_STATIC_ASSERT _Static_assert
#endif

#define ULANG_SLOTS        3u
#define ULANG_KEYS         54u    // ALPHA + NUM + ADDITIONAL (lang/lang_lut.h)
#define ULANG_VARIANTS     4u     // VAR_SMALL, VAR_SHIFT, VAR_CAPS, VAR_ALTGR
#define ULANG_CELL_WORDS   4u     // three codepoints and the 0 terminator
#define ULANG_CELL_BYTES   (ULANG_CELL_WORDS * 4u)
#define ULANG_CELLS_BYTES  (ULANG_KEYS * ULANG_VARIANTS * ULANG_CELL_BYTES)   // 3456
#define ULANG_PAGE_BYTES   256u
#define ULANG_CELLS_OFFSET ULANG_PAGE_BYTES                                   // page 1
#define ULANG_IMAGE_BYTES  (ULANG_CELLS_OFFSET + ULANG_CELLS_BYTES)           // 3712
#define ULANG_IMAGE_PAGES  ((ULANG_IMAGE_BYTES + ULANG_PAGE_BYTES - 1u) / ULANG_PAGE_BYTES)
#define ULANG_SECTOR_BYTES 4096u

ULANG_STATIC_ASSERT(ULANG_IMAGE_BYTES <= ULANG_SECTOR_BYTES, "a slot image fits its sector");

#define ULANG_MAGIC         0x474E4C55u   // "ULNG"
#define ULANG_VERSION       1u
#define ULANG_FLAG_OVERRIDE 0x01u         // the slot replaces the built-in language with its code
#define ULANG_NO_BASE       0xFFu

// Page 0 of a slot. BEGIN programs every field except `magic` and the two CRCs (left
// erased, 0xFF); COMMIT programs those three last. NOR flash only clears bits, so the
// second program of the page changes nothing else. A slot is valid only with the
// magic and both CRCs matching.
typedef struct {
    uint32_t magic;          // ULANG_MAGIC, written by COMMIT
    uint16_t version;
    uint8_t  slot;
    uint8_t  flags;          // ULANG_FLAG_*
    char     code[4];        // "deDE": two lower-case, then two upper-case ASCII letters
    uint8_t  iso_lang;       // ISO 639 index, iso_lang_country.py (cmd 27 list entry)
    uint8_t  iso_country;    // ISO 3166 index
    uint8_t  base_lang;      // the built-in it overrides, else ULANG_NO_BASE
    uint8_t  flag_lang;      // the built-in whose flag it shows, else ULANG_NO_BASE
    uint32_t code_text[6];   // U"xx-YY", drawn straight from flash
    uint32_t cells_crc;      // CRC32 of the ULANG_CELLS_BYTES legend bytes, written by COMMIT
    uint32_t header_crc;     // CRC32 of the bytes above, written by COMMIT
} ulang_header_t;

ULANG_STATIC_ASSERT(sizeof(ulang_header_t) == 48u, "ulang_header_t is 48 bytes");

// Reply status of cmd 51 (data[3]); also the reason a commit was refused.
#define ULANG_OK            0u
#define ULANG_ERR_SLOT      1u    // no such slot
#define ULANG_ERR_STATE     2u    // no upload begun for this slot, or one is in progress elsewhere
#define ULANG_ERR_OFFSET    3u    // a chunk out of order or past the end
#define ULANG_ERR_CRC       4u    // the legends do not match the CRC the host sent
#define ULANG_ERR_CELL      5u    // a legend is not up to three codepoints of U+0020 and above
#define ULANG_ERR_CODE      6u    // not a "xxYY" code, or an ISO pair that does not name it
#define ULANG_ERR_NO_BASE   7u    // override asked, but no built-in language has this code
#define ULANG_ERR_TAKEN     8u    // a built-in language or another slot already has this code
#define ULANG_ERR_FLASH     9u    // the flash did not read back
#define ULANG_ERR_BUSY      10u   // a firmware update or another flash write is running

// The check stored beside poly_eeconf_t.lang_num: a CRC-16/CCITT-FALSE of the stored
// language and the packed recents. A build that knows lang_num writes it with every
// write of either. A build that does not (an older firmware after a downgrade) changes
// them without it, and an interrupted renumbering leaves it stale; both then read as
// not written by a build that knows lang_num (a match by chance: 1 in 65536).
static inline uint16_t ulang_lang_check(uint8_t lang, const uint8_t *mru, uint8_t n) {
    uint16_t crc = 0xFFFFu;
    for (int i = -1; i < (int)n; i++) {
        crc ^= (uint16_t)((unsigned)(i < 0 ? lang : mru[i]) << 8);
        for (uint8_t b = 0; b < 8; b++) {
            crc = (uint16_t)((crc & 0x8000u) ? ((unsigned)crc << 1) ^ 0x1021u : (unsigned)crc << 1);
        }
    }
    return crc;
}

// The built-in count the stored lang and mru_lang were written with (poly_eeconf_t):
// lang_num when its marker is set and the check still matches, else `unmarked` (the
// count of every build before lang_num existed). Called at boot.
static inline uint8_t ulang_stored_base(bool marker_ok, uint8_t lang_num, uint16_t check,
                                        uint8_t lang, const uint8_t *mru, uint8_t n,
                                        uint8_t unmarked) {
    return marker_ok && check == ulang_lang_check(lang, mru, n) ? lang_num : unmarked;
}

// A language number stored by a build with `was` built-ins, in the numbers of a build
// with `now` built-ins. The user slots come right after the built-ins, so a slot moves
// with the count and a built-in keeps its number. 0xFF when the number names no
// language in the new build: past the old slots, or a built-in it does not have.
// On an upgrade (was < now) running it again on its own output changes nothing: a
// number already in the new slot range is kept, because the older build has no
// language there. stamp_lang_num() writes the moved numbers before the new base, so a
// power cut between the two writes moves them a second time at the next boot. On a
// downgrade (was > now) the new slot range holds built-ins of the newer build, so the
// old slot range is checked first and such a built-in names no language here.
static inline uint8_t ulang_rebase(uint8_t lang, uint8_t was, uint8_t now) {
    if (was < now && lang >= now && (unsigned)(lang - now) < ULANG_SLOTS) return lang;
    if (lang >= was && (unsigned)(lang - was) < ULANG_SLOTS) return (uint8_t)(now + (lang - was));
    if (lang >= was || lang >= now) return 0xFF;
    return lang;
}

// A codepoint a legend may hold: printable, not a surrogate, at most U+10FFFF.
static inline bool ulang_cp_ok(uint32_t cp) {
    if (cp < 0x20u || cp == 0x7Fu) return false;
    if (cp >= 0xD800u && cp <= 0xDFFFu) return false;
    return cp <= 0x10FFFFu;
}

// True when `up` is the capital of the small letter `lo`, in Basic Latin, Latin-1,
// Latin Extended-A, Latin Extended Additional, Greek and Cyrillic. A user slot's Shift preview is left out for
// such a key, as shift_preview_redundant does for a built-in.
static inline bool ulang_case_pair(uint32_t lo, uint32_t up) {
    if ((lo >= 0x61u && lo <= 0x7Au) || (lo >= 0xE0u && lo <= 0xFEu && lo != 0xF7u) ||
        (lo >= 0x3B1u && lo <= 0x3C9u && lo != 0x3C2u) || (lo >= 0x430u && lo <= 0x44Fu)) {
        return up == lo - 0x20u;
    }
    if (lo >= 0x450u && lo <= 0x45Fu) return up == lo - 0x50u;
    if (lo >= 0x100u && lo <= 0x17Fu) {
        // Pairs of capital then small; between U+0139 and U+0148 and from U+0179, the
        // capital is the odd one.
        const bool odd_small = (lo >= 0x139u && lo <= 0x148u) || lo >= 0x179u;
        return ((lo & 1u) == (odd_small ? 0u : 1u)) && up == lo - 1u &&
               lo != 0x131u && lo != 0x138u && lo != 0x149u && lo != 0x17Fu;
    }
    // Latin Extended Additional (ạ ọ ụ ṅ ẹ ṣ ...): capital even, small odd. U+1E96 to
    // U+1E9F have no plain pairs.
    if ((lo >= 0x1E01u && lo <= 0x1E95u) || (lo >= 0x1EA1u && lo <= 0x1EFFu)) {
        return (lo & 1u) == 1u && up == lo - 1u;
    }
    return false;
}

// Up to three codepoints packed from the front, then zeros; the last word is 0.
static inline bool ulang_cell_ok(const uint32_t w[ULANG_CELL_WORDS]) {
    if (w[ULANG_CELL_WORDS - 1u] != 0u) return false;
    bool ended = false;
    for (uint32_t i = 0; i < ULANG_CELL_WORDS - 1u; i++) {
        if (w[i] == 0u) {
            ended = true;
        } else if (ended || !ulang_cp_ok(w[i])) {
            return false;
        }
    }
    return true;
}

static inline bool ulang_cells_ok(const uint32_t *cells) {
    for (uint32_t c = 0; c < ULANG_KEYS * ULANG_VARIANTS; c++) {
        if (!ulang_cell_ok(&cells[c * ULANG_CELL_WORDS])) return false;
    }
    return true;
}

// "deDE": the form cmd 7 / cmd 9 use for every language.
static inline bool ulang_code_ok(const char code[4]) {
    return code[0] >= 'a' && code[0] <= 'z' && code[1] >= 'a' && code[1] <= 'z' &&
           code[2] >= 'A' && code[2] <= 'Z' && code[3] >= 'A' && code[3] <= 'Z';
}

static inline uint32_t ulang_code_u32(const char code[4]) {
    return ((uint32_t)(uint8_t)code[0] << 24) | ((uint32_t)(uint8_t)code[1] << 16) |
           ((uint32_t)(uint8_t)code[2] << 8) | (uint32_t)(uint8_t)code[3];
}

// U"xx-YY" of a "xxYY" code, the form the status OLED and the language layer draw.
static inline void ulang_code_text(uint32_t out[6], const char code[4]) {
    out[0] = (uint8_t)code[0];
    out[1] = (uint8_t)code[1];
    out[2] = '-';
    out[3] = (uint8_t)code[2];
    out[4] = (uint8_t)code[3];
    out[5] = 0;
}

// The header fields a valid slot must have, apart from the CRCs (those need the
// firmware's CRC routine and are checked in user_lang.c).
static inline bool ulang_header_fields_ok(const ulang_header_t *h, uint8_t slot) {
    if (h->magic != ULANG_MAGIC || h->version != ULANG_VERSION || h->slot != slot) return false;
    if ((h->flags & ~ULANG_FLAG_OVERRIDE) != 0u || !ulang_code_ok(h->code)) return false;
    uint32_t text[6];
    ulang_code_text(text, h->code);
    for (uint32_t i = 0; i < 6u; i++) {
        if (h->code_text[i] != text[i]) return false;
    }
    const bool override = (h->flags & ULANG_FLAG_OVERRIDE) != 0u;
    if (override && h->flag_lang != h->base_lang) return false;
    return override ? h->base_lang != ULANG_NO_BASE : h->base_lang == ULANG_NO_BASE;
}

// The offset (in the slot image) and length of message `i` of the copy to the other
// half: the legend pages first, the header page last, each page in `chunk` bytes.
// Returns false past the last message. Shared by the master's sender and the tests.
static inline bool ulang_copy_step(uint32_t i, uint32_t chunk, uint32_t *offset, uint32_t *len) {
    const uint32_t per_page = ULANG_PAGE_BYTES / chunk;
    const uint32_t page     = i / per_page;
    if (page >= ULANG_IMAGE_PAGES) return false;
    const uint32_t img_page = (page + 1u) % ULANG_IMAGE_PAGES;   // pages 1..N-1, then 0
    *offset = img_page * ULANG_PAGE_BYTES + (i % per_page) * chunk;
    *len    = chunk;
    return true;
}
