// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Not quantum.h: standalone, so the COMMIT status contract is unit-tested without the
// keyboard config.
#include <stdint.h>
#include <stdbool.h>

#define CMD_FONTPACK_BEGIN   0x50  // data[2..5]=pack_size, data[6..9]=pack_crc32 (whole pack)
#define CMD_FONTPACK_CHUNK   0x51  // data[2..5]=offset, data[6..61]=FW_UP_CHUNK_SIZE bytes
#define CMD_FONTPACK_COMMIT  0x52  // verify CRC from flash + reload (no reboot); reply[3..4]=content_version

// COMMIT reply status (reply[2]). A link failure and a data failure need different
// host responses (see CMD_FONTPACK_COMMIT in hid_fontpack.c).
#define FONTPACK_COMMIT_OK        '.'  // both halves FINALIZED (see the reload note below)
#define FONTPACK_COMMIT_REJECTED  'R'  // master finalize refused the image (staged CRC / invalid PlyF)
#define FONTPACK_COMMIT_NO_SLAVE  'L'  // master committed (reply[3..4] valid), slave did not ACK — retry COMMIT
// reply[3..4] = the slot's content_version when the master's copy is live ('.', 'L').
// ⚠️ Font bundles only: DOOMWAD/DOOMPACK leave them 0.
// ⚠️ '.' means both halves finalized, not that the slave rebuilt its font table: the
// ~50 ms reload is deferred to housekeeping, because heavy work inside the split
// transaction overran its window. The slave ACKs on the transport CRC, so the
// deferred reload cannot fail.
// ⚠️ The host treats 'L' as "other half unverified" and re-flashes the bundle.
// Older hosts read any non-'.' as failure; older firmware answers '!'. No
// PROTOCOL_VERSION bump needed.
// Pure, so the contract is tested here too (base/tests/fw_up_verdict_tests.cpp).
// slave_refused is only meaningful when master_ok && !slave_ok; else false.
// A master rejection outranks everything.
static inline uint8_t fontpack_commit_status(bool master_ok, bool slave_ok, bool slave_refused) {
    if (master_ok && slave_ok)      return FONTPACK_COMMIT_OK;
    if (!master_ok || slave_refused) return FONTPACK_COMMIT_REJECTED;
    return FONTPACK_COMMIT_NO_SLAVE;
}

#define CMD_FONTPACK_STATUS  0x53  // reply: [3]=present [4]=abi [5..6]=content_version [7..8]=font_count

// Handles commands 0x50–0x53 from raw_hid_receive(). True = handled, response sent.
bool hid_fontpack_receive(uint8_t *data, uint8_t length);
