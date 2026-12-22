// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Crash diagnostics: what a HardFault, an unhandled exception or a watchdog timeout
// leaves behind, and how the next boot reports it.
//
// The Cortex-M0+ has one fault vector and no fault-status registers: the only
// evidence is the stacked frame (r0-r3, r12, LR, PC, xPSR).
//   1. SRAM survives a watchdog / soft reset, not a power cycle: the record is in a
//      NOLOAD block (`.ram0.crash_record`), guarded by magic + CRC.
//   2. CHIP_RESET (POR / RUN / PSM) and WATCHDOG.REASON (timer / forced) give the
//      reset cause.
//   3. A watchdog reset resets the whole chip, so the handler records and reboots.
//
// Lifecycle:
//   fault / halt / timeout  -> record into the NOLOAD block, watchdog reboot
//   crash_record_init()     -> validate, read the reset cause, archive to a flash
//                              sector below the apply log, clear RAM, mark "fresh"
//   boot banner             -> `   crash: side=master kind=...`, repeated for a
//                              late console
//   HID cmd 39              -> read (master or pulled slave record) / clear
//   slave                   -> pulled over USER_SYNC_SLAVE_DATA once per link-up,
//                              printed as `side=slave` (the slave has no console)
//
// A watchdog timeout has no frame, so the loop tags what it is doing (the phase
// breadcrumb) into the same block, and the record has the last tag.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// --- the record -----------------------------------------------------------

#define CRASH_RECORD_MAGIC 0xC4A5C0DEu

enum crash_kind {
    CRASH_KIND_NONE      = 0,
    CRASH_KIND_HARDFAULT = 1,  // HardFault vector: frame captured from the active stack
    CRASH_KIND_UNHANDLED = 2,  // any other unhandled vector (ICSR names it)
    CRASH_KIND_WATCHDOG  = 3,  // synthesised at boot: REASON.TIMER + the watchdog_enable() marker
    CRASH_KIND_HALT      = 4,  // crash_record_halt(): a deliberate "cannot continue"
};

// Reset-cause bits captured at the boot that reported the record.
#define CRASH_RESET_HAD_POR     (1u << 0)
#define CRASH_RESET_HAD_RUN     (1u << 1)
#define CRASH_RESET_HAD_PSM     (1u << 2)
#define CRASH_RESET_WD_TIMER    (1u << 4)
#define CRASH_RESET_WD_FORCE    (1u << 5)

#define CRASH_FW_LEN 8

// 48 bytes, packed: fits a HID report and the slave pull (RPC_S2M_BUFFER_SIZE 72)
// beside the flags byte. ⚠️ Wire order: PolyKybdHost decodes it with a struct
// format, so append, never insert.
typedef struct __attribute__((packed)) {
    uint32_t magic;         // CRASH_RECORD_MAGIC
    uint8_t  kind;          // enum crash_kind
    uint8_t  core;          // SIO CPUID of the core that recorded it
    uint8_t  consecutive;   // crashes in a row since a clean boot (1 = first)
    uint8_t  reset_reason;  // CRASH_RESET_* of the boot that reported it (0 while still in RAM)
    uint32_t pc;            // stacked return address (faulting instruction or the next)
    uint32_t lr;
    uint32_t sp;            // the stack pointer the frame was read from
    uint32_t xpsr;
    uint32_t icsr;          // SCB->ICSR: VECTACTIVE names the exception
    uint32_t uptime_ms;     // timer_read32() at the crash (0 for a watchdog record)
    uint16_t phase;         // enum crash_phase -- what the loop was doing
    uint16_t phase_arg;     // per-phase detail (HID cmd id, split tid, ...)
    char     fw[CRASH_FW_LEN];  // FW_VERSION, NUL-padded: the ELF for addr2line
    uint32_t crc;           // crc32 over everything above
} poly_crash_record_t;

_Static_assert(sizeof(poly_crash_record_t) == 48, "poly_crash_record_t is a wire format");

// --- the phase breadcrumb -------------------------------------------------

enum crash_phase {
    CRASH_PHASE_UNKNOWN    = 0,
    CRASH_PHASE_BOOT       = 1,   // post_init not finished
    CRASH_PHASE_LOOP       = 2,   // main loop, nothing tagged
    CRASH_PHASE_HID        = 3,   // raw_hid_receive(), arg = command id
    CRASH_PHASE_BRIDGE     = 4,   // send_to_bridge(), arg = transaction id
    CRASH_PHASE_CORE1_WAIT = 5,   // core0 spinning on core1's counter
    CRASH_PHASE_FLASH      = 6,   // flash program/erase, arg = 1 program / 2 erase
    CRASH_PHASE_SUSPEND    = 7,   // USB suspend loop
    CRASH_PHASE_APPLY      = 8,   // firmware self-apply (watchdog is OFF here)
};
// ⚠️ PolyKybdHost's crash_report.py names these: keep both in step.

// Returns the previous tag for crash_phase_leave(). Two RAM stores.
uint32_t crash_phase_enter(uint16_t phase, uint16_t arg);
void     crash_phase_leave(uint32_t prev);

// --- boot-time capture and reporting --------------------------------------

// Call once at the top of keyboard_pre_init_user(), before QMK's own init, so the
// previous record is archived before a fault can recur. Archives to flash at once:
// a RAM copy kept until post_init is lost to a reset in the boot window.
// ⚠️ The flash write runs without the core1 lockout, which is only correct because
// core1 is not launched yet. The lockout's release relaunches core1, which would
// block post_init's multicore_launch_core1() forever. Never move this into post_init.
void crash_record_init(void);

// "power-on", "run-pin", "wd-forced", "wd-timer", "debugger" or "unknown".
const char *crash_reset_cause_name(uint8_t reason);

// Banner line for why this boot happened:
//   reset: cause=power-on reason=0x01 ram=lost record=no
// ram=lost: the block's magic did not survive (power loss, a moved block, or an
// overwrite). record=yes: this boot captured a record (cmd 39 clear keeps it).
void crash_record_emit_reset_line(void);

// True when this boot followed a crash.
bool crash_record_fresh(void);

// False when the flash archive is empty.
bool crash_record_archived(poly_crash_record_t *out);

// Erases the archive and forgets the fresh flag and the pulled slave copy.
void crash_record_clear(void);

// ⚠️ PolyKybdHost and the HIL rig parse this exact shape:
//   crash: side=master kind=hardfault core=0 pc=0x10012345 lr=... sp=... psr=... icsr=...
//          phase=3:0x0015 up=123456ms n=1 reason=0x22 fw=0.18.0
// snprintf return semantics.
int crash_record_format(const poly_crash_record_t *rec, const char *side, char *buf, size_t n);

// Prints the fresh master record and the pulled slave record, if present.
void crash_record_emit_lines(void);

// Cmd 39 reply body: [0] flags, [1..48] record (zeroed when absent).
//   which: 0 = master's archive, 1 = last pulled slave record.
//   flags: bit0 present, bit1 fresh (recorded by the boot before this one).
// Returns the bytes written (49).
#define CRASH_HID_FLAG_PRESENT (1u << 0)
#define CRASH_HID_FLAG_FRESH   (1u << 1)
#define CRASH_HID_BODY_LEN     (1u + sizeof(poly_crash_record_t))
uint8_t crash_record_hid_body(uint8_t which, uint8_t *out, uint8_t out_len);

// --- the split link ---------------------------------------------------------

// Slave: reply for SLAVE_DATA_CRASH; same body as the HID reply for `which` 0.
void crash_record_slave_reply(uint8_t *out, uint8_t out_len);

// Master: stores the slave's body and prints it once when fresh. False when the
// body did not decode (short / bad CRC).
bool crash_record_note_slave(const uint8_t *body, uint8_t len);

// No-op unless a fresh slave record is held.
void crash_record_emit_slave_line(void);

// --- the slave-record acknowledgement (crash_ack.h) --------------------------
// Without it, a master-only reboot re-reports an old slave crash as fresh (the
// slave's FRESH bit is relative to the slave's boot).

// Master, from cmd 39 after the reply body is built. A fresh slave record queues
// an ack.
void crash_record_note_host_read(uint8_t which);
// Master: the queued ack's record CRC.
bool crash_record_ack_pending(uint32_t *crc);
// Master: the ack reached the slave, or no longer applies.
void crash_record_ack_done(void);
// Slave: true if `crc` names this half's record.
bool crash_record_slave_ack(uint32_t crc);

// --- the watchdog -----------------------------------------------------------

// Call at the end of keyboard_post_init_user(): boot work (a keymap discard) can
// block for seconds.
#define CRASH_WATCHDOG_MS 8000u   // the RP2040 maximum is ~8.3 s
void crash_watchdog_start(void);
// Arms without declaring the boot survived, for the final boot render (boot_diag.c).
// Keeps the BOOT breadcrumb (`phase=1:0x08NN`) and `consecutive`, which
// crash_watchdog_start() resets.
void crash_watchdog_arm(void);
void crash_watchdog_feed(void);
// Disarm before a long stop that never returns: self-apply, bootloader jump,
// deliberate reset. ⚠️ Armed across BOOTSEL it would reboot the bootrom during a UF2
// copy. Also clears the watchdog_enable() marker (scratch4): WD_TIMER counts as a
// hang only while it is set, because the bootrom's post-UF2 reboot is a watchdog
// reboot too.
void crash_watchdog_stop(void);

// Records kind HALT and reboots.
void crash_record_halt(uint16_t arg) __attribute__((noreturn));
