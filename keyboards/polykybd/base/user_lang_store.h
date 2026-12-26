// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41; 9-byte tags and fixed language
// numbers since v48; 16-bit language numbers since v49): the stored format and its
// validation. Pure, header-only, unit-tested (make test:polykybd_user_lang_store).
// Flash, lookup and copy to the other half: keys_com/user_lang.c.
//
// A slot is one 4 KB flash sector at the top of the staging region (fw_staging.h:
// slots 0..2 below the combo store, slots 3..15 below those), read in place (XIP): no
// RAM copy.
//   page 0 (256 B)   ulang_header_t, the chosen flag (ulang_flag_t, v53), then 0xFF
//   pages 1..14      the legends: ULANG_KEYS x ULANG_VARIANTS cells, each
//                    ULANG_CELL_WORDS little-endian uint32 codepoints, 0-terminated
//   then, up to 15   the slot's own flag picture and its CRC32 (v54), only when chosen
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
#include "base/lang_num.h"

#ifdef __cplusplus
#    define ULANG_STATIC_ASSERT static_assert
#else
#    define ULANG_STATIC_ASSERT _Static_assert
#endif

#define ULANG_SLOTS        16u   // v51; 3 before
#define ULANG_V49_INDEX    13u   // a header written before v51 has index - 13 in `slot`
#define ULANG_LIST_V49     3u    // LANG_SET op 0 and op 3 (cmd 53) and cmd 27 list indices 0..2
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

// The slot's own flag picture (v54), straight after the legends: 1 bit per pixel, rows
// from the top, the leftmost pixel in bit 7. As wide as the space left of the language
// code on a language key. Its CRC32 (LE) follows it. The host sends both as further
// upload bytes after the legends.
#define ULANG_PIC_W        56u
#define ULANG_PIC_H        40u
#define ULANG_PIC_BYTES    (ULANG_PIC_W / 8u * ULANG_PIC_H)                   // 280
#define ULANG_PIC_STORED   (ULANG_PIC_BYTES + 4u)                             // with its CRC32
#define ULANG_PIC_OFFSET   ULANG_IMAGE_BYTES
#define ULANG_PIC_PAGES    ((ULANG_PIC_OFFSET + ULANG_PIC_STORED + ULANG_PAGE_BYTES - 1u) / ULANG_PAGE_BYTES)

ULANG_STATIC_ASSERT(ULANG_IMAGE_BYTES <= ULANG_SECTOR_BYTES, "a slot image fits its sector");
ULANG_STATIC_ASSERT(ULANG_PIC_PAGES * ULANG_PAGE_BYTES <= ULANG_SECTOR_BYTES, "the flag picture fits too");

#define ULANG_MAGIC         0x474E4C55u   // "ULNG"
// 3: 16-bit base language (v49), its high byte in the byte that was `reserved`.
// 2: 9-byte tag (v48), 8-bit base language; still read, so a slot survives the update.
// A version 1 slot reads as empty.
#define ULANG_VERSION       3u
#define ULANG_VERSION_V2    2u
#define ULANG_FLAG_OVERRIDE 0x01u         // the slot replaces the built-in language with its tag
#define ULANG_NO_BASE       LANG_NONE     // ulang_base(): the slot overrides no built-in
#define ULANG_NO_BASE_BYTE  0xFFu         // the stored low byte of "no base"

// The language numbers of the slots are fixed: 8189, 8190 and 8191 (base/lang_num.h),
// whatever the number of built-in languages (at most 8189).
#define ULANG_FIRST_LANG    LANG_FIRST_SLOT
ULANG_STATIC_ASSERT(LANG_SLOT_COUNT == ULANG_SLOTS, "lang_num.h and the slot count agree");

// A language tag (protocol v47, cmd 53): language (ISO 639, 2 or 3 lower-case letters),
// an optional script (ISO 15924, one capital and three small letters), the country (ISO
// 3166 alpha-2), each NUL-padded: "haw\0" "\0\0\0\0" "US". 9 bytes.
#define ULANG_TAG_BYTES     9u
#define ULANG_TEXT_WORDS    7u            // U"haw-US" and the 0

// Page 0 of a slot. BEGIN programs every field except `magic` and the two CRCs; COMMIT
// programs those last (NOR only clears bits). Valid only with magic and both CRCs.
// The slot has no 4-character code of its own: on cmd 7, 9 and 27 an override has its
// built-in's code, a new language its slot's fixed code (ulang_slot_code: "qaZZ",
// "qbZZ", "qcZZ"); the host reads the tag with cmd 53 op 3.
typedef struct {
    uint32_t magic;                        // ULANG_MAGIC, written by COMMIT
    uint16_t version;
    uint8_t  slot;
    uint8_t  flags;                        // ULANG_FLAG_*
    uint8_t  tag[ULANG_TAG_BYTES];         // the language tag (ulang_tag_ok)
    // The built-in it overrides: base_lang | base_hi << 8 (ulang_base). Version 2 had
    // no high byte (base_hi 0) and 0xFF for none; version 3 writes 0xFFFF for none.
    uint8_t  base_lang;
    // Version 2: the built-in whose flag it showed. Version 3 writes the base's low byte
    // (an override) or 0xFF and does not read it: the flag is found at boot (user_lang.c).
    uint8_t  flag_lang;
    uint8_t  base_hi;
    uint32_t code_text[ULANG_TEXT_WORDS];  // U"haw-US", drawn straight from flash
    uint32_t cells_crc;                    // CRC32 of the ULANG_CELLS_BYTES legend bytes, written by COMMIT
    uint32_t header_crc;                   // CRC32 of the bytes above, written by COMMIT
} ulang_header_t;

ULANG_STATIC_ASSERT(sizeof(ulang_header_t) == 56u, "ulang_header_t is 56 bytes");

// The flag the user chose for the slot (v53), after the header in page 0: the number of
// the built-in language whose flag it shows. Outside the header and its CRC, so a
// firmware before v53 still reads the slot (it shows the flag of the tag's country).
typedef struct {
    uint16_t lang;                         // a built-in language number
    uint16_t check;                        // ~lang; erased flash (0xFFFF, 0xFFFF) is no choice
} ulang_flag_t;

#define ULANG_FLAG_OFFSET   ((uint32_t)sizeof(ulang_header_t))
// Instead of a language number (v54): the slot shows its own picture (ULANG_PIC_*).
// Firmware v53 finds no built-in with this number and shows the flag of the country.
#define ULANG_FLAG_PICTURE  0xFFFEu
ULANG_STATIC_ASSERT(ULANG_FLAG_PICTURE > ULANG_FIRST_LANG + ULANG_SLOTS && ULANG_FLAG_PICTURE != LANG_NONE,
                    "no language has the number of the picture");
ULANG_STATIC_ASSERT(ULANG_FLAG_OFFSET + sizeof(ulang_flag_t) <= ULANG_PAGE_BYTES, "the chosen flag is in page 0");

// The writing direction the user chose for the slot (v56), after the chosen flag and like
// it outside the header and its CRC: firmware before v56 still reads the slot, and tells
// the direction by the letters.
typedef struct {
    uint8_t dir;                           // ULANG_DIR_*
    uint8_t check;                         // ~dir; erased flash (0xFF, 0xFF) is no choice
} ulang_dir_t;

#define ULANG_DIR_OFFSET    (ULANG_FLAG_OFFSET + (uint32_t)sizeof(ulang_flag_t))
#define ULANG_DIR_AUTO      0u             // no choice: the letters decide (lang_is_rtl)
#define ULANG_DIR_LTR       1u
#define ULANG_DIR_RTL       2u
ULANG_STATIC_ASSERT(ULANG_DIR_OFFSET + sizeof(ulang_dir_t) <= ULANG_PAGE_BYTES, "the direction is in page 0");

// Request flags of cmd 51 op 1, never stored in the header. A firmware before the
// version refuses them.
#define ULANG_REQ_FLAG      0x02u         // v53: a flag number follows the tag
#define ULANG_REQ_LTR       0x04u         // v56: the writing direction, at most one of the two
#define ULANG_REQ_RTL       0x08u

// The direction of the request flags; both together ask for none (user_lang_begin
// refuses the bits that ulang_req_strip() leaves).
static inline uint8_t ulang_req_dir(uint8_t req) {
    const uint8_t bits = req & (ULANG_REQ_LTR | ULANG_REQ_RTL);
    return bits == ULANG_REQ_LTR ? ULANG_DIR_LTR : bits == ULANG_REQ_RTL ? ULANG_DIR_RTL : ULANG_DIR_AUTO;
}

static inline uint8_t ulang_req_strip(uint8_t req) {
    return ulang_req_dir(req) == ULANG_DIR_AUTO ? req : (uint8_t)(req & ~(ULANG_REQ_LTR | ULANG_REQ_RTL));
}

static inline ulang_dir_t ulang_dir_make(uint8_t dir) {
    ulang_dir_t d = {0xFFu, 0xFFu};
    if (dir == ULANG_DIR_LTR || dir == ULANG_DIR_RTL) {
        d.dir   = dir;
        d.check = (uint8_t)~dir;
    }
    return d;
}

// The chosen direction, ULANG_DIR_AUTO when none is stored or the record is damaged.
static inline uint8_t ulang_dir_choice(const ulang_dir_t *d) {
    const bool ok = d->check == (uint8_t)~d->dir && (d->dir == ULANG_DIR_LTR || d->dir == ULANG_DIR_RTL);
    return ok ? d->dir : ULANG_DIR_AUTO;
}

static inline ulang_flag_t ulang_flag_make(poly_lang_t lang) {
    ulang_flag_t f;
    f.lang  = (uint16_t)lang;
    f.check = lang == LANG_NONE ? 0xFFFFu : (uint16_t)~(uint16_t)lang;
    return f;
}

// The chosen flag, else LANG_NONE: nothing stored, damaged, or not one of `langs` built-ins.
static inline poly_lang_t ulang_flag_choice(const ulang_flag_t *f, uint16_t langs) {
    if (f->check != (uint16_t)~f->lang || f->lang >= langs) return LANG_NONE;
    return (poly_lang_t)f->lang;
}

static inline bool ulang_flag_is_picture(const ulang_flag_t *f) {
    return f->lang == ULANG_FLAG_PICTURE && f->check == (uint16_t)~f->lang;
}

// The upload bytes of a slot: its legends, and with an own flag the picture and its CRC32.
static inline uint32_t ulang_upload_bytes(const ulang_flag_t *f) {
    return ULANG_CELLS_BYTES + (ulang_flag_is_picture(f) ? ULANG_PIC_STORED : 0u);
}

// The pages the other half needs of a slot.
static inline uint32_t ulang_slot_pages(const ulang_flag_t *f) {
    return ulang_flag_is_picture(f) ? ULANG_PIC_PAGES : ULANG_IMAGE_PAGES;
}

// What the two halves compare to see that they hold the same slot: the header CRC, and
// the chosen flag, the CRC of its picture and the direction, which the header CRC does
// not cover. `pic_crc`: 0 without an undamaged picture.
static inline uint32_t ulang_slot_crc(const ulang_header_t *h, const ulang_flag_t *f, uint32_t pic_crc,
                                      const ulang_dir_t *d) {
    const uint32_t crc = h->header_crc ^ (ulang_dir_choice(d) * 0x9E3779B1u);
    if (f->check != (uint16_t)~f->lang) return crc;
    return crc ^ (((uint32_t)f->lang << 16) | f->check) ^ pic_crc;
}

// Reply status of cmd 51 (data[3]); also the reason a commit was refused.
#define ULANG_OK            0u
#define ULANG_ERR_SLOT      1u    // no such slot
#define ULANG_ERR_STATE     2u    // no upload begun for this slot, or one is in progress elsewhere
#define ULANG_ERR_OFFSET    3u    // a chunk out of order or past the end
#define ULANG_ERR_CRC       4u    // the legends or the flag picture do not match the CRC the host sent
#define ULANG_ERR_CELL      5u    // a legend is not up to three codepoints of U+0020 and above
#define ULANG_ERR_CODE      6u    // not a language tag (ulang_tag_ok)
#define ULANG_ERR_NO_BASE   7u    // override asked, but no built-in language has this tag
#define ULANG_ERR_TAKEN     8u    // a built-in language or another slot already has this tag
#define ULANG_ERR_FLASH     9u    // the flash did not read back
#define ULANG_ERR_BUSY      10u   // a firmware update or another flash write is running
#define ULANG_ERR_OUTPUT    11u   // the outputs are damaged or not of the format (v52, user_lang_output.h)
#define ULANG_ERR_FLAG      12u   // no built-in language has the number of the chosen flag (v53)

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

static inline bool ulang_lower(uint8_t c) {
    return c >= 'a' && c <= 'z';
}

static inline bool ulang_upper(uint8_t c) {
    return c >= 'A' && c <= 'Z';
}

// A language tag: 2 or 3 small letters then NUL, a script of one capital and three
// small letters or four NULs, two capitals. The same rule as the host's TAG_RE.
static inline bool ulang_tag_ok(const uint8_t t[ULANG_TAG_BYTES]) {
    if (!ulang_lower(t[0]) || !ulang_lower(t[1]) || (t[2] != 0u && !ulang_lower(t[2]))) return false;
    if (t[3] != 0u) {
        if (!ulang_upper(t[3]) || !ulang_lower(t[4]) || !ulang_lower(t[5]) || !ulang_lower(t[6])) return false;
    } else if ((t[4] | t[5] | t[6]) != 0u) {
        return false;
    }
    return ulang_upper(t[7]) && ulang_upper(t[8]);
}

// U"haw-US" of a tag, the form the status OLED and the language layer draw: the
// language, '-', the country. The script is not shown.
static inline void ulang_tag_text(uint32_t out[ULANG_TEXT_WORDS], const uint8_t t[ULANG_TAG_BYTES]) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < 3u && t[i] != 0u; i++) out[n++] = t[i];
    out[n++] = '-';
    out[n++] = t[7];
    out[n++] = t[8];
    while (n < ULANG_TEXT_WORDS) out[n++] = 0;
}

// Part `part` of a language code text (0: the language, 1: the country): "de-DE" gives
// "de" / "DE", "haw-US" "haw" / "US". Up to 3 codepoints and a 0 in `out`. The status
// OLEDs draw the two parts on two lines.
static inline void ulang_code_part(const uint32_t *code, uint8_t part, uint32_t out[4]) {
    uint32_t i = 0, n = 0;
    if (part) {
        while (code[i] != 0u && code[i] != '-') i++;
        if (code[i] == '-') i++;
    }
    while (code[i] != 0u && code[i] != '-' && n < 3u) out[n++] = code[i++];
    out[n] = 0;
}

// The 4-character code of a user language with a new language on cmd 7 and 9: "qaZZ" ..
// "qpZZ" (index 0..15). ISO 639 keeps "qaa".."qtz" for local use, and ISO 3166 keeps
// "ZZ". iso_lang_country.py has only "qa", "qb", "qc": cmd 27 lists only those. The host
// shows the tag.
static inline void ulang_slot_code(uint8_t slot, char out[4]) {
    out[0] = 'q';
    out[1] = (char)('a' + slot);
    out[2] = 'Z';
    out[3] = 'Z';
}

static inline uint32_t ulang_code_u32(const char code[4]) {
    return ((uint32_t)(uint8_t)code[0] << 24) | ((uint32_t)(uint8_t)code[1] << 16) |
           ((uint32_t)(uint8_t)code[2] << 8) | (uint32_t)(uint8_t)code[3];
}

// The built-in language a slot overrides, else ULANG_NO_BASE: both header versions.
static inline poly_lang_t ulang_base(const ulang_header_t *h) {
    if (h->version == ULANG_VERSION_V2) {
        return h->base_lang == ULANG_NO_BASE_BYTE ? ULANG_NO_BASE : (poly_lang_t)h->base_lang;
    }
    return (poly_lang_t)(h->base_lang | ((uint16_t)h->base_hi << 8));
}

// The header fields a valid slot must have, apart from the CRCs (those need the
// firmware's CRC routine and are checked in user_lang.c).
static inline bool ulang_header_fields_ok(const ulang_header_t *h, uint8_t slot) {
    // Before v51 the three user languages were indices 0..2 in the sectors that are
    // 13..15 now. Their header keeps the old index 0..2 (user_lang.c writes it so too),
    // so firmware before v51 still reads them after a downgrade.
    if (h->magic != ULANG_MAGIC) return false;
    if (slot >= ULANG_SLOTS) return false;
    if (h->slot != slot && !(slot >= ULANG_V49_INDEX && h->slot == slot - ULANG_V49_INDEX)) return false;
    if (h->version != ULANG_VERSION && h->version != ULANG_VERSION_V2) return false;
    if (h->version == ULANG_VERSION_V2 && h->base_hi != 0u) return false;
    if ((h->flags & ~ULANG_FLAG_OVERRIDE) != 0u || !ulang_tag_ok(h->tag)) return false;
    uint32_t text[ULANG_TEXT_WORDS];
    ulang_tag_text(text, h->tag);
    for (uint32_t i = 0; i < ULANG_TEXT_WORDS; i++) {
        if (h->code_text[i] != text[i]) return false;
    }
    const bool override = (h->flags & ULANG_FLAG_OVERRIDE) != 0u;
    if (override && h->flag_lang != h->base_lang) return false;
    const poly_lang_t base = ulang_base(h);
    if (override) return base != ULANG_NO_BASE && base < LANG_MAX_BUILTIN;
    return base == ULANG_NO_BASE;
}

// The offset (in the slot image) and length of message `i` of the copy to the other
// half: the legend pages first, the header page last, each page in `chunk` bytes.
// `pages`: ulang_slot_pages(), or uout_image_pages() for an output sector.
// Returns false past the last message. Shared by the master's sender and the tests.
static inline bool ulang_copy_step(uint32_t i, uint32_t chunk, uint32_t pages, uint32_t *offset, uint32_t *len) {
    const uint32_t per_page = ULANG_PAGE_BYTES / chunk;
    const uint32_t page     = i / per_page;
    if (page >= pages) return false;
    const uint32_t img_page = (page + 1u) % pages;               // pages 1..N-1, then 0
    *offset = img_page * ULANG_PAGE_BYTES + (i % per_page) * chunk;
    *len    = chunk;
    return true;
}
