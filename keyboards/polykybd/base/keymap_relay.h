// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// The relay of a keymap write (id_dynamic_keymap_set_keycode, _set_buffer, _reset)
// from the master to the slave half: what the master answers the host, and the
// resend that brings the slave's stored keymap back to the master's.
//
// Each half stores its own copy of the keymap in its EEPROM and draws its legends
// from that copy. A write the slave did not receive leaves its keycaps on the old
// keymap. The master used to answer the host with success in that case.
//
// Pure (stdint/stdbool and sync_ack.h only), so it is unit-tested:
// make test:polykybd_keymap_relay. The firmware binding is in split_sync.c.

#include <stdbool.h>
#include <stdint.h>

#include "sync_ack.h"

typedef enum {
    KEYMAP_RELAY_OK = 0,  // the slave acknowledged the write
    KEYMAP_RELAY_NO_PEER, // the write did not arrive and the split link is down
    KEYMAP_RELAY_FAILED,  // the write did not arrive although the split link is up
} keymap_relay_verdict_t;

// `ack` is what send_to_bridge() returned. `link_up` is is_transport_connected()
// read after the relay. A board that runs with one half has the link down, so a
// relay that got no answer is its normal state and not an error.
static inline keymap_relay_verdict_t keymap_relay_classify(uint8_t ack, bool link_up) {
    if (sync_succeeded(ack)) return KEYMAP_RELAY_OK;
    return link_up ? KEYMAP_RELAY_FAILED : KEYMAP_RELAY_NO_PEER;
}

// What the host is told. Only KEYMAP_RELAY_FAILED is an error: the user sees two
// halves, and one of them still shows the old keymap.
static inline bool keymap_relay_host_ok(keymap_relay_verdict_t verdict) {
    return verdict != KEYMAP_RELAY_FAILED;
}

// The slave's copy is no longer known to equal the master's after any write that
// was not acknowledged, also on a board whose other half is plugged in later.
static inline bool keymap_relay_needs_resync(keymap_relay_verdict_t verdict) {
    return verdict != KEYMAP_RELAY_OK;
}

// The resend of the stored keymap: the master's bytes [0, total) go to the slave
// as id_dynamic_keymap_set_buffer frames, in order, one frame per call.
typedef struct {
    bool     stale;  // the slave's copy may differ from the master's
    uint16_t cursor; // bytes [0, cursor) were acknowledged since the last mark
} keymap_resync_t;

// A write was not acknowledged. Also restarts a resend in progress: the bytes
// before the cursor may be the ones that changed.
static inline void keymap_resync_mark(keymap_resync_t *s) {
    s->stale  = true;
    s->cursor = 0;
}

// The next frame to send. Returns false when nothing is to be sent; *offset and
// *size are then left as they were.
static inline bool keymap_resync_next(const keymap_resync_t *s, uint16_t total, uint8_t max_chunk, uint16_t *offset, uint8_t *size) {
    if (!s->stale || max_chunk == 0 || s->cursor >= total) return false;
    const uint16_t left = (uint16_t)(total - s->cursor);
    *offset = s->cursor;
    *size   = left < max_chunk ? (uint8_t)left : max_chunk;
    return true;
}

// The slave acknowledged the frame keymap_resync_next() returned. The resend is
// complete when the cursor reaches `total`.
static inline void keymap_resync_acked(keymap_resync_t *s, uint8_t size, uint16_t total) {
    if (!s->stale) return;
    const uint16_t left = s->cursor < total ? (uint16_t)(total - s->cursor) : 0;
    s->cursor = (uint16_t)(s->cursor + (size < left ? size : left));
    if (s->cursor >= total) {
        s->stale  = false;
        s->cursor = 0;
    }
}
