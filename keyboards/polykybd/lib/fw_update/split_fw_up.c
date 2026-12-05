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

// ---------------------------------------------------------------------------
// HID firmware update — master-side chunk relay
// ---------------------------------------------------------------------------

// Relay one upload chunk to the slave with up to 10 retries. Builds the CRC'd
// fw_up_chunk_sync_t (op = FLASH_STAGE_CHUNK) and sends USER_SYNC_FLASH_STAGE,
// accepting only an identity-bound reply whose write cursor advanced PAST `offset`
// (so a stale previous-chunk ACK can't silently desynchronise the two halves'
// cursors). Returns true on a slave ACK. Shared by the firmware-update and
// font-pack chunk paths, which used to carry a byte-identical copy of this loop.
// When `log_tag` is non-NULL and debug is enabled it logs each retry (the
// firmware-update path passes "FW_UP_CHUNK"); the font-pack path passes NULL
// for a quiet relay, matching its prior behaviour.
bool fw_up_relay_chunk_to_slave(uint32_t offset, const uint8_t *chunk_data, uint32_t len, const char *log_tag) {
    if (len == 0 || len > FW_UP_RELAY_CHUNK_MAX) return false;
    // Only the header and `len` data bytes go on the wire (72 bytes for a HID
    // chunk, 252 for a full pipe chunk), and the CRC covers exactly those.
    const uint8_t      wire_len = (uint8_t)(FW_UP_CHUNK_HDR + len);
    fw_up_chunk_sync_t chunk_msg;
    chunk_msg.op     = FLASH_STAGE_CHUNK;
    chunk_msg.offset = offset;
    chunk_msg.len    = len;
    memcpy(chunk_msg.data, chunk_data, len);
    chunk_msg.crc32 = crc32_1byte(&((const uint8_t *)&chunk_msg)[4], wire_len - 4, 0);
    uint8_t slave_ack = SYNC_GIVEUP;   // no answer yet
    // What each failed attempt got back, for the line printed when all of them fail.
    // stale_ack: an ACK whose cursor is not past this chunk (a reply to an earlier one).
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
    // Printed without debug_enable: a field log has only this to say why a chunk
    // was NACKed (2026-10-21: three NACKs in a font-pack flash and no reason).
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

// ---------------------------------------------------------------------------
// HID firmware update — slave-side split transaction handlers
// ---------------------------------------------------------------------------

// Diagnostic status query: slave returns its fw_staging internal counters
// + state so the master can uprintf them after a failed chunk to distinguish
// "slave hung before handler" vs "slave handler ran and rejected".  See
// FW_UP_DEBUG_NOTES.md.
static void flash_stage_status(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (out_len != sizeof(fw_up_status_reply_t) || !out_data) return;
    // The request payload only exists to give the framework something to send;
    // CRC verification is best-effort — we still want to return a status snapshot
    // even if the request CRC is corrupt, since the CRC will most likely fail
    // exactly when something is wrong on the link.
    fw_up_status_reply_t *reply = (fw_up_status_reply_t *)out_data;
    fw_staging_get_status(&reply->status);
    reply->crc32 = crc32_1byte((const uint8_t *)&reply->status, sizeof(reply->status), 0);
    (void)in_len;
    (void)in_data;
}

// Read-only: this half's per-bundle content_version (protocol v20). Guards the
// exact reply size like BEGIN/CHUNK/COMMIT, so a probe sized for another op
// never lands here.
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

// Read-only: this half's flash unique ID (protocol v37, cmd 50). The ID was read
// at boot (lib/drivers/hw_uid.h), so this handler touches no flash.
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

// Slave schedules staging erase and reports readiness back to master.
//
// Protocol:
//   New image   : start deferred erase, return SYNC_ACK_SIG ("erase started, not ready").
//   Re-poll     : SYNC_BUSY while erasing, SYNC_ACK once complete.
//                 s_begun_size/crc are NOT reset on "done" — additional polls of the
//                 same image return SYNC_ACK without re-triggering the erase, so a
//                 UART-missed ACK does not cause an unnecessary full re-erase cycle.
//   Dirty retry : if chunks were written since the last erase (partial previous attempt),
//                 re-erase before allowing more writes (NOR flash needs erase before 0→1).
//
// The deferred erase is rate-limited to one sector per 70 ms in housekeeping so
// the split UART stays responsive between 50 ms erase blackouts.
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
        // ⚠️ Resolve and VALIDATE the slot before recording this identity. Caching
        // s_begun_* first meant a refused bundle was remembered as "begun", so an
        // identical retry (send_to_bridge then retried a refusal; a host BEGIN
        // retry still repeats it) took the same_image path below, skipped this
        // validation entirely, found no erase pending and could ACK a bundle we
        // had just refused, against whatever slot was last set. Pre-existing;
        // found in review of the refusal relabel.
        if (msg->target == FW_TARGET_FONTPACK) {
            uint32_t slot_off = 0, slot_size = 0;
            if (!fontpack_slot(msg->bundle, &slot_off, &slot_size)) {
                // Unknown bundle id — REFUSE (not a CRC error: the frame was fine,
                // we understood it and will not stage to a stale slot). Retrying
                // cannot help; the halves disagree about the bundle layout. Nothing
                // has been recorded, so a repeat request is refused again.
                ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
                return;
            }
            // FONTPACK: point the stager at this bundle's fixed slot before erasing.
            fw_staging_set_fontpack_slot(slot_off, slot_size);
        } else if (msg->target == FW_TARGET_DOOMWAD) {
            // The doom WHX slot is fixed (upper resource region).
            fw_staging_set_fontpack_slot(FW_DOOMWAD_SLOT_OFF, FW_DOOMWAD_SLOT_SIZE);
        } else if (msg->target == FW_TARGET_DOOMPACK) {
            // The executable engine pack slot is fixed (top 248 KB, below the EEPROM —
            // docs/design/doom-pack.md; the slave's drone runs the same pack).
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

    // Re-poll: same image. SYNC_BUSY, not SYNC_CRC32_ERR — this is a perfectly
    // normal "not yet", and calling it a CRC error is what made that value
    // meaningless. The master's decision here is `ack == SYNC_ACK` either way, so
    // an old master facing this new value still just keeps polling.
    const uint8_t retry = fw_staging_begin_retry();
    if (retry == FW_BEGIN_RETRY_BUSY) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_BUSY;
        return;
    }

    // Erase done. BEGIN again in two cases (fw_stage_begin_retry, base/fw_stage.h):
    // chunks were written since the last erase (retry after a partial failure; NOR
    // flash bits cannot go 0→1 without erasing first), or a COMMIT ended the stream
    // before the first chunk, so no stream is open and every chunk would be refused.
    if (retry == FW_BEGIN_RETRY_RESTART) {
        fw_staging_begin_deferred_target(msg->image_size, msg->image_crc, msg->target);
        uprintf("slave FW_UP_BEGIN: same image again, erase restarted\n");
        ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK_SIG;
        return;
    }

    // Staging is clean and erase is complete.  Keep s_begun_size/crc set so
    // subsequent polls of the same image also return SYNC_ACK without restarting.
    uprintf("slave FW_UP_BEGIN: erase complete, ready\n");
    ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK;
}

// Slave writes one firmware chunk to its staging area.
// Replies with the identity-bound fw_up_chunk_reply_t (ack + post-RPC write
// cursor) so the master can tell a genuine ACK from a stale previous reply —
// see the struct comment in split_fw_up.h.
static void flash_stage_chunk(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    // Variable length: the header plus msg->len data bytes, 1..FW_UP_RELAY_CHUNK_MAX.
    // A message whose in_len disagrees with its own len field is malformed and gets
    // no reply, like a wrong-sized message before (the master retries).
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
        // Step 1: slave actually writes the chunk into its staging buffer.
        // 56 B per chunk → s_page_buf; every FLASH_PAGE_SIZE/56 ≈ 5 chunks
        // the buffer fills and flush_page() halts core1 via PSM, disables
        // IRQs, runs flash_range_program (~5 ms), restores IRQs, restarts
        // core1.  ~1100 page writes over a full fw_up.  If any of these
        // wedges the next chunk RPC, the master log will stop logging
        // chunks and `slave status (chunk-fail)` will show whether the
        // slave is fully hung or just slow.
#ifdef FW_UP_CHUNK_NOOP_PROBE
        // PROBE (run 4): skip ONLY the staging write — keep the in_len guard and
        // the CRC check above (the 2026-05-20 "verified transport baseline"
        // b4a939f6 did exactly this and streamed every chunk).  The run-3/4
        // bracket probe proved a same-size 64 B FW_UP_STATUS txn round-trips on
        // the slave microseconds before this chunk, so the only change from that
        // streaming baseline is removing fw_staging_write_chunk:
        //   chunks ACK now    -> the wedge is inside fw_staging_write_chunk
        //   chunks still fail  -> the FW_UP_CHUNK transaction dispatch itself
        //                         wedges (or the slave isn't running this build)
        // See config.h FW_UP_CHUNK_NOOP_PROBE / docs/archive/fw-up-baseline.md (run 4).
        bool ok = true;
#else
        bool ok = fw_staging_write_chunk(msg->offset, msg->data, (uint8_t)msg->len);
#endif
        // A rejected write is a REFUSAL, not a CRC error — the frame checked out
        // above; the stager declined the offset. (The relay still retries, and the
        // next_offset invariant still guards a stale reply.)
        ack = ok ? SYNC_ACK : SYNC_NACK_REFUSED;
    }
    fw_staging_note_chunk_call(msg->offset, ack);
    reply->ack         = ack;
    reply->next_offset = fw_staging_next_offset();
}

// Slave verifies staged CRC and arms the commit flag.
// The actual flash apply is deferred to housekeeping_task_user() so the ACK
// can be returned before the split link goes dark during the reboot.
static void flash_stage_commit(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len != sizeof(fw_up_commit_sync_t) || !in_data || out_len != sizeof(poly_sync_reply_t) || !out_data) return;
    // Verify the request CRC (covers the `op` selector) so COMMIT carries the same
    // size + integrity guard as BEGIN/CHUNK — send_to_bridge always fills a valid
    // CRC, so this only rejects a corrupted/misrouted frame, which the master retries.
    const fw_up_commit_sync_t *msg = (const fw_up_commit_sync_t *)in_data;
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    if (crc32 != msg->crc32) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }
    // Defer the heavy FONTPACK reload out of this transaction callback: the
    // ~50 ms full-body verify+reassemble overran the ~20 ms split-transaction
    // window, so the master timed out and mis-reported COMMIT as a CRC failure
    // even though the pack loaded. Firmware-target finalize is O(1) (unaffected).
    bool ok = fw_staging_finalize_defer_reload();
    // A refusal gets SYNC_NACK_REFUSED, NOT SYNC_CRC32_ERR. We answered and the
    // answer is "no": the master must re-flash, whereas SYNC_CRC32_ERR asks it to
    // retry — which for a genuinely bad staged image just fails again. The garbled
    // request above keeps SYNC_CRC32_ERR, because there a retry is exactly right.
    uint8_t ack = ok ? SYNC_ACK : SYNC_NACK_REFUSED;
    // Recorded so a STATUS probe can still report this verdict if the reply below
    // never reaches the master (the case that made the two indistinguishable).
    fw_staging_note_commit_ack(ack);
    ((poly_sync_reply_t *)out_data)->ack = ack;
}

// Read-only STATUS probe of the other half (master side). Returns false when the
// RPC fails or the reply's own CRC does not check out — a corrupted snapshot must
// not be believed, since the caller uses it to decide whether a flash landed.
//
// Uses transaction_rpc_exec directly: send_to_bridge hardcodes the 1-byte
// poly_sync_reply_t and cannot carry this bigger struct.
// The bare RPC. Split out so the logger can still PRINT a snapshot whose CRC does
// not check out (labelled as suspect) while the decision path below refuses it — a
// corrupt snapshot is worth seeing but must never be acted on.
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

// Classify a non-ACK COMMIT ack, asking the slave directly when the ack itself is
// ambiguous. Returns true when the slave REFUSED (a data failure: re-flash), false
// when this looks like a link failure (retrying the COMMIT is free and usually works).
//
// ⚠️ fw_up_active is NOT a usable discriminator on its own: finalize clears it
// whether it succeeded or refused, so "cleared" is equally consistent with a
// refusal and with a SUCCESS whose ack was lost in transit. Treating that as a
// refusal would turn the common lost-ack case — which a single free COMMIT retry
// fixes — into a full re-stream of the pack. So we read the recorded verdict.
// The DECISION itself is fw_up_classify_commit_failure() in base/fw_up_verdict.c —
// pure and unit-tested (base/tests/fw_up_verdict_tests.cpp). What stays here is the
// I/O the decision needs and the diagnostics a field log is read from.
bool fw_up_slave_refused_commit(uint8_t slave_ack, const char *tag) {
    // Short-circuit before any RPC: a refusal is self-describing, and this runs
    // inside raw_hid_receive() on the main loop.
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

// Single slave-side dispatcher for the flash-staging stream.  Reads the `op`
// word (immediately after the CRC32) and routes to the per-op handler above.
// BEGIN / CHUNK / COMMIT each verify the request CRC32 (which covers `op`) and
// guard their exact in_len/out_len — so a corrupted or misrouted op lands on a
// size/CRC mismatch and the handler returns without a valid ACK, which the master
// reads as a failure and retries.  STATUS is intentionally best-effort: un-CRC'd
// and guarding only on out_len (so it can still answer the deliberately-oversized
// diagnostic probe) — it is read-only, so a misroute to it is harmless.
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

// Master commands the slave to restart, so BOTH halves come back together (like a
// replug).  Without this the slave keeps running its old firmware / stale state,
// and the rebooted master cannot re-establish the split link — it hangs on the
// boot splash (the right half's "SPLIT 72").  ONE transaction (USER_SYNC_RESET)
// serves every restart path; the `action` byte selects apply-and-reboot vs plain
// reboot.  Guarded by a magic + CRC (and, for apply, a valid-staged-image check)
// so a stray transaction can never trigger an unexpected reset.  The restart is
// deferred to the slave's housekeeping so we ACK the master before our split link
// goes dark.
void user_sync_reset_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len != sizeof(poly_reset_sync_t) || !in_data || out_len != sizeof(poly_sync_reply_t) || !out_data) return;
    const poly_reset_sync_t *msg = (const poly_reset_sync_t *)in_data;
    uint32_t crc32 = crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0);
    if (crc32 != msg->crc32 || msg->magic != POLY_RESET_MAGIC) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }
    if (msg->action == RESET_ACTION_APPLY) {
        // Install the staged image, then reboot — reject unless a valid image is
        // staged. REFUSED, not a CRC error: the master must re-stage, and the log
        // line it prints (ack=0x%02x) can now say which of the two happened.
        if (!fw_staging_has_valid_staged_image()) {
            ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
            return;
        }
        fw_staging_arm_apply();    // housekeeping_task_user() → fw_staging_apply_and_reboot()
    } else if (msg->action == RESET_ACTION_REBOOT) {
        // Reboot only (QK_REBOOT path). Handedness-change carrier (see
        // poly_reset_sync_t): when requested, persist this (slave) half's new
        // handedness stamp before the reboot so it comes up on the corrected
        // left/right assignment.  Plain QK_REBOOT leaves this zero.
        if (msg->set_handedness) {
            // Record only. This is a split-transaction callback (~20 ms budget)
            // and both writes it needs -- the EEPROM byte, which can trigger a
            // wear-levelling consolidation, and the handedness stamp, which can
            // erase a sector -- are far too slow to do here. housekeeping's
            // reboot path calls poly_hand_flush_pending() before mcu_reset().
            poly_hand_set_pending(msg->is_left != 0);
        }
        fw_staging_arm_reboot();   // housekeeping_task_user() → mcu_reset()
    } else {
        // Unknown action — refuse rather than guess (magic+CRC already passed, so
        // this only happens on a genuinely malformed request).
        ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
        return;
    }
    ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK;
}

// ── The slave's bundle versions (master side, protocol v20) ──────────────────
// See fw_up_versions_reply_t. Unknown until the slave answers once; a failed or
// CRC-bad read keeps the previous answer and retries on the next tick.
#define SLAVE_VERSIONS_RETRY_MS 1000u
static uint16_t s_slave_ver[FONTPACK_BUNDLE_COUNT];
static bool     s_slave_ver_known = false;
static bool     s_slave_ver_stale = true;     // read at boot
// Per bundle: a COMMIT that did not succeed on both halves, not yet confirmed by
// a read. GET_ID then reports below both halves (fw_up_combined_bundle_version).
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
    // A link drop can hide a slave that was reflashed or swapped meanwhile, so
    // any change of the link state forgets the cache: the master reports its own
    // versions until a fresh read lands (review of #317).
    static bool s_link_up = false;
    const bool up = is_transport_connected();
    if (up != s_link_up) {
        s_link_up = up;
        s_slave_ver_stale = true;
        // Read again soon, but never before a deadline a COMMIT set: the slave
        // reloads a committed bundle in its housekeeping, and an early read
        // could return the old version (fw_up_note_slave_bundle and
        // fw_up_slave_versions_invalidate both wait for it).
        // "Pending" means at most 3 s ahead: a deadline from long ago would
        // otherwise look like a future one once the 32-bit timer wraps.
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

// After a COMMIT BOTH halves acknowledged. The slave's font-table reload is
// deferred to its housekeeping, so an immediate read could still return the old
// version and make a perfect flash look like it missed a half. Record what the
// slave committed now, and confirm it with a read a few seconds later.
void fw_up_note_slave_bundle(uint8_t bundle, uint16_t version) {
    if (bundle < FONTPACK_BUNDLE_COUNT && s_slave_ver_known) {
        s_slave_ver[bundle] = version;
    }
    s_slave_ver_stale = true;
    s_slave_ver_next  = timer_read32() + 3u * SLAVE_VERSIONS_RETRY_MS;
}

bool fw_up_slave_bundle_version(uint8_t bundle, uint16_t *ver) {
    // Not while a confirming read is pending: after a COMMIT,
    // fw_up_note_slave_bundle() stores the committed version before the slave
    // has reloaded that bundle in its housekeeping.
    const bool known = s_slave_ver_known && !s_slave_ver_stale && bundle < FONTPACK_BUNDLE_COUNT;
    if (ver) *ver = known ? s_slave_ver[bundle] : 0u;
    return known;
}

void fw_up_slave_versions_invalidate(uint8_t bundle) {
    if (bundle < FONTPACK_BUNDLE_COUNT && !s_slave_ver_uncertain[bundle]) {
        s_slave_ver_uncertain[bundle] = true;
        poly_state_touch();   // the V block for this bundle just went below both
    }
    // Not at once: the slave reloads a committed bundle later, in its
    // housekeeping, so an immediate read could return the old version and clear
    // the flag. Same delay as the read that confirms a successful COMMIT.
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

// The first relay failure of a burst logs the slave's whole status (its cursor, the
// last chunk it saw and why it refused it); the rest of the burst only reads the
// cursor, so a link that fails every chunk does not flood the console. A relayed
// chunk ends the burst, and so does a new BEGIN: a stream that ended on a failure
// must not silence the next stream's first one.
static bool s_relay_fail_logged = false;

char fw_up_xfer_begin(fw_up_begin_sync_t *msg, bool master_ok, fw_up_xfer_key_t *last,
                      fw_up_xfer_begin_t *out) {
    // ⚠️ The key alone cannot tell a re-poll from a RETRY. It outlives the attempt it
    // describes: COMMIT's finalize clears fw_up_active on success and refusal alike,
    // but leaves the key set. The host's answer to a refused unsigned image is "flash
    // again and press A", i.e. the SAME size and CRC, so the retry matched the key and
    // skipped everything below: no poly_prepare_for_flash(), no master erase, and
    // fw_up_active stayed false for the whole stream. Idle was then free to start Eden
    // on the master mid-flash, and its keycaps kept redrawing on Shift (field,
    // 2026-10-09). The slave never had this hole -- it re-erases dirty staging itself.
    // A re-poll only ever arrives while the master's own transfer is still live.
    out->new_image = (msg->image_size != last->size || msg->image_crc != last->crc ||
                      msg->bundle != last->bundle) ||
                     !fw_staging_fw_up_active();
    if (out->new_image && master_ok) {
        last->size   = msg->image_size;
        last->crc    = msg->image_crc;
        last->bundle = msg->bundle;
        s_relay_fail_logged = false;
        // Drop to the base layer + refresh before the flash holds the main loop, so
        // the user can still type plain characters meanwhile.
        poly_prepare_for_flash();
        // The master stages its OWN copy with the deferred erase -- the same path as
        // the slave -- so its USB stays alive: housekeeping drives
        // fw_staging_process_deferred() one erase unit per pass, FW_ERASE_GAP_MS
        // apart (a 4 KB sector for a resource slot). This also halts the
        // master's core1 and sets fw_up_active.
        fw_staging_begin_deferred_target(msg->image_size, msg->image_crc, msg->target);
        // Fire-and-forget: kicks the slave's deferred erase so both halves erase in
        // parallel. Readiness is the poll below (and the host's re-polls).
        send_to_bridge(USER_SYNC_FLASH_STAGE, msg, sizeof(*msg), 3);
    }
    // ONE readiness poll, no retry loop: if either half is not ready the host
    // re-polls after a short delay, letting the main loop advance both erases.
    out->slave_ack   = master_ok ? send_to_bridge(USER_SYNC_FLASH_STAGE, msg, sizeof(*msg), 1)
                                 : SYNC_GIVEUP;   // never asked: the master rejected the image
    out->slave_ok    = (out->slave_ack == SYNC_ACK);
    out->master_done = !fw_staging_erase_pending();
    if (!master_ok) return '!';
    return (out->slave_ok && out->master_done) ? '.' : '~';
}

bool fw_up_xfer_block(uint32_t offset, const uint8_t *data, uint32_t len, uint32_t *resume, bool *relay_ok) {
    // The reply is identity-bound (fw_up_chunk_reply_t), not the bare 1-byte ack: a
    // chunk only counts once the slave's write cursor moved PAST this offset. With
    // the bare ACK a stale reply from the previous chunk desynchronised the cursors
    // (2026-06-10, updates dying at 6% / 83%). A duplicate of an already-staged
    // chunk has next_offset > offset and passes, so re-sends are idempotent.
    const bool relayed = fw_up_relay_chunk_to_slave(offset, data, len, "FW_UP_BLOCK");
    bool ok = relayed;
    if (ok) {
        ok = fw_staging_write_chunk(offset, data, (uint8_t)len);
        if (!ok) uprintf("FW_UP_BLOCK: master staging write FAILED offset=%lu\n", (unsigned long)offset);
    }
    if (relay_ok) *relay_ok = relayed;
    uint32_t next = fw_staging_next_offset();
    if (!ok) {
        // The lower of the two cursors. If the slave is unreachable its cursor is
        // unknown, so report the master's (the sender retries the current chunk).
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
