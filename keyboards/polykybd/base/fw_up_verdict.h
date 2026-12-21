// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// Pure decision layer for the flash-staging COMMIT outcome: does a failed COMMIT mean
// "the data is bad" or "the answer got lost"? No RPC, logging or globals, so it is
// unit-tested; split_fw_up.c does the I/O and calls in for the verdict.
// Depends on sync_ack.h + fw_staging.h (both dependency-free) and crc32_1byte.

#include <stdint.h>
#include <stdbool.h>

#include "sync_ack.h"
#include "lib/drivers/fw_staging.h"

// Why a COMMIT that did not come back SYNC_ACK failed. The two need OPPOSITE
// responses, which is the whole reason this distinction exists: re-flashing a
// dropped ack wastes tens of KB over a busy link, and retrying genuinely bad data
// just fails again.
enum fw_up_commit_verdict {
    FW_UP_COMMIT_REFUSED,       // the slave processed it and said no  -> re-flash
    FW_UP_COMMIT_LINK_FAILURE,  // the answer never arrived            -> retry COMMIT (free)
};

// True when the ack byte alone settles it, so the caller must not spend a STATUS RPC.
// Only a refusal is self-describing; SYNC_GIVEUP and SYNC_CRC32_ERR need the probe
// (did the slave's finalize run?). Separate so the caller can return before doing I/O
// inside raw_hid_receive().
bool fw_up_commit_ack_is_self_describing(uint8_t slave_ack);

// Classify a non-ACK COMMIT.
//   slave_ack    — SYNC_GIVEUP (no answer), SYNC_CRC32_ERR (the slave got a garbled
//                  frame) or SYNC_NACK_REFUSED (it answered and refused)
//   status_ok    — a CRC-valid status snapshot was obtained from the slave
//   recorded_ack — that snapshot's last_commit_ack (ignored when !status_ok)
// ⚠️ fw_up_active is deliberately not an input: finalize clears it on success and on
// refusal, so only the recorded verdict tells a refusal from a lost ack.
enum fw_up_commit_verdict fw_up_classify_commit_failure(uint8_t slave_ack, bool status_ok,
                                                        uint8_t recorded_ack);

// The STATUS snapshot's own integrity check. A snapshot decides whether a flash
// landed, so a corrupt one must be refused rather than believed — the reply rides
// the same un-CRC'd link as everything else.
bool fw_up_status_crc_ok(const fw_staging_status_t *status, uint32_t claimed_crc);

// The per-bundle version GET_ID's V block reports for both halves. Until the master
// has read the slave's versions it is the master's own; when the halves agree, that
// version; when they differ, the lower one minus one (0 at the floor), so the host
// sees the bundle as out of date and flashes both halves.
// `slave_uncertain`: a COMMIT of this bundle did not succeed on both halves and no read
// has confirmed the slave since; the result is then below both halves (below the
// master's when the slave is unknown).
uint16_t fw_up_combined_bundle_version(uint16_t master_ver, bool slave_ver_known,
                                       uint16_t slave_ver, bool slave_uncertain);
