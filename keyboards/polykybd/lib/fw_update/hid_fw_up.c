// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "hid_fw_up.h"
#include "lib/hid/hid_com.h"   // raw_hid_send_before_reset

#include QMK_KEYBOARD_H
#include "raw_hid.h"
#include "config.h"
#include "split_fw_up.h"
#include "lib/split_link/bridge_helper.h"
#include "polymod_crc32.h"
#include <transactions.h>
#include "lib/drivers/fw_staging.h"
#include "base/update.h"   // poly_prepare_for_flash()
#include "hardware/flash.h"

#include <print.h>
#include <string.h>
#include "keys_com/poly_keymap.h"

#define HID_DATA_IDX 2

bool hid_fw_up_receive(uint8_t *data, uint8_t length) {
    switch (data[1]) {

        case CMD_FW_UP_BEGIN: { // data[2..5]=image_size, data[6..9]=image_crc
            uint32_t image_size, image_crc;
            memcpy(&image_size, &data[HID_DATA_IDX],   4);
            memcpy(&image_crc,  &data[HID_DATA_IDX+4], 4);
            bool master_ok = (image_size > 0 && image_size <= FW_UP_MAX_SIZE);

            fw_up_begin_sync_t begin_msg;
            memset(&begin_msg, 0, sizeof(begin_msg));   // padding is in the CRC
            begin_msg.op         = FLASH_STAGE_BEGIN;
            begin_msg.image_size = image_size;
            begin_msg.image_crc  = image_crc;
            begin_msg.target     = FW_TARGET_FIRMWARE;
            begin_msg.crc32      = 0;

            // Track the image so re-polls from the host don't redo the slave kick.
            static fw_up_xfer_key_t s_erased = FW_UP_XFER_KEY_NONE;
            fw_up_xfer_begin_t r;
            const char status = fw_up_xfer_begin(&begin_msg, master_ok, &s_erased, &r);
            const bool new_image   = r.new_image;
            const uint8_t slave_ack = r.slave_ack;
            const bool slave_ok    = r.slave_ok;
            const bool master_done = r.master_done;
            if (new_image && master_ok) {
                uprintf("FW_UP_BEGIN: new image size=%lu crc=0x%08lx (master+slave staging)\n",
                        image_size, image_crc);
            }

            memset(data, 0, length);
            data[0] = 'P';
            data[1] = CMD_FW_UP_BEGIN;
            data[2] = (uint8_t)status;   // '!' invalid image, '.' both ready, '~' re-poll
            uprintf("FW_UP_BEGIN: slave_ack=0x%02x slave_ok=%d new_image=%d\n",
                    slave_ack, slave_ok, new_image);
            // Log slave state once, at the first poll where the slave is ready.
            static bool s_logged_ready_status = false;
            if (slave_ok && master_done && !s_logged_ready_status) {
                s_logged_ready_status = true;
                fw_up_log_slave_status("begin-ready", NULL);
            }
            // While the slave erases, log its state every 16 polls (~4 s at the
            // host's 250 ms poll), to see erase_sector_next advance.
            // ⚠️ Also accept SYNC_CRC32_ERR: an older slave sends it instead of
            // SYNC_BUSY, and the halves can run different firmware during an update.
            static uint16_t s_pending_poll_count = 0;
            if (!slave_ok && (slave_ack == SYNC_BUSY || slave_ack == SYNC_CRC32_ERR)) {
                if ((++s_pending_poll_count & 0x0F) == 0) {
                    fw_up_log_slave_status("begin-pending", NULL);
                }
            } else {
                s_pending_poll_count = 0;
            }
            if (new_image) {
                // A new image logs again.
                s_logged_ready_status = false;
                s_pending_poll_count = 0;
            }
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FW_UP_CHUNK: { // data[2..5]=offset, data[6..61]=56 bytes of firmware
#ifdef FW_UP_VERBOSE
            uint32_t offset;
            memcpy(&offset, &data[HID_DATA_IDX], 4);
            uprintf("FW_UP_CHUNK: offset=%lu\n", offset);
            // Diagnostic before the first chunk: a small status read, then a 64 B
            // M2S status read (the handler ignores in_len). Small OK + large FAIL:
            // large M2S transfers broken; small FAIL: slave hung after the erase.
            // See docs/archive/fw-up-baseline.md (run 3).
            if (offset == 0) {
                fw_up_log_slave_status("pre-chunk", NULL);
                uint8_t              big_req[64];
                fw_up_status_reply_t big_reply;
                memset(big_req, 0xA5, sizeof(big_req));
                uint32_t st_op = FLASH_STAGE_STATUS;
                memcpy(&big_req[4], &st_op, sizeof(st_op));
                memset(&big_reply, 0, sizeof(big_reply));
                bool big_ok = transaction_rpc_exec(USER_SYNC_FLASH_STAGE,
                                                   sizeof(big_req), big_req,
                                                   sizeof(big_reply), &big_reply);
                uprintf("FW_UP probe: pre-chunk 64B-M2S status xfer -> %s\n",
                        big_ok ? "OK" : "FAILED");
            }
#endif
            // Relay, then the master's write; a NACK has the resume point.
            bool relay_ok = false;
            const bool ok = fw_up_xfer_chunk(data, length, CMD_FW_UP_CHUNK, "FW_UP_CHUNK", &relay_ok);
#ifdef FW_UP_VERBOSE
            uprintf("FW_UP_CHUNK: slave_ack=0x%02x master_write_ok=%d\n", relay_ok ? SYNC_ACK : SYNC_GIVEUP, ok);
#else
            (void)ok;
#endif
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FW_UP_SIGNATURE: { // data[2]=part(0/1), data[3..34]=32 sig bytes
            // The 64-byte Ed25519 signature in two parts; verified at COMMIT.
            static uint8_t s_sig_buf[FW_SIG_LEN];
            uint8_t part = data[HID_DATA_IDX];
            bool ok = (part < 2);
            if (ok) {
                memcpy(&s_sig_buf[(uint16_t)part * 32], &data[HID_DATA_IDX + 1], 32);
                if (part == 1) {
                    fw_staging_set_signature(s_sig_buf);
                }
            }
            memset(data, 0, length);
            memcpy(data, ok ? "P\x45." : "P\x45!", 3);
            raw_hid_send(data, length);
            uprintf("FW_UP_SIGNATURE: part=%u %s\n", part, ok ? "stored" : "BAD");
            return true;
        }

        case CMD_FW_UP_COMMIT: { // verify staged CRC on both halves (no apply/reboot yet)
            // Slave first, then the master. Finalize verifies the CRC, clears
            // fw_up_active and restarts core1; it does not apply (FW_UP_APPLY does).
            // 'x' cancels a pending confirmation. ⚠️ HID may only deny: an
            // attacker on the flash channel can send anything a host can.
            if (data[2] == 'x' && fw_staging_awaiting_confirm()) {
                fw_staging_confirm_answer(false);
            }
            // While the prompt is up the host re-polls COMMIT; the slave already
            // committed, and re-running its finalize re-erases its 4 KB header sector.
            uint8_t slave_ack = fw_staging_confirm_in_progress()
                                    ? SYNC_ACK
                                    : fw_up_xfer_commit_slave();
            bool master_ok = fw_staging_finalize();
            bool ok = (slave_ack == SYNC_ACK) && master_ok;
            // Logs whether a non-ACK slave refused or lost its answer ('!' cannot say).
            if (!ok && slave_ack != SYNC_ACK && !fw_staging_awaiting_confirm()) {
                (void)fw_up_slave_refused_commit(slave_ack, "FW_UP_COMMIT");
            }
            memset(data, 0, length);
            // '.' ok, '?' awaiting keyboard confirmation (re-poll), 'S' not validly
            // signed, '!' staged CRC mismatch.
            const bool awaiting = fw_staging_awaiting_confirm();
            const char *status = ok       ? "P\x42."
                               : awaiting ? "P\x42?"
                               : fw_staging_refused_unsigned() ? "P\x42S"
                                                               : "P\x42!";
            memcpy(data, status, 3);
            uprintf("FW_UP_COMMIT: slave_ack=0x%02x master_finalize=%d%s\n",
                    slave_ack, master_ok,
                    awaiting ? " (awaiting keyboard confirmation)"
                             : fw_staging_refused_unsigned() ? " (refused: unsigned)" : "");
            raw_hid_send(data, length);
            return true;
        }

        case CMD_FW_UP_APPLY: {
            // The self-flash writes sector 0 last, with VTOR in RAM
            // (docs/archive/fw-up-baseline.md "Phase 2 — run 2"). A failure is
            // BOOTSEL/UF2-recoverable.
            bool ok = fw_staging_has_valid_staged_image();
            memset(data, 0, length);
            memcpy(data, ok ? "P\x44." : "P\x44!", 3);
            // The apply reboots this half; the host must have the verdict first.
            if (ok) {
                raw_hid_send_before_reset(data, length);
            } else {
                raw_hid_send(data, length);
            }
            uprintf("FW_UP_APPLY: master self-apply %s\n",
                    ok ? "armed (rebooting…)" : "REJECTED (no valid staged image)");
            if (ok) {
                // The slave applies and reboots too: a master-only reboot leaves a
                // stale slave, and the master hangs on the boot splash.
                poly_reset_sync_t apply_msg = { .crc32 = 0, .magic = POLY_RESET_MAGIC,
                                                .action = RESET_ACTION_APPLY };
                // See fw_up_send_slave_reset(). The slave apply is idempotent.
                uint8_t slave_ack = fw_up_send_slave_reset(&apply_msg);
                uprintf("FW_UP_APPLY: slave apply+reboot (USER_SYNC_RESET) ack=0x%02x\n", slave_ack);
                fw_staging_arm_apply();   // housekeeping → fw_staging_apply_and_reboot()
            }
            return true;
        }

        case CMD_FW_UP_GET_VERSION: { // version string + fw_size + fw_crc
            uint32_t fw_size = fw_staging_get_own_fw_size();
            uint32_t fw_crc  = fw_staging_get_own_fw_crc();
            memset(data, 0, length);
            memcpy(data, "P\x43.", 3);
            size_t version_len = strlen(FW_VERSION);
            if (version_len >= FW_UP_VERSION_LEN) version_len = FW_UP_VERSION_LEN - 1;
            memcpy(&data[3], FW_VERSION, version_len);
            memcpy(&data[3 + FW_UP_VERSION_LEN], &fw_size, 4);
            memcpy(&data[3 + FW_UP_VERSION_LEN + 4], &fw_crc, 4);
            uprintf("FW_UP_GET_VERSION: %s size=%lu crc=0x%08lx\n", FW_VERSION, fw_size, fw_crc);
            raw_hid_send(data, length);
            return true;
        }

        default:
            return false;
    }
}
