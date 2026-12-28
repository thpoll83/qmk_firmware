// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// HID transport for flashing the "PlyF" font pack to both halves, on the
// firmware-update machinery (fw_staging with FW_TARGET_FONTPACK). It writes in place
// at the resource region and reloads fonts on commit, with no reboot. The slave
// takes the `target` from BEGIN.

#include "hid_fontpack.h"

#include QMK_KEYBOARD_H
#include "raw_hid.h"
#include "config.h"
#include "lib/fw_update/split_fw_up.h"
#include "lib/split_link/bridge_helper.h"
#include <transactions.h>
#include "lib/drivers/fw_staging.h"
#include "base/fontpack.h"
#include "base/update.h"        // poly_prepare_for_flash()
#include "doom/doom_mode.h"     // doom_mode_active()

#include <print.h>
#include <string.h>
#include "keys_com/poly_keymap.h"

#define HID_DATA_IDX 2

// Bundle of the current BEGIN/CHUNK/COMMIT sequence, for COMMIT's content_version.
static uint8_t s_fontpack_bundle = 0;

// 'P', cmd, status: hid_reply() is boolean and cannot express COMMIT's three
// outcomes. ⚠️ No string literal: in `"P\x52C"` the 'C' joins the hex escape.
static inline void fontpack_reply_status(uint8_t *data, uint8_t cmd, uint8_t status) {
    data[0] = 'P';
    data[1] = cmd;
    data[2] = status;
}

bool hid_fontpack_receive(uint8_t *data, uint8_t length) {
    switch (data[1]) {

        case CMD_FONTPACK_BEGIN: {   // data[2..5]=pack_size, data[6..9]=pack_crc, data[10]=bundle_id
            uint32_t pack_size, pack_crc;
            memcpy(&pack_size, &data[HID_DATA_IDX],     4);
            memcpy(&pack_crc,  &data[HID_DATA_IDX + 4], 4);
            uint8_t  bundle = data[HID_DATA_IDX + 8];
            s_fontpack_bundle = bundle;

            // FONTPACK_BUNDLE_DOOMWAD / _DOOMPACK select the doom slots
            // (docs/design/doom-pack.md): same transport, other slot and finalize.
            bool    is_doomwad  = (bundle == FONTPACK_BUNDLE_DOOMWAD);
            bool    is_doompack = (bundle == FONTPACK_BUNDLE_DOOMPACK);
            uint8_t target      = is_doomwad  ? FW_TARGET_DOOMWAD
                                : is_doompack ? FW_TARGET_DOOMPACK
                                              : FW_TARGET_FONTPACK;

            // An unknown id or a pack bigger than the slot is rejected. Never in game
            // mode: the stager halts core1.
            uint32_t slot_off = 0, slot_size = 0;
            bool     slot_ok;
            if (is_doomwad) {
                slot_off  = FW_DOOMWAD_SLOT_OFF;
                slot_size = FW_DOOMWAD_SLOT_SIZE;
                slot_ok   = true;
            } else if (is_doompack) {
                slot_off  = FW_DOOMPACK_SLOT_OFF;
                slot_size = FW_DOOMPACK_SLOT_SIZE;
                slot_ok   = true;
            } else {
                slot_ok = fontpack_slot(bundle, &slot_off, &slot_size);
            }
            // Doom targets: a magic-sized floor; finalize checks the rest.
            uint32_t min_size  = (is_doomwad || is_doompack) ? 8u : (uint32_t)sizeof(fontpack_header_t);
            bool     master_ok = (slot_ok && !doom_mode_active() &&
                                  pack_size >= min_size && pack_size <= slot_size);
            if (slot_ok) fw_staging_set_fontpack_slot(slot_off, slot_size);

            fw_up_begin_sync_t begin_msg;
            memset(&begin_msg, 0, sizeof(begin_msg));   // padding is in the CRC
            begin_msg.op         = FLASH_STAGE_BEGIN;
            begin_msg.image_size = pack_size;
            begin_msg.image_crc  = pack_crc;
            begin_msg.target     = target;
            begin_msg.bundle     = bundle;
            begin_msg.crc32      = 0;

            // A new image (or bundle) starts the erase once; re-polls do not.
            static fw_up_xfer_key_t s_erased = FW_UP_XFER_KEY_NONE;
            // Dedup for the "slave not ready" line; a new image re-arms it.
            static uint8_t  s_last_begin_slave_ack = 0xFF;
            fw_up_xfer_begin_t r;
            const char status = fw_up_xfer_begin(&begin_msg, master_ok, &s_erased, &r);
            const uint8_t slave_ack   = r.slave_ack;
            const bool    slave_ok    = r.slave_ok;
            const bool    master_done = r.master_done;
            if (r.new_image && master_ok) {
                s_last_begin_slave_ack = 0xFF;
                uprintf("FONTPACK_BEGIN: bundle=%u size=%lu crc=0x%08lx (master+slave staging)\n",
                        bundle, (unsigned long)pack_size, (unsigned long)pack_crc);
            }

            // Master erased but slave not ready: log the slave's answer, on change
            // only. Tells "still erasing" (SYNC_ACK_SIG / SYNC_BUSY) from "not
            // answering" (SYNC_GIVEUP / SYNC_CRC32_ERR); the rig reads only the master.
            if (master_ok && master_done && !slave_ok) {
                if (slave_ack != s_last_begin_slave_ack) {
                    s_last_begin_slave_ack = slave_ack;
                    uprintf("FONTPACK_BEGIN: master erased, slave not ready (bundle=%u slave_ack=0x%02x)\n",
                            bundle, slave_ack);
                    // The slave's fw_staging counters over the read-only STATUS op.
                    fw_up_log_slave_status("begin-not-ready", NULL);
                }
            }

            memset(data, 0, length);
            // '!' invalid size, '.' both halves erased (stream chunks), '~' re-poll
            fontpack_reply_status(data, CMD_FONTPACK_BEGIN, (uint8_t)status);
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FONTPACK_CHUNK: {   // data[2..5]=offset, data[6..]=FW_UP_CHUNK_SIZE bytes
            // Slave first (a chunk counts once its cursor moved past this offset),
            // then the master. A NACK reports the lower of the two cursors.
            (void)fw_up_xfer_chunk(data, length, CMD_FONTPACK_CHUNK, "FONTPACK_CHUNK", NULL);
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FONTPACK_COMMIT: {   // slave finalize+reload, then master finalize+reload (no reboot)
            uint8_t slave_ack = fw_up_xfer_commit_slave();
            bool master_ok = fw_staging_finalize();   // verifies CRC + fontpack_reload()
            bool is_doom = s_fontpack_bundle == FONTPACK_BUNDLE_DOOMWAD ||
                           s_fontpack_bundle == FONTPACK_BUNDLE_DOOMPACK;
            bool slave_ok = (slave_ack == SYNC_ACK);
            bool ok = slave_ok && master_ok;

            // A lost ACK and a bad image need different remedies:
            //   '.' both halves finalized (hid_fontpack.h)
            //   'R' rejected: master CRC mismatch / invalid PlyF, or the slave refused.
            //       The host re-flashes.
            //   'L' master live, slave did not answer. COMMIT is idempotent on both
            //       halves, so the host may resend it.
            // Probe the slave only when its answer is ambiguous (it costs an RPC on
            // the main loop).
            bool slave_refused = !slave_ok && master_ok &&
                                 fw_up_slave_refused_commit(slave_ack, "FONTPACK_COMMIT");
            uint8_t status = fontpack_commit_status(master_ok, slave_ok, slave_refused);
            memset(data, 0, length);
            fontpack_reply_status(data, CMD_FONTPACK_COMMIT, status);
            // content_version whenever the master's copy is live, 'L' included.
            if (master_ok && !is_doom) {
                uint16_t cver = fontpack_bundle_version(s_fontpack_bundle);
                memcpy(&data[3], &cver, 2);
                // The 'V' block combines both halves: record the slave's version.
                if (slave_ok) {
                    fw_up_note_slave_bundle(s_fontpack_bundle, cver);
                }
            }
            // Any other outcome may have changed the slave's copy: re-read its versions.
            if (!is_doom && !(master_ok && slave_ok)) {
                fw_up_slave_versions_invalidate(s_fontpack_bundle);
            }
            const char *outcome = ok ? (is_doom ? "installed" : "live")
                                     : !master_ok    ? "REJECTED (master finalize)"
                                     : slave_refused ? "REJECTED (slave refused)"
                                                     : "UNCONFIRMED (slave ACK lost)";
            if (is_doom) {
                uprintf("FONTPACK_COMMIT: %s slave=0x%02x master=%d -> %s\n",
                        s_fontpack_bundle == FONTPACK_BUNDLE_DOOMWAD ? "DOOMWAD" : "DOOMPACK",
                        slave_ack, master_ok, outcome);
            } else {
                uprintf("FONTPACK_COMMIT: bundle=%u slave=0x%02x master=%d -> %s (present=%d fonts=%u cver=%u)\n",
                        s_fontpack_bundle, slave_ack, master_ok, outcome,
                        fontpack_bundle_present(s_fontpack_bundle), fontpack_font_count(),
                        fontpack_bundle_version(s_fontpack_bundle));
            }
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FONTPACK_STATUS: {   // present, expected_abi, content_version, font_count
            memset(data, 0, length);
            memcpy(data, "P\x53.", 3);
            data[3] = fontpack_present() ? 1 : 0;
            data[4] = (uint8_t)FONTPACK_ABI_VERSION;
            uint16_t cver = fontpack_content_version();
            memcpy(&data[5], &cver, 2);
            // Byte 8 is the high byte (always 0 in older firmware), so no new protocol
            // version: a host that reads byte 7 only shows the count modulo 256.
            data[7] = (uint8_t)fontpack_font_count();
            data[8] = (uint8_t)(fontpack_font_count() >> 8);
            raw_hid_send(data, length);
            uprintf("FONTPACK_STATUS: present=%d abi=%u cver=%u fonts=%u\n",
                    fontpack_present(), (unsigned)FONTPACK_ABI_VERSION,
                    fontpack_content_version(), fontpack_font_count());
            return true;
        }

        default:
            return false;
    }
}
