// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "config.h"
#include "lib/system/state.h"
#include "keys_com/mru.h"     // MRU_EMOJI_PACKED / MRU_CAP
// The ack values; a separate header so the contract is unit-tested without config.
#include "base/sync_ack.h"
#include "keys_com/poly_macro.h"

#include <stdint.h>
#include <stdbool.h>


// overlay_sync_t.segment bit 7: a raw pool-slot write (cmd 46, AI card). No display
// position is marked as having an overlay.
#define OVERLAY_SEG_RAW_SLOT 0x80u

typedef struct _overlay_sync_t {
    uint32_t crc32;
    uint16_t adj_idx;
    uint8_t segment;
    uint8_t overlay[BYTES_PER_SEGMENT];
} overlay_sync_t;

// `len` is COMPRESSED_START or COMPRESSED_MAX for an RLE fragment. With
// PRC_BRIDGE_FLAG it is a whole PRC image (cmd 41): compressed[] = top, left,
// height, width, then (len & 0x7F) - 4 payload bytes. Saves a transaction id.
#define PRC_BRIDGE_FLAG 0x80
// With PRC_BRIDGE_FLAG, in adj_idx: a strip of a picture for pool slot adj_idx & 0x3FFF
// (cmd 55, prc_strip_apply()). No display position is marked and nothing is drawn yet.
#define PRC_BRIDGE_STRIP       0x8000u
#define PRC_BRIDGE_STRIP_FIRST 0x4000u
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

// Bridged overlay-mapping report. `width`/`bytes` describe the packed stream: cmd 21
// is (10, HID_DATA_MAX), cmd 33 has the host's width over OVERLAY_MAP_W_BYTES.
// ⚠️ No count field (the sender repeats the last pair), so wrong values decode
// trailing junk as mappings.
// Flag in width: the payload is a cmd 42 icon fill (saves a split42 transaction id).
// The low bits are the value width.
#define OVERLAY_MAP_ICON_FILL 0x80u
// Flag in width: draw every pair dimmed. The master translates the host's
// OVERLAY_MAP_W_DIM (0x80, taken here by the icon fill).
#define OVERLAY_MAP_SYNC_DIM  0x40u

typedef struct _overlay_map_sync_t {
    uint32_t crc32;
    uint8_t  width;
    uint8_t  bytes;
    uint8_t  mapping[HID_DATA_MAX];
} overlay_map_sync_t;

// Emoji + language MRU recents, master->slave, when the lists change.
typedef struct _mru_sync_t {
    uint32_t crc32;
    uint8_t  emoji[MRU_EMOJI_PACKED];
    uint8_t  lang[MRU_CAP];      // low bytes of lang+1 (mru.c)
    uint8_t  lang_hi[MRU_CAP];   // high bytes (v51)
} mru_sync_t;
// Only these contiguous bytes are sent, not the struct's tail padding.
#define MRU_SYNC_BYTES (4u + MRU_EMOJI_PACKED + 2u * MRU_CAP)

void user_sync_poly_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);
// Starts an Eden replay the master requested. Main thread only: the handler runs on
// the split-protocol thread and must not touch the panels.
void split_sync_drain_anim_replay(void);
// Runs a bridged keymap reset. Main thread only: its EEPROM writes take far longer
// than a split handler may.
void split_sync_drain_keymap_reset(void);

void user_sync_latin_ex_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_lastkey_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_layer_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_compressed_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_roi_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Master: relays a host keymap write to the slave. False when the link is up and the
// slave did not ACK. Any unacknowledged write makes keymap_relay_tick() resend the
// stored keymap.
bool keymap_relay_report(const uint8_t *report, uint8_t report_len);
// Master, housekeeping: one frame of the stored keymap per call while a resend is
// pending.
void keymap_relay_tick(void);

void dynamic_keymap_set_buffer_poly(uint16_t offset, uint16_t size, const uint8_t *data);

// Capped to the host-writable layers: layers >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT
// stay read-only.
void dynamic_keymap_set_keycode_poly(uint8_t layer, uint8_t row, uint8_t column, uint16_t keycode);
void dynamic_keymap_reset_poly(void);
uint8_t dynamic_keymap_migrate_poly(uint16_t from, uint16_t to);
uint8_t dynamic_keymap_migrate_layers_poly(uint8_t first, uint8_t last, uint16_t from, uint16_t to);

// Private ops on the DYNAMIC KEYMAP transaction (op in commands[0]), to save
// split-transaction slots (see config.h). Clear of the VIA ids the handler matches
// (0x05, 0x06, 0x09, 0x13, 'P' 0x50) and below id_unhandled 0xFF.
#define POLY_KEYMAP_OP_MACRO_LABEL 0xB1
// Combos / tap dance (cmd 48): one [kind][index][10-byte record] per message, then a
// commit; the slave writes its flash in housekeeping.
#define POLY_KEYMAP_OP_COMBO_REC    0xB2
#define POLY_KEYMAP_OP_COMBO_COMMIT 0xB3
#define POLY_KEYMAP_OP_COMBO_CHECK  0xB4   // + uint32 LE: the master's record CRC; ACK when the slave's flash matches
// User language slots (cmd 51): [slot] then the op's fields. The slave writes flash
// in user_lang_tick() and refuses messages while that is pending.
#define POLY_KEYMAP_OP_ULANG_BEGIN  0xB5   // erase the slot's sector for a copy
#define POLY_KEYMAP_OP_ULANG_DATA   0xB6   // + offset (u16 BE), length, bytes of the slot image
#define POLY_KEYMAP_OP_ULANG_CHECK  0xB7   // + uint32 LE header CRC (0 when empty), filled byte; ACK when the slave's slot matches both
#define POLY_KEYMAP_OP_ULANG_CLEAR  0xB8   // erase the slot's sector; the slot is empty

// True only on a real ACK; callers keep it queued otherwise.
bool poly_macro_look_bridge(uint8_t id, const poly_macro_look_t *look);

void user_sync_dynamic_keymap_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_overlay_map_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

void user_sync_mru_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

#ifdef POLYKYBD_DOOM
// Doom slave lockstep mirror (doom/doom_mirror.h).
void user_sync_doom_mirror_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);
#endif

// The magic is the build date YYMMDD as 3 BCD bytes; a different build date resets
// the EEPROM data.
#ifndef POLY_EEPROM_MAGIC_ADDR
#    define POLY_EEPROM_MAGIC_ADDR (EECONFIG_SIZE)
#endif

#define POLY_EEPROM_LAYOUT_OPTIONS_ADDR (POLY_EEPROM_MAGIC_ADDR + 3)

// ⚠️ Changing this size after release invalidates the EEPROM.
#ifndef POLY_EEPROM_LAYOUT_OPTIONS_SIZE
#    define POLY_EEPROM_LAYOUT_OPTIONS_SIZE 1
#endif

// Dynamic keymaps start here when there is no custom config.
#define POLY_EEPROM_CUSTOM_CONFIG_ADDR (POLY_EEPROM_LAYOUT_OPTIONS_ADDR + POLY_EEPROM_LAYOUT_OPTIONS_SIZE)

#ifndef POLY_EEPROM_CUSTOM_CONFIG_SIZE
#    define POLY_EEPROM_CUSTOM_CONFIG_SIZE 0
#endif

#define POLY_EEPROM_CONFIG_END (POLY_EEPROM_CUSTOM_CONFIG_ADDR + POLY_EEPROM_CUSTOM_CONFIG_SIZE)
