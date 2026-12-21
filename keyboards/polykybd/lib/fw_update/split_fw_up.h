// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "lib/split_link/split_sync.h"
#include "lib/drivers/fw_staging.h"
#include "fonts/generated/fontpack_layout.h"   // FONTPACK_BUNDLE_COUNT

#include <stdint.h>

// Firmware / font-pack update: split-link transactions (master -> slave).

#define FW_UP_VERSION_LEN 16

// One transaction, USER_SYNC_FLASH_STAGE, for the whole stream (QMK caps the table at
// 32); an `op` word after the CRC32 selects the step. ⚠️ `op` is a uint32_t so the
// u32 fields stay 4-byte aligned: the Cortex-M0+ has no unaligned word access.
enum flash_stage_op {
    FLASH_STAGE_BEGIN  = 0,  // size/crc, starts the deferred erase
    FLASH_STAGE_CHUNK  = 1,  // 1..FW_UP_RELAY_CHUNK_MAX bytes
    FLASH_STAGE_COMMIT = 2,  // verify staged CRC + finalize (no reboot)
    FLASH_STAGE_STATUS = 3,  // read-only: fw_staging counters
    FLASH_STAGE_VERSIONS = 4, // read-only: per-bundle content_version
    FLASH_STAGE_HW_UID = 5,   // read-only: flash unique ID (cmd 50)
};

// `target` (fw_target_t) selects the flash region and finalize; 0 = FIRMWARE.
// CHUNK and COMMIT have no target: the slave keeps the one from BEGIN.
typedef struct _fw_up_begin_sync_t {
    uint32_t crc32;
    uint32_t op;         // = FLASH_STAGE_BEGIN
    uint32_t image_size;
    uint32_t image_crc;
    uint8_t  target;
    uint8_t  bundle;   // FONTPACK target: which bundle slot (fontpack_slot()); 0 for FIRMWARE
} fw_up_begin_sync_t;

// Sent as FW_UP_CHUNK_HDR + len bytes: a 56-byte HID chunk is a 72-byte transaction,
// a 236-byte pipe chunk the full 252 (RPC_M2S_BUFFER_SIZE). The CRC covers op,
// offset, len and the sent data only. `len` is a uint32_t to keep `data` aligned.
#define FW_UP_CHUNK_HDR 16
typedef struct _fw_up_chunk_sync_t {
    uint32_t crc32;
    uint32_t op;         // = FLASH_STAGE_CHUNK
    uint32_t offset;
    uint32_t len;        // data bytes in this message
    uint8_t  data[FW_UP_RELAY_CHUNK_MAX];
} fw_up_chunk_sync_t;
static_assert(sizeof(fw_up_chunk_sync_t) == FW_UP_CHUNK_HDR + FW_UP_RELAY_CHUNK_MAX,
              "fw_up_chunk_sync_t header is not 16 bytes");
static_assert(sizeof(fw_up_chunk_sync_t) <= RPC_M2S_BUFFER_SIZE,
              "fw_up_chunk_sync_t exceeds RPC_M2S_BUFFER_SIZE: the relay would be silently rejected");
static_assert(sizeof(fw_up_chunk_sync_t) <= 255,
              "QMK's RPC length is a uint8_t: a 256-byte message cannot be sent");
static_assert(FW_UP_CHUNK_SIZE <= FW_UP_RELAY_CHUNK_MAX, "the HID chunk must fit one relay message");

typedef struct _fw_up_commit_sync_t {
    uint32_t crc32;
    uint32_t op;         // = FLASH_STAGE_COMMIT
} fw_up_commit_sync_t;

// Identity-bound chunk ACK. next_offset is the slave's cursor after this RPC; the
// master accepts the chunk only when ack == SYNC_ACK and next_offset > offset. A
// stale reply (next_offset == offset) is rejected; a duplicate re-send passes.
// A bare ACK let the two cursors drift apart.
typedef struct _fw_up_chunk_reply_t {
    uint8_t  ack;
    uint8_t  _pad[3];
    uint32_t next_offset;
} fw_up_chunk_reply_t;

// Diagnostic: the slave's fw_staging counters, to tell "chunk never received" from
// "received and rejected".
typedef struct _fw_up_status_request_t {
    uint32_t crc32;
    uint32_t op;          // = FLASH_STAGE_STATUS
    uint32_t dummy;
} fw_up_status_request_t;

typedef struct _fw_up_status_reply_t {
    uint32_t            crc32;
    fw_staging_status_t status;
} fw_up_status_reply_t;

// ⚠️ transaction_rpc_exec returns false without sending for a reply larger than
// RPC_S2M_BUFFER_SIZE, with nothing in the log.
static_assert(sizeof(fw_up_status_reply_t) <= RPC_S2M_BUFFER_SIZE,
              "fw_up_status_reply_t exceeds RPC_S2M_BUFFER_SIZE — the STATUS probe would silently stop answering");

// The slave's bundle versions. GET_ID's 'V' block combines both halves
// (fw_up_combined_bundle_version), so a half that missed a flash reads as behind and
// the host flashes it again. Same request as STATUS. The count makes a zeroed reply
// from an older slave fail.
typedef struct _fw_up_versions_reply_t {
    uint32_t crc32;                          // CRC over count + ver[]
    uint16_t count;                          // == FONTPACK_BUNDLE_COUNT
    uint16_t ver[FONTPACK_BUNDLE_COUNT];     // content_version per bundle, 0 if absent
} fw_up_versions_reply_t;

static_assert(sizeof(fw_up_versions_reply_t) <= RPC_S2M_BUFFER_SIZE,
              "fw_up_versions_reply_t exceeds RPC_S2M_BUFFER_SIZE -- the VERSIONS probe would silently stop answering");

// The slave's flash unique ID (cmd 50). Same request as STATUS. The magic makes a
// zeroed reply from an older slave fail (its CRC would be 0 too).
#define FW_UP_HW_UID_MAGIC 0x55494430u   // "0DIU"
typedef struct _fw_up_hw_uid_reply_t {
    uint32_t crc32;
    uint32_t magic;      // == FW_UP_HW_UID_MAGIC
    uint8_t  valid;
    uint8_t  _pad[3];
    uint8_t  uid[8];     // POLY_HW_UID_LEN, zero when !valid
} fw_up_hw_uid_reply_t;

static_assert(sizeof(fw_up_hw_uid_reply_t) <= RPC_S2M_BUFFER_SIZE,
              "fw_up_hw_uid_reply_t exceeds RPC_S2M_BUFFER_SIZE -- the HW_UID probe would silently stop answering");

// Master: true and uid filled only for a valid reply (magic, CRC, valid).
bool fw_up_query_slave_hw_uid(uint8_t uid[8]);

// Master, housekeeping: re-reads the slave's versions until it answers (at boot and
// after each COMMIT); a change calls poly_state_touch(). Until then the master
// reports its own versions.
void     fw_up_slave_versions_tick(void);
void     fw_up_note_slave_bundle(uint8_t bundle, uint16_t version);
// After a COMMIT with unknown effect on the slave: re-read after its deferred
// reload. Until then GET_ID reports the bundle as behind and the cmd 42 guard
// treats the slave as unknown.
void     fw_up_slave_versions_invalidate(uint8_t bundle);
uint16_t fw_up_reported_bundle_version(uint8_t bundle);
// False (*ver 0) until read from the slave since link-up and the last COMMIT. Never
// returns a version a COMMIT recorded before the confirming read.
bool     fw_up_slave_bundle_version(uint8_t bundle, uint16_t *ver);

// USER_SYNC_RESET: every "restart the other half" action; the magic guards against
// a stray transaction.
//   RESET_ACTION_APPLY  — install the staged image, then reboot (NACK without a
//                         valid staged image).
//   RESET_ACTION_REBOOT — reboot only (QK_REBOOT). With set_handedness != 0 the
//                         slave first stores `is_left` (hid_cmd_25).
#define POLY_RESET_MAGIC 0xB007B007u

enum reset_action {
    RESET_ACTION_APPLY  = 0,  // install the staged image, then reboot
    RESET_ACTION_REBOOT = 1,
};

typedef struct _poly_reset_sync_t {
    uint32_t crc32;          // [0..3] filled in by send_to_bridge()
    uint32_t magic;          // [4..7] POLY_RESET_MAGIC
    uint8_t  action;         // [8]    enum reset_action
    uint8_t  set_handedness; // [9]    reboot only: 1 = store `is_left` first
    uint8_t  is_left;        // [10]   1 = left
} poly_reset_sync_t;

// Master: relays one chunk with retries. `log_tag` non-NULL logs each retry. True on
// slave ACK.
bool fw_up_relay_chunk_to_slave(uint32_t offset, const uint8_t *chunk_data, uint32_t len, const char *log_tag);

// One block from any channel (HID chunk commands, bulk pipe). Slave first, then the
// master, so a failed relay keeps both cursors together. `*resume`: the master's
// cursor on success, else the lower of both. `*relay_ok` is optional. True when
// both halves stored it.
bool fw_up_xfer_block(uint32_t offset, const uint8_t *data, uint32_t len, uint32_t *resume, bool *relay_ok);

// Slave dispatcher for USER_SYNC_FLASH_STAGE, by `op`.
void user_sync_flash_stage_handler  (uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// Master steps shared by the firmware update (0x40..0x42) and the font-pack / DOOM
// transfer (0x50..0x52). The COMMIT status bytes differ ('. ? S !' vs '. R L').

// The image the last BEGIN started, so re-polls do not restart the erase.
typedef struct {
    uint32_t size;
    uint32_t crc;
    uint8_t  bundle;
} fw_up_xfer_key_t;
#define FW_UP_XFER_KEY_NONE {0u, 0u, 0xFFu}

typedef struct {
    bool    new_image;
    uint8_t slave_ack;   // SYNC_GIVEUP when not asked
    bool    slave_ok;    // slave_ack == SYNC_ACK (ACK_SIG means "keep polling")
    bool    master_done; // the master's deferred erase has finished
} fw_up_xfer_begin_t;

// One BEGIN poll. A new valid image: poly_prepare_for_flash(), start both erases.
// Then asks the slave once. Returns '!' rejected, '.' both ready, '~' re-poll.
char fw_up_xfer_begin(fw_up_begin_sync_t *msg, bool master_ok, fw_up_xfer_key_t *last,
                      fw_up_xfer_begin_t *out);

// One CHUNK (data[2..5] offset, data[6..] FW_UP_CHUNK_SIZE bytes) via
// fw_up_xfer_block(). Rewrites `data` as "P<cmd>." or "P<cmd>!"; a NACK has the
// resume offset at data[3..6]. True on ACK.
bool fw_up_xfer_chunk(uint8_t *data, uint8_t length, uint8_t cmd, const char *tag, bool *relay_ok);

// Finalizes the slave's copy (10 retries).
uint8_t fw_up_xfer_commit_slave(void);

bool fw_up_query_slave_status(fw_staging_status_t *out);
// One console line, also for a bad CRC (marked). True and `out` (may be NULL)
// filled when valid.
bool fw_up_log_slave_status(const char *tag, fw_staging_status_t *out);
// True when a non-ACK COMMIT means the slave refused (re-flash), not a lost answer
// (retry).
bool fw_up_slave_refused_commit(uint8_t slave_ack, const char *tag);
void user_sync_reset_handler        (uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data);

// ⚠️ Every reboot handoff uses this: a lost reset frame lets the master reboot alone
// and hang on the boot splash. 20 retries, then one more round. Safe to repeat (the
// slave only arms a deferred action). Fills msg->crc32. Worst case ~1 s.
uint8_t fw_up_send_slave_reset(poly_reset_sync_t *msg);
