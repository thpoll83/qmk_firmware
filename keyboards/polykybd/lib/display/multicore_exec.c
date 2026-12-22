// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "multicore_exec.h"
#include "lib/drivers/crash_record.h"
#include "polykybd.h"

#include "print.h"
#include "config.h"
#include "lib/drivers/helpers.h"
#include "base/update.h"
#include "polymod_rle.h"
#include "lib/drivers/disp_array.h"
#include "polymod_core1.h"
#include "fill_overlay.h"   // for mark_display_has_overlay_post_upload
#include "features/anim/startup_anim.h"   // startup_anim_core1_job (the Eden idle keycap job)
#include "doom/doom_mode.h"      // doom_mode_active: DOOM owns core1 while it runs
#include "polymod_core1_owner.h"    // core1_held/hold/release: the one owner of core1
#include "base/core1_suspend.h"  // core1_suspend_step/core1_resume_step: the hold across a USB suspend

#ifdef USE_CORE1
#include "pico/platform.h"   // __no_inline_not_in_flash_func
#include "hardware/structs/timer.h"   // timer_hw: a clock that runs with interrupts off

#include "hardware/sync.h"            // save_and_disable_interrupts / restore_interrupts
#include "wait.h"                     // wait_ms: a recovering hand-over sleeps, never spins

// Sent by core0 with IRQs off before an EEPROM write; core1 answers it from
// core1_fifo_pop_ram() and never reaches core1_entry()'s switch.
#define CORE1_CMD_PARK 0xcafe0005u

// Incremented by core1, in RAM, each time it takes CORE1_CMD_PARK off the FIFO.
static volatile uint32_t s_c1_park_acks = 0;

// ⚠️ core1's command wait, in RAM: an EEPROM write takes the QSPI out of XIP, and a
// wait loop in flash would fault or stall (fw_staging.c, "Dual-core flash safety").
// It answers CORE1_CMD_PARK here. By FIFO order, an acknowledged PARK proves core1
// finished every earlier command and is back in RAM; matching job counters do not
// (a job publishes completion before returning through flash code).
static uint32_t __no_inline_not_in_flash_func(core1_fifo_pop_ram)(void) {
    // `while (true)`: cppcheck reports `for (;;)` here as internalAstError.
    while (true) {
        while (!(sio_hw->fifo_st & SIO_FIFO_ST_VLD_BITS)) {
            __asm volatile("wfe");
        }
        const uint32_t word = sio_hw->fifo_rd;
        if (word != CORE1_CMD_PARK) {
            return word;
        }
        s_c1_park_acks = s_c1_park_acks + 1u;
    }
}

// Set from a forced core1 reset during an EEPROM write until the relaunch. Every
// hand-over waits on it (core1_wait_recovered), or the slave's split thread could spin
// on a core1 in reset.
static volatile bool s_c1_recovering = false;

static void core1_wait_recovered(void) {
    while (s_c1_recovering) {
        wait_ms(1);
    }
}

static volatile uint16_t core1_bit_index = 0;
static volatile uint32_t core1_decomp_count = 0;
static volatile uint32_t core0_decomp_count = 0;
// When core0 last handed core1 a fragment. Written by core0 only.
static uint32_t core1_pushed_at = 0;

// The command core1 last started and its argument (0 = none). Written by core1 only;
// names what a stopped core1 was doing.
static volatile uint32_t core1_last_cmd = 0;
static volatile uint32_t core1_last_arg = 0;

static volatile uint8_t core1_buffer[HID_DATA_MAX];
// ⚠️ A byte count despite the name: 360 - core1_bit_index/8, rle_decompress's `max`.
static volatile int16_t core1_max_bitlen;
static volatile uint16_t core1_idx;
static volatile roi_update_data_t core1_roi;
// Set by core0 before each push: the variant is on screen, so core1 requests a refresh
// on completion. Published before the FIFO push, like core1_idx.
static volatile bool core1_visible = true;

// Read into the boot paint breadcrumbs (boot_diag.c).
volatile uint32_t g_core1_entered = 0;

typedef enum {
    CORE1_CMD_DECOMPRESS     = 0xcafe0001,
    CORE1_CMD_ROI_UPDATE     = 0xcafe0002,
    CORE1_CMD_RESET_BIT_IDX  = 0xcafe0003,
    CORE1_CMD_EDEN_KEY       = 0xcafe0004,   // followed by ONE argument word
#ifdef POLYKYBD_CRASH_TEST
    CORE1_CMD_CRASH_TEST     = 0xcafe00ff,
#endif
} fifo_command_t;

// Overlay buffers for core1 processing
extern uint8_t overlays [NUM_OVERLAY_SLOTS][72*40/8]; // ResX*ResY/PixelPerByte

// ⚠️ No printf on core1: the stack is small.
void core1_entry(void) {
    // ⚠️ PRIMASK=1, or core1 hangs on overlay/ROI data: ChibiOS's Vector80 (SIO_IRQ_PROC1)
    // epilogue pends an NMI, whose context switch hangs a core with no thread state.
    // core1 has no IRQ-driven work, so this is safe. See
    // docs/debugging/investigation-history.md, "core1 hangs whenever overlay/ROI data
    // is processed".
    __asm volatile("cpsid i" ::: "memory");
    multicore_fifo_drain();
    // Only after the drain: once this reads 1 an EEPROM write waits for a PARK, which
    // a later drain could swallow.
    dmb();
    g_core1_entered = 1u;
    dmb();
    while (true) {
        uint32_t cmd = core1_fifo_pop_ram();  // blocks if empty; in RAM (see above)
        core1_last_cmd = cmd;
        core1_last_arg = 0;
        switch (cmd) {
            case CORE1_CMD_DECOMPRESS:{
                    uint16_t data_len = core1_bit_index==0?COMPRESSED_START:COMPRESSED_MAX;
                    core1_bit_index += rle_decompress(get_overlay(core1_idx)+core1_bit_index/8, PK_MAX(0,core1_max_bitlen), core1_buffer, data_len, core1_bit_index);

                    if (core1_bit_index >= 360*8 -1) {
                        mark_display_has_overlay_post_upload(core1_idx);
                        // No update_performed(): not user activity (base/update.h).
                        if (core1_visible) {
                            request_disp_refresh();
                        }
                        core1_bit_index = 0;
                    }
                    core1_decomp_count++;
                    if(core1_decomp_count==0) { //handle overflow
                        core1_decomp_count=1;
                    }
                    dmb();
                } break;
            case CORE1_CMD_ROI_UPDATE:{
                    uint8_t data_len = ROI_MAX;
                    if(core1_bit_index==0) {
                        core1_bit_index = core1_roi.y * SCREEN_WIDTH + core1_roi.x;
                        data_len = ROI_START;
                    }
                    core1_bit_index = copy_rectangle_to_overlay(core1_bit_index, get_overlay(core1_idx), core1_buffer, &core1_roi, data_len);
                    if(core1_bit_index >= 2880) {
                        mark_display_has_overlay_post_upload(core1_idx);
                        // No update_performed() (base/update.h).
                        if (core1_visible) {
                            request_disp_refresh();
                        }
                        core1_bit_index = 0;
                    }
                    core1_decomp_count++;
                    if(core1_decomp_count==0) { //handle overflow
                        core1_decomp_count=1;
                    }
                    dmb();
                } break;
            case CORE1_CMD_RESET_BIT_IDX:
                core1_bit_index = 0;
                dmb();
                break;
            case CORE1_CMD_EDEN_KEY:
                // One Eden keycap (startup_anim.c); the argument follows in the FIFO.
                // Stack measured: docs/display/idle-styles.md, "The idle loop on core1".
                {
                    // Pushed with the command with IRQs off: no PARK in between.
                    const uint32_t arg = multicore_fifo_pop_blocking();
                    core1_last_arg = arg;
                    startup_anim_core1_job(arg);
                }
                break;
#ifdef POLYKYBD_CRASH_TEST
            case CORE1_CMD_CRASH_TEST: {
                    // An unaligned word store HardFaults on ARMv6-M; the handler runs on
                    // core1 (`core` reads 1).
                    // ⚠️ The address must go through a volatile: a constant lets GCC
                    // split the store into four strb, which do not fault.
                    static volatile uintptr_t bad_addr;
                    bad_addr = ((uintptr_t)&core1_decomp_count) + 1u;
                    volatile uint32_t *bad = (volatile uint32_t *)bad_addr;
                    // Tags the record as this trigger.
                    (void)crash_phase_enter(CRASH_PHASE_CORE1_WAIT, 0x00C1);
                    *bad = 0xDEADBEEFu;
                } break;
#endif
            default: break;
        }
    }
}

bool core1_eden_available(void) {
    dmb();
    return g_core1_entered != 0u && !doom_mode_active() && !s_c1_recovering;
}

void core1_eden_key(uint32_t arg) {
    core1_wait_recovered();
    // IRQs off: an EEPROM write cannot put its PARK between command and argument.
    const uint32_t irq = save_and_disable_interrupts();
    multicore_fifo_push_blocking(CORE1_CMD_EDEN_KEY);
    multicore_fifo_push_blocking(arg);
    restore_interrupts(irq);
}

bool core1_is_busy(void) {
    dmb();
    return core0_decomp_count != core1_decomp_count;
}

// ---- core1 stall recovery ----
// A fragment takes under 1 ms, behind at most two Eden jobs (~4.3 ms each).
#define CORE1_STALL_MS 500u

// The last recovery, printed from the HID path (core1_stall_report()): QMK drops
// console output nobody reads. Printed CORE1_STALL_REPORTS times in case the host's
// console was not up yet. ⚠️ Every copy has the same ID, "recovery <n> since boot at
// <uptime> ms": the host's problem scan counts one recovery once by it.
#define CORE1_STALL_REPORTS      3u
#define CORE1_STALL_REPORT_GAP_MS 10000u
static struct {
    uint32_t count;      // recoveries since boot
    uint32_t stalled_ms; // how long the oldest fragment had waited
    uint32_t last_cmd;   // core1_last_cmd when it was found stopped
    uint32_t last_arg;
    uint32_t c0, c1;     // core0_decomp_count / core1_decomp_count
    uint32_t entered;    // g_core1_entered
    uint32_t at_ms;      // uptime of the recovery: with `count`, the recovery's ID
    uint32_t printed_at; // uptime of the last copy printed
    uint8_t  printed;    // copies printed of this recovery
    bool     relaunched; // the bounded relaunch answered
    const char *where;   // "" (the raw-HID gate), " at suspend", " at EEPROM write"
} s_c1_stall;

// Record what a stalled core1 left behind. Call before the hold clears it.
static void core1_note_stall(uint32_t stalled_ms, const char *where) {
    s_c1_stall.count++;
    s_c1_stall.stalled_ms = stalled_ms;
    s_c1_stall.last_cmd   = core1_last_cmd;
    s_c1_stall.last_arg   = core1_last_arg;
    s_c1_stall.c0         = core0_decomp_count;
    s_c1_stall.c1         = core1_decomp_count;
    s_c1_stall.entered    = g_core1_entered;
    s_c1_stall.at_ms      = timer_read32();
    s_c1_stall.printed    = 0;
    s_c1_stall.where      = where;
    s_c1_stall.relaunched = false;
}

// core1 is in reset, so core0 owns the shared words. A fragment is lost only when one
// was owed; otherwise the decode cursor must survive a hold between two reports.
static void core1_drop_work(bool fragment_lost) {
    // A fragment in flight is lost: its overlay keeps whatever was decoded so far.
    if (fragment_lost) {
        core1_bit_index = 0;
    }
    core1_decomp_count = core0_decomp_count;
    core1_last_cmd     = 0;
    core1_last_arg     = 0;
    g_core1_entered    = 0u;
    // Or the idle loop waits for the lost Eden jobs forever.
    startup_anim_core1_lost();
    dmb();
}

static void core1_hold_and_drop(void) {
    const bool fragment_lost = core1_is_busy();
    // Through core1_owner, not a raw PSM write, so the hold count stays right.
    core1_hold();
    core1_drop_work(fragment_lost);
}

// After CORE1_STALL_MS without an answer: reset, drop the work, relaunch.
static void core1_recover(uint32_t stalled_ms) {
    core1_note_stall(stalled_ms, "");
    core1_hold_and_drop();
    // Bounded, so a dead core1 does not hang core0.
    s_c1_stall.relaunched = core1_release();
}

// ---- core1 across a USB suspend (base/core1_suspend.h) ----
// Master only: on the slave a fragment pushed into a held core1 spins until the
// watchdog fires.
static core1_suspend_t s_c1_suspend;
static bool            s_c1_suspend_stalled;   // this suspend's hold recorded a stall

// The main loop may reset core1: master, no DOOM.
static bool core1_service_ours(void) {
    return is_keyboard_master() && !doom_mode_active() && core1_tenant() == CORE1_TENANT_SERVICE;
}

void core1_suspend_tick(void) {
    const bool eligible = core1_service_ours() && !core1_held();
    const bool owes = eligible && (core1_is_busy() || startup_anim_core1_owes());
    const uint32_t now = timer_read32();
    switch (core1_suspend_step(&s_c1_suspend, eligible, owes, now)) {
        case CORE1_SUSPEND_HOLD:
            s_c1_suspend_stalled = false;
            core1_hold_and_drop();
            break;
        case CORE1_SUSPEND_HOLD_STALLED: {
            // An Eden job's age is unknown: at least this wait.
            uint32_t stalled_ms = s_c1_suspend.waited;
            if (core1_is_busy()) {
                const uint32_t fragment_ms = timer_elapsed32(core1_pushed_at);
                if (fragment_ms > stalled_ms) stalled_ms = fragment_ms;
            }
            core1_note_stall(stalled_ms, " at suspend");
            s_c1_suspend_stalled = true;
            core1_hold_and_drop();
        } break;
        case CORE1_SUSPEND_NONE:
            break;
    }
}

void core1_resume(void) {
    if (!core1_resume_step(&s_c1_suspend)) {
        return;
    }
    const bool relaunched = core1_release();
    if (s_c1_suspend_stalled) {
        s_c1_stall.relaunched = relaunched;
        s_c1_suspend_stalled  = false;
    }
    // A failed relaunch is reported by core1_owner; the raw-HID gate retries.
}

// ---- core1 during an EEPROM write ----
// Overrides the weak hooks in wear_leveling_rp2040_flash.c
// (docs/build/upstream-patches.md), so every EEPROM write is covered, on both halves
// and from any thread. The quiesce hook (IRQs off) sends CORE1_CMD_PARK and waits for
// the ack from RAM. No ack within CORE1_FLASH_WAIT_US: core1 is stuck in flash code,
// so it is forced into reset and its work dropped in the same IRQs-off window;
// hand-overs sleep (s_c1_recovering) until the resume hook relaunches it. Not under
// DOOM, and not for a core1 still launching.
static volatile bool s_c1_forced_off_for_flash;

void wear_leveling_rp2040_flash_quiesce(void) {
    if (core1_held() || doom_mode_active() || core1_tenant() != CORE1_TENANT_SERVICE ||
        g_core1_entered == 0u) {
        return;   // in reset, not the service, or not in core1_entry() yet (unchanged)
    }
    const uint32_t acks   = s_c1_park_acks;
    const uint32_t start  = timer_hw->timerawl;
    bool           pushed = false;
    for (;;) {
        // Never block on a full FIFO here: a core1 that stopped would hold it full.
        if (!pushed && multicore_fifo_wready()) {
            sio_hw->fifo_wr = CORE1_CMD_PARK;
            __asm volatile("sev");
            pushed = true;
        }
        const bool     parked = pushed && s_c1_park_acks != acks;
        const uint32_t waited = timer_hw->timerawl - start;
        switch (core1_flash_wait_step(!parked, waited)) {
            case CORE1_FLASH_PROCEED:
                return;
            case CORE1_FLASH_WAIT:
                break;
            case CORE1_FLASH_FORCE_OFF: {
                const bool fragment_lost = core1_is_busy();
                // A raw PSM write; the resume hook's core1_hold() fixes the count.
                core1_hw_force_off();
                core1_note_stall(waited / 1000u, " at EEPROM write");
                core1_drop_work(fragment_lost);
                s_c1_recovering           = true;
                s_c1_forced_off_for_flash = true;
                return;
            }
        }
    }
}

void wear_leveling_rp2040_flash_resume(void) {
    if (!s_c1_forced_off_for_flash) {
        return;
    }
    s_c1_forced_off_for_flash = false;
    core1_hold();   // the work was dropped in the quiesce window; this counts the hold
    s_c1_stall.relaunched = core1_release();
    s_c1_recovering       = false;
}

bool core1_suspend_flush_ready(void) {
    if (core1_held()) {
        return true;    // in reset: nothing to fetch
    }
    if (core1_service_ours()) {
        return false;   // master: core1_suspend_tick() takes the hold first
    }
    if (doom_mode_active() || core1_tenant() != CORE1_TENANT_SERVICE) {
        return true;    // DOOM's engine: unchanged behaviour
    }
    // Slave: the main loop must not reset core1, so flush once it owes nothing. If it
    // never finishes, the dirty flags wait for the next suspend.
    return !core1_is_busy() && !startup_anim_core1_owes();
}

void core1_off_during(void (*write)(void)) {
    if (!core1_service_ours() || core1_held()) {
        write();   // core1 is off already, or not ours to reset (unchanged behaviour)
        return;
    }
    // The raw-HID gate ensures no fragment is owed; only Eden jobs can be dropped.
    core1_hold_and_drop();
    write();
    (void)core1_release();   // a relaunch that does not answer is reported by core1_owner
}

void core1_stall_report(void) {
    if (s_c1_stall.count == 0 || s_c1_stall.printed >= CORE1_STALL_REPORTS) {
        return;
    }
    // Recorded at suspend but not relaunched yet: the wake decides the outcome.
    if (s_c1_suspend_stalled) {
        return;
    }
    if (s_c1_stall.printed > 0 && timer_elapsed32(s_c1_stall.printed_at) < CORE1_STALL_REPORT_GAP_MS) {
        return;
    }
    s_c1_stall.printed++;
    s_c1_stall.printed_at = timer_read32();
    // ⚠️ `where` goes before the outcome: PolyKybdHost problem_scan.py reads
    // "core1 relaunched (recovery N since boot at M ms" as one unbroken run.
    uprintf("WARNING core1 stalled: no answer for %lu ms%s (last cmd 0x%08lx arg 0x%08lx, "
            "counts %lu/%lu, entered %lu) - %s (recovery %lu since boot at %lu ms, report %u/%u)\n",
            (unsigned long)s_c1_stall.stalled_ms, s_c1_stall.where ? s_c1_stall.where : "",
            (unsigned long)s_c1_stall.last_cmd,
            (unsigned long)s_c1_stall.last_arg, (unsigned long)s_c1_stall.c0,
            (unsigned long)s_c1_stall.c1, (unsigned long)s_c1_stall.entered,
            s_c1_stall.relaunched ? "core1 relaunched" : "core1 relaunch FAILED, overlays degraded until reboot",
            (unsigned long)s_c1_stall.count, (unsigned long)s_c1_stall.at_ms,
            (unsigned)s_c1_stall.printed, (unsigned)CORE1_STALL_REPORTS);
}

// Overrides the weak hook in usb_main.c: while core1 is busy, leave the next raw HID
// packet queued (RAW_OUT_CAPACITY=4) so matrix_task runs.
// ⚠️ The refusal must end: a stopped core1 would close the OUT queue for good (the
// endpoint NAKs, no watchdog fires). After CORE1_STALL_MS the gate relaunches core1.
// Master only: on the slave a relaunch could interleave with the split thread's push.
bool raw_hid_pre_receive_kb(void) {
    // Covers a wake event QMK's USB queue dropped, which would leave core1 held.
    core1_resume();
    if (!core1_is_busy()) {
        return true;
    }
    if (!is_keyboard_master() || doom_mode_active() || core1_held()) {
        return false;   // core1 is busy on purpose (a flash write holds it), or not ours to reset from here
    }
    const uint32_t stalled_ms = timer_elapsed32(core1_pushed_at);
    if (stalled_ms < CORE1_STALL_MS) {
        return false;
    }
    core1_recover(stalled_ms);
    return true;
}

void core1_decompress_fragment(uint8_t keycode, uint8_t mod, uint16_t overlay_idx, const uint8_t* compressed, bool visible, bool first) {
    // Callers behind the raw-HID gate never wait here; others (the split bridge) spin.
    core1_wait_recovered();
    dmb();
    // A watchdog timeout here then reads as "core0 waiting on core1".
    uint32_t crash_tag = crash_phase_enter(CRASH_PHASE_CORE1_WAIT, 0);
    while(core0_decomp_count!=core1_decomp_count) {
        dmb();
    }
    crash_phase_leave(crash_tag);
    // A new image starts at pixel 0: core1 rewinds only after a whole image, so an
    // image a recovery dropped would shift the next one. core1 is idle here.
    if (first) {
        core1_bit_index = 0;
    }
    //copy data to dedicated buffers
    uint8_t data_len = core1_bit_index==0?COMPRESSED_START:COMPRESSED_MAX;
    core1_max_bitlen = 360 - core1_bit_index/8;
    core1_idx = overlay_idx;
    core1_visible = visible;
    for(uint8_t i=0;i<data_len;++i) {
        core1_buffer[i] = compressed[i]; //memcopy not avialable for volatile memory
    }

#ifdef POLY_DEBUG_HID
#    ifdef CORE1_STACK_HWM
    uprintf("CORE1: Key 0x%x (mod 0x%x) fragment decompression: (added %d bytes, bit index: %d, stack HWM: %lu).\n", keycode, mod, core1_bit_index==0?COMPRESSED_START:COMPRESSED_MAX, core1_bit_index, (unsigned long)core1_stack_high_water_mark());
#    else
    uprintf("CORE1: Key 0x%x (mod 0x%x) fragment decompression: (added %d bytes, bit index: %d).\n", keycode, mod, core1_bit_index==0?COMPRESSED_START:COMPRESSED_MAX, core1_bit_index);
#    endif
#else
    (void)keycode;
    (void)mod;
#endif
    core1_pushed_at = timer_read32();
    core0_decomp_count++;
    if(core0_decomp_count==0) { //handle overflow
        core0_decomp_count=1;
    }
    dmb();
    //allow core1 to start decompressing
    multicore_fifo_push_blocking(CORE1_CMD_DECOMPRESS);
}

void core1_roi_start(void) {
    // No wait or dmb: RESET touches only core1_bit_index, FIFO order finishes earlier
    // work first, and core1_update_roi() waits before writing buffers.
    core1_wait_recovered();
    multicore_fifo_push_blocking(CORE1_CMD_RESET_BIT_IDX);
}

void core1_update_roi(uint8_t keycode, uint8_t mod, uint16_t overlay_idx, const uint8_t* data, const roi_update_data_t* roi, bool visible) {
    // See core1_decompress_fragment for the backpressure rationale.
    core1_wait_recovered();
    dmb();
    // A watchdog timeout here then reads as "core0 waiting on core1".
    uint32_t crash_tag = crash_phase_enter(CRASH_PHASE_CORE1_WAIT, 0);
    while(core0_decomp_count!=core1_decomp_count) {
        dmb();
    }
    crash_phase_leave(crash_tag);
    core1_roi = *roi;
    core1_idx = overlay_idx;
    core1_visible = visible;
    const uint8_t data_len = core1_bit_index==0?ROI_START:ROI_MAX;
    for(uint8_t i=0;i<data_len;++i) {
        core1_buffer[i] =  data[i]; //memcopy not available for volatile memory
    }

#ifdef POLY_DEBUG_HID
#    ifdef CORE1_STACK_HWM
    uprintf("CORE1: Key 0x%x (mod 0x%x) roi update: (added %d bytes, bit index: %d, stack HWM: %lu).\n", keycode, mod, data_len, core1_bit_index, (unsigned long)core1_stack_high_water_mark());
#    else
    uprintf("CORE1: Key 0x%x (mod 0x%x) roi update: (added %d bytes, bit index: %d).\n", keycode, mod, data_len, core1_bit_index);
#    endif
#else
    (void)keycode;
    (void)mod;
#endif
    core1_pushed_at = timer_read32();
    core0_decomp_count++;
    if(core0_decomp_count==0) { //handle overflow
        core0_decomp_count=1;
    }
    dmb();
    //allow core1 to start decompressing
    multicore_fifo_push_blocking(CORE1_CMD_ROI_UPDATE);
}
#ifdef POLYKYBD_CRASH_TEST
void core1_crash_test(void) {
    multicore_fifo_push_blocking(CORE1_CMD_CRASH_TEST);
}
#endif


#else  // !USE_CORE1: no core1 service, so the Eden idle loop renders on core0
bool core1_eden_available(void) { return false; }
void core1_eden_key(uint32_t arg) { (void)arg; }
void core1_suspend_tick(void) {}
void core1_resume(void) {}
bool core1_suspend_flush_ready(void) { return true; }
void core1_off_during(void (*write)(void)) { write(); }
#endif
