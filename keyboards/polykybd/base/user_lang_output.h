// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the keys of a user language TYPE (HID cmd 51 ops 6..10, protocol v52): the
// stored format, its validation and the choice for one key press. Pure, header-only,
// unit-tested (make test:polykybd_user_lang_output). Flash: keys_com/user_lang.c;
// typing: keys_com/user_lang_type.c. The legends are base/user_lang_store.h.
//
// One 4 KB sector per user language:
//   page 0 (256 B)   uout_header_t, then 0xFF; programmed last
//   from page 1      the section, byte for byte what the host sends
//                    (PolyKybdHost polyhost/services/user_lang_outputs.py):
//     0   "PKLO", version (u16 LE), length (u16 LE, the CRC included)
//     8   the kinds, 2 bits per cell, lowest bits first; cell = key * 4 + variant.
//         Version 2 (protocol v55) has one more cell per key, 216 + key: Shift + AltGr
//     62  the lists; in version 2 the Shift + AltGr legends are first (54 cells as in
//         user_lang_store.h), and the lists start at 940:
//         the remaps, by cell: cell, HID keycode, modifiers (0x02 Shift, 0x40 AltGr)
//         the overrides, by cell: cell, count (1..3), code points of 3 bytes LE
//         Bit 7 of the modifiers and of the count is bit 8 of the cell.
//     ..  CRC32 LE of everything before it
// The header has the CRC of the legends the outputs were made for: outputs never apply
// to other legends, also when an older firmware replaced only the legends.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "base/user_lang_store.h"
#include "base/compose.h"

#define UOUT_CELLS          (ULANG_KEYS * ULANG_VARIANTS)         // 216
#define UOUT_KINDS_OFFSET   8u
#define UOUT_KINDS_BYTES    (UOUT_CELLS / 4u)                     // 54
#define UOUT_LISTS_OFFSET   (UOUT_KINDS_OFFSET + UOUT_KINDS_BYTES)
#define UOUT_MIN_BYTES      (UOUT_LISTS_OFFSET + 4u)
#define UOUT_SECTION_OFFSET ULANG_PAGE_BYTES
#define UOUT_MAX_BYTES      (ULANG_SECTOR_BYTES - UOUT_SECTION_OFFSET)   // 3840
#define UOUT_SECTION_MAGIC  0x4F4C4B50u   // "PKLO"
#define UOUT_VERSION        1u            // of the header, and of a section without Shift + AltGr
#define UOUT_VERSION_BOTH   2u            // a section with the Shift + AltGr level
#define UOUT_CELLS_BOTH     (UOUT_CELLS + ULANG_KEYS)             // 270
#define UOUT_BOTH_OFFSET    (UOUT_KINDS_OFFSET + (UOUT_CELLS_BOTH + 3u) / 4u)              // 76
#define UOUT_LISTS_BOTH     (UOUT_BOTH_OFFSET + ULANG_KEYS * ULANG_CELL_BYTES)             // 940
#define UOUT_CELL_BIT8      0x80u
#define UOUT_MAX_TEXT       3u
// The code points one key press types: the longest text of a key in all reference layouts
// (Bengali অ্যা). lang/tests/typed_legends_test.py fails when a legend needs more.
#define UOUT_PRESS_TEXT     4u

ULANG_STATIC_ASSERT(UOUT_BOTH_OFFSET % 4u == 0u, "the Shift + AltGr legends are read in place as words");
// Every cell with an override of three code points is the largest section of version 1. In
// version 2 that is 74 bytes too long: the host refuses such a language.
ULANG_STATIC_ASSERT(UOUT_LISTS_OFFSET + UOUT_CELLS * (2u + 3u * UOUT_MAX_TEXT) + 4u <= UOUT_MAX_BYTES,
                    "every possible section fits");

enum { UOUT_INHERIT = 0, UOUT_UNICODE = 1, UOUT_REMAP = 2, UOUT_DEAD = 3 };

#define UOUT_MOD_SHIFT 0x02u    // the HID bit of left Shift
#define UOUT_MOD_ALTGR 0x40u    // the HID bit of right Alt
#define UOUT_KC_FIRST  0x04u    // the HID keyboard page without the modifiers
#define UOUT_KC_LAST   0xA4u

// How the active user language types (cmd 51 op 10). RAM only: the host sets it for the
// computer it runs on. KEYS after a boot, so a keyboard on a computer without the host,
// or on one with the language installed as a layout, sends plain keys.
enum {
    UOUT_TYPE_KEYS  = 0,        // the physical keys; the OS layout decides
    UOUT_TYPE_REMAP = 1,        // remaps only: the computer takes no Unicode input
    UOUT_TYPE_ALL   = 2,        // remaps and Unicode
    // The same for a user language with outputs. Every other language types its legends
    // (base/legend_typing.h):
    UOUT_TYPE_LEGENDS_US = 3,   // the computer's layout is US English
    UOUT_TYPE_LEGENDS    = 4,   // it is another one
};

#define UOUT_MAGIC 0x54554F55u  // "UOUT"

typedef struct {
    uint32_t magic;             // UOUT_MAGIC
    uint16_t version;           // UOUT_VERSION
    uint16_t length;            // section bytes
    uint32_t legends_crc;       // cells_crc of the legends the outputs belong to
    uint32_t section_crc;       // the last 4 bytes of the section
    uint32_t header_crc;        // CRC32 of the bytes above
} uout_header_t;

ULANG_STATIC_ASSERT(sizeof(uout_header_t) == 20u, "uout_header_t is 20 bytes");

static inline uint16_t uout_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static inline uint32_t uout_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint32_t uout_cp(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
}

// The section has the Shift + AltGr level.
static inline bool uout_has_both(const uint8_t *section) {
    return uout_u16(section + 4) == UOUT_VERSION_BOTH;
}

static inline uint32_t uout_cells(const uint8_t *section) {
    return uout_has_both(section) ? UOUT_CELLS_BOTH : UOUT_CELLS;
}

static inline uint32_t uout_lists(const uint8_t *section) {
    return uout_has_both(section) ? UOUT_LISTS_BOTH : UOUT_LISTS_OFFSET;
}

// The Shift + AltGr legend of a key. The section is word-aligned, in flash and in the tests.
static inline const uint32_t *uout_both_legend(const uint8_t *section, uint32_t key) {
    return (const uint32_t *)(const void *)(section + UOUT_BOTH_OFFSET) + key * ULANG_CELL_WORDS;
}

// The cell of a list entry. `flags`: its modifiers or its count.
static inline uint32_t uout_entry_cell(uint8_t cell, uint8_t flags) {
    return cell | (uint32_t)(flags & UOUT_CELL_BIT8) << 1;
}

static inline uint8_t uout_kind(const uint8_t *section, uint32_t cell) {
    return (uint8_t)((section[UOUT_KINDS_OFFSET + cell / 4u] >> (cell % 4u * 2u)) & 3u);
}

// A code point a key may type: no control character, surrogate or private-use one
// (the keyboard's own glyphs are private-use code points).
static inline bool uout_cp_typable(uint32_t cp) {
    if (!ulang_cp_ok(cp) || (cp >= 0x80u && cp < 0xA0u)) return false;
    return !(cp >= 0xE000u && cp <= 0xF8FFu) && cp < 0xF0000u;
}

// The section's structure: everything but the CRC, which needs the firmware's routine.
// `length` bytes are readable. After this the lookups below stay inside the section.
static inline bool uout_section_ok(const uint8_t *s, uint32_t length) {
    if (length < UOUT_MIN_BYTES || length > UOUT_MAX_BYTES) return false;
    if (uout_u32(s) != UOUT_SECTION_MAGIC || uout_u16(s + 6) != length) return false;
    if (uout_u16(s + 4) != UOUT_VERSION && !uout_has_both(s)) return false;
    const uint32_t end = length - 4u, cells = uout_cells(s);
    uint32_t       pos = uout_lists(s);
    if (pos > end) return false;
    for (uint32_t key = 0; uout_has_both(s) && key < ULANG_KEYS; key++) {
        if (!ulang_cell_ok(uout_both_legend(s, key))) return false;
    }
    for (uint32_t cell = 0; cell < cells; cell++) {
        if (uout_kind(s, cell) != UOUT_REMAP) continue;
        if (pos + 3u > end || uout_entry_cell(s[pos], s[pos + 2]) != cell || s[pos + 1] < UOUT_KC_FIRST || s[pos + 1] > UOUT_KC_LAST ||
            (s[pos + 2] & ~(UOUT_MOD_SHIFT | UOUT_MOD_ALTGR | UOUT_CELL_BIT8)) != 0u) {
            return false;
        }
        pos += 3u;
    }
    int32_t last = -1;
    while (pos < end) {
        if (pos + 2u > end) return false;
        const uint32_t cell = uout_entry_cell(s[pos], s[pos + 1]), n = s[pos + 1] & ~UOUT_CELL_BIT8;
        if (cell >= cells || (int32_t)cell <= last || n < 1u || n > UOUT_MAX_TEXT || pos + 2u + 3u * n > end) return false;
        const uint8_t kind = uout_kind(s, cell);
        if (kind != UOUT_UNICODE && !(kind == UOUT_DEAD && n == 1u)) return false;
        for (uint32_t i = 0; i < n; i++) {
            if (!uout_cp_typable(uout_cp(&s[pos + 2u + 3u * i]))) return false;
        }
        last = (int32_t)cell;
        pos += 2u + 3u * n;
    }
    return true;
}

// The remap entry (cell, keycode, modifiers) of a remap cell.
static inline const uint8_t *uout_remap(const uint8_t *s, uint32_t cell) {
    uint32_t n = 0;
    for (uint32_t c = 0; c < cell; c++) n += uout_kind(s, c) == UOUT_REMAP;
    return s + uout_lists(s) + 3u * n;
}

// The override entry (cell, count, code points) of a cell, or a null pointer.
static inline const uint8_t *uout_override(const uint8_t *s, uint32_t cell) {
    const uint32_t end = (uint32_t)uout_u16(s + 6) - 4u;
    uint32_t       pos = (uint32_t)(uout_remap(s, uout_cells(s)) - s);
    while (pos < end && uout_entry_cell(s[pos], s[pos + 1]) < cell) pos += 2u + 3u * (s[pos + 1] & ~UOUT_CELL_BIT8);
    return pos < end && uout_entry_cell(s[pos], s[pos + 1]) == cell ? s + pos : (const uint8_t *)0;
}

// Some key types something of its own. False for a section that only shows Shift + AltGr
// legends: the language then types as one without outputs.
static inline bool uout_types(const uint8_t *s) {
    for (uint32_t i = UOUT_KINDS_OFFSET; i < UOUT_KINDS_OFFSET + (uout_cells(s) + 3u) / 4u; i++) {
        if (s[i]) return true;
    }
    return false;
}

// The modifiers of a press: what the board holds, one-shot ones included.
typedef struct {
    bool shift;
    bool altgr;
    bool command;               // Ctrl, GUI or left Alt: a shortcut
    bool caps_lock;
} uout_mods_t;

typedef enum { UOUT_DO_KEY = 0, UOUT_DO_REMAP, UOUT_DO_TEXT, UOUT_DO_DEAD } uout_do_t;

typedef struct {
    uout_do_t what;             // UOUT_DO_KEY: send the physical key, change nothing
    uint8_t   keycode;          // REMAP
    uint8_t   mods;             // REMAP: UOUT_MOD_*, the only Shift / AltGr to hold
    uint8_t   n;                // TEXT: 1..UOUT_PRESS_TEXT; DEAD: 1, the combining mark
    uint32_t  text[UOUT_PRESS_TEXT];
} uout_action_t;

static inline bool uout_same_legend(const uint32_t *a, const uint32_t *b) {
    for (uint32_t i = 0; i < ULANG_CELL_WORDS; i++) {
        if (a[i] != b[i]) return false;
        if (a[i] == 0u) return true;
    }
    return true;
}

// The cell a press takes, or -1 for the physical key. `legends` are the slot's cells.
// The rule is that of the installed layouts (PolyKybdHost services/xkb_layout.py):
//   - Shift + AltGr has a cell in a section of version 2. Without one the OS layout decides.
//   - Caps Lock: its own output when it has one; an empty Caps legend makes Caps Lock
//     act as Shift; a Caps legend equal to the normal or the Shift one takes that cell.
static inline int32_t uout_cell(const uint8_t *s, const uint32_t *legends, uint32_t key, uout_mods_t m) {
    const uint32_t first = key * ULANG_VARIANTS;
    if (m.altgr) return !m.shift ? (int32_t)(first + 3u) : uout_has_both(s) ? (int32_t)(UOUT_CELLS + key) : -1;
    if (!m.caps_lock) return (int32_t)(first + (m.shift ? 1u : 0u));
    if (uout_kind(s, first + 2u) != UOUT_INHERIT) return (int32_t)(first + (m.shift ? 1u : 2u));
    const uint32_t *row  = legends + first * ULANG_CELL_WORDS;
    const uint32_t *caps = row + 2u * ULANG_CELL_WORDS;
    if (caps[0] == 0u) return (int32_t)(first + (m.shift ? 0u : 1u));
    if (m.shift) return (int32_t)(first + 1u);
    if (uout_same_legend(caps, row)) return (int32_t)first;
    if (uout_same_legend(caps, row + ULANG_CELL_WORDS)) return (int32_t)(first + 1u);
    return -1;
}

// What one press does. `s` passed uout_section_ok(), `key` is below ULANG_KEYS.
// A dead key takes its mark from its override, or from the accent it shows.
static inline uout_action_t uout_resolve(const uint8_t *s, const uint32_t *legends, uint32_t key,
                                         uout_mods_t m, uint8_t typing) {
    uout_action_t a = {UOUT_DO_KEY, 0, 0, 0, {0}};
    if (typing == UOUT_TYPE_KEYS || key >= ULANG_KEYS) return a;
    const int32_t cell = uout_cell(s, legends, key, m);
    if (cell < 0) return a;
    const uint8_t kind = uout_kind(s, (uint32_t)cell);
    if (kind == UOUT_REMAP) {
        const uint8_t *r = uout_remap(s, (uint32_t)cell);
        a.what    = UOUT_DO_REMAP;
        a.keycode = r[1];
        a.mods    = r[2] & (UOUT_MOD_SHIFT | UOUT_MOD_ALTGR);
        // The computer's Caps Lock is on too and inverts Shift for the letters A..Z.
        if (m.caps_lock && a.keycode <= 0x1Du) a.mods ^= UOUT_MOD_SHIFT;
        return a;
    }
    // Shortcuts keep the physical key, as an installed non-Latin layout does.
    if (kind == UOUT_INHERIT || typing < UOUT_TYPE_ALL || m.command) return a;
    const uint8_t *o = uout_override(s, (uint32_t)cell);
    const uint32_t *w = (uint32_t)cell < UOUT_CELLS ? legends + (uint32_t)cell * ULANG_CELL_WORDS : uout_both_legend(s, key);
    if (kind == UOUT_DEAD) {
        a.text[0] = o ? uout_cp(&o[2]) : compose_mark(w[0]);
        if (a.text[0] == 0u) return a;
        a.n    = 1;
        a.what = UOUT_DO_DEAD;
        return a;
    }
    for (uint32_t i = 0; i < UOUT_MAX_TEXT; i++) {
        const uint32_t cp = o ? (i < (o[1] & ~UOUT_CELL_BIT8) ? uout_cp(&o[2u + 3u * i]) : 0u) : w[i];
        if (cp == 0u) break;
        if (!uout_cp_typable(cp)) return a;      // a glyph of the keyboard: nothing to type
        a.text[a.n++] = cp;
    }
    if (a.n) a.what = UOUT_DO_TEXT;
    return a;
}

// The pages of an output sector in use: the header page and those of the section.
static inline uint32_t uout_image_pages(uint32_t length) {
    return 1u + (length + ULANG_PAGE_BYTES - 1u) / ULANG_PAGE_BYTES;
}
