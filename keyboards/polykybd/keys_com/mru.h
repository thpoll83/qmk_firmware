// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "base/lang_num.h"

// ── Most-Recently-Used lists for the emoji and language selection layers ──────
//
// Both the emoji layer (_EMJ) and the language layer (_LL) share a unified top
// row that shows the user's most-recently-selected items:
//   * emoji recents store Unicode codepoints
//   * language recents store LANG_* enum indices
//
// The lists live in RAM, are synced master->slave (both halves render the top
// row), and are persisted to EEPROM only on a power-suspension event (and on an
// explicit host save command) — and only when they actually changed since the
// last save (the `dirty` flag), to avoid pointless flash wear.

// The emoji recents are stored as a compact code rather than the raw 32-bit
// codepoint: 4 bits select the emoji category (tab) and 10 bits index the glyph
// within that category (EMJ_CATEGORIES[cat].codepoints[offset]). The emoji layer
// owns the pack/unpack; mru.c stores the 14-bit code in a uint16 at runtime and
// bit-packs it for EEPROM / split-sync. Safe because the EEPROM is reset on every
// firmware update (build-date magic + EECONFIG size), so a stored code is always
// interpreted against the same table layout that produced it.
//
// 10-bit offset caps a category at 1024 glyphs (largest today is ~300).

#define MRU_CAP          12u    // visible MRU slots per layer (top row minus 2 ends)
#define MRU_EMOJI_EMPTY  0x3FFFu  // 14-bit all-ones (cat 15) — never a valid code
#define MRU_LANG_EMPTY   LANG_NONE   // mru_lang_get(); stored as the byte LANG_BYTE_NONE

// Emoji codes serialise to 14 bits each; languages stay one byte.
#define MRU_EMOJI_BITS    14u
#define MRU_EMOJI_PACKED  ((MRU_CAP * MRU_EMOJI_BITS + 7u) / 8u)   // 21 bytes

// Clears both lists (RAM only). Call once at init.
void mru_init(void);

// ── Emoji recents (14-bit category|offset codes, held in a uint16) ───────────
// Insert `code` at the front, de-duplicating (moves an existing entry to front)
// and evicting the oldest when full. No-op for code == MRU_EMOJI_EMPTY.
void     mru_emoji_push(uint16_t code);
// Code at MRU position `pos` (0 == most recent), or MRU_EMOJI_EMPTY if empty.
uint16_t mru_emoji_get(uint8_t pos);
void     mru_emoji_clear(void);
// Replace the whole emoji list (used by the layer's "Preset" key).
void     mru_emoji_set_all(const uint16_t codes[MRU_CAP]);

// ── Language recents (language numbers, base/lang_num.h) ─────────────────────
// Stored in the byte form, so a language with no byte form (a built-in at 252 or
// above) is not pushed.
void        mru_lang_push(poly_lang_t lang);
void        mru_lang_remove(poly_lang_t lang);
poly_lang_t mru_lang_get(uint8_t pos);   // MRU_LANG_EMPTY if empty
void     mru_lang_clear(void);
void     mru_lang_preset(void);

// ── Persistence (EEPROM is written by state.c) ───────────────────────────────
// True when the lists differ from what was last loaded/saved to EEPROM.
bool            mru_dirty(void);
void            mru_clear_dirty(void);
// Bit-pack the emoji recents into MRU_EMOJI_PACKED bytes (for EEPROM / sync).
void            mru_emoji_pack(uint8_t out[MRU_EMOJI_PACKED]);
// Serialise the language recents (one byte per slot, 0 == empty) for EEPROM/sync.
void            mru_lang_pack(uint8_t out[MRU_CAP]);
// Replace the lists from a stored blob (clears dirty, schedules a slave resync).
void            mru_load(const uint8_t emoji_packed[MRU_EMOJI_PACKED], const uint8_t lang[MRU_CAP]);

// ── Split sync (master pushes to slave) ──────────────────────────────────────
bool mru_sync_pending(void);
void mru_clear_sync_pending(void);
// Slave applies an incoming snapshot. Marks the lists dirty (the slave persists
// its own EEPROM copy on suspend) but not sync_pending (only the master pushes).
void mru_apply_sync(const uint8_t emoji_packed[MRU_EMOJI_PACKED], const uint8_t lang[MRU_CAP]);
