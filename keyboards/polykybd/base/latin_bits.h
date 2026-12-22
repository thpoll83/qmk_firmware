// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
//
// The Intl latin variation packing, separate from lib/system/state.h so the host unit
// tests link it (base/tests/latin_bits_tests.cpp). No QMK dependency.
#pragma once

#include <stdint.h>

// --- Intl latin variations: which letter a key hosts, and which form it picks --
// Two 6-bit arrays, indexed by target slot (the remappable key), not by letter:
//   assign[slot]        the base letter whose variation row this key hosts;
//                       LATIN_ASSIGN_NONE = its own letter. Shared across case, so
//                       Shift follows the remap.
//   ex[slot][case]      the chosen variation within that row, per case (the upper and
//                       lower rows differ in length).
// Six bits hold every form (the widest, O, has 34) and the 26 letters plus sentinel.
// ⚠️ Never infer "never written" from the bytes; gate on latin_pick_migrated. Wear
// levelling returns cleared bytes as zero, which reads as "every key hosts 'a'".
// ⚠️ Use latin_pick_get/set, never open-coded shifts and masks.
#define LATIN_PICK_BITS    6
#define LATIN_PICK_MAX     (1u << LATIN_PICK_BITS)             /* 64 */
// Slots 0..25 are A..Z; 26..37 are KC_MINUS 0x2D .. KC_SLASH 0x38, twelve contiguous
// keycodes (`kc - KC_MINUS + 26`, latin_target_slot()). A key masked or absent on a
// board is simply unreachable there. Only a letter can be a source, hence separate
// bounds.
#define LATIN_LETTER_TARGETS 26
#define LATIN_PUNCT_TARGETS  12
#define LATIN_TARGETS      (LATIN_LETTER_TARGETS + LATIN_PUNCT_TARGETS)   /* 38 */
#define LATIN_PICK_FIELDS  (LATIN_TARGETS * 2)                 /* upper + lower  */
#define LATIN_PICK_BYTES   ((LATIN_PICK_FIELDS * LATIN_PICK_BITS + 7) / 8)  /* 57 */
#define LATIN_ASSIGN_BYTES ((LATIN_TARGETS * LATIN_PICK_BITS + 7) / 8)      /* 29 */

// ⚠️ EEPROM keeps letters and punctuation in separate blocks, and the letter block keeps
// its offsets and size: growing it would move latin_pick_migrated. An old EEPROM reads
// the appended block as zeros ("not written").
// The pick split is byte-aligned (52 x 6 bits = 39 bytes, then 24 x 6 = 18 bytes), so
// it is a memcpy. The assign split is not (26 x 6 = 19.5 bytes), so the punctuation
// assignments are their own array, indexed from zero and copied field by field.
#define LATIN_PICK_BASE_BYTES   ((LATIN_LETTER_TARGETS * 2 * LATIN_PICK_BITS + 7) / 8) /* 39 */
#define LATIN_PICK_EXT_BYTES    (LATIN_PICK_BYTES - LATIN_PICK_BASE_BYTES)             /* 18 */
#define LATIN_ASSIGN_BASE_BYTES ((LATIN_LETTER_TARGETS * LATIN_PICK_BITS + 7) / 8)     /* 20 */
#define LATIN_ASSIGN_EXT_BYTES  ((LATIN_PUNCT_TARGETS * LATIN_PICK_BITS + 7) / 8)      /* 9  */
#define LATIN_ASSIGN_NONE  (uint8_t)(LATIN_PICK_MAX - 1u)      /* 0x3F -- see above */
// Byte fill that makes EVERY 6-bit field read LATIN_ASSIGN_NONE. 0x3F does not tile
// a byte (6 does not divide 8), so memset(map, LATIN_ASSIGN_NONE, n) would leave a
// mix of values -- it is 0xFF that fills every field with all-ones.
#define LATIN_ASSIGN_FILL  0xFFu

// Pick fields are CASE-INTERLEAVED (slot*2 + case), not case-blocked.  Growing
// LATIN_TARGETS then APPENDS fields instead of inserting a second block in the
// middle, so the existing letters keep their field indices.  Blocked layout was
// the original and is converted once at load (LATIN_PICK_INTERLEAVED).
#define LATIN_PICK_UPPER   0
#define LATIN_PICK_LOWER   1
#define latin_pick_field(slot, upper) (uint8_t)((slot) * 2u + ((upper) ? LATIN_PICK_UPPER : LATIN_PICK_LOWER))

// A field can straddle a byte boundary, so the helpers use a 16-bit window, guarded by
// `len` (the last field ends on the final byte). `len` serves both the 39-byte pick
// array and the 20-byte assignment map.
static inline uint8_t latin_bits_get(const uint8_t* buf, uint8_t len, uint8_t field) {
    const uint16_t bit = (uint16_t)field * LATIN_PICK_BITS;
    const uint16_t by  = bit >> 3;
    const uint8_t  sh  = (uint8_t)(bit & 7u);
    uint16_t       w   = (uint16_t)buf[by];
    if (by + 1u < len) w |= (uint16_t)buf[by + 1u] << 8;
    return (uint8_t)((w >> sh) & (LATIN_PICK_MAX - 1u));
}

static inline void latin_bits_set(uint8_t* buf, uint8_t len, uint8_t field, uint8_t value) {
    const uint16_t bit  = (uint16_t)field * LATIN_PICK_BITS;
    const uint16_t by   = bit >> 3;
    const uint8_t  sh   = (uint8_t)(bit & 7u);
    const uint16_t mask = (uint16_t)(LATIN_PICK_MAX - 1u) << sh;
    const uint16_t val  = (uint16_t)(value & (LATIN_PICK_MAX - 1u)) << sh;
    buf[by]             = (uint8_t)((buf[by] & ~(uint8_t)mask) | (uint8_t)val);
    if (by + 1u < len) {
        buf[by + 1u] = (uint8_t)((buf[by + 1u] & ~(uint8_t)(mask >> 8)) | (uint8_t)(val >> 8));
    }
}

static inline uint8_t latin_pick_get(const uint8_t* ex, uint8_t field) {
    return latin_bits_get(ex, LATIN_PICK_BYTES, field);
}

static inline void latin_pick_set(uint8_t* ex, uint8_t field, uint8_t value) {
    latin_bits_set(ex, LATIN_PICK_BYTES, field, value);
}

// The letter whose variation row this key hosts, or -1 for "none".  Unassigned
// (or a stale value past the alphabet) falls back to the key's OWN letter, so a
// fresh EEPROM and a corrupt one both behave like the un-remapped keyboard — but
// only slots 0..25 have an own letter to fall back to.  An unassigned punctuation
// key has no row at all, which is what keeps `,` a comma until someone maps it.
static inline int8_t latin_assign_get(const uint8_t* assign, uint8_t slot) {
    const uint8_t v = latin_bits_get(assign, LATIN_ASSIGN_BYTES, slot);
    if (v < LATIN_LETTER_TARGETS) return (int8_t)v;
    return (slot < LATIN_LETTER_TARGETS) ? (int8_t)slot : -1;
}

static inline void latin_assign_set(uint8_t* assign, uint8_t slot, uint8_t letter) {
    latin_bits_set(assign, LATIN_ASSIGN_BYTES, slot, letter);
}
