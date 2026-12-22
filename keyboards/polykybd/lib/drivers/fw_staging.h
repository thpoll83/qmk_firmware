// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// ── PolyKybd RP2040 flash map (8 MB external QSPI) ───────────────────────────
// All offsets are from the start of physical flash (XIP_BASE + offset = XIP addr):
//
//   0x000000 .. 0x200000   running firmware         (linker flash1 XIP = 2 MB)
//   0x200000 .. 0x400000   firmware-update staging  (4 KB header + staged image)
//   0x400000 .. 0x7FE000   resource / overlay data  (FW_RESOURCE_OFFSET)
//   0x7FE000 .. 0x800000   EEPROM  (wear-levelling backing store, NOT ours)
//
// ⚠️ QMK's wear-levelling EEPROM sits at the top of flash, inside the resource
// region, and holds every user setting (keymap, brightness, language, ...).
//
// FW_STAGING_OFFSET equals the linker's flash1 length (2 MB, RP2040_FLASH.ld), so a
// build over 2 MB fails to link instead of overwriting a staged update.
// FW_UP_MAX_SIZE keeps header + image below the resource region. Both are
// _Static_assert'ed in fw_staging.c.
#define FW_STAGING_OFFSET      0x200000UL      // staging starts at 2 MB (== linker flash1 length)
#define FW_STAGING_HEADER_SIZE 0x001000UL      // first 4 KB of staging = header sector
#define FW_STAGING_DATA_OFFSET (FW_STAGING_OFFSET + FW_STAGING_HEADER_SIZE)
// Gap between two erase units of the deferred erase, from the end of the previous
// one, so the split link and USB can answer. A 4 KB sector erase is ~60 ms, a 64 KB
// block 240-270 ms (measured). The firmware image erases in blocks, a resource slot
// in sectors (the user may be typing).
#define FW_ERASE_GAP_MS 20
#define FW_RESOURCE_OFFSET     0x400000UL      // resource/overlay region (== FLASH_TARGET_OFFSET in keymap.c)
// The self-apply's progress log, at the top of staging: not in the firmware being
// overwritten, and kept by a BOOTSEL/UF2 recovery. ⚠️ The static assert keeps it off
// the staged image, or the copy would read a source erased after its CRC check.
#define FW_APPLY_LOG_SECTORS   8UL
#define FW_APPLY_LOG_BYTES     (FW_APPLY_LOG_SECTORS * 4096UL)
#define FW_APPLY_LOG_OFFSET    (FW_RESOURCE_OFFSET - FW_APPLY_LOG_BYTES)
// One sector below the apply log: the crash-record archive (crash_record.c), so a
// record survives a power cycle.
// ⚠️ Each sector carved from the top of staging shrinks FW_UP_MAX_SIZE, which
// PolyKybdHost hid_fw_up.py mirrors.
#define FW_CRASH_LOG_OFFSET    (FW_APPLY_LOG_OFFSET - 4096UL)
// One sector below the crash log: the handedness stamp (base/hand_stamp.c). Not in
// the EEPROM: QMK's wear-levelling recovery clears the whole store to zeros, and a
// zero reads as a valid `right`.
#define FW_HAND_STAMP_OFFSET   (FW_CRASH_LOG_OFFSET - 4096UL)
// Two sectors below the handedness stamp: combos and tap dances (cmd 48,
// base/combo_store.h). Not in the EEPROM (full, one RAM byte per byte). Two sectors,
// so the newest valid copy is never the one erased.
#define FW_COMBO_STORE_BYTES   8192UL
#define FW_COMBO_STORE_OFFSET  (FW_HAND_STAMP_OFFSET - FW_COMBO_STORE_BYTES)
// Below the combo store: the user languages (cmd 51, keys_com/user_lang.c), one sector
// each, index i at FW_USER_LANG_OFFSET + i * 4096. Valid only after COMMIT writes the
// magic. 16 since v51: the three sectors before v51 are indices 13..15.
#define FW_USER_LANG_SLOTS     16UL
#define FW_USER_LANG_BYTES     (FW_USER_LANG_SLOTS * 4096UL)
#define FW_USER_LANG_OFFSET    (FW_COMBO_STORE_OFFSET - FW_USER_LANG_BYTES)
// Below the user languages: what each one types (cmd 51 op 6, v52,
// base/user_lang_output.h), one sector per user language, in the same order.
#define FW_USER_OUT_OFFSET     (FW_USER_LANG_OFFSET - FW_USER_LANG_BYTES)
// Staging minus the header and the sectors above (1,868 KB since v52; 1,932 KB in v51;
// 1,984 KB before); mirrored by PolyKybdHost hid_fw_up.py.
#define FW_UP_MAX_SIZE         0x1D3000UL
#define FW_STAGING_MAGIC       0xD1F1A51BUL

// Per HID chunk: 2 framing + 4 offset + 56 data + 2 spare = 64 bytes.
#define FW_UP_CHUNK_SIZE 56
// Most data per split RPC: 16-byte header + 236 = 252 = RPC_M2S_BUFFER_SIZE.
#define FW_UP_RELAY_CHUNK_MAX 236

// FW-2 confirmation: under FW_REQUIRE_SIGNATURE an unsigned image raises an A/R
// prompt on the keycaps. ⚠️ The answer must come off the matrix, not HID: whoever
// can talk the flash protocol could forge it. A timeout refuses. RAM only.
#define FW_CONFIRM_WINDOW_MS 60000u

// True while the prompt is up: COMMIT answers '?' and the keycaps show A/R.
bool fw_staging_awaiting_confirm(void);
// From the prompt until the COMMIT that consumes the answer. COMMIT then skips the
// slave, whose finalize would re-erase its header sector per poll.
bool fw_staging_confirm_in_progress(void);
// From process_record_user on the master. The first call while pending decides.
void fw_staging_confirm_answer(bool accept);
// Times the prompt out (reject). Once per housekeeping pass.
void fw_staging_confirm_tick(void);

// The last finalize refused an image that was not validly signed (not a CRC
// mismatch), so COMMIT can answer 'S'.
bool fw_staging_refused_unsigned(void);

// Must be called once before any other fw_staging_* function.

// Other flash work holds core1 with core1_hold()/core1_release()
// (polymod_core1_owner.h); holds nest, so none releases core1 mid-erase.

// Why an apply was refused: nothing staged, or staged bytes damaged.
typedef enum {
    FW_APPLY_OK = 0,      // header magic present and the flashed bytes match their CRC
    FW_APPLY_NO_IMAGE,    // no FW_STAGING_MAGIC: nothing is staged
    FW_APPLY_BAD_CRC,     // image present, CRC mismatch: truncated or corrupt
} fw_apply_verdict_t;

// CRC of the staged image in flash (COMMIT checked the bytes in RAM only).
// ⚠️ On FW_APPLY_NO_IMAGE the out-params are untouched: initialise them.
fw_apply_verdict_t fw_staging_verify_staged_flash(uint32_t *size, uint32_t *expect_crc, uint32_t *actual_crc);


// Disarm an armed apply without applying it.
void fw_staging_cancel_apply(void);

// Whether the last self-apply finished its copy (in flash until the next BEGIN, so
// it survives a power cycle).
bool fw_staging_last_apply_completed(uint32_t *sectors, uint32_t *size, uint32_t *psm_spins);

// Where the last copy first disagreed with its source; 0xFFFFFFFF = identical.
bool fw_staging_last_apply_diff(uint32_t *offset, uint32_t *got, uint32_t *want);

// How far the last copy got, from the in-flash progress log. The order is sectors
// 16..N-1, then 1..15, then 0 (under 64 KB: N-1 down to 1, then 0). False: none done.
bool fw_staging_apply_progress(uint32_t *lowest, uint32_t *highest, uint32_t *count);

// The last self-apply reached the copy.
bool fw_staging_apply_started(void);

// First sector of the copy: stage (1 about to erase, 2 erased, 3 first page written),
// its offset, and its first word read back at stages 2 and 3.
bool fw_staging_apply_marks(uint32_t *stage, uint32_t *addr, uint32_t *erased, uint32_t *progd, uint32_t *srcw);

void fw_staging_init(void);

// The previous self-apply's progress from the watchdog scratch (cleared at init).
// False when no apply preceded this boot. The apply itself cannot log.
bool fw_staging_apply_breadcrumb(uint32_t *last_sector, bool *completed, uint32_t *psm_spins);

// Target region and finalize action; the transfer is the same for all:
//   FIRMWARE  staging region + header sector; finalize stamps the header for apply.
//   FONTPACK  "PlyF" in place in the resource region; finalize reloads the fonts.
//   DOOMWAD   WHX data at its fixed slot (TINY_WAD_ADDR); finalize checks "IWHX".
//   DOOMPACK  "PlyX" engine pack (docs/design/doom-pack.md); finalize checks the
//             header; the loader checks the CRC at game entry.
typedef enum {
    FW_TARGET_FIRMWARE = 0,
    FW_TARGET_FONTPACK = 1,
    FW_TARGET_DOOMWAD  = 2,
    FW_TARGET_DOOMPACK = 3,
} fw_target_t;

// The wear-levelling EEPROM at the top of flash. Equals WEAR_LEVELING_BACKING_SIZE
// (asserted in fw_staging.c); a literal so host unit tests need no config.h.
#define FW_EEPROM_RESERVE_SIZE 0x002000UL      // 8 KB

// The doom slots, relative to FW_RESOURCE_OFFSET:
//   flash 0x600000..0x7BFFFF (1.75 MB)  WHX data, XIP TINY_WAD_ADDR 0x10600000
//   flash 0x7C0000..0x7FDFFF (248 KB)   DoomPack, XIP 0x107C0000
//   flash 0x7FE000..0x7FFFFF ( 8 KB)    EEPROM (FW_EEPROM_RESERVE_SIZE)
// ⚠️ The DoomPack slot must stop short of the EEPROM: a pack up to slot_size - 64
// is accepted and would erase the user's settings.
#define FW_DOOMWAD_SLOT_OFF   0x200000UL
#define FW_DOOMWAD_SLOT_SIZE  0x1C0000UL
#define FW_DOOMPACK_SLOT_OFF  0x3C0000UL
#define FW_DOOMPACK_SLOT_SIZE (0x040000UL - FW_EEPROM_RESERVE_SIZE)   // 248 KB

// Pseudo bundle ids (CMD_FONTPACK_BEGIN data[10]) for the doom targets. Mirrored by
// PolyKybdHost hid_fontpack.py (DOOMWAD_BUNDLE_ID / DOOMPACK_BUNDLE_ID).
#define FONTPACK_BUNDLE_DOOMWAD  0x7Fu
#define FONTPACK_BUNDLE_DOOMPACK 0x7Eu

// Synchronous: blocks for the whole erase. Both halves use the deferred begin.
void fw_staging_begin(uint32_t image_size, uint32_t image_crc);              // FIRMWARE target
void fw_staging_begin_target(uint32_t image_size, uint32_t image_crc, uint8_t target);

// Returns at once (safe in a split handler); fw_staging_process_deferred() erases.
void fw_staging_begin_deferred(uint32_t image_size, uint32_t image_crc);     // FIRMWARE target
void fw_staging_begin_deferred_target(uint32_t image_size, uint32_t image_crc, uint8_t target);

// Slot (relative to FW_RESOURCE_OFFSET) for the next sequence; call before the begin
// on both halves. No effect on FIRMWARE.
void fw_staging_set_fontpack_slot(uint32_t slot_off, uint32_t slot_size);

// For the bundle-name label (fontpack_slot_name()); FONTPACK target only.
uint32_t fw_staging_fontpack_slot_off(void);

// Erases one unit per call, FW_ERASE_GAP_MS apart. From housekeeping_task_user().
void fw_staging_process_deferred(void);

// `offset` must equal the bytes already written.
bool fw_staging_write_chunk(uint32_t offset, const uint8_t *data, uint8_t len);

// Flushes the last page, verifies the CRC, writes the header magic. True on a match.
bool fw_staging_finalize(void);

// Slave: defers the ~50 ms font-pack reload to housekeeping (the split window is
// ~20 ms). ACKs on the transport CRC.
bool fw_staging_finalize_defer_reload(void);

// From housekeeping. True if it reloaded now (refresh the display).
bool fw_staging_process_fontpack_reload(void);

bool fw_staging_erase_pending(void);

// From begin until finalize returns. ⚠️ No EEPROM saves meanwhile: a wear-levelling
// erase (~100 ms, IRQs off) would exhaust the chunk retries.
bool fw_staging_fw_up_active(void);

// 0xFF when idle, else the FW_TARGET_*. Image size 0 when idle.
uint8_t  fw_staging_active_target(void);
uint32_t fw_staging_image_size(void);

// Write cursor: the next expected chunk offset (fw_up_chunk_reply_t, chunk NACK).
uint32_t fw_staging_next_offset(void);

// Chunks written since the last begin (needs a new erase), or a finalize cut a
// deferred erase short.
bool fw_staging_written(void);

// fw_begin_retry_t (base/fw_stage.h) for a BEGIN of the image already begun.
uint8_t fw_staging_begin_retry(void);

// From a successful finalize until fw_staging_apply_and_reboot().
bool fw_staging_commit_pending(void);

// From linker symbols.
uint32_t fw_staging_get_own_fw_size(void);

// Slow.
uint32_t fw_staging_get_own_fw_crc(void);

// XIP address of __flash_binary_start.
const uint8_t *fw_staging_get_fw_base(void);

// Never returns, unless no valid image is staged.
void fw_staging_apply_and_reboot(void);

// Magic present and size in range.
bool fw_staging_has_valid_staged_image(void);

// ── Firmware image signature (FW-2) ──
#define FW_SIG_LEN 64

// Ed25519 against FW_SIGNING_PUBKEY, for every signed artifact. ⚠️ Also false for the
// all-zero placeholder key (a low-order point; fw_pubkey_provisioned()). SHA-512 over
// `len` bytes: never inside a split transaction.
bool fw_sig_verify(const uint8_t sig[FW_SIG_LEN], const void *msg, size_t len);

// From CMD_FW_UP_SIGNATURE before COMMIT; finalize verifies it (master only):
//   - without FW_REQUIRE_SIGNATURE: logged only;
//   - with it (rules.mk sets it): a missing signature raises the A/R prompt, an
//     invalid one is refused.
// Cleared by every begin. FIRMWARE target only.
void fw_staging_set_signature(const uint8_t sig[FW_SIG_LEN]);

// Housekeeping then runs fw_staging_apply_and_reboot(). After a successful COMMIT;
// master only.
void fw_staging_arm_apply(void);

// Slave QK_REBOOT path: housekeeping calls mcu_reset(), no apply.
void fw_staging_arm_reboot(void);
bool fw_staging_reboot_pending(void);

// True while an apply or reset is imminent: the display gate for the orange cue,
// the blank keycaps and the "Applying Firmware" notice.
// ⚠️ Not fw_staging_fw_up_active(), which covers only the transfer. The apply returns
// between stages, and oled_task_user() and update_displays() must not repaint over
// the cue then; both ask this.
static inline bool fw_staging_board_is_flashing(void) {
    return fw_staging_commit_pending() || fw_staging_reboot_pending();
}

// Diagnostic snapshot from the slave's handlers, read by the master after a failure.
typedef struct _fw_staging_status_t {
    uint8_t  initialized;
    uint8_t  fw_up_active;
    uint8_t  erase_pending;
    uint8_t  last_chunk_ack;        // SYNC_ACK / SYNC_CRC32_ERR / SYNC_NACK_REFUSED
    uint16_t erase_sector_next;
    uint16_t erase_sector_count;
    uint32_t next_offset;            // s_next_offset (bytes accepted)
    uint32_t last_chunk_offset;      // offset arg of most recent chunk
    uint16_t begin_handler_calls;
    uint16_t chunk_handler_calls;
    uint16_t chunk_handler_errors;   // chunks that hit CRC mismatch / write fail
    uint16_t process_deferred_calls; // times fw_staging_process_deferred() entered
    uint16_t process_deferred_advances; // times a unit was actually erased
    // The slave's last COMMIT ack (0 = none): tells a refusal from a lost reply.
    uint8_t  last_commit_ack;
    // fw_chunk_refusal_t of the last refused chunk (0 = none; older slaves send 0).
    uint8_t  last_chunk_refusal;
} fw_staging_status_t;

// Safe from anywhere.
void fw_staging_get_status(fw_staging_status_t *out);

// Counter / state mutators used by the split handlers in split_fw_up.c.
void fw_staging_note_begin_call(void);
void fw_staging_note_chunk_call(uint32_t offset, uint8_t ack);
// For a later STATUS probe, if the COMMIT reply is lost.
void fw_staging_note_commit_ack(uint8_t ack);
