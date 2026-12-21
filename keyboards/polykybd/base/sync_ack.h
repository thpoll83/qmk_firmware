// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// The split-link ACK vocabulary, in its own header with only stdint/stdbool, so the
// contract is unit-testable without config.h. split_sync.h includes it.

#include <stdint.h>
#include <stdbool.h>

// ── The vocabulary ──────────────────────────────────────────────────────────
// SUCCESS (sync_succeeded() below is the only correct way to test for it):
//   SYNC_ACK      the slave processed the request
//   SYNC_ACK_SIG  processed, and signalling something in-band (the flash-staging
//                 begin uses it for "erase started, keep polling")
// FAILURE — each needs a DIFFERENT response, which is why they are separate values:
//   SYNC_CRC32_ERR     the frame I received did not check out  -> retry, it may
//                      well arrive intact next time
//   SYNC_NACK_REFUSED  I processed it and the answer is NO     -> re-flash; asking
//                      again cannot change what is in my flash
//   SYNC_BUSY          a normal not-yet state (the flash-staging begin re-poll
//                      while the deferred erase runs)          -> keep polling
//   SYNC_GIVEUP        no answer was obtained at all: send_to_bridge exhausted its
//                      retries, or we never even asked         -> retry
//
// ⚠️ Do not overload SYNC_CRC32_ERR again: a refusal and a dropped frame need opposite
// responses.
#define SYNC_ACK_SIG      0b01001101
#define SYNC_ACK          0b11001010
#define SYNC_CRC32_ERR    0b00110101
#define SYNC_NACK_REFUSED 0b10110010
#define SYNC_BUSY         0b00011011
#define SYNC_GIVEUP       0b11100100

// ── Why these particular bytes ─────────────────────────────────────�
// The reply carries no CRC, so the values are complement pairs at popcount 4 with a
// minimum pairwise Hamming distance of 4; one flipped bit cannot turn one verdict into
// another:
//   SYNC_ACK 0xCA ↔ SYNC_CRC32_ERR 0x35   (distance 8)
//   SYNC_ACK_SIG 0x4D ↔ SYNC_NACK_REFUSED 0xB2
//   SYNC_BUSY 0x1B ↔ SYNC_GIVEUP 0xE4
// 0x00/0xFF are avoided: a stuck or floating line reads as those.
// ⚠️ A new value must keep the minimum distance 4 (8 such values remain);
// SyncAckTest.AckValuesStayHammingSpaced (base/tests/fw_up_verdict_tests.cpp) fails
// otherwise.

typedef struct _poly_sync_reply_t {
    uint8_t ack;
} poly_sync_reply_t;

// send_to_bridge() returns the slave's reply byte, or SYNC_GIVEUP when no answer was
// obtained. Every value is non-zero, so `if(!send_to_bridge(...))` is not a failure
// check (a give-up would advance the global snapshot and the sync would never re-fire).
// Always classify through this helper.
// It is a whitelist (fail-closed): a new failure value is a failure at every call site.
static inline bool sync_succeeded(uint8_t ack) {
    return ack == SYNC_ACK || ack == SYNC_ACK_SIG;
}

// Was this exchange a link fault (no reply, or the slave reports a corrupt frame), as
// opposed to a verdict the slave sent? Shared by the err% numerator and the give-up
// counter. `got_reply`: the transport delivered a reply.
// Deliberately not a list of the failure values, so a new ack value needs no edit.
static inline bool sync_is_link_fault(bool got_reply, uint8_t ack) {
    return !got_reply || ack == SYNC_CRC32_ERR;
}

// Can sending the same request again change this answer? send_to_bridge() asks after
// every delivered non-ACK reply. A refusal is the slave's verdict on its flash or on a
// request it understood, so retrying cannot change it. Everything else (corrupt frame,
// SYNC_BUSY, unknown values) may, so the default is "retry".
static inline bool sync_retry_may_help(uint8_t ack) {
    return ack != SYNC_NACK_REFUSED;
}
