// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// See crash_record.h for the design.
#include "crash_record.h"
#include "base/crash_ack.h"

#include "quantum.h"          // FW_VERSION
#include "print.h"
#include "fw_staging.h"       // FW_CRASH_LOG_OFFSET
#include "polymod_core1_owner.h"      // core1_hold()/core1_release() around the write
#include "polymod_crc32.h"

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "hardware/watchdog.h"
#include "hardware/structs/watchdog.h"
#include "hardware/structs/vreg_and_chip_reset.h"
#include "hardware/structs/sio.h"
#include "hardware/structs/scb.h"
#include "hardware/structs/timer.h"

#include <string.h>
#include <stdio.h>

// The NOLOAD block: `.ram0.*` follows __ram0_noinit__ (ChibiOS rules_memory.ld), so
// crt0 neither loads nor clears it. Random after a power-on: magic and CRC.
#define CRASH_RAM_MAGIC 0x5AFEB007u

// Reboots in a row before the fault handler halts instead (no reboot storm).
#define CRASH_LOOP_LIMIT 5u

typedef struct {
    uint32_t          magic;
    uint32_t          consecutive;   // crashes in a row so far (0 after a clean boot)
    volatile uint16_t phase;
    volatile uint16_t phase_arg;
    poly_crash_record_t rec;         // rec.magic == CRASH_RECORD_MAGIC while a crash is pending
} crash_ram_t;

static crash_ram_t s_ram __attribute__((section(".ram0.crash_record"), aligned(4)));

// Per-boot state (ordinary .bss).
static bool                 s_fresh        = false;   // this boot captured a record
static bool                 s_have_archive = false;
static poly_crash_record_t  s_archive;                 // last archived record (flash copy)
static bool                 s_have_slave   = false;
static bool                 s_slave_fresh  = false;
static poly_crash_record_t  s_slave;                   // last record pulled from the slave
// Why this boot happened, for the banner, with or without a record.
static uint8_t              s_boot_reason  = 0;       // CRASH_RESET_* bits
static bool                 s_ram_lost     = false;   // the NOLOAD block held no magic
static bool                 s_boot_record  = false;   // THIS boot captured a record; unlike
                                                      // s_fresh, cmd 39's clear does not reset it
// crash_ack.h. Slave: which own record the host saw. Master: the queued ack.
static crash_ack_t          s_ack;
static crash_ack_pending_t  s_ack_pending;

// --- Helpers ---
static uint32_t rec_crc(const poly_crash_record_t *r) {
    return crc32_1byte(r, (uint16_t)offsetof(poly_crash_record_t, crc), 0);
}

static bool rec_valid(const poly_crash_record_t *r) {
    return r->magic == CRASH_RECORD_MAGIC && r->crc == rec_crc(r);
}

static void ram_block_reset(void) {
    memset(&s_ram, 0, sizeof(s_ram));
    s_ram.magic = CRASH_RAM_MAGIC;
    s_ram.phase = CRASH_PHASE_BOOT;
}

static uint32_t uptime_ms_raw(void) {
    // The hardware timer, not QMK's timer_read32(): this runs inside a fault
    // handler where the OS tick may be exactly what is broken.
    return timer_hw->timerawl / 1000u;
}

// ⚠️ An SP outside SRAM must not be read in the fault handler: a second fault
// locks the core with the record half-written.
static bool frame_readable(const uint32_t *frame) {
    uint32_t a = (uint32_t)frame;
    return frame != NULL && a >= 0x20000000u && a + 32u <= 0x20042000u && (a & 3u) == 0u;
}

static void copy_fw(char *dst) {
    const char *v = FW_VERSION;
    size_t      n = strlen(v);
    if (n > CRASH_FW_LEN) n = CRASH_FW_LEN;
    memset(dst, 0, CRASH_FW_LEN);
    memcpy(dst, v, n);
}

// Fill the record fields shared by every kind. Interrupts are assumed OFF.
static void rec_fill(poly_crash_record_t *r, uint8_t kind, const uint32_t *frame, uint32_t sp) {
    memset(r, 0, sizeof(*r));
    r->magic     = CRASH_RECORD_MAGIC;
    r->kind      = kind;
    r->core      = (uint8_t)sio_hw->cpuid;
    r->consecutive = (uint8_t)((s_ram.magic == CRASH_RAM_MAGIC ? s_ram.consecutive : 0u) + 1u);
    if (frame_readable(frame)) {
        // Cortex-M exception frame: r0 r1 r2 r3 r12 lr pc xpsr
        r->lr   = frame[5];
        r->pc   = frame[6];
        r->xpsr = frame[7];
    }
    r->sp        = sp;
    r->icsr      = scb_hw->icsr;
    r->uptime_ms = uptime_ms_raw();
    r->phase     = (s_ram.magic == CRASH_RAM_MAGIC) ? s_ram.phase : CRASH_PHASE_UNKNOWN;
    r->phase_arg = (s_ram.magic == CRASH_RAM_MAGIC) ? s_ram.phase_arg : 0;
    copy_fw(r->fw);
    r->crc = rec_crc(r);
}

// Record into the NOLOAD block and reboot the whole chip. Never returns.
static void __attribute__((noreturn)) record_and_reboot(uint8_t kind, const uint32_t *frame, uint32_t sp) {
    __asm volatile("cpsid i" ::: "memory");
    if (s_ram.magic != CRASH_RAM_MAGIC) {
        // Power-on garbage or a fault before init: start the block fresh so the
        // record at least carries a sane counter.
        memset(&s_ram, 0, sizeof(s_ram));
        s_ram.magic = CRASH_RAM_MAGIC;
    }
    rec_fill(&s_ram.rec, kind, frame, sp);
    __asm volatile("dsb" ::: "memory");
    if (s_ram.rec.consecutive > CRASH_LOOP_LIMIT) {
        // Crash loop: halt. Disarm the watchdog, or it turns the halt into a
        // reboot every 8 s. The record stays in RAM for the next reset.
        crash_watchdog_stop();
        while (1) { __asm volatile("wfi"); }
    }
    // Full-chip reset, like mcu_reset() (poly_util.c).
    watchdog_reboot(0, 0, 0);
    while (1) { }
}

// --- Fault handlers ---

// Called from HardFault_Handler with the active stack's frame and EXC_RETURN.
void crash_record_fault(const uint32_t *frame, uint32_t exc_return) __attribute__((noreturn, used));
void crash_record_fault(const uint32_t *frame, uint32_t exc_return) {
    (void)exc_return;
    record_and_reboot(CRASH_KIND_HARDFAULT, frame, (uint32_t)frame);
}

// Overrides ChibiOS's weak handler on both cores. Naked: EXC_RETURN bit 2 picks the
// stack, then tail-call.
__attribute__((naked, noreturn)) void HardFault_Handler(void) {
    __asm volatile(
        "movs r0, #4          \n"
        "mov  r1, lr          \n"
        "tst  r0, r1          \n"
        "beq  1f              \n"
        "mrs  r0, psp         \n"
        "b    2f              \n"
        "1: mrs r0, msp       \n"
        "2: mov r1, lr        \n"
        "ldr  r2, =crash_record_fault \n"
        "bx   r2              \n"
        ".ltorg               \n");
}

// Every other unhandled vector arrives via vectors.S's shared body (EXC_RETURN is
// gone). Prefer PSP when it points into SRAM; ICSR's vector number is reliable.
void crash_record_unhandled(uint32_t msp, uint32_t psp) __attribute__((noreturn, used));
void crash_record_unhandled(uint32_t msp, uint32_t psp) {
    const bool psp_sane = (psp >= 0x20000000u) && (psp < 0x20042000u) && ((psp & 3u) == 0u);
    uint32_t   sp       = psp_sane ? psp : msp;
    record_and_reboot(CRASH_KIND_UNHANDLED, (const uint32_t *)sp, sp);
}

__attribute__((naked, noreturn)) void _unhandled_exception(void) {
    __asm volatile(
        "mrs  r0, msp         \n"
        "mrs  r1, psp         \n"
        "ldr  r2, =crash_record_unhandled \n"
        "bx   r2              \n"
        ".ltorg               \n");
}

void crash_record_halt(uint16_t arg) {
    // A deliberate stop: no frame, but keep the caller's own tag as the detail.
    if (s_ram.magic == CRASH_RAM_MAGIC) s_ram.phase_arg = arg;
    record_and_reboot(CRASH_KIND_HALT, NULL, 0);
}

// --- Phase breadcrumb ---
uint32_t crash_phase_enter(uint16_t phase, uint16_t arg) {
    uint32_t prev = ((uint32_t)s_ram.phase << 16) | s_ram.phase_arg;
    s_ram.phase_arg = arg;
    s_ram.phase     = phase;
    return prev;
}

void crash_phase_leave(uint32_t prev) {
    s_ram.phase_arg = (uint16_t)(prev & 0xFFFFu);
    s_ram.phase     = (uint16_t)(prev >> 16);
}

// Flash archive: one 4 KB sector, one 256-byte page per record, erased when full
// (one erase per 16 records). Read the last valid page; write the first erased one.
#define ARCHIVE_PAGES (FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE)

static const poly_crash_record_t *archive_page(uint32_t i) {
    return (const poly_crash_record_t *)(XIP_BASE + FW_CRASH_LOG_OFFSET + i * FLASH_PAGE_SIZE);
}

static bool page_erased(uint32_t i) {
    return archive_page(i)->magic == 0xFFFFFFFFu;
}

static void archive_scan(void) {
    s_have_archive = false;
    for (uint32_t i = 0; i < ARCHIVE_PAGES; i++) {
        const poly_crash_record_t *p = archive_page(i);
        if (page_erased(i)) break;
        if (rec_valid(p)) {
            s_archive      = *p;
            s_have_archive = true;
        }
    }
}

// `lockout`: hold core1 around the write; required at runtime (core1 runs from
// XIP). ⚠️ Must be false from crash_record_init(): core1 is not launched yet, and
// the release's relaunch would block post_init's multicore_launch_core1() forever.
static void flash_guarded(bool erase, uint32_t off, const uint8_t *page, bool lockout) {
    uint32_t tag = crash_phase_enter(CRASH_PHASE_FLASH, erase ? 2 : 1);
    if (lockout) core1_hold();
    uint32_t irq = save_and_disable_interrupts();
    if (erase) {
        flash_range_erase(off, FLASH_SECTOR_SIZE);
    } else {
        flash_range_program(off, page, FLASH_PAGE_SIZE);
    }
    restore_interrupts(irq);
    if (lockout) core1_release();
    crash_phase_leave(tag);
}

static void archive_append(const poly_crash_record_t *rec, bool lockout) {
    uint32_t slot = ARCHIVE_PAGES;
    for (uint32_t i = 0; i < ARCHIVE_PAGES; i++) {
        if (page_erased(i)) { slot = i; break; }
    }
    if (slot == ARCHIVE_PAGES) {
        flash_guarded(true, FW_CRASH_LOG_OFFSET, NULL, lockout);
        slot = 0;
    }
    uint8_t page[FLASH_PAGE_SIZE];
    memset(page, 0xFF, sizeof(page));
    memcpy(page, rec, sizeof(*rec));
    flash_guarded(false, FW_CRASH_LOG_OFFSET + slot * FLASH_PAGE_SIZE, page, lockout);
    s_archive      = *rec;
    s_have_archive = true;
}

// --- Boot-time capture ---
static uint8_t read_reset_reason(void) {
    uint8_t  bits = 0;
    uint32_t chip = vreg_and_chip_reset_hw->chip_reset;
    if (chip & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_POR_BITS)         bits |= CRASH_RESET_HAD_POR;
    if (chip & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_RUN_BITS)         bits |= CRASH_RESET_HAD_RUN;
    if (chip & VREG_AND_CHIP_RESET_CHIP_RESET_HAD_PSM_RESTART_BITS) bits |= CRASH_RESET_HAD_PSM;
    uint32_t wd = watchdog_hw->reason;
    if (wd & WATCHDOG_REASON_TIMER_BITS) bits |= CRASH_RESET_WD_TIMER;
    if (wd & WATCHDOG_REASON_FORCE_BITS) bits |= CRASH_RESET_WD_FORCE;
    return bits;
}

void crash_record_init(void) {
    const uint8_t reason = read_reset_reason();
    s_boot_reason = reason;
    s_ram_lost    = s_ram.magic != CRASH_RAM_MAGIC;
    // Zeroed at declaration: only the `have` branches fill it, and cppcheck
    // cannot see that guard (uninitStructMember).
    poly_crash_record_t captured;
    memset(&captured, 0, sizeof(captured));
    bool have = false;

    if (s_ram.magic != CRASH_RAM_MAGIC) {
        // Power-on (or the first boot of this firmware): nothing to report.
        ram_block_reset();
    } else if (rec_valid(&s_ram.rec)) {
        captured = s_ram.rec;
        have     = true;
    } else if ((reason & CRASH_RESET_WD_TIMER) && watchdog_enable_caused_reboot()) {
        // A hang: build a record from the breadcrumb (no frame exists).
        // ⚠️ REASON.TIMER alone is not a hang: the bootrom's reboot after a UF2
        // copy reads TIMER too. watchdog_enable_caused_reboot() tests the scratch4
        // marker, which crash_watchdog_start() sets and every deliberate reboot
        // clears.
        captured.magic       = CRASH_RECORD_MAGIC;
        captured.kind        = CRASH_KIND_WATCHDOG;
        captured.core        = 0;
        captured.consecutive = (uint8_t)(s_ram.consecutive + 1u);
        captured.phase       = s_ram.phase;
        captured.phase_arg   = s_ram.phase_arg;
        copy_fw(captured.fw);
        have = true;
    }

    if (have) {
        captured.reset_reason = reason;
        captured.crc          = rec_crc(&captured);
        s_ram.consecutive     = captured.consecutive;
        s_fresh               = true;
        s_boot_record         = true;
    } else {
        s_ram.consecutive = 0;
    }
    // The RAM copy has done its job either way; a stale one must never be
    // re-reported by a later boot.
    memset(&s_ram.rec, 0, sizeof(s_ram.rec));
    s_ram.phase     = CRASH_PHASE_BOOT;
    s_ram.phase_arg = 0;

    archive_scan();
    if (have) {
        // Archived now, before this boot can fault again. No core1 lockout (see
        // flash_guarded). Only the first CRASH_LOOP_LIMIT of a loop; the banner
        // still reports later ones from RAM.
        if (captured.consecutive <= CRASH_LOOP_LIMIT) {
            archive_append(&captured, /*lockout=*/false);
        } else {
            s_archive      = captured;
            s_have_archive = true;
        }
    }
}

// A non-zero WATCHDOG.REASON names a watchdog reboot. CHIP_RESET is sticky across
// watchdog reboots, so it decides only when REASON is zero.
const char *crash_reset_cause_name(uint8_t reason) {
    if (reason & CRASH_RESET_WD_TIMER) return "wd-timer";   // hang, or the bootrom's reboot after a UF2 copy
    if (reason & CRASH_RESET_WD_FORCE) return "wd-forced";  // mcu_reset(), the fault handler, the self-apply
    if (reason & CRASH_RESET_HAD_RUN)  return "run-pin";
    if (reason & CRASH_RESET_HAD_PSM)  return "debugger";
    if (reason & CRASH_RESET_HAD_POR)  return "power-on";   // POR or brownout
    return "unknown";
}

void crash_record_emit_reset_line(void) {
    uprintf("   reset: cause=%s reason=0x%02x ram=%s record=%s\n",
            crash_reset_cause_name(s_boot_reason), (unsigned)s_boot_reason,
            s_ram_lost ? "lost" : "kept", s_boot_record ? "yes" : "no");
}

bool crash_record_fresh(void) {
    return s_fresh;
}

bool crash_record_archived(poly_crash_record_t *out) {
    if (!s_have_archive) return false;
    if (out) *out = s_archive;
    return true;
}

void crash_record_clear(void) {
    if (!page_erased(0)) {
        flash_guarded(true, FW_CRASH_LOG_OFFSET, NULL, /*lockout=*/true);
    }
    s_have_archive = false;
    s_fresh        = false;
    s_have_slave   = false;
    s_slave_fresh  = false;
    s_ack_pending.pending = false;
    memset(&s_archive, 0, sizeof(s_archive));
    memset(&s_slave, 0, sizeof(s_slave));
}

// --- Reporting ---
static const char *kind_name(uint8_t kind) {
    switch (kind) {
        case CRASH_KIND_HARDFAULT: return "hardfault";
        case CRASH_KIND_UNHANDLED: return "unhandled";
        case CRASH_KIND_WATCHDOG:  return "watchdog";
        case CRASH_KIND_HALT:      return "halt";
        default:                   return "none";
    }
}

int crash_record_format(const poly_crash_record_t *rec, const char *side, char *buf, size_t n) {
    char fw[CRASH_FW_LEN + 1];
    memcpy(fw, rec->fw, CRASH_FW_LEN);
    fw[CRASH_FW_LEN] = '\0';
    return snprintf(buf, n,
                    "crash: side=%s kind=%s core=%u pc=0x%08lx lr=0x%08lx sp=0x%08lx "
                    "psr=0x%08lx icsr=0x%08lx phase=%u:0x%04x up=%lums n=%u reason=0x%02x fw=%s",
                    side, kind_name(rec->kind), (unsigned)rec->core,
                    (unsigned long)rec->pc, (unsigned long)rec->lr, (unsigned long)rec->sp,
                    (unsigned long)rec->xpsr, (unsigned long)rec->icsr,
                    (unsigned)rec->phase, (unsigned)rec->phase_arg,
                    (unsigned long)rec->uptime_ms, (unsigned)rec->consecutive,
                    (unsigned)rec->reset_reason, fw);
}

static void emit_one(const poly_crash_record_t *rec, const char *side) {
    char line[192];
    crash_record_format(rec, side, line, sizeof(line));
    uprintf("   %s\n", line);
}

void crash_record_emit_lines(void) {
    // Only a FRESH record is announced: the archive is a history for polyctl /
    // the HID command, not something to re-report at every boot forever.
    if (s_fresh && s_have_archive) emit_one(&s_archive, "master");
    // The slave's line is scheduled by the pull (crash_record_emit_slave_line()).
}

// The pull repeats this a few times (the console can drop a read); the host
// dedupes identical lines.
void crash_record_emit_slave_line(void) {
    if (s_have_slave && s_slave_fresh) emit_one(&s_slave, "slave");
}

static uint8_t fill_body(uint8_t *out, uint8_t out_len, bool present, bool fresh,
                         const poly_crash_record_t *rec) {
    if (out_len < CRASH_HID_BODY_LEN) return 0;
    out[0] = (present ? CRASH_HID_FLAG_PRESENT : 0) | (fresh ? CRASH_HID_FLAG_FRESH : 0);
    if (present) {
        memcpy(&out[1], rec, sizeof(*rec));
    } else {
        memset(&out[1], 0, sizeof(*rec));
    }
    return (uint8_t)CRASH_HID_BODY_LEN;
}

uint8_t crash_record_hid_body(uint8_t which, uint8_t *out, uint8_t out_len) {
    if (which == 1) {
        return fill_body(out, out_len, s_have_slave, s_slave_fresh, &s_slave);
    }
    return fill_body(out, out_len, s_have_archive, s_fresh, &s_archive);
}

// --- Split link ---
void crash_record_slave_reply(uint8_t *out, uint8_t out_len) {
    // FRESH only until the host has seen it; see crash_ack.h. s_fresh itself is
    // untouched, because the late-boot guard reads it as "the previous boot died".
    (void)fill_body(out, out_len, s_have_archive,
                    crash_ack_slave_fresh(s_fresh, &s_ack, s_archive.crc), &s_archive);
}

bool crash_record_slave_ack(uint32_t crc) {
    return crash_ack_apply(&s_ack, s_have_archive, s_archive.crc, crc);
}

void crash_record_note_host_read(uint8_t which) {
    if (which != 1) return;
    if (crash_ack_note_host_read(&s_ack_pending, s_have_slave, s_slave_fresh, s_slave.crc)) {
        // The host has it, so stop re-printing it too.
        s_slave_fresh = false;
    }
}

bool crash_record_ack_pending(uint32_t *crc) {
    if (!s_ack_pending.pending) return false;
    if (crc) *crc = s_ack_pending.crc;
    return true;
}

void crash_record_ack_done(void) {
    s_ack_pending.pending = false;
}

bool crash_record_note_slave(const uint8_t *body, uint8_t len) {
    if (len < CRASH_HID_BODY_LEN) return false;
    if (!(body[0] & CRASH_HID_FLAG_PRESENT)) {
        s_have_slave = false;
        return true;
    }
    poly_crash_record_t rec;
    memcpy(&rec, &body[1], sizeof(rec));
    if (!rec_valid(&rec)) return false;
    s_slave       = rec;
    s_have_slave  = true;
    s_slave_fresh = (body[0] & CRASH_HID_FLAG_FRESH) != 0;
    if (s_slave_fresh) emit_one(&s_slave, "slave");
    return true;
}

// --- Watchdog ---
void crash_watchdog_arm(void) {
    // No bookkeeping (crash_record.h). Re-arming later is harmless.
    watchdog_enable(CRASH_WATCHDOG_MS, true);
}
void crash_watchdog_start(void) {
    // post_init finished: not a boot loop, so the count restarts. A runtime crash
    // on every boot reboots rather than halts.
    s_ram.consecutive = 0;
    s_ram.phase       = CRASH_PHASE_LOOP;
    watchdog_enable(CRASH_WATCHDOG_MS, true);
}

void crash_watchdog_feed(void) {
    watchdog_update();
}

void crash_watchdog_stop(void) {
    hw_clear_bits(&watchdog_hw->ctrl, WATCHDOG_CTRL_ENABLE_BITS);
    // So the deliberate reset that follows does not read as a hang (crash_record_init()).
    watchdog_hw->scratch[4] = 0;
}
