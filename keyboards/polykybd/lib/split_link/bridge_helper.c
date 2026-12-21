// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "bridge_helper.h"

#include QMK_KEYBOARD_H
#include "quantum.h"
#include "polymod_crc32.h"
#include "split_sync.h"
#include "config.h"
#include "dev/profiling/loop_profile.h"
#include "lib/drivers/crash_record.h"   // crash_phase_enter()/leave()
#ifdef POLYKYBD_LOOP_PROFILE
#    include "hardware/structs/timer.h"   // timer_hw->timerawl (1 MHz)
#endif

#include <print.h>
#include <transactions.h>

#include <string.h>

static enum com_state com = NOT_INITIALIZED;

// Split-link counters (master, core0 only, since boot). The QMK transport has no
// payload check, so the per-transaction CRC32 (split_sync.c) is the only detection
// of a flipped bit. A summary line is printed every LINK_STATS_LOG_EVERY frames.
#ifndef LINK_STATS_LOG_EVERY
#    define LINK_STATS_LOG_EVERY 200
#endif
static uint32_t ls_attempts       = 0;  // transaction_rpc_exec calls
static uint32_t ls_crc_err        = 0;  // SYNC_CRC32_ERR: corrupted in flight
static uint32_t ls_nack           = 0;  // valid non-ACK (BUSY / REFUSED): not a link fault
static uint32_t ls_transport_fail = 0;  // timeout / handshake / no reply
static uint32_t ls_call_giveup    = 0;  // calls that ended on a link fault
static uint32_t ls_last_log       = 0;  // ls_attempts at the last summary

void poly_get_link_stats(poly_link_stats_t* out) {
    if (!out) return;
    out->attempts       = ls_attempts;
    out->crc_err        = ls_crc_err;
    out->nack           = ls_nack;
    out->transport_fail = ls_transport_fail;
    out->giveup         = ls_call_giveup;
}

uint32_t poly_link_err_permille(void) {
    // Same expression as the console summary in send_to_bridge_impl().
    const uint32_t errs = ls_crc_err + ls_transport_fail;
    return ls_attempts ? (uint32_t)(((uint64_t)errs * 1000U) / ls_attempts) : 0U;
}

void set_com_state(enum com_state state) {
    com = state;
}

bool is_usb_host_side(void) {
    return com == USB_HOST;
}

const char* tid_to_str(int8_t tid) {
    switch (tid)
    {
    case USER_SYNC_LAYER_DATA: return "UserLayer";
    case USER_SYNC_POLY_DATA:  return "UserPoly";
    case USER_SYNC_LASTKEY_DATA: return "UserLastKey";
    case USER_SYNC_LATIN_EX_DATA: return "UserLatinEx";
    case USER_SYNC_OVERLAY_DATA: return "UserOverlay";
    case USER_SYNC_COMPRESSED_DATA: return "UserCompressed";
    case USER_SYNC_ROI_DATA: return "UserRoi";
    case USER_SYNC_DYNAMIC_KEYMAP_DATA: return "UserDynMap";
    case USER_SYNC_OVERLAY_MAP_DATA: return "UserOverlayMap";
    case USER_SYNC_FLASH_STAGE:  return "FlashStage";
    case USER_SYNC_RESET:        return "Reset";
    case USER_SYNC_FX_DATA:      return "ScreenFx";
    default: return "Not registered";
    }
}

static uint8_t send_to_bridge_impl(int8_t tid, void* buffer_with4crc_bytes, const uint8_t num_bytes, const uint8_t max_retries);

// Crash-record phase around the blocking bridge, so a watchdog reset names the
// transaction.
uint8_t send_to_bridge(int8_t tid, void* buffer_with4crc_bytes, const uint8_t num_bytes, const uint8_t max_retries) {
    uint32_t tag = crash_phase_enter(CRASH_PHASE_BRIDGE, (uint16_t)(uint8_t)tid);
    uint8_t  ack = send_to_bridge_impl(tid, buffer_with4crc_bytes, num_bytes, max_retries);
    crash_phase_leave(tag);
    return ack;
}

static uint8_t send_to_bridge_impl(int8_t tid, void* buffer_with4crc_bytes, const uint8_t num_bytes, const uint8_t max_retries) {
    poly_sync_reply_t reply;
    uint8_t retry = 0;

    // Not gated on debug_enable: no key content in it.
    if ((ls_attempts - ls_last_log) >= LINK_STATS_LOG_EVERY) {
        ls_last_log = ls_attempts;
        // err% excludes `nack`: SYNC_BUSY comes on every erase re-poll.
        uint32_t errs    = ls_crc_err + ls_transport_fail;
        uint32_t permille = ls_attempts ? (uint32_t)(((uint64_t)errs * 1000U) / ls_attempts) : 0U;
        uprintf("Split link: %lu tx crc_err=%lu nack=%lu transport_fail=%lu giveup=%lu err=%lu.%lu%%\n",
                (unsigned long)ls_attempts, (unsigned long)ls_crc_err, (unsigned long)ls_nack,
                (unsigned long)ls_transport_fail, (unsigned long)ls_call_giveup,
                (unsigned long)(permille / 10U), (unsigned long)(permille % 10U));
    }

    *((uint32_t *)buffer_with4crc_bytes) = crc32_1byte(&((uint8_t *)buffer_with4crc_bytes)[4], num_bytes-4, 0);
    // What the slave said, kept across retries.
    uint8_t last_ack  = SYNC_GIVEUP;
    bool    got_reply = false;
    for(; retry<max_retries; ++retry) {
        // transaction_rpc_exec() leaves the reply untouched on a transport failure.
        reply.ack = SYNC_GIVEUP;
#ifdef POLYKYBD_LOOP_PROFILE
        uint32_t _lp_t0 = timer_hw->timerawl;
#endif
        bool sync_success = transaction_rpc_exec(tid, num_bytes, buffer_with4crc_bytes, sizeof(poly_sync_reply_t), &reply);
#ifdef POLYKYBD_LOOP_PROFILE
        // Bridge time for the loop profiler.
        loop_profile_add_bridge_us(timer_hw->timerawl - _lp_t0);
#endif
        ls_attempts++;
        if(sync_success) {
            got_reply = true;
            last_ack  = reply.ack;
        }
        if(sync_success && (reply.ack == SYNC_ACK || reply.ack == SYNC_ACK_SIG)) {
            return reply.ack;
        }
        // Only CRC errors and transport failures are link faults.
        if(!sync_success) {
            ls_transport_fail++;
        } else if(sync_is_link_fault(true, reply.ack)) {
            ls_crc_err++;
        } else {
            ls_nack++;
        }
        // A refusal is final (sync_ack.h).
        if(sync_success && !sync_retry_may_help(reply.ack)) {
            break;
        }
        if(debug_enable) {
            uprintf("Bridge sync retry %d (tid: %s, success: %d, ack: %d, bytes: %d)\n", retry, tid_to_str(tid), sync_success, reply.ack, num_bytes);
        }
    }
    // A give-up only when the call ended on a link fault: the flash_stage_begin
    // re-poll (max_retries=1) ends on SYNC_BUSY in normal operation.
    if(sync_is_link_fault(got_reply, last_ack)) {
        ls_call_giveup++;
    }
    if(debug_enable) {
        uprintf("Failed to sync %d bytes for transaction %s!\n", num_bytes, tid_to_str(tid));
    }

    // ⚠️ Return what the slave said, SYNC_GIVEUP only when it never answered. Callers
    // (fw_up_slave_refused_commit(), the erase-progress counter) depend on the real
    // value.
    return got_reply ? last_ack : SYNC_GIVEUP;
}

bool differ(const void* b1, const void* b2, uint8_t byte_count) {
    return memcmp(&((const uint8_t *)b1)[4], &((const uint8_t *)b2)[4], byte_count - 4) != 0; // start after crc32
}
