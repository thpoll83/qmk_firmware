// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
//
// Handedness that survives an EEPROM wipe.
// Stock EE_HANDS stores the side in emulated EEPROM, where a cleared store reads zero,
// a valid `right`. QMK's wear-levelling recovery clears the whole store on a checksum
// mismatch or a torn log entry, and the routine EEPROM write (save_all_dirty() at
// suspend) can be cut by a dropped hub. So the authoritative copy is one flash sector
// we own, below the crash archive (FW_HAND_STAMP_OFFSET); it changes almost never.
// BOOTSEL/UF2 can write it directly: `dev/tools/make_hand_uf2.py --side left|right`
// builds a 512-byte UF2 that stamps one half (`--append-to` folds it into a firmware
// UF2).
// Written append-style, one page at a time: a torn page fails its CRC and the scan
// falls back to the previous good page.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// One page holds one stamp; 16 pages per 4 KB sector.
typedef struct __attribute__((packed)) {
    uint32_t magic;    // POLY_HAND_STAMP_MAGIC
    uint8_t  is_left;  // 1 = this half is the left one
    uint8_t  pad[3];   // [0] writer, [1] board flags, [2] 0 -- keeps `crc` word-aligned
    uint32_t crc;      // crc32 over the bytes before it
} poly_hand_stamp_t;

#define POLY_HAND_STAMP_MAGIC 0x48414E44UL  // 'HAND'

// --- board flags (pad[1]) ---------------------------------------------------
// PCB facts the firmware cannot read from the hardware, stored per half with the
// handedness. Records written before this field have pad[1] = 0 ("rev3 or later").
// SPLIT_VBUS: a Rev.2 board passes VBUS over the split cable and its GP24 divider taps
// VSYS, so GP24 reads high on both halves; with the flag, is_keyboard_master_impl()
// (polykybd.c) picks the master by USB enumeration. Set it on each half, plugged in
// alone: HID cmd 25 with data[HID_DATA_IDX+1] = POLY_BOARD_OP_SET_SPLIT_VBUS
// (protocol 24).
#define POLY_HAND_FLAG_SPLIT_VBUS 0x01u
#define POLY_HAND_FLAGS_KNOWN     (POLY_HAND_FLAG_SPLIT_VBUS)

// The board-flag byte of cmd 25. 0 keeps the stored flags, so a host that predates
// it (and zero-pads the report) cannot clear a flag by setting the side.
typedef enum {
    POLY_BOARD_OP_KEEP             = 0,
    POLY_BOARD_OP_CLEAR_SPLIT_VBUS = 1,
    POLY_BOARD_OP_SET_SPLIT_VBUS   = 2,
    POLY_BOARD_OP_COUNT
} poly_board_op_t;

// Pure: the flags a record gets after `op`. `op` must be < POLY_BOARD_OP_COUNT
// (cmd 25 NACKs anything else before it changes anything).
static inline uint8_t poly_hand_apply_board_op(uint8_t flags, uint8_t op) {
    switch (op) {
        case POLY_BOARD_OP_CLEAR_SPLIT_VBUS: return (uint8_t)(flags & ~POLY_HAND_FLAG_SPLIT_VBUS);
        case POLY_BOARD_OP_SET_SPLIT_VBUS:   return (uint8_t)(flags | POLY_HAND_FLAG_SPLIT_VBUS);
        default:                             return flags;
    }
}

// Pure: is this half the master? `split_vbus` is the flag above, `vbus` the GP24
// reading, `enumerated` whether USB enumerated within the timeout. Only a flagged
// board waits for enumeration; on every other board this is the stock GP24 rule.
static inline bool poly_master_decide(bool split_vbus, bool vbus, bool enumerated) {
    return split_vbus ? enumerated : vbus;
}

// --- the decision -----------------------------------------------------------
// Pure, so the ordering can be tested without a flash part (the same seam as
// base/fw_up_verdict.c and base/map_codec.h). Everything below it is I/O.
typedef struct {
    bool is_left;    // the handedness to use for this boot
    bool migrate;    // no stamp yet and the EEPROM looks trustworthy: stamp it now
    bool repair_ee;  // the stamp disagrees with EEPROM: rewrite the EEPROM byte
} poly_hand_decision_t;

// `ee_enabled` is eeconfig_is_enabled() read BEFORE split_pre_init() gets a
// chance to run eeconfig_init(). It is the only thing that separates "this board
// is genuinely right-handed" from "this store was just wiped", because the
// handedness byte reads zero in both cases.
static inline poly_hand_decision_t poly_hand_decide(bool stamp_valid, bool stamp_is_left, bool ee_enabled, bool ee_is_left) {
    poly_hand_decision_t d = {.is_left = ee_is_left, .migrate = false, .repair_ee = false};
    if (stamp_valid) {
        // The stamp outranks EEPROM unconditionally -- that IS the feature. A
        // disagreement means the EEPROM byte was lost (or reset by
        // eeconfig_init()), so put it back rather than leaving the two to
        // disagree for every stock QMK path that reads it directly.
        d.is_left   = stamp_is_left;
        d.repair_ee = (ee_is_left != stamp_is_left);
    } else if (ee_enabled) {
        // No stamp yet: every board flashed before this existed. Adopt what the
        // EEPROM says WHILE it still looks healthy -- this is the one chance to
        // capture the value before a wipe makes it unrecoverable.
        d.migrate = true;
    }
    // else: no stamp AND the store is blank or wiped. Whatever the byte says is a
    // guess, so use it (unchanged behaviour) but do NOT stamp it -- cementing a
    // wrong side is worse than leaving the board where it already is.
    return d;
}

// Where this boot's handedness came from. Reported by the boot banner rather than
// printed when it is worked out: that happens in pre_init, long before a console
// can be attached, and this is diagnostic information for exactly the failure the
// module exists to survive -- printing it where nobody can read it is no use.
typedef enum {
    POLY_HAND_SRC_STAMP    = 0,  // read back from the flash stamp
    POLY_HAND_SRC_MIGRATED = 1,  // no stamp yet; adopted from a healthy EEPROM and stamped
    POLY_HAND_SRC_EEPROM   = 2,  // no stamp AND the store looked blank: an unstamped guess
} poly_hand_source_t;

poly_hand_source_t poly_hand_source(void);
bool               poly_hand_ee_repaired(void);

// Which record answered, so an experiment can prove its write was stored:
//   slot   the page of the answer. A UF2 always writes page 0 (the bootrom erases the
//          4 KB sector first); stamp_write() appends at the first free page.
//   count  valid records in the sector; an erase-then-program leaves exactly 1.
//   writer poly_hand_stamp_t.pad[0]: POLY_HAND_WRITER_UF2 from make_hand_uf2.py, 0 from
//          stamp_write(). Inside the CRC span; stamp_valid() ignores it.
#define POLY_HAND_WRITER_FIRMWARE 0x00u
#define POLY_HAND_WRITER_UF2      0x55u
uint8_t poly_hand_stamp_slot(void);
uint8_t poly_hand_stamp_count(void);
uint8_t poly_hand_stamp_writer(void);

// The board flags of the record that answered (0 when there is none). Resolves on
// first use like poly_hand_is_left(), so it is valid in split_pre_init().
uint8_t poly_hand_board_flags(void);

// --- I/O --------------------------------------------------------------------
// Resolve + migrate. Call once from keyboard_pre_init_user(), before quantum_init()
// can erase the store (and the "was it wiped?" signal). No core1 lockout: core1 is
// not launched yet (see crash_record_init()).
void poly_hand_boot_init(void);

// Rewrite the EEPROM handedness byte when it disagreed with the stamp, so a downgrade
// to firmware without the stamp picks the right side. Deferred to
// keyboard_post_init_user(): quantum_init() may erase the store in between.
void poly_hand_post_init(void);

// The resolved handedness. Safe to call at any time: it resolves on first use, so
// it is correct even if something reads it before poly_hand_boot_init().
bool poly_hand_is_left(void);

// Provisioning build only (`-e POLYKYBD_FORCE_HAND=left|right`): stamp this half's side
// from the image, flashed over BOOTSEL like any firmware .uf2 (the standalone stamp UF2
// route: see dev/tools/make_hand_uf2.py). Uses stamp_write(), as HID cmd 25 does.
// Writes only when the sector differs. Call from keyboard_pre_init_user() before
// poly_hand_boot_init().
// ⚠️ Such an image rewrites the side on every boot that disagrees, so release .uf2
// files stay handedness-neutral. Flash the normal image after provisioning.
void poly_hand_force_stamp(bool is_left);

// Record a handedness change (HID cmd 25 on the master, the reset-sync carrier on
// the slave). Deliberately does no flash or EEPROM work: the slave's caller is a
// split-transaction handler with a ~20 ms budget. poly_hand_flush_pending() does
// the writing.
void poly_hand_set_pending(bool is_left);

// Record a board-flag change (cmd 25's second payload byte) to go with the pending
// handedness. Master only: the flags describe this half's PCB and are not sent to
// the slave. Call after poly_hand_set_pending(); POLY_BOARD_OP_KEEP is a no-op.
void poly_hand_set_pending_board_op(uint8_t op);

// Write a pending handedness change to the EEPROM byte and the stamp. Call from
// the main loop, before the reboot that adopts it. No-op when nothing is pending.
void poly_hand_flush_pending(void);
