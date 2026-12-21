// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The stage of an fw_staging stream (firmware image, font-pack bundle, doom WHX or
// pack) as one explicit state. FINALIZED ends a running erase. Pure
// (make test:polykybd_fw_stage).
// The FW-2 prompt is its own machine in fw_staging.c, and the commit, reboot and
// font-pack-reload requests are independent flags, not stages.
typedef enum {
    FW_STAGE_IDLE = 0,  // no stream
    FW_STAGE_ERASING,   // a deferred BEGIN is erasing the slot, one sector per pass
    FW_STAGE_RECEIVING, // the slot is erased; chunks are accepted until finalize
} fw_stage_t;

typedef enum {
    FW_EV_BEGIN_SYNC,     // fw_staging_begin_target(): erased synchronously, size valid
    FW_EV_BEGIN_DEFERRED, // fw_staging_begin_deferred_target(): size valid
    FW_EV_BEGIN_REFUSED,  // either BEGIN with a size of 0 or past the slot
    FW_EV_ERASE_DONE,     // fw_staging_process_deferred() erased the last sector
    FW_EV_FINALIZED,      // fw_staging_finalize*(): the stream is over, verdict aside
} fw_stage_event_t;

fw_stage_t fw_stage_next(fw_stage_t stage, fw_stage_event_t ev);

// Whether fw_staging_write_chunk() may write a chunk: only while a stream is open and
// its slot is erased (RECEIVING); not while erasing and not in IDLE (a chunk after a
// finalize would be programmed at a non-page-aligned offset). A finalize that cut the
// erase short also leaves IDLE (erase_cut_short only selects the refusal reason). Only
// the next BEGIN, which erases again, opens the slot.
bool fw_stage_accepts_chunk(fw_stage_t stage, bool erase_cut_short);

// What the slave answers a BEGIN for the image it already began (flash_stage_begin,
// split_fw_up.c). `written` is fw_staging_written(): chunks arrived since the last
// erase, or a finalize cut the erase short.
typedef enum {
    FW_BEGIN_RETRY_BUSY = 0, // the erase is running: answer "not yet"
    FW_BEGIN_RETRY_RESTART,  // BEGIN again: the slot holds data, or no stream is open
    FW_BEGIN_RETRY_READY,    // the slot is erased and the stream is open: chunks may come
} fw_begin_retry_t;

// IDLE restarts also with a clean slot. A COMMIT that arrived after the erase and
// before the first chunk ended the stream and wrote nothing; "ready" would then send
// the master's chunks to a stage that refuses every one of them (no-stream).
fw_begin_retry_t fw_stage_begin_retry(fw_stage_t stage, bool written);

// Why fw_staging_write_chunk() refused the most recent chunk. The slave has no
// console, so its uprintf of the reason is lost; this code reaches the master in
// the STATUS reply (fw_staging_status_t.last_chunk_refusal) instead.
typedef enum {
    FW_CHUNK_REFUSAL_NONE = 0,     // written, or never reached the stager (see last_chunk_ack)
    FW_CHUNK_REFUSAL_NOT_INITIALIZED,
    FW_CHUNK_REFUSAL_ERASE_CUT_SHORT,
    FW_CHUNK_REFUSAL_ERASE_PENDING,
    FW_CHUNK_REFUSAL_OFFSET_MISMATCH, // ahead of the cursor: an earlier chunk is missing
    FW_CHUNK_REFUSAL_PAST_END,
    FW_CHUNK_REFUSAL_NO_STREAM,       // no BEGIN since boot or since the last finalize
} fw_chunk_refusal_t;

// Short name for the console line; "unknown" for a value this build does not know.
const char *fw_chunk_refusal_name(uint8_t refusal);
