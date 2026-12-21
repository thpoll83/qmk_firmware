// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// ── The overlay icon library ("PlyI", HID cmd 42, protocol v20) ──────────────
// Shared template icons in the font-pack region (bundle id 8). The host sends
// (pool slot, icon id) pairs and each half draws the icon from its own flash.
// Design: docs/design/overlay-icon-library.md.
//
// FILE FORMAT: a PlyF pack (base/fontpack.h) with three differences:
//   - magic "PlyI"; each loader accepts only its own magic, so an icon bundle never
//     enters the legend lookup.
//   - a record's first..last is a range of icon ids, contiguous from id 0 across
//     records (several records because bitmapOffset was 16 bits before ABI 4).
//   - a glyph bitmap is row-major, MSB first, (width*height + 7) / 8 bytes (the pool's
//     bit order, so a blit is a bit copy). xOffset/yOffset are the top-left corner in
//     the 72x40 keycap frame; only the id travels on the wire.
// Dependency-free apart from crc32 (make test:polykybd_icon_lib).

#define ICONLIB_FRAME_W      72u
#define ICONLIB_FRAME_H      40u
#define ICONLIB_FRAME_BYTES  (ICONLIB_FRAME_W * ICONLIB_FRAME_H / 8u)   // 360
#define ICONLIB_MAX_RECORDS  16u

// Validate the PlyI bundle at `base` and make it the loaded library. `cap`
// bounds it to its slot (0 = no cap). *out_ver gets content_version on success.
// A valid EMPTY bundle (header only, no records) is the wipe sentinel: it loads
// as present with zero icons. On failure the library is unloaded.
bool     iconlib_load_at(const uint8_t *base, uint32_t cap, uint16_t *out_ver);
void     iconlib_unload(void);
bool     iconlib_present(void);   // a valid bundle (possibly empty) is loaded
uint16_t iconlib_count(void);     // number of icon ids (0 when absent)

// Clear the 360-byte `frame` and draw icon `id` into it. False, with the frame
// untouched, for an unknown id or a glyph whose box or bitmap does not fit.
bool     iconlib_blit(uint16_t id, uint8_t *frame);

// ── cmd 42 pair list ─────────────────────────────────────────
// `bytes` bytes of `width`-bit values (base/map_codec.h), read as (pool slot, icon id)
// pairs. No count: the sender pads by repeating the last pair.
// `slot_ptr(slot)` returns the 360-byte pool buffer for a slot, or NULL.
// Returns ICONLIB_FILL_OK when every pair applied, else the index of the first pair
// that did not; pairs before it were applied, the rest were not.
#define ICONLIB_FILL_OK 0xFFu
uint8_t  iconlib_fill_pairs(const uint8_t *buf, uint8_t bytes, uint8_t width,
                            uint16_t n_slots, uint8_t *(*slot_ptr)(uint16_t slot));

// Whether the master may fill from its library while the slave draws the same report
// (cmd 42): only when the master has read the slave's versions since the link came up
// and they match its content_version (an id names a glyph only within one library
// build). Otherwise the master refuses at pair 0 and the host uploads bitmaps. A master
// with no library (version 0) refuses too.
bool iconlib_fill_allowed(uint16_t master_ver, bool slave_ver_known, uint16_t slave_ver);
