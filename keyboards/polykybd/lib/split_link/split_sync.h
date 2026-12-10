// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "config.h"
#include "lib/system/state.h"
#include "keys_com/mru.h"     // MRU_EMOJI_PACKED / MRU_CAP used by mru_sync_t below
// The ack vocabulary (SYNC_ACK / SYNC_ACK_SIG / SYNC_CRC32_ERR /
// SYNC_NACK_REFUSED, poly_sync_reply_t, sync_succeeded) lives in its own
// dependency-free header so the contract can be unit-tested without the keyboard
// config this file needs for the structs below. Re-exported here, so every
// existing `#include "split_sync.h"` consumer is unaffected.
#include "base/sync_ack.h"
// poly_macro_look_t crosses this link, so the declaration below needs the type. It is
// a plain POD header (stdint/stdbool + config.h), so this costs nothing.
#include "keys_com/poly_macro.h"

#include <stdint.h>
#include <stdbool.h>


// overlay_sync_t.segment bit 7: a raw pool-slot write (cmd 46, an AI card, ai_mode.c).
// adj_idx is the pool slot as always, but no display position is marked as having an
// overlay: the card is drawn by AI mode, not by the app's mapping.
#define OVERLAY_SEG_RAW_SLOT 0x80u

typedef struct _overlay_sync_t {
    uint32_t crc32;
    uint16_t adj_idx;
    uint8_t segment;
    uint8_t overlay[BYTES_PER_SEGMENT];
} overlay_sync_t;

// `len` is COMPRESSED_START or COMPRESSED_MAX for an RLE fragment. With
// PRC_BRIDGE_FLAG set it is instead a whole PRC-coded image (cmd 41):
// compressed[] = top, left, height, width, then (len & 0x7F) - 4 payload bytes.
// The flag keeps cmd 41 off a transaction id of its own.
#define PRC_BRIDGE_FLAG 0x80
typedef struct _compressed_overlay_sync_t {
    uint32_t crc32;
    uint16_t adj_idx;
    uint8_t len;
    uint8_t compressed[COMPRESSED_MAX];
} compressed_overlay_sync_t;
_Static_assert(COMPRESSED_MAX < PRC_BRIDGE_FLAG, "an RLE fragment length would read as a PRC record");

typedef struct _roi_overlay_sync_t {
    uint32_t crc32;
    uint16_t adj_idx;
    uint8_t data[ROI_MAX];
    uint8_t msg_idx;
} roi_overlay_sync_t;

typedef struct _dynamic_keymap_sync_t {
    uint32_t crc32;
    uint8_t  commands[RAW_EPSIZE];
} dynamic_keymap_sync_t;

// A bridged overlay-mapping report. `width`/`bytes` describe the packed stream so
// the slave decodes it exactly as the master did — they differ per source: cmd 21
// is always (10, HID_DATA_MAX) while cmd 33 carries the host's chosen width over
// OVERLAY_MAP_W_BYTES. There is no count field (the sender fills every value by
// repeating the last pair), so getting these two wrong decodes trailing junk as
// real mappings.
// Flag in overlay_map_sync_t.width: the payload is a cmd 42 icon FILL, not a
// mapping chunk (protocol v20). It rides this transaction id for the same reason
// PRC rides the compressed one: a new id would cost the split42 transaction
// budget. The low bits are the value width; a real mapping width never sets it.
#define OVERLAY_MAP_ICON_FILL 0x80u
// Flag in overlay_map_sync_t.width (protocol v23): every pair in this chunk is drawn
// dimmed. The host's own bit for it is OVERLAY_MAP_W_DIM (0x80), which this
// transaction already uses for the icon fill, so the master translates it.
#define OVERLAY_MAP_SYNC_DIM  0x40u

typedef struct _overlay_map_sync_t {
    uint32_t crc32;
    uint8_t  width;
    uint8_t  bytes;
    uint8_t  mapping[HID_DATA_MAX];
} overlay_map_sync_t;

// Emoji + language MRU recents, pushed master->slave so both halves render the
// top row identically. Sent only when the lists change (mru_sync_pending()).
typedef struct _mru_sync_t {
    uint32_t crc32;
    uint8_t  emoji[MRU_EMOJI_PACKED];
    uint8_t  lang[MRU_CAP];
} mru_sync_t;
// crc + packed emoji + lang are contiguous (no padding before `lang`); only these
// bytes are transmitted, so the uint32 crc's tail padding never goes on the wire.
#define MRU_SYNC_BYTES (4u + MRU_EMOJI_PACKED + MRU_CAP)

// Handles incoming poly_sync data for the bridge with CRC32 validation.
void user_sync_poly_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);
// Start an Eden replay the master requested over the link. Main thread only
// (housekeeping): the handler above runs on the split-protocol thread and must not
// touch the panels.
void split_sync_drain_anim_replay(void);
// Run a keymap reset the master bridged over. Main thread only (housekeeping): the
// reset's EEPROM writes take far longer than the split handler may.
void split_sync_drain_keymap_reset(void);

// Handles incoming latin_sync data with CRC32 validation, saves to EEPROM and refreshes display.
void user_sync_latin_ex_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles incoming last key data on bridge with CRC32 validation, updates both local and global state.
void user_sync_lastkey_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles incoming layer data on bridge with CRC32 validation.
void user_sync_layer_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles incoming overlay segment data on bridge with CRC32 validation, marks as used when complete.
void user_sync_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles compressed overlay data on bridge with CRC32 validation, decompresses using core1 or local decompression.
void user_sync_compressed_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_roi_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Master: relay a keymap write the host sent (the report's first `report_len` bytes)
// to the slave. Returns what the host may be told: false when the split link is up
// and the slave did not acknowledge the write. A write that was not acknowledged
// (also with the link down) makes keymap_relay_tick() resend the stored keymap.
bool keymap_relay_report(const uint8_t *report, uint8_t report_len);
// Master, housekeeping: sends one frame of the stored keymap per call until the
// slave has all of it. Returns at once when no resend is pending.
void keymap_relay_tick(void);

void dynamic_keymap_set_buffer_poly(uint16_t offset, uint16_t size, const uint8_t *data);

// Single-keycode write capped to the host-writable layers (same bound as
// dynamic_keymap_set_buffer_poly) so the function layers (language, emoji, …) at
// indices >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT stay read-only.
void dynamic_keymap_set_keycode_poly(uint8_t layer, uint8_t row, uint8_t column, uint16_t keycode);
void dynamic_keymap_reset_poly(void);
uint8_t dynamic_keymap_migrate_poly(uint16_t from, uint16_t to);
uint8_t dynamic_keymap_migrate_layers_poly(uint8_t first, uint8_t last, uint16_t from, uint16_t to);

// Macro labels ride the DYNAMIC KEYMAP transaction rather than spending one of the 32
// split-transaction slots (config.h explains how close to the cap that table is). That
// handler is already op-dispatched on commands[0], so a private op costs nothing --
// this is the same multiplexing the MRU snapshots and the doom mirror do on
// USER_SYNC_OVERLAY_MAP_DATA.
//
// The value sits well clear of every VIA id the handler already matches
// (id_dynamic_keymap_set_keycode 0x05, _reset 0x06, id_custom_save 0x09,
// _set_buffer 0x13, plus the private 'P' 0x50) and below id_unhandled 0xFF.
#define POLY_KEYMAP_OP_MACRO_LABEL 0xB1
// Runtime combos / tap dance (cmd 48, poly_combos.c): one record per message
// ([kind][index][10-byte record]), then a commit that makes the slave write its own
// flash sector in housekeeping.
#define POLY_KEYMAP_OP_COMBO_REC    0xB2
#define POLY_KEYMAP_OP_COMBO_COMMIT 0xB3
#define POLY_KEYMAP_OP_COMBO_CHECK  0xB4   // + uint32 LE: the master's record CRC; ACK when the slave's flash matches
// User language slots (cmd 51, keys_com/user_lang.c): [slot] then the op's fields.
// The slave stores each message and writes its flash in housekeeping
// (user_lang_tick()); it refuses messages while that work is pending.
#define POLY_KEYMAP_OP_ULANG_BEGIN  0xB5   // erase the slot's sector for a copy
#define POLY_KEYMAP_OP_ULANG_DATA   0xB6   // + offset (u16 BE), length, bytes of the slot image
#define POLY_KEYMAP_OP_ULANG_CHECK  0xB7   // + uint32 LE header CRC (0 when empty), filled byte; ACK when the slave's slot matches both
#define POLY_KEYMAP_OP_ULANG_CLEAR  0xB8   // erase the slot's sector; the slot is empty

// Push one macro's whole look to the slave. Returns true only on a real ACK -- callers
// use that to decide whether to keep it queued.
bool poly_macro_look_bridge(uint8_t id, const poly_macro_look_t *look);

void user_sync_dynamic_keymap_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles incoming overlay mapping data on bridge with CRC32 validation.
void user_sync_overlay_map_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Handles incoming MRU (emoji + language recents) data on bridge with CRC32 validation.
void user_sync_mru_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

#ifdef POLYKYBD_DOOM
// Doom slave lockstep mirror: ticcmd stream + START/BREAK control messages
// into the game arena's mailbox (doom/doom_mirror.h).
void user_sync_doom_mirror_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);
#endif

// Keyboard level code can change where the dynamic keymap stores the magic.
// The magic is the build date YYMMDD encoded as BCD in 3 bytes,
// thus installing firmware built on a different date to the one
// already installed can be detected and the EEPROM data is reset.
// The only reason this is important is in case EEPROM usage changes
// and the EEPROM was not explicitly reset by bootmagic lite.
#ifndef POLY_EEPROM_MAGIC_ADDR
#    define POLY_EEPROM_MAGIC_ADDR (EECONFIG_SIZE)
#endif

#define POLY_EEPROM_LAYOUT_OPTIONS_ADDR (POLY_EEPROM_MAGIC_ADDR + 3)

// Changing the layout options size after release will invalidate EEPROM,
// but this is something that should be set correctly on initial implementation.
// 1 byte is enough for most uses (i.e. 8 binary states, or 6 binary + 1 ternary/quaternary )
#ifndef POLY_EEPROM_LAYOUT_OPTIONS_SIZE
#    define POLY_EEPROM_LAYOUT_OPTIONS_SIZE 1
#endif

// The end of the EEPROM memory used by the dynamic keymap
// By default, dynamic keymaps will start at this if there is no
// custom config
#define POLY_EEPROM_CUSTOM_CONFIG_ADDR (POLY_EEPROM_LAYOUT_OPTIONS_ADDR + POLY_EEPROM_LAYOUT_OPTIONS_SIZE)

#ifndef POLY_EEPROM_CUSTOM_CONFIG_SIZE
#    define POLY_EEPROM_CUSTOM_CONFIG_SIZE 0
#endif

#define POLY_EEPROM_CONFIG_END (POLY_EEPROM_CUSTOM_CONFIG_ADDR + POLY_EEPROM_CUSTOM_CONFIG_SIZE)
