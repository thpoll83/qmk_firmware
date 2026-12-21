// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "split_fw_up.h"

#include "quantum.h"
#include "polymod_crc32.h"
#include "lib/drivers/fw_staging.h"   // fw_staging_set_fontpack_slot
#include "base/fw_stage.h"     // fw_chunk_refusal_name for the slave status line
#include "base/fontpack.h"     // fontpack_slot, FW_TARGET_FONTPACK via fw_staging.h
#include "base/fw_up_verdict.h"  // pure COMMIT-failure classification (unit-tested)
#include "base/hand_stamp.h"     // handedness change: record here, write from the main loop
#include "lib/drivers/hw_uid.h"         // FLASH_STAGE_HW_UID (cmd 50)

_Static_assert(POLY_HW_UID_LEN == sizeof(((fw_up_hw_uid_reply_t *)0)->uid), "the wire ID is POLY_HW_UID_LEN bytes");
#include "lib/split_link/bridge_helper.h"       // send_to_bridge
#include "keys_com/poly_keymap.h"         // poly_prepare_for_flash
#include "split_util.h"          // is_transport_connected
#include "lib/system/state.h"               // poly_state_touch: tell the host the V block moved

#include <transactions.h>
#include <print.h>
#include <string.h>

// --- Master-side chunk relay ---

// Up to 10 retries. Accepts only a reply whose cursor moved past `offset`
// (split_fw_up.h, fw_up_chunk_reply_t).
bool fw_up_relay_chunk_to_slave(uint32_t offset, const uint8_t *chunk_data, uint32_t len, const char *log_tag) {
    if (len == 0 || len > FW_UP_RELAY_CHUNK_MAX) return false;
    // Only header + `len` bytes are sent and CRC'd.
    const uint8_t      wire_len = (uint8_t)(FW_UP_CHUNK_HDR + len);
    fw_up_chunk_sync_t chunk_msg;
    chunk_msg.op     = FLASH_STAGE_CHUNK;
    chunk_msg.offset = offset;
    chunk_msg.len    = len;
    memcpy(chunk_msg.data, chunk_data, len);
    chunk_msg.crc32 = crc32_1byte(&((const uint8_t *)&chunk_msg)[4], wire_len - 4, 0);
    uint8_t slave_ack = SYNC_GIVEUP;   // no answer yet
    // Per failed attempt, for the line printed when all fail. stale_ack: cursor not past
    // this chunk.
    uint8_t  n_rpc_fail = 0, n_refused = 0, n_crc_err = 0, n_stale_ack = 0, n_other = 0;
    uint8_t  last_ack  = SYNC_GIVEUP;
    uint32_t last_next = 0;
    const uint8_t attempts = 10;
    for (uint8_t retry = 0; retry < attempts; ++retry) {
        fw_up_chunk_reply_t reply;
        memset(&reply, 0, sizeof(reply));
        reply.ack = SYNC_GIVEUP;   // sentinel: transaction_rpc_exec may not write it
        bool ok_rpc = transaction_rpc_exec(USER_SYNC_FLASH_STAGE, wire_len, &chunk_msg,
                                           sizeof(reply), &reply);
        if (ok_rpc && reply.ack == SYNC_ACK && reply.next_offset > offset) {
            slave_ack = SYNC_ACK;
            if (log_tag && debug_enable && retry > 0) {
                uprintf("%s relay ok on retry %u (offset=%lu slave_next=%lu)\n",
                        log_tag, retry, offset, reply.next_offset);
            }
            break;
        }
        if (!ok_rpc) {
            n_rpc_fail++;
        } else if (reply.ack == SYNC_ACK) {
            n_stale_ack++;
        } else if (reply.ack == SYNC_NACK_REFUSED) {
            n_refused++;
        } else if (reply.ack == SYNC_CRC32_ERR) {
            n_crc_err++;
        } else {
            n_other++;
        }
        last_ack  = reply.ack;
        last_next = reply.next_offset;
        if (log_tag && debug_enable) {
            uprintf("%s relay retry %u (offset=%lu success=%d ack=0x%02x slave_next=%lu)\n",
                    log_tag, retry, offset, (int)ok_rpc, reply.ack, reply.next_offset);
        }
    }
    // Not gated on debug_enable: the only record of why a chunk was NACKed.
    if (slave_ack != SYNC_ACK && log_tag) {
        uprintf("%s relay FAILED offset=%lu len=%lu after %u attempts: rpc_fail=%u refused=%u "
                "crc_err=%u stale_ack=%u other=%u (last ack=0x%02x slave_next=%lu)\n",
                log_tag, (unsigned long)offset, (unsigned long)len, (unsigned)attempts,
                (unsigned)n_rpc_fail, (unsigned)n_refused, (unsigned)n_crc_err,
                (unsigned)n_stale_ack, (unsigned)n_other, (unsigned)last_ack,
                (unsigned long)last_next);
    }
    return slave_ack == SYNC_ACK;
}

// --- Slave-side handlers ---

// The slave's fw_staging counters, for the master's log after a failed chunk.
static void flash_stage_status(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (out_len != sizeof(fw_up_status_reply_t) || !out_data) return;
    // Answers even with a bad request CRC: that is when the snapshot matters.
    fw_up_status_reply_t *reply = (fw_up_status_reply_t *)out_data;
    fw_staging_get_status(&reply->status);
    reply->crc32 = crc32_1byte((const uint8_t *)&reply->status, sizeof(reply->status), 0);
    (void)in_len;
    (void)in_data;
}

// Read-only. Guards the exact reply size, so a probe for another op never lands here.
static void flash_stage_versions(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (out_len != sizeof(fw_up_versions_reply_t) || !out_data) return;
    fw_up_versions_reply_t *reply = (fw_up_versions_reply_t *)out_data;
    reply->count = FONTPACK_BUNDLE_COUNT;
    for (uint8_t b = 0; b < FONTPACK_BUNDLE_COUNT; ++b) {
        reply->ver[b] = fontpack_bundle_version(b);
    }
    reply->crc32 = crc32_1byte((const uint8_t *)reply + 4, sizeof(*reply) - 4, 0);
    (void)in_len;
    (void)in_data;
}

// Read-only; the ID was read at boot (hw_uid.h), so no flash access.
static void flash_stage_hw_uid(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (out_len != sizeof(fw_up_hw_uid_reply_t) || !out_data) return;
    fw_up_hw_uid_reply_t *reply = (fw_up_hw_uid_reply_t *)out_data;
    memset(reply, 0, sizeof(*reply));
    reply->magic = FW_UP_HW_UID_MAGIC;
    reply->valid = poly_hw_uid(reply->uid) ? 1u : 0u;
    reply->crc32 = crc32_1byte((const uint8_t *)reply + 4, sizeof(*reply) - 4, 0);
    (void)in_len;
    (void)in_data;
}

//   New image   : start the deferred erase, SYNC_ACK_SIG ("started, not ready").
//   Re-poll     : SYNC_BUSY while erasing, then SYNC_ACK. s_begun_size/crc stay set,
//                 so a lost ACK does not restart the erase.
//   Dirty retry : chunks written since the last erase: erase again (NOR needs it).
// The deferred erase runs one unit per housekeeping pass, FW_ERASE_GAP_MS apart, so
// the split link stays responsive.
static void flash_stage_begin(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len != sizeof(fw_up_begin_sync_t) || !in_data || out_len != sizeof(poly_sync_reply_t) || !out_data) return;
    fw_staging_note_begin_call();
    const fw_up_begin_sync_t *msg = (const fw_up_begin_sync_t *)in_data;
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    if (crc32 != msg->crc32) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }

    static uint32_t s_begun_size   = 0;
    static uint32_t s_begun_crc    = 0;
    static uint8_t  s_begun_target = 0xFF;
    static uint8_t  s_begun_bundle = 0xFF;
    bool same_image = (msg->image_size == s_begun_size && msg->image_crc == s_begun_crc &&
                       msg->target == s_begun_target && msg->bundle == s_begun_bundle);

    if (!same_image) {
        // ⚠️ Validate the slot before recording s_begun_*, or an identical retry
        // takes the same_image path and ACKs a refused bundle.
        if (msg->target == FW_TARGET_FONTPACK) {
            uint32_t slot_off = 0, slot_size = 0;
            if (!fontpack_slot(msg->bundle, &slot_off, &slot_size)) {
                // Unknown bundle: refuse (the halves disagree on the layout).
                ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
                return;
            }
            // FONTPACK: point the stager at this bundle's fixed slot before erasing.
            fw_staging_set_fontpack_slot(slot_off, slot_size);
        } else if (msg->target == FW_TARGET_DOOMWAD) {
            // The doom WHX slot is fixed (upper resource region).
            fw_staging_set_fontpack_slot(FW_DOOMWAD_SLOT_OFF, FW_DOOMWAD_SLOT_SIZE);
        } else if (msg->target == FW_TARGET_DOOMPACK) {
            // Fixed slot: top 248 KB, below the EEPROM (docs/design/doom-pack.md).
            fw_staging_set_fontpack_slot(FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_SIZE);
        }
        s_begun_size   = msg->image_size;
        s_begun_crc    = msg->image_crc;
        s_begun_target = msg->target;
        s_begun_bundle = msg->bundle;
        fw_staging_begin_deferred_target(msg->image_size, msg->image_crc, msg->target);
        uprintf("slave FW_UP_BEGIN: size=%lu crc=0x%08lx target=%u started erase\n",
                msg->image_size, msg->image_crc, msg->target);
        ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK_SIG;  // "erase started, keep polling"
        return;
    }

    // Re-poll of the same image: SYNC_BUSY means "not yet".
    const uint8_t retry = fw_staging_begin_retry();
    if (retry == FW_BEGIN_RETRY_BUSY) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_BUSY;
        return;
    }

    // Erase done. Restart (base/fw_stage.h) when chunks were written since the erase
    // (NOR bits cannot go 0→1), or a COMMIT closed the stream before the first chunk.
    if (retry == FW_BEGIN_RETRY_RESTART) {
        fw_staging_begin_deferred_target(msg->image_size, msg->image_crc, msg->target);
        uprintf("slave FW_UP_BEGIN: same image again, erase restarted\n");
        ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK_SIG;
        return;
    }

    // s_begun_size/crc stay set, so later polls also get SYNC_ACK.
    uprintf("slave FW_UP_BEGIN: erase complete, ready\n");
    ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK;
}

// Replies with fw_up_chunk_reply_t (split_fw_up.h).
static void flash_stage_chunk(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    // Header + msg->len bytes. An in_len that disagrees with len gets no reply.
    if (in_len < FW_UP_CHUNK_HDR + 1 || !in_data || out_len != sizeof(fw_up_chunk_reply_t) || !out_data) return;
    const fw_up_chunk_sync_t *msg = (const fw_up_chunk_sync_t *)in_data;
    if (msg->len == 0 || msg->len > FW_UP_RELAY_CHUNK_MAX || in_len != FW_UP_CHUNK_HDR + msg->len) return;
    fw_up_chunk_reply_t *reply = (fw_up_chunk_reply_t *)out_data;
    memset(reply, 0, sizeof(*reply));
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    uint8_t ack;
    if (crc32 != msg->crc32) {
        uprintf("slave FW_UP_CHUNK: CRC32 err offset=%lu\n", msg->offset);
        ack = SYNC_CRC32_ERR;
    } else {
#ifdef FW_UP_CHUNK_NOOP_PROBE
        // Probe: skip only the staging write, to tell a wedge in
        // fw_staging_write_chunk from one in the transaction dispatch
        // (docs/archive/fw-up-baseline.md, run 4).
        bool ok = true;
#else
        bool ok = fw_staging_write_chunk(msg->offset, msg->data, (uint8_t)msg->len);
#endif
        // The frame was fine; the stager declined the offset.
        ack = ok ? SYNC_ACK : SYNC_NACK_REFUSED;
    }
    fw_staging_note_chunk_call(msg->offset, ack);
    reply->ack         = ack;
    reply->next_offset = fw_staging_next_offset();
}

// Verifies the staged CRC; heavy work is deferred to housekeeping, so the ACK goes
// out first.
static void flash_stage_commit(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len != sizeof(fw_up_commit_sync_t) || !in_data || out_len != sizeof(poly_sync_reply_t) || !out_data) return;
    // The CRC covers `op`, so a corrupted or misrouted frame is rejected and retried.
    const fw_up_commit_sync_t *msg = (const fw_up_commit_sync_t *)in_data;
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    if (crc32 != msg->crc32) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }
    // ⚠️ The ~50 ms font-pack reload is deferred: it overran the ~20 ms split window.
    bool ok = fw_staging_finalize_defer_reload();
    // A refusal means re-flash; SYNC_CRC32_ERR (garbled request above) means retry.
    uint8_t ack = ok ? SYNC_ACK : SYNC_NACK_REFUSED;
    // For a STATUS probe, in case this reply is lost.
    fw_staging_note_commit_ack(ack);
    ((poly_sync_reply_t *)out_data)->ack = ack;
}

// The bare STATUS RPC (transaction_rpc_exec: send_to_bridge only takes the 1-byte
// reply). The logger prints a bad-CRC snapshot as suspect; the decision path refuses it.
static bool fetch_slave_status(fw_up_status_reply_t *reply) {
    fw_up_status_request_t req = { .crc32 = 0, .op = FLASH_STAGE_STATUS, .dummy = 0 };
    memset(reply, 0, sizeof(*reply));
    return transaction_rpc_exec(USER_SYNC_FLASH_STAGE, sizeof(req), &req, sizeof(*reply), reply);
}

static bool slave_status_crc_ok(const fw_up_status_reply_t *reply) {
    return fw_up_status_crc_ok(&reply->status, reply->crc32);
}

bool fw_up_query_slave_status(fw_staging_status_t *out) {
    if (!out) return false;
    fw_up_status_reply_t reply;
    if (!fetch_slave_status(&reply) || !slave_status_crc_ok(&reply)) return false;
    *out = reply.status;
    return true;
}

bool fw_up_log_slave_status(const char *tag, fw_staging_status_t *out) {
    fw_up_status_reply_t reply;
    if (!fetch_slave_status(&reply)) {
        uprintf("slave status (%s): RPC FAILED — slave unresponsive\n", tag);
        return false;
    }
    // Printed either way; the tag says whether to trust the numbers.
    const char *suspect = slave_status_crc_ok(&reply) ? "" : " [CRC BAD — values suspect]";
    const fw_staging_status_t s = reply.status;
    uprintf("slave status (%s): init=%u active=%u erase_pending=%u erase=%u/%u "
            "next_off=%lu begin_calls=%u chunk_calls=%u chunk_errs=%u "
            "last_chunk_off=%lu last_ack=0x%02x refusal=%s last_commit_ack=0x%02x "
            "pd_calls=%u pd_advances=%u%s\n",
            tag,
            (unsigned)s.initialized, (unsigned)s.fw_up_active, (unsigned)s.erase_pending,
            (unsigned)s.erase_sector_next, (unsigned)s.erase_sector_count,
            (unsigned long)s.next_offset,
            (unsigned)s.begin_handler_calls, (unsigned)s.chunk_handler_calls,
            (unsigned)s.chunk_handler_errors,
            (unsigned long)s.last_chunk_offset, (unsigned)s.last_chunk_ack,
            fw_chunk_refusal_name(s.last_chunk_refusal), (unsigned)s.last_commit_ack,
            (unsigned)s.process_deferred_calls, (unsigned)s.process_deferred_advances, suspect);
    if (!slave_status_crc_ok(&reply)) return false;
    if (out) *out = s;
    return true;
}

// Asks the slave when the ack is ambiguous. True: refused (re-flash); false: a link
// failure (retry COMMIT).
// ⚠️ fw_up_active cannot decide it: finalize clears it on success and refusal alike.
// The recorded verdict does. Decision: fw_up_classify_commit_failure()
// (base/fw_up_verdict.c, unit-tested).
bool fw_up_slave_refused_commit(uint8_t slave_ack, const char *tag) {
    // No RPC for a self-describing ack (this runs on the main loop).
    if (fw_up_commit_ack_is_self_describing(slave_ack)) {
        uprintf("%s: slave REFUSED (ack=0x%02x) -> data failure\n", tag, slave_ack);
        return true;
    }
    fw_staging_status_t s        = {0};
    bool                status_ok = fw_up_query_slave_status(&s);
    enum fw_up_commit_verdict verdict =
        fw_up_classify_commit_failure(slave_ack, status_ok, s.last_commit_ack);

    if (!status_ok) {
        uprintf("%s: slave ack=0x%02x and the status probe failed too "
                "-> assuming link failure\n", tag, slave_ack);
    } else if (verdict == FW_UP_COMMIT_REFUSED) {
        uprintf("%s: slave ack=0x%02x lost, but its recorded verdict is REFUSED "
                "(last_commit_ack=0x%02x) -> data failure\n",
                tag, slave_ack, (unsigned)s.last_commit_ack);
    } else {
        uprintf("%s: slave ack=0x%02x, recorded verdict 0x%02x (active=%u next_off=%lu) "
                "-> link failure, COMMIT is safe to retry\n",
                tag, slave_ack, (unsigned)s.last_commit_ack,
                (unsigned)s.fw_up_active, (unsigned long)s.next_offset);
    }
    return verdict == FW_UP_COMMIT_REFUSED;
}

// Routes by `op`. BEGIN / CHUNK / COMMIT check the CRC and exact sizes, so a misrouted
// op gets no valid ACK. STATUS is read-only and checks only out_len (it answers the
// oversized diagnostic probe).
void user_sync_flash_stage_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (!in_data || in_len < 8) return;   // need at least crc32 + op
    uint32_t op;
    memcpy(&op, &((const uint8_t *)in_data)[4], sizeof(op));
    switch (op) {
        case FLASH_STAGE_BEGIN:  flash_stage_begin (in_len, in_data, out_len, out_data); break;
        case FLASH_STAGE_CHUNK:  flash_stage_chunk (in_len, in_data, out_len, out_data); break;
        case FLASH_STAGE_COMMIT: flash_stage_commit(in_len, in_data, out_len, out_data); break;
        case FLASH_STAGE_STATUS: flash_stage_status(in_len, in_data, out_len, out_data); break;
        case FLASH_STAGE_VERSIONS: flash_stage_versions(in_len, in_data, out_len, out_data); break;
        case FLASH_STAGE_HW_UID: flash_stage_hw_uid(in_len, in_data, out_len, out_data); break;
        default: break;   // unknown op — leave out_data untouched → master retries
    }
}

// Restarts the slave with the master; otherwise the master hangs on the boot splash.
// The restart is deferred to housekeeping, so the ACK goes out first.
void user_sync_reset_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len != sizeof(poly_reset_sync_t) || !in_data || out_len != sizeof(poly_sync_reply_t) || !out_data) return;
    const poly_reset_sync_t *msg = (const poly_reset_sync_t *)in_data;
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    if (crc32 != msg->crc32 || msg->magic != POLY_RESET_MAGIC) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }
    if (msg->action == RESET_ACTION_APPLY) {
        // Refused without a valid staged image (the master must re-stage).
        if (!fw_staging_has_valid_staged_image()) {
            ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
            return;
        }
        fw_staging_arm_apply();    // housekeeping_task_user() → fw_staging_apply_and_reboot()
    } else if (msg->action == RESET_ACTION_REBOOT) {
        // Reboot only; optionally stores the new handedness first (poly_reset_sync_t).
        if (msg->set_handedness) {
            // Record only (~20 ms split budget; the writes can erase). The reboot
            // path calls poly_hand_flush_pending().
            poly_hand_set_pending(msg->is_left != 0);
        }
        fw_staging_arm_reboot();   // housekeeping_task_user() → mcu_reset()
    } else {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
        return;
    }
    ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK;
}

// --- The slave's bundle versions (master side; fw_up_versions_reply_t) ---
// A failed or CRC-bad read keeps the previous answer and retries.
#define SLAVE_VERSIONS_RETRY_MS 1000u
static uint16_t s_slave_ver[FONTPACK_BUNDLE_COUNT];
static bool     s_slave_ver_known = false;
static bool     s_slave_ver_stale = true;     // read at boot
// Per bundle: a COMMIT not confirmed on both halves; GET_ID reports it as behind.
static bool     s_slave_ver_uncertain[FONTPACK_BUNDLE_COUNT];
static uint32_t s_slave_ver_next  = 0;

static bool query_slave_versions(fw_up_versions_reply_t *reply) {
    fw_up_status_request_t req = { .crc32 = 0, .op = FLASH_STAGE_VERSIONS, .dummy = 0 };
    memset(reply, 0, sizeof(*reply));
    if (!transaction_rpc_exec(USER_SYNC_FLASH_STAGE, sizeof(req), &req, sizeof(*reply), reply)) {
        return false;
    }
    return reply->count == FONTPACK_BUNDLE_COUNT &&
           reply->crc32 == crc32_1byte((const uint8_t *)reply + 4, sizeof(*reply) - 4, 0);
}

bool fw_up_query_slave_hw_uid(uint8_t uid[8]) {
    memset(uid, 0, 8);
    if (!is_transport_connected()) return false;
    fw_up_status_request_t req = { .crc32 = 0, .op = FLASH_STAGE_HW_UID, .dummy = 0 };
    for (uint8_t attempt = 0; attempt < 2; ++attempt) {
        fw_up_hw_uid_reply_t reply;
        memset(&reply, 0, sizeof(reply));
        if (!transaction_rpc_exec(USER_SYNC_FLASH_STAGE, sizeof(req), &req, sizeof(reply), &reply)) {
            continue;
        }
        if (reply.magic != FW_UP_HW_UID_MAGIC ||
            reply.crc32 != crc32_1byte((const uint8_t *)&reply + 4, sizeof(reply) - 4, 0)) {
            continue;   // an older slave leaves the reply zeroed: no magic
        }
        if (reply.valid != 1u) return false;
        memcpy(uid, reply.uid, 8);
        return true;
    }
    return false;
}

void fw_up_slave_versions_tick(void) {
    // A link change forgets the cache: the slave may have been reflashed or swapped.
    static bool s_link_up = false;
    const bool up = is_transport_connected();
    if (up != s_link_up) {
        s_link_up = up;
        s_slave_ver_stale = true;
        // Not before a deadline a COMMIT set (the slave reloads later). "Pending" is
        // at most 3 s ahead, so an old deadline does not look future after a wrap.
        const uint32_t now = timer_read32();
        if ((uint32_t)(s_slave_ver_next - now) > 3u * SLAVE_VERSIONS_RETRY_MS) {
            s_slave_ver_next = now;
        }
        if (s_slave_ver_known) {
            s_slave_ver_known = false;
            poly_state_touch();   // the V block just changed back to the master's
        }
    }
    if (!s_slave_ver_stale || timer_expired32(timer_read32(), s_slave_ver_next) == false) {
        return;
    }
    s_slave_ver_next = timer_read32() + SLAVE_VERSIONS_RETRY_MS;
    if (!is_transport_connected()) {
        return;
    }
    fw_up_versions_reply_t reply;
    if (!query_slave_versions(&reply)) {
        return;   // an older slave never answers this op: the master's versions stand
    }
    bool changed = !s_slave_ver_known || memcmp(s_slave_ver, reply.ver, sizeof(s_slave_ver)) != 0;
    bool was_uncertain = false;
    for (uint8_t b = 0; b < FONTPACK_BUNDLE_COUNT; ++b) {
        was_uncertain = was_uncertain || s_slave_ver_uncertain[b];
        s_slave_ver_uncertain[b] = false;
    }
    memcpy(s_slave_ver, reply.ver, sizeof(s_slave_ver));
    s_slave_ver_known = true;
    s_slave_ver_stale = false;
    if (was_uncertain && !changed) {
        poly_state_touch();   // the V block leaves its conservative value
    }
    if (changed) {
        uprint("Slave bundle versions:");
        for (uint8_t b = 0; b < FONTPACK_BUNDLE_COUNT; ++b) uprintf(" %u", (unsigned)s_slave_ver[b]);
        uprint("\n");
        poly_state_touch();
    }
}

// After a COMMIT both halves ACKed: record the version now, confirm by a read 3 s
// later (the slave's reload is deferred).
void fw_up_note_slave_bundle(uint8_t bundle, uint16_t version) {
    if (bundle < FONTPACK_BUNDLE_COUNT && s_slave_ver_known) {
        s_slave_ver[bundle] = version;
    }
    s_slave_ver_stale = true;
    s_slave_ver_next  = timer_read32() + 3u * SLAVE_VERSIONS_RETRY_MS;
}

bool fw_up_slave_bundle_version(uint8_t bundle, uint16_t *ver) {
    // Not while a confirming read is pending.
    const bool known = s_slave_ver_known && !s_slave_ver_stale && bundle < FONTPACK_BUNDLE_COUNT;
    if (ver) *ver = known ? s_slave_ver[bundle] : 0u;
    return known;
}

void fw_up_slave_versions_invalidate(uint8_t bundle) {
    if (bundle < FONTPACK_BUNDLE_COUNT && !s_slave_ver_uncertain[bundle]) {
        s_slave_ver_uncertain[bundle] = true;
        poly_state_touch();   // the V block for this bundle just went below both
    }
    // Same delay as fw_up_note_slave_bundle(): the slave reloads later.
    s_slave_ver_stale = true;
    s_slave_ver_next  = timer_read32() + 3u * SLAVE_VERSIONS_RETRY_MS;
}

uint16_t fw_up_reported_bundle_version(uint8_t bundle) {
    const uint16_t own = fontpack_bundle_version(bundle);
    if (bundle >= FONTPACK_BUNDLE_COUNT) return own;
    return fw_up_combined_bundle_version(own, s_slave_ver_known, s_slave_ver[bundle],
                                         s_slave_ver_uncertain[bundle]);
}

uint8_t fw_up_send_slave_reset(poly_reset_sync_t *msg) {
    uint8_t ack = send_to_bridge(USER_SYNC_RESET, msg, sizeof(*msg), 20);
    if (!sync_succeeded(ack)) {
        ack = send_to_bridge(USER_SYNC_RESET, msg, sizeof(*msg), 20);
    }
    return ack;
}

// The first relay failure of a burst logs the slave's full status; later ones do not.
// A relayed chunk or a new BEGIN ends the burst.
static bool s_relay_fail_logged = false;

char fw_up_xfer_begin(fw_up_begin_sync_t *msg, bool master_ok, fw_up_xfer_key_t *last,
                      fw_up_xfer_begin_t *out) {
    // ⚠️ The key alone cannot tell a re-poll from a retry of the same image (a refused
    // unsigned image is re-flashed unchanged): a re-poll only comes while
    // fw_up_active. Otherwise the retry skips the erase and Eden can start mid-flash.
    out->new_image = (msg->image_size != last->size || msg->image_crc != last->crc ||
                      msg->bundle != last->bundle) ||
                     !fw_staging_fw_up_active();
    if (out->new_image && master_ok) {
        last->size   = msg->image_size;
        last->crc    = msg->image_crc;
        last->bundle = msg->bundle;
        s_relay_fail_logged = false;
        // Base layer, so plain typing works during the flash.
        poly_prepare_for_flash();
        // Deferred erase like the slave, so USB stays alive: one unit per pass,
        // FW_ERASE_GAP_MS apart. Also halts core1 and sets fw_up_active.
        fw_staging_begin_deferred_target(msg->image_size, msg->image_crc, msg->target);
        // Starts the slave's erase in parallel; readiness is polled below.
        send_to_bridge(USER_SYNC_FLASH_STAGE, msg, sizeof(*msg), 3);
    }
    // One poll; the host re-polls, so the main loop advances both erases.
    out->slave_ack   = master_ok ? send_to_bridge(USER_SYNC_FLASH_STAGE, msg, sizeof(*msg), 1)
                                 : SYNC_GIVEUP;   // never asked: the master rejected the image
    out->slave_ok    = (out->slave_ack == SYNC_ACK);
    out->master_done = !fw_staging_erase_pending();
    if (!master_ok) return '!';
    return (out->slave_ok && out->master_done) ? '.' : '~';
}

bool fw_up_xfer_block(uint32_t offset, const uint8_t *data, uint32_t len, uint32_t *resume, bool *relay_ok) {
    // Identity-bound reply (fw_up_chunk_reply_t).
    const bool relayed = fw_up_relay_chunk_to_slave(offset, data, len, "FW_UP_BLOCK");
    bool ok = relayed;
    if (ok) {
        ok = fw_staging_write_chunk(offset, data, (uint8_t)len);
        if (!ok) uprintf("FW_UP_BLOCK: master staging write FAILED offset=%lu\n", (unsigned long)offset);
    }
    if (relay_ok) *relay_ok = relayed;
    uint32_t next = fw_staging_next_offset();
    if (!ok) {
        // The lower cursor; the master's when the slave is unreachable.
        fw_staging_status_t st;
        bool                have_st;
        if (!relayed && !s_relay_fail_logged) {
            s_relay_fail_logged = true;
            have_st             = fw_up_log_slave_status("chunk-fail", &st);
        } else {
            have_st = fw_up_query_slave_status(&st);
        }
        if (have_st && st.next_offset < next) {
            next = st.next_offset;
        }
        uprintf("FW_UP_BLOCK: NACK offset=%lu len=%lu resume=%lu\n",
                (unsigned long)offset, (unsigned long)len, (unsigned long)next);
    }
    if (relayed) s_relay_fail_logged = false;
    if (resume) *resume = next;
    return ok;
}

bool fw_up_xfer_chunk(uint8_t *data, uint8_t length, uint8_t cmd, const char *tag, bool *relay_ok) {
    uint32_t offset;
    memcpy(&offset, &data[2], 4);
    uint32_t   resume = 0;
    const bool ok     = fw_up_xfer_block(offset, &data[6], FW_UP_CHUNK_SIZE, &resume, relay_ok);

    memset(data, 0, length);
    data[0] = 'P';
    data[1] = cmd;
    data[2] = ok ? '.' : '!';
    if (!ok) {
        memcpy(&data[3], &resume, 4);
        uprintf("%s: NACK offset=%lu resume=%lu\n", tag, (unsigned long)offset, (unsigned long)resume);
    }
    return ok;
}

uint8_t fw_up_xfer_commit_slave(void) {
    fw_up_commit_sync_t commit_msg = { .crc32 = 0, .op = FLASH_STAGE_COMMIT };
    return send_to_bridge(USER_SYNC_FLASH_STAGE, &commit_msg, sizeof(commit_msg), 10);
}
