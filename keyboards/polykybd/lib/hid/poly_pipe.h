// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright 2026 PolyKybd
//
// The bulk pipe: a CDC-ACM (VIRTSER_ENABLE) channel next to raw HID for large
// transfers. Its BULK endpoints take 64-byte packets back to back instead of one
// HID report per 1 ms frame. Raw HID stays the control channel; the pipe carries
// the measurement commands and the firmware-update chunks.
// See docs/protocol/bulk-pipe.md.
//
// Frame (both directions):
//   'P' 'B'  cmd  len_lo len_hi  payload[len]  crc_lo .. crc_hi
// crc32 (zlib.crc32) over cmd, len_lo, len_hi and the payload. A reply has
// cmd | 0x80. A bad-CRC frame is counted and dropped, never answered. Bytes
// outside a frame (ModemManager probes, noise) are counted as resync and dropped.
#pragma once

#include <stdint.h>
#include <stdbool.h>

// 1: PING, SINK, STAT, RESET, ECHO. 2: FW_CHUNK. The host gates each command on
// the version PING reports; the HID PROTOCOL_VERSION does not cover the pipe.
#define POLY_PIPE_PROTOCOL 2
#define POLY_PIPE_MAX_PAYLOAD 512 // buffered commands (ECHO, FW_CHUNK); SINK streams any length
// poly_pipe_task() drops a frame whose bytes stop for this long (host closed the
// port mid-frame). A frame's bytes normally arrive within milliseconds.
#define POLY_PIPE_FRAME_IDLE_MS 1000

enum poly_pipe_cmd {
    POLY_PIPE_PING     = 0x01, // -> proto u8, max_payload u16, epsize u8, out_capacity u8, FW_VERSION
    POLY_PIPE_SINK     = 0x02, // payload discarded, counted and CRC-chained; no reply
    POLY_PIPE_STAT     = 0x03, // -> counters (poly_pipe_stats_t, little endian)
    POLY_PIPE_RESET    = 0x04, // zero the counters; -> empty ack
    POLY_PIPE_ECHO     = 0x05, // -> the payload (<= POLY_PIPE_MAX_PAYLOAD)
    POLY_PIPE_FW_CHUNK = 0x10, // offset u32, data[1..FW_UP_RELAY_CHUNK_MAX] -> status u8 ('.'/'!'), resume u32
    POLY_PIPE_REPLY    = 0x80,
};

// FW_CHUNK: the firmware-update CHUNK step on the pipe (BEGIN, SIGNATURE, COMMIT,
// APPLY stay on raw HID). The master relays the chunk to the slave, then writes it
// (fw_up_xfer_block). Resume offset: the master's cursor on '.', the lower of both
// halves' cursors on '!'.
// ⚠️ virtser_task() drains the whole OUT queue in one pass, so the host must pace
// by the replies (a window of a few frames), or the main loop stays in it.
#define POLY_PIPE_FW_CHUNK_REPLY_LEN 5

typedef struct {
    uint32_t sink_bytes;   // SINK payload bytes since RESET
    uint32_t frames_ok;    // frames whose CRC matched (every command)
    uint32_t frames_bad;   // CRC mismatch, or a buffered frame over MAX_PAYLOAD
    uint32_t resync_bytes; // bytes dropped while hunting for the magic
    uint32_t sink_crc;     // crc32 chained over every SINK payload byte
    uint32_t first_ms;     // timer at the first SINK byte after RESET
    uint32_t last_ms;      // timer at the end of the last good SINK frame
} poly_pipe_stats_t;

#ifdef POLYKYBD_BULK_PIPE
const poly_pipe_stats_t *poly_pipe_stats(void);
// From housekeeping: drops a frame whose bytes stopped (POLY_PIPE_FRAME_IDLE_MS).
void poly_pipe_task(void);
#endif
