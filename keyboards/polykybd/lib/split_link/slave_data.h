// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// USER_SYNC_SLAVE_DATA: the one generic slave->master pull channel (see the
// transaction-table note in config.h). The request is a `kind` byte; the slave
// answers into the reply buffer (max out_len). For more slave data, add a kind and
// a case in slave_data.c, not a new transaction. Both halves run the same image,
// so the payload structs need no versioning.
#pragma once

#include <stdint.h>

enum slave_data_kind {
    SLAVE_DATA_SENSOR = 0,  // ltr559_sync_t: {avg lux, proximity}   (POLYKYBD_LTR559_DRIVE)
    SLAVE_DATA_CRASH  = 1,  // crash_record: [flags][poly_crash_record_t] (crash_record.h)
#ifdef POLYKYBD_CRASH_TEST
    SLAVE_DATA_CRASH_TEST = 2,  // TEST BUILDS ONLY: fault on the slave, never answers
#endif
    SLAVE_DATA_CRASH_ACK = 3,   // request [kind][u32 crc]: the host has seen that record
};

// Call once from keyboard_post_init_user() on both halves.
void slave_data_register(void);

// Master, every housekeeping pass: pulls the slave's crash record once per link-up
// (bounded retries) into crash_record_note_slave(), and sends the ack queued by
// cmd 39 (base/crash_ack.h). No-op on the slave.
void slave_data_crash_pull_tick(void);

#ifdef POLYKYBD_CRASH_TEST
// Test builds only (dev/diag/crash_test.h). Asks the slave to fault. The pull fails
// by design; after the link returns, slave_data_crash_pull_tick() prints the record
// as `side=slave`.
void slave_data_request_crash_test(void);
#endif
