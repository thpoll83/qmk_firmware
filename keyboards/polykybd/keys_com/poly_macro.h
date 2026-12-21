// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "base/macro_decode.h"   // POLY_MACRO_INCOMPLETE, the wire format

// Dynamic macros with a keycap legend.
// Storage: QMK's dynamic-macro buffer (NUL-terminated bodies at
// DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR) plus a fixed-stride label array at the top of the
// same region (config.h).
// ⚠️ Playback is ours: dynamic_keymap_macro_send() runs inline with a busy-wait delay,
// which would stall the matrix scan, the split link, USB and the displays.
// poly_macro_tick() runs at most one step per housekeeping pass.

#define POLY_MACRO_NONE 0xFF

// Macro slots on the utility layer: M0..M11 on twelve keys; Shift reaches M12..M15 on
// the first four (the other eight draw blank). _UL already uses Shift to modify keys.
#define POLY_MACRO_BANK 12

// The macro a keymap slot plays for the modifier state, or POLY_MACRO_NONE for a
// shifted slot with nothing behind it (blank, inert keycap).
// ⚠️ One implementation for the action and the render path, so they cannot disagree.
static inline uint8_t poly_macro_banked_id(uint8_t slot, bool shift) {
    const uint16_t id = (uint16_t)slot + (shift ? POLY_MACRO_BANK : 0u);
    return (id < POLY_MACRO_COUNT) ? (uint8_t)id : POLY_MACRO_NONE;
}

// Spacing between steps. TAP_CODE_DELAY is 0 on this board, which would run steps
// back-to-back -- still one per main-loop pass, so still yielding, but fast enough that
// some hosts drop events. 8 ms is comfortably above USB polling without being felt.
#ifndef POLY_MACRO_STEP_MS
#    define POLY_MACRO_STEP_MS 8
#endif

// ---------------------------------------------------------------------------
// Bodies

// Total body bytes available (labels excluded) and how many are in use.
uint16_t poly_macro_capacity(void);
uint16_t poly_macro_bytes_used(void);

// Read/write a window of the body buffer. Both clamp to the body region, so neither
// can reach the labels.
void poly_macro_read(uint16_t offset, uint16_t size, uint8_t *out);
void poly_macro_write(uint16_t offset, uint16_t size, const uint8_t *data);

// Zero every body and every label.
void poly_macro_reset_all(void);

// ---------------------------------------------------------------------------
// Look: the caption, and how the keycap draws it

// How a macro's keycap is composed. A macro owns its whole cell (config.h).
enum poly_macro_style {
    POLY_MACRO_STYLE_INDEX = 0,  // "M3" above the caption. The default, and the only
                                 // one that needs no font pack and no decision.
    POLY_MACRO_STYLE_ICON  = 1,  // a chosen glyph above the caption
    POLY_MACRO_STYLE_TEXT  = 2,  // the caption alone, at the largest face that fits
    POLY_MACRO_STYLE_ICON_ONLY = 3,  // the icon alone, centred in the whole cell
    POLY_MACRO_STYLE_COUNT
};

// The whole appearance of one macro in one value, so a caller cannot mix fields from
// different moments. Field order is for padding: icon first gives 20 B instead of 24.
typedef struct {
    uint32_t icon;                           // codepoint for STYLE_ICON, 0 = none
    uint8_t  style;                          // enum poly_macro_style
    char     text[POLY_MACRO_LABEL_LEN + 1]; // NUL-terminated caption
} poly_macro_look_t;

// Looks are cached in RAM on both halves: the render path reads one per macro keycap
// per refresh, and the slave's EEPROM never sees macros.
// Fills `out` for macro `id`; an unknown id gives the default look (index style, no
// icon, empty caption).
void poly_macro_look_get(uint8_t id, poly_macro_look_t *out);

// Convenience for the callers that only want the caption. `out` must hold at least
// POLY_MACRO_LABEL_LEN + 1 bytes.
void poly_macro_label_get(uint8_t id, char *out);

// Stores the look and queues it for the slave. The caption keeps up to
// POLY_MACRO_LABEL_LEN bytes, NUL-padded; non-ASCII bytes are dropped (the _Nano_ face
// covers 0x20..0x7E only). An unknown style falls back to STYLE_INDEX, which always
// draws something.
void poly_macro_look_set(uint8_t id, const poly_macro_look_t *look);

// The ONE byte layout of a look, shared by EEPROM and the split link:
//   [0] style  [1..4] icon, little-endian  [5..16] caption, NUL-padded
// pack() stops the caption at its NUL and zero-fills the rest; unpack() always
// NUL-terminates. Neither validates the style -- that is look_store()'s job.
void poly_macro_look_pack(const poly_macro_look_t *look, uint8_t out[POLY_MACRO_LOOK_LEN]);
void poly_macro_look_unpack(const uint8_t in[POLY_MACRO_LOOK_LEN], poly_macro_look_t *look);

// Little-endian icon codepoint, as it appears in a look record and in cmd 38's reply.
static inline void poly_macro_icon_put(uint8_t *out, uint32_t icon) {
    for (uint8_t n = 0; n < POLY_MACRO_ICON_LEN; n++) out[n] = (uint8_t)((icon >> (8 * n)) & 0xFFu);
}
static inline uint32_t poly_macro_icon_get(const uint8_t *in) {
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) | ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

// Fill the RAM cache from EEPROM. Master only -- called once at boot.
void poly_macro_labels_load(void);

// Give every empty slot (no body, no stored look) the stock look: the Mayan numeral
// for its index over the caption "Macro". Master only; the slave gets it over the link.
// Clearing a macro therefore gives its keycap the stock look back.
// An unwritten look reads as all-zero (wear levelling clears to 0, not 0xFF), which
// is also the default look.
void poly_macro_seed_defaults(void);

// Slave side: adopt a look pushed over the split link. RAM only; the slave never
// persists one, because the master is authoritative and re-pushes every boot.
void poly_macro_look_adopt(uint8_t id, const poly_macro_look_t *look);

// Master side: push at most ONE queued look to the slave. Call from housekeeping --
// never inline in the HID handler, where sixteen bridges of up to ten retries each
// would be seconds of dead main loop on exactly the bad link that needed the retries.
// Returns true when it sent something, so the caller can see the queue draining.
bool poly_macro_label_sync_tick(void);

// Queue every look for the slave. Used at boot, once the link is up: the slave comes
// up with an empty cache and nothing else would ever fill it.
void poly_macro_labels_mark_all_dirty(void);

// ---------------------------------------------------------------------------
// Playback

// Start macro `id`. Returns false when the id is out of range, the macro is empty, or
// the buffer looks mid-write. Aborts any macro already running.
bool poly_macro_start(uint8_t id);

// Stop immediately and release everything the macro registered.
void poly_macro_abort(void);

bool poly_macro_active(void);

// Advance at most one step. Call from housekeeping on the master.
void poly_macro_tick(void);
