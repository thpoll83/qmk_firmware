// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "base/lang_num.h"

// ── Most-Recently-Used lists for the emoji and language selection layers ──────
// Emoji recents store codepoint codes, language recents LANG_* indices. Kept in RAM,
// synced master->slave, and saved to EEPROM only on suspend (or a host save) when dirty.

// Emoji recents are a 14-bit code: 4 bits category (tab), 10 bits index into
// EMJ_CATEGORIES[cat].codepoints (max 1024 per category). The emoji layer packs and
// unpacks; mru.c bit-packs it for EEPROM and split sync.
// ⚠️ A stored code is decoded against the current category tables, so reordering a
// category changes what saved recents show.

#define MRU_CAP          12u    // visible MRU slots per layer (top row minus 2 ends)
#define MRU_EMOJI_EMPTY  0x3FFFu  // 14-bit all-ones (cat 15) — never a valid code
#define MRU_LANG_EMPTY   LANG_NONE   // mru_lang_get(); stored as 0 (lang+1 convention)

// Emoji codes serialise to 14 bits each; languages to two bytes (v51), kept as a low
// and a high array so the low bytes stay where a board before v51 stored them.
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
void            mru_lang_pack(uint8_t lo[MRU_CAP], uint8_t hi[MRU_CAP]);
// Replace the lists from a stored blob (clears dirty, schedules a slave resync).
// lang_hi NULL: lang_lo is the byte form of a board before v51.
void            mru_load(const uint8_t emoji_packed[MRU_EMOJI_PACKED], const uint8_t lang_lo[MRU_CAP],
                         const uint8_t lang_hi[MRU_CAP]);

// ── Split sync (master pushes to slave) ──────────────────────────────────────
bool mru_sync_pending(void);
void mru_clear_sync_pending(void);
// Slave applies an incoming snapshot. Marks the lists dirty (the slave persists
// its own EEPROM copy on suspend) but not sync_pending (only the master pushes).
void mru_apply_sync(const uint8_t emoji_packed[MRU_EMOJI_PACKED], const uint8_t lang_lo[MRU_CAP],
                    const uint8_t lang_hi[MRU_CAP]);
