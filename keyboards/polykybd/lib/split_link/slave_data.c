// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// See slave_data.h.
#include "slave_data.h"

#include QMK_KEYBOARD_H
#include "quantum.h"
#include "transactions.h"
#include "split_util.h"        // is_transport_connected()
#include "bridge_helper.h"     // is_usb_host_side()
#include "lib/drivers/crash_record.h"
#include "print.h"           // uprintf
#ifdef POLYKYBD_CRASH_TEST
#    include "dev/diag/crash_test.h"
#endif
#ifdef POLYKYBD_LTR559_DRIVE
#    include "lib/peripherals/ltr559_policy.h"
#endif

#include <string.h>

// Slave side: answer the master's pull for the requested `kind`.
static void user_sync_slave_data_handler(uint8_t in_len, const void *in_data, uint8_t out_len, void *out_data) {
    uint8_t kind = (in_len >= 1) ? ((const uint8_t *)in_data)[0] : SLAVE_DATA_SENSOR;
    switch (kind) {
#ifdef POLYKYBD_LTR559_DRIVE
        case SLAVE_DATA_SENSOR:
            poly_ltr559_slave_sensor_reply(out_data, out_len);
            break;
#endif
        case SLAVE_DATA_CRASH:
            crash_record_slave_reply((uint8_t *)out_data, out_len);
            break;
        case SLAVE_DATA_CRASH_ACK:
            // Only records a flag (crash_ack.h). Nothing heavy in a split handler.
            if (in_len >= 1u + sizeof(uint32_t)) {
                uint32_t crc;
                memcpy(&crc, (const uint8_t *)in_data + 1, sizeof(crc));
                (void)crash_record_slave_ack(crc);
            }
            break;
#ifdef POLYKYBD_CRASH_TEST
        case SLAVE_DATA_CRASH_TEST:
            crash_test_slave_fault();   // does not return: records and reboots
#endif
        default:
            break;  // unknown kind: leave the reply buffer as-is
    }
}

void slave_data_register(void) {
    transaction_register_rpc(USER_SYNC_SLAVE_DATA, user_sync_slave_data_handler);
}

// Crash-record pull, once per link-up: the slave's record changes only at its boot,
// which the master sees as a link drop. Spaced retries: the slave may still be
// settling after the link comes up.
#define CRASH_PULL_TRIES       3u
#define CRASH_PULL_SPACING_MS  2000u
#define SLAVE_EMIT_REPEATS     4u
#define SLAVE_EMIT_SPACING_MS  1500u
#define CRASH_ACK_SPACING_MS   500u   // a failed RPC costs its timeouts; do not spin on it
static uint32_t s_ack_last = 0;
static uint8_t  s_emits   = 0;
static uint32_t s_emit_at = 0;

#ifdef POLYKYBD_CRASH_TEST
// A crash test must not depend on the master seeing a link drop (that needs
// SPLIT_MAX_CONNECTION_ERRORS before the slave is back: a race). Retry for a
// bounded window instead.
#    define CRASH_FORCE_WINDOW_MS 30000u
static bool     s_forcing     = false;
static uint32_t s_force_start = 0;
#endif

// File scope so slave_data_request_crash_test() can re-arm the pull.
static bool     s_linked = false;
static uint8_t  s_tries  = 0;
static uint32_t s_last   = 0;

void slave_data_crash_pull_tick(void) {
    if (!is_usb_host_side()) return;

    if (s_emits > 0 && timer_elapsed32(s_emit_at) >= SLAVE_EMIT_SPACING_MS) {
        s_emit_at = timer_read32();
        s_emits--;
        crash_record_emit_slave_line();
    }

    const bool linked = is_transport_connected();
    if (!linked) {
        // Re-arm for the next link-up (a slave reboot presents exactly like this).
        s_linked = false;
        s_tries  = 0;
        // Also covers a slave that crashed identically again (same CRC).
        crash_record_ack_done();
        return;
    }
    if (!s_linked) {
        s_linked = true;
        s_tries  = 0;
        s_last   = timer_read32();
        return;   // give the freshly-linked slave one spacing before the first pull
    }
    // Tells the slave the host has read its record, so a master-only reboot does not
    // pull it as fresh again (base/crash_ack.h). Retried until the RPC succeeds.
    uint32_t ack_crc;
    if (crash_record_ack_pending(&ack_crc) && timer_elapsed32(s_ack_last) >= CRASH_ACK_SPACING_MS) {
        s_ack_last = timer_read32();
        uint8_t req[1u + sizeof(ack_crc)];
        req[0] = SLAVE_DATA_CRASH_ACK;
        memcpy(&req[1], &ack_crc, sizeof(ack_crc));
        uint8_t  none = 0;
        uint32_t tag  = crash_phase_enter(CRASH_PHASE_BRIDGE, USER_SYNC_SLAVE_DATA);
        bool     sent = transaction_rpc_exec(USER_SYNC_SLAVE_DATA, sizeof(req), req, sizeof(none), &none);
        crash_phase_leave(tag);
        if (sent) crash_record_ack_done();
    }

    bool forcing = false;
#ifdef POLYKYBD_CRASH_TEST
    if (s_forcing && timer_elapsed32(s_force_start) >= CRASH_FORCE_WINDOW_MS) s_forcing = false;
    forcing = s_forcing;
#endif
    if (!forcing && s_tries >= CRASH_PULL_TRIES) return;
    if (timer_elapsed32(s_last) < CRASH_PULL_SPACING_MS) return;
    s_last = timer_read32();
    s_tries++;

    uint8_t kind = SLAVE_DATA_CRASH;
    uint8_t reply[CRASH_HID_BODY_LEN];
    memset(reply, 0, sizeof(reply));
    uint32_t tag = crash_phase_enter(CRASH_PHASE_BRIDGE, USER_SYNC_SLAVE_DATA);
    bool ok = transaction_rpc_exec(USER_SYNC_SLAVE_DATA, sizeof(kind), &kind, sizeof(reply), reply);
    crash_phase_leave(tag);
    const bool noted   = ok && crash_record_note_slave(reply, sizeof(reply));
    const bool present = noted && (reply[0] & CRASH_HID_FLAG_PRESENT) != 0;
#ifdef POLYKYBD_CRASH_TEST
    // One line per forced pull, to tell which step fails on hardware.
    if (forcing) {
        uprintf("crash-test: slave pull #%u ok=%u flags=0x%02X\n",
                (unsigned)s_tries, (unsigned)ok, (unsigned)(ok ? reply[0] : 0u));
    }
#endif
    // Only a present record ends the pull: crash_record_note_slave() also returns
    // true for an empty reply (a pull before the slave archived its record).
    if (present) {
        s_tries = CRASH_PULL_TRIES;   // done for this link-up
        // Repeat the slave's line: the console can drop a read.
        s_emits    = SLAVE_EMIT_REPEATS;
        s_emit_at  = timer_read32();
#ifdef POLYKYBD_CRASH_TEST
        s_forcing = false;
#endif
    }
}

#ifdef POLYKYBD_CRASH_TEST
void slave_data_request_crash_test(void) {
    // Opens the forced window (CRASH_FORCE_WINDOW_MS). Leaves s_linked/s_tries alone:
    // the drop path re-arms them.
    s_forcing     = true;
    s_force_start = timer_read32();
    s_last        = timer_read32();   // give the slave one spacing to reboot first

    uint8_t kind = SLAVE_DATA_CRASH_TEST;
    uint8_t reply[CRASH_HID_BODY_LEN];
    memset(reply, 0, sizeof(reply));
    // Returns false: the slave faults inside the handler.
    (void)transaction_rpc_exec(USER_SYNC_SLAVE_DATA, sizeof(kind), &kind, sizeof(reply), reply);
}
#endif
