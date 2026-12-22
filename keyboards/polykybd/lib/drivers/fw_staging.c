// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "quantum.h"

#include "fw_staging.h"
#include "base/fw_stage.h"         // IDLE / ERASING / RECEIVING transitions (pure)
#include "base/sync_ack.h"         // SYNC_NACK_REFUSED: which chunk calls carry a refusal reason
#include "base/fontpack.h"        // FONTPACK target: fontpack_reload()/present + max size
#include "polymod_crc32.h"
#include "monocypher-ed25519.h"   // FW-2: Ed25519 image signature verify (polymod_monocypher)
#include "base/fw_pubkey.h"                    // FW-2: FW_SIGNING_PUBKEY (image signing key)
#include "base/fw_sig_policy.h"                // fw_sig_verify_with(): the placeholder-key refusal
#include "crash_record.h"                 // crash_watchdog_stop() before the self-apply
#include "doom/doom_mode.h"               // DOOMPACK target: drop the loader's refusal latch
                                          // (no-op stubs when the game is not compiled in)

#include "hardware/flash.h"
#include "hardware/sync.h"

#include <string.h>

// Flash-partition invariants (map in fw_staging.h): an overlap fails the build.
_Static_assert(FW_UP_MAX_SIZE <= FW_STAGING_OFFSET,
               "a staged image cannot be larger than the firmware partition");
_Static_assert(FW_STAGING_DATA_OFFSET + FW_UP_MAX_SIZE <= FW_RESOURCE_OFFSET,
               "staging area overruns the resource region (FLASH_TARGET_OFFSET)");
// ⚠️ The staged image must not reach the apply log (top of staging).
_Static_assert(FW_STAGING_DATA_OFFSET + FW_UP_MAX_SIZE <= FW_APPLY_LOG_OFFSET,
               "a staged image can reach the apply progress log");
// ⚠️ This must name the lowest sector carved off the top of staging: update it when
// another one is added.
_Static_assert(FW_STAGING_DATA_OFFSET + FW_UP_MAX_SIZE <= FW_USER_OUT_OFFSET,
               "a staged image can reach the user languages / combo store / handedness stamp / crash archive");
_Static_assert(FW_USER_OUT_OFFSET + FW_USER_LANG_BYTES <= FW_USER_LANG_OFFSET && FW_USER_OUT_OFFSET % 4096UL == 0,
               "the user language outputs overlap the user languages, or are not sector-aligned");
_Static_assert(FW_USER_LANG_OFFSET + FW_USER_LANG_BYTES <= FW_COMBO_STORE_OFFSET,
               "the user language slots overlap the combo store");
_Static_assert(FW_USER_LANG_OFFSET % 4096UL == 0,
               "the user language slots are not sector-aligned; flash_range_erase() requires it");
_Static_assert(FW_COMBO_STORE_OFFSET + FW_COMBO_STORE_BYTES <= FW_HAND_STAMP_OFFSET,
               "the combo store overlaps the handedness stamp");
_Static_assert(FW_COMBO_STORE_OFFSET % 4096UL == 0,
               "the combo store is not sector-aligned; flash_range_erase() requires it");
_Static_assert(FW_HAND_STAMP_OFFSET + 4096UL <= FW_CRASH_LOG_OFFSET,
               "the handedness stamp overlaps the crash archive");
// ⚠️ Sector-aligned: hand_stamp.c passes it to flash_range_erase(). The overlap
// asserts do not check alignment.
_Static_assert(FW_HAND_STAMP_OFFSET % 4096UL == 0,
               "the handedness stamp is not sector-aligned; flash_range_erase() requires it");
_Static_assert(FW_CRASH_LOG_OFFSET + 4096UL <= FW_APPLY_LOG_OFFSET,
               "the crash archive overlaps the apply progress log");
_Static_assert(FW_APPLY_LOG_OFFSET + FW_APPLY_LOG_BYTES <= FW_RESOURCE_OFFSET,
               "the apply progress log runs into the resource region");

// The last resource slot must stop short of the wear-levelling EEPROM:
_Static_assert(FW_EEPROM_RESERVE_SIZE == WEAR_LEVELING_BACKING_SIZE,
               "fw_staging.h EEPROM reservation disagrees with WEAR_LEVELING_BACKING_SIZE");
_Static_assert(FW_RESOURCE_OFFSET + FW_DOOMPACK_SLOT_OFF + FW_DOOMPACK_SLOT_SIZE
                   <= PICO_FLASH_SIZE_BYTES - WEAR_LEVELING_BACKING_SIZE,
               "DoomPack slot overlaps the EEPROM backing store at the top of flash");

// ---------------------------------------------------------------------------
// Dual-core flash safety: ⚠️ core1 is held in PSM reset around every flash_range_*
// call. The XIP cache flush makes core1's next fetch from flash fault, and the
// HardFault handler (in flash) faults again: lockup.
// PSM (datasheet §2.14): base 0x40010000; FRCE_OFF +0x04; DONE +0x0C; PROC1 = bit 16.
// core1 stays held for the whole update (BEGIN to finalize): each restart from ROM
// opens the Vector80/NMI window before core1_entry()'s cpsid i. finalize restarts
// it; a successful apply resets the chip.
// ---------------------------------------------------------------------------
// The stream stage: IDLE / ERASING / RECEIVING; transitions only through
// fw_stage_next(). Declared here because the core1 stage hold reads it.
static fw_stage_t s_stage = FW_STAGE_IDLE;
// A finalize stopped the erase: the slot counts as dirty (fw_staging_written()).
static bool s_erase_cut_short = false;

#ifdef USE_CORE1
#include "polymod_core1.h"
#include "polymod_core1_owner.h"

#define _PSM_WDSEL     (*(volatile uint32_t *)(0x40010000u + 0x08u))
#define _WD_CTRL       (*(volatile uint32_t *)(0x40058000u + 0x00u))
// SCRATCH0..3 are ours (the bootrom owns 4..7); they survive a watchdog reset, not a
// power cycle: the self-flash's breadcrumb channel.
// FW_STAGING_HOST_TEST (base/tests/fw_staging_mock/): these are plain variables, the
// flash an array, and the test supplies fw_staging_do_apply().
#ifndef FW_STAGING_HOST_TEST
#define _WD_SCRATCH0   (*(volatile uint32_t *)(0x40058000u + 0x0cu))
#define _WD_SCRATCH1   (*(volatile uint32_t *)(0x40058000u + 0x10u))
#define _WD_SCRATCH2   (*(volatile uint32_t *)(0x40058000u + 0x14u))
#endif
#define _WD_SCRATCH4   (*(volatile uint32_t *)(0x40058000u + 0x1cu))
#define FW_APPLY_CRUMB_SECTOR 0xB0070000u   // | sector currently being written
#define FW_APPLY_CRUMB_DONE   0xB007D01Eu   // copy loop finished, about to reset
#define FW_APPLY_DONE_MAGIC   0xD09EF1A5u   // same, recorded in flash so it outlives a power cycle
#define FW_APPLY_LOG_MAGIC    0x5EC70000u   // | sector, one page per completed sector
#define FW_APPLY_LOG_START    0x57A27EDDu   // written to the log's LAST page before sector 1 is touched
// Bracket markers around the first image sector only.
#define FW_APPLY_LOG_PRE_ERASE   0xB1000001u
#define FW_APPLY_LOG_POST_ERASE  0xB1000002u
#define FW_APPLY_LOG_POST_PROG   0xB1000003u
#define FW_APPLY_LOG_PAGE_PRE    121u
#define FW_APPLY_LOG_POST        122u
#define FW_APPLY_LOG_PAGE_PROG   123u
#define FW_APPLY_LOG_POST_READ   0xB1000004u
#define FW_APPLY_LOG_PAGE_READ   124u
// One log page per copied sector, at the top of staging (FW_APPLY_LOG_* in the
// header). 128 pages: sectors past 127 are not logged.
#define FW_APPLY_LOG_PAGES    (FW_APPLY_LOG_SECTORS * (FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE))

// ⚠️ A DMA channel reading flash stalls the bus once the QSPI leaves XIP. Abort all
// channels and wait. Raw registers, so it inlines into the RAM routine.
#define _DMA_ABORT (*(volatile uint32_t *)(0x50000000u + 0x444u))
#ifndef FW_STAGING_HOST_TEST   // ARM instruction; only the applier calls it
static inline void __attribute__((always_inline)) dma_abort_all(void) {
    _DMA_ABORT = 0xFFFFu;
    __asm volatile ("dsb" ::: "memory");
    uint32_t spins = 0;
    while (_DMA_ABORT && spins < 1000000u) spins++;
}
#endif

#define _PSM_FRCE_OFF  (*(volatile uint32_t *)0x40010004u)
#define _PSM_DONE      (*(volatile uint32_t *)0x4001000cu)
#define _PSM_PROC1_BIT (1u << 16)

// ⚠️ Spins until the PSM reset of core1 has landed (the DSB only orders the store);
// a core1 fetch in flight when the QSPI leaves XIP stalls the bus for good. Returns
// the spin count. always_inline for the RAM apply routine (no flash calls); bounded.
static inline uint32_t __attribute__((always_inline)) psm_wait_proc1_off(void) {
    uint32_t spins = 0;
    while ((_PSM_DONE & _PSM_PROC1_BIT) && spins < 1000000u) {
        spins++;
    }
    return spins;
}

// fw_staging's hold on core1, from BEGIN until the erase completes or finalize. A
// flag, because BEGIN can repeat for the same image. Other holders nest through
// core1_owner's count.
// ⚠️ On the slave, take (split thread) can preempt drop (main thread). The flag
// changes under core1_owner's lock; a drop is skipped while an erase is pending.
static bool s_stage_hold = false;

static void stage_hold_take(void) {
    bool take = false;
    core1_hw_lock();
    if (!s_stage_hold) {
        s_stage_hold = true;
        take         = true;
    }
    core1_hw_unlock();
    if (take) {
        core1_hold();
    }
}

static void stage_hold_drop(void) {
    bool drop = false;
    core1_hw_lock();
    if (s_stage_hold && s_stage != FW_STAGE_ERASING) {
        s_stage_hold = false;
        drop         = true;
    }
    core1_hw_unlock();
    if (drop) {
        core1_release();
    }
}
#endif

// Linker symbols.
extern uint8_t __flash_binary_start;
extern uint8_t __flash_binary_end;

static bool     s_initialized = false;

// Target of the current begin/chunk/finalize sequence (set at begin).
static uint8_t  s_target = FW_TARGET_FIRMWARE;

// The slot in the resource region (fw_staging_set_fontpack_slot, before begin).
static uint32_t s_fontpack_slot_off  = 0;
static uint32_t s_fontpack_slot_size = FONTPACK_FLASH_MAX_SIZE;

// Resource targets write in place; FIRMWARE behind a 4 KB header sector.
static inline uint32_t target_data_offset(void) {
    return (s_target != FW_TARGET_FIRMWARE) ? (FW_RESOURCE_OFFSET + s_fontpack_slot_off)
                                            : FW_STAGING_DATA_OFFSET;
}
static inline bool target_has_header(void) {
    return s_target == FW_TARGET_FIRMWARE;
}
static inline uint32_t target_max_size(void) {
    return (s_target != FW_TARGET_FIRMWARE) ? s_fontpack_slot_size : FW_UP_MAX_SIZE;
}

// ---------------------------------------------------------------------------
// Erase units over a contiguous range (FIRMWARE: header sector + data). Each step
// runs with IRQs off: no matrix scan, no USB for its duration.
// FIRMWARE erases 64 KB blocks where aligned and inside the range (0xD8, 240-270 ms
// measured), else 4 KB sectors (~60 ms). Resource targets erase 4 KB sectors only:
// the user may be typing during them. A unit that reads blank is skipped (~3 ms per
// 64 KB read).
// ---------------------------------------------------------------------------
static inline uint32_t erase_unit_offset(uint32_t sector_index) {
    return (target_has_header() ? FW_STAGING_OFFSET : target_data_offset()) + sector_index * FLASH_SECTOR_SIZE;
}

static uint32_t erase_unit_bytes(uint32_t sector_index, uint32_t sector_count) {
    if (!target_has_header()) return FLASH_SECTOR_SIZE; // resource slot: short steps
    const uint32_t offset = erase_unit_offset(sector_index);
    const uint32_t left   = (sector_count - sector_index) * FLASH_SECTOR_SIZE;
    return ((offset & (FLASH_BLOCK_SIZE - 1)) == 0 && left >= FLASH_BLOCK_SIZE) ? FLASH_BLOCK_SIZE
                                                                                : FLASH_SECTOR_SIZE;
}

static bool flash_range_blank(uint32_t flash_offs, uint32_t count) {
    const uint32_t *p = (const uint32_t *)(XIP_NOCACHE_NOALLOC_BASE + flash_offs);
    for (uint32_t i = 0; i < count / 4; i++) {
        if (p[i] != 0xFFFFFFFFu) return false;
    }
    return true;
}

static uint16_t s_erase_units_done;     // erases issued since BEGIN (blocks + sectors)
static uint16_t s_erase_units_skipped;  // units found blank and not erased

// Skips a blank unit, else erases it with IRQs off (the caller holds core1).
// Advances `*next`. True if an erase was issued.
static bool erase_step(uint32_t *next, uint32_t count) {
    const uint32_t offset = erase_unit_offset(*next);
    const uint32_t bytes  = erase_unit_bytes(*next, count);
    *next += bytes / FLASH_SECTOR_SIZE;
    if (flash_range_blank(offset, bytes)) {
        s_erase_units_skipped++;
        return false;
    }
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(offset, bytes);
    restore_interrupts(irq);
    s_erase_units_done++;
    return true;
}

void fw_staging_set_fontpack_slot(uint32_t slot_off, uint32_t slot_size) {
    s_fontpack_slot_off  = slot_off;
    s_fontpack_slot_size = slot_size;
}

uint32_t fw_staging_fontpack_slot_off(void) {
    return s_fontpack_slot_off;
}

// --- Staging state ---
static uint32_t s_image_size;
static uint32_t s_image_crc;

// Page-accumulation buffer (FLASH_PAGE_SIZE = 256 bytes)
static uint8_t  s_page_buf[FLASH_PAGE_SIZE];
static uint32_t s_next_offset;   // total bytes accepted so far
static uint32_t s_buf_fill;      // bytes pending in s_page_buf
static uint32_t s_staged_crc;    // running CRC32 of received image bytes (for O(1) finalize)

// From CMD_FW_UP_SIGNATURE; verified in fw_staging_finalize() on the master.
static uint8_t  s_signature[FW_SIG_LEN];
static bool     s_signature_present;

// FW-2 confirmation state; reset by every begin.
static enum { CONFIRM_IDLE = 0, CONFIRM_PENDING, CONFIRM_ACCEPTED, CONFIRM_REJECTED }
                s_confirm    = CONFIRM_IDLE;
static uint32_t s_confirm_at = 0;

static bool     s_commit_pending;
static bool     s_reboot_pending;   // deferred plain reboot (QK_REBOOT slave path)
static bool     s_fontpack_reload_pending;  // slave: defer the heavy FONTPACK reload to housekeeping

static bool fw_staging_finalize_impl(bool defer_fontpack_reload);

// --- Deferred-erase state ---
static uint32_t s_erase_sector_count;  // total sectors to erase (header + data)
static uint32_t s_erase_sector_next;   // next sector index not yet erased
static uint32_t s_erase_attempt;       // bumped by every deferred BEGIN; the erase pass checks it

// --- Diagnostic counters (fw_staging_get_status) ---
static uint16_t s_begin_handler_calls;
static uint16_t s_chunk_handler_calls;
static uint16_t s_chunk_handler_errors;
static uint16_t s_process_deferred_calls;     // every entry into process_deferred
static uint16_t s_process_deferred_advances;  // every actual sector erase
static uint32_t s_last_chunk_offset;
static uint8_t  s_last_chunk_ack;
static uint8_t  s_last_commit_ack;   // ack the slave's COMMIT handler last returned
// Set by fw_staging_write_chunk() on a refusal; fw_staging_note_chunk_call() turns
// it into the reported s_last_chunk_refusal for that chunk.
static uint8_t  s_write_refusal;
static uint8_t  s_last_chunk_refusal;

// flash_range_program with IRQs off and a (nesting) core1 hold.
static void flash_program_guarded(uint32_t flash_offs, const uint8_t *buf, uint32_t size) {
#ifdef USE_CORE1
    core1_hold();
#endif
    uint32_t irq = save_and_disable_interrupts();
    flash_range_program(flash_offs, buf, size);
    restore_interrupts(irq);
#ifdef USE_CORE1
    core1_release();
#endif
}

static void flush_page(void) {
    uint32_t flash_offs = target_data_offset() + (s_next_offset - s_buf_fill);
    flash_program_guarded(flash_offs, s_page_buf, FLASH_PAGE_SIZE);
    memset(s_page_buf, 0xFF, FLASH_PAGE_SIZE);
    s_buf_fill = 0;
}

// {magic, size, crc} into the header sector (erased by begin), on a CRC match.
static void write_staging_header(uint32_t size, uint32_t crc) {
    uint8_t  hdr[FLASH_PAGE_SIZE];
    uint32_t words[3] = { FW_STAGING_MAGIC, size, crc };
    memset(hdr, 0xFF, sizeof(hdr));
    memcpy(hdr, words, sizeof(words));
    flash_program_guarded(FW_STAGING_OFFSET, hdr, FLASH_PAGE_SIZE);
}

// --- Public API ---

// From the watchdog scratch at boot, then cleared. Printed by boot_diag.c.
static uint32_t s_crumb_sector = 0;
static uint32_t s_crumb_done   = 0;
static uint32_t s_crumb_spins  = 0;
static uint32_t s_done_sectors = 0;   // from the in-flash record, 0 = none present
static uint32_t s_done_size    = 0;
static uint32_t s_done_spins   = 0;
static uint32_t s_done_diff_at = 0xFFFFFFFFu;   // offset of the first byte the copy got wrong
static uint32_t s_done_diff_got = 0;
static uint32_t s_done_diff_want = 0;
static uint32_t s_log_max   = 0;   // highest sector the copy logged as completed
static uint32_t s_log_min   = 0;   // lowest ditto (the copy logs body sectors ascending, then 1..15, then 0)
static uint32_t s_log_count = 0;   // how many sectors it logged at all
static bool     s_log_started = false;   // the copy reached its first sector
static uint32_t s_mark_stage = 0;        // 0 none, 1 pre-erase, 2 post-erase, 3 post-program
static uint32_t s_mark_addr  = 0;        // flash offset of the first image sector touched
static uint32_t s_mark_read_erased = 0;  // its first word read back after the erase
static uint32_t s_mark_read_progd  = 0;  // ...and after the first page was programmed
static uint32_t s_mark_src_word    = 0;  // first word read back from the staging source

bool fw_staging_apply_marks(uint32_t *stage, uint32_t *addr, uint32_t *erased, uint32_t *progd, uint32_t *srcw) {
    if (s_mark_stage == 0) return false;
    if (stage)  *stage  = s_mark_stage;
    if (addr)   *addr   = s_mark_addr;
    if (erased) *erased = s_mark_read_erased;
    if (progd)  *progd  = s_mark_read_progd;
    if (srcw)   *srcw   = s_mark_src_word;
    return true;
}

bool fw_staging_apply_progress(uint32_t *lowest, uint32_t *highest, uint32_t *count) {
    if (s_log_count == 0) return false;
    if (lowest)  *lowest  = s_log_min;
    if (highest) *highest = s_log_max;
    if (count)   *count   = s_log_count;
    return true;
}

bool fw_staging_apply_started(void) { return s_log_started; }

bool fw_staging_last_apply_completed(uint32_t *sectors, uint32_t *size, uint32_t *psm_spins) {
    if (s_done_sectors == 0) return false;
    if (sectors)   *sectors   = s_done_sectors;
    if (size)      *size      = s_done_size;
    if (psm_spins) *psm_spins = s_done_spins;
    return true;
}

bool fw_staging_last_apply_diff(uint32_t *offset, uint32_t *got, uint32_t *want) {
    if (s_done_sectors == 0) return false;
    if (offset) *offset = s_done_diff_at;
    if (got)    *got    = s_done_diff_got;
    if (want)   *want   = s_done_diff_want;
    return true;
}

bool fw_staging_apply_breadcrumb(uint32_t *last_sector, bool *completed, uint32_t *psm_spins) {
    if ((s_crumb_sector & 0xFFFF0000u) != FW_APPLY_CRUMB_SECTOR) return false;
    if (last_sector) *last_sector = s_crumb_sector & 0xFFFFu;
    if (completed)   *completed   = (s_crumb_done == FW_APPLY_CRUMB_DONE);
    if (psm_spins)   *psm_spins   = s_crumb_spins;
    return true;
}


void fw_staging_init(void) {
    for (uint32_t i = 0; i < FW_APPLY_LOG_PAGES; i++) {
        const uint32_t w = *(const uint32_t *)(XIP_BASE + FW_APPLY_LOG_OFFSET + i * FLASH_PAGE_SIZE);
        const uint32_t w1 = *(const uint32_t *)(XIP_BASE + FW_APPLY_LOG_OFFSET + i * FLASH_PAGE_SIZE + 4);
        if (w == FW_APPLY_LOG_START) {
            s_log_started = true;
        } else if (w == FW_APPLY_LOG_PRE_ERASE) {
            s_mark_stage = 1; s_mark_addr = w1;
        } else if (w == FW_APPLY_LOG_POST_ERASE) {
            if (s_mark_stage < 2) s_mark_stage = 2;
            s_mark_read_erased = w1;
        } else if (w == FW_APPLY_LOG_POST_READ) {
            if (s_mark_stage < 3) s_mark_stage = 3;
            s_mark_src_word = w1;
        } else if (w == FW_APPLY_LOG_POST_PROG) {
            if (s_mark_stage < 4) s_mark_stage = 4;
            s_mark_read_progd = w1;
        } else if ((w & 0xFFFF0000u) == FW_APPLY_LOG_MAGIC) {
            s_log_count++;
            const uint32_t sec = w & 0xFFFFu;
            if (sec > s_log_max || s_log_count == 1) s_log_max = sec;
            if (sec < s_log_min || s_log_count == 1) s_log_min = sec;
        }
    }
    const uint32_t *done = (const uint32_t *)(XIP_BASE + FW_STAGING_OFFSET + FLASH_PAGE_SIZE);
    if (done[0] == FW_APPLY_DONE_MAGIC) {
        s_done_sectors = done[1];
        s_done_size    = done[2];
        s_done_spins   = done[3];
        s_done_diff_at   = done[4];
        s_done_diff_got  = done[5];
        s_done_diff_want = done[6];
    }
    s_crumb_sector = _WD_SCRATCH0;
    s_crumb_done   = _WD_SCRATCH1;
    s_crumb_spins  = _WD_SCRATCH2;
    _WD_SCRATCH0 = 0;
    _WD_SCRATCH1 = 0;
    _WD_SCRATCH2 = 0;

    s_initialized          = true;
    s_commit_pending       = false;
    s_reboot_pending       = false;
    s_stage                = FW_STAGE_IDLE;
    s_erase_cut_short      = false;
    // Call counts stay cumulative; the last-chunk fields describe the last attempt.
    s_last_chunk_offset    = 0;
    s_last_chunk_ack       = 0;
    s_last_commit_ack      = 0;
    s_last_chunk_refusal   = FW_CHUNK_REFUSAL_NONE;
}

// Synchronous: blocks for the whole erase (IRQs on between units). Both halves use
// the deferred path.
void fw_staging_begin(uint32_t image_size, uint32_t image_crc) {
    fw_staging_begin_target(image_size, image_crc, FW_TARGET_FIRMWARE);
}

void fw_staging_begin_target(uint32_t image_size, uint32_t image_crc, uint8_t target) {
    if (!s_initialized) fw_staging_init();

    s_target         = target;
    s_next_offset    = 0;
    s_buf_fill       = 0;
    s_staged_crc     = 0;
    s_signature_present = false;  // FW-2: each new image must re-supply its signature
    s_confirm           = CONFIRM_IDLE;   // ...and re-confirm, if it turns out unsigned
    s_commit_pending = false;
    memset(s_page_buf, 0xFF, FLASH_PAGE_SIZE);

    if (image_size == 0 || image_size > target_max_size()) {
        s_image_size = 0;
        s_image_crc  = 0;
        s_stage      = fw_stage_next(s_stage, FW_EV_BEGIN_REFUSED);
        return;
    }
    s_image_size      = image_size;
    s_image_crc       = image_crc;
    s_stage           = fw_stage_next(s_stage, FW_EV_BEGIN_SYNC);
    s_erase_cut_short = false;
    // Per attempt: a stale verdict would misclassify a lost COMMIT ack.
    s_last_commit_ack = 0;

    // IRQs on between units, for USB and the watchdog.
    uint32_t data_sectors = (image_size + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE;
    uint32_t count        = (target_has_header() ? 1u : 0u) + data_sectors;
    uint32_t next         = 0;
    s_erase_units_done = s_erase_units_skipped = 0;

#ifdef USE_CORE1
    core1_hold();
#endif
    while (next < count) {
        (void)erase_step(&next, count);
    }
#ifdef USE_CORE1
    core1_release();
#endif
}

// Returns at once (safe in a split handler); fw_staging_process_deferred() erases.
void fw_staging_begin_deferred(uint32_t image_size, uint32_t image_crc) {
    fw_staging_begin_deferred_target(image_size, image_crc, FW_TARGET_FIRMWARE);
}

void fw_staging_begin_deferred_target(uint32_t image_size, uint32_t image_crc, uint8_t target) {
    if (!s_initialized) fw_staging_init();

    s_target         = target;
    s_next_offset    = 0;
    s_buf_fill       = 0;
    s_staged_crc     = 0;
    s_signature_present = false;  // FW-2: each new image must re-supply its signature
    s_confirm           = CONFIRM_IDLE;   // ...and re-confirm, if it turns out unsigned
    s_commit_pending = false;
    memset(s_page_buf, 0xFF, FLASH_PAGE_SIZE);

    if (image_size == 0 || image_size > target_max_size()) {
        s_image_size = 0;
        s_image_crc  = 0;
        s_stage      = fw_stage_next(s_stage, FW_EV_BEGIN_REFUSED);
        return;
    }
    s_image_size = image_size;
    s_image_crc  = image_crc;
    // Per attempt: a stale verdict would misclassify a lost COMMIT ack.
    s_last_commit_ack = 0;

    uint32_t data_sectors   = (image_size + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE;
    // FIRMWARE: index 0 = header sector, 1..N = data. FONTPACK: 0..N-1 = data (no header).
    s_erase_sector_count    = (target_has_header() ? 1u : 0u) + data_sectors;
    s_erase_sector_next     = 0;
    s_erase_attempt++;
    s_erase_units_done = s_erase_units_skipped = 0;
    s_stage                 = fw_stage_next(s_stage, FW_EV_BEGIN_DEFERRED);
    s_erase_cut_short       = false;
#ifdef USE_CORE1
    // Held for the whole update (see "Dual-core flash safety").
    stage_hold_take();
#endif
}

// ERASING -> RECEIVING with IRQs off: a finalize on the slave's split thread could
// set IDLE between read and store. True if this call transitioned (it drops the hold).
static bool erase_done_transition(void) {
    uint32_t   irq  = save_and_disable_interrupts();
    const bool done = s_stage == FW_STAGE_ERASING;
    if (done) {
        s_stage = fw_stage_next(s_stage, FW_EV_ERASE_DONE);
    }
    restore_interrupts(irq);
    return done;
}

// End of the last deferred erase. File scope for fw_staging_host_reset().
static uint32_t s_last_sector_ms = 0;

// One erase unit per call, from housekeeping, until fw_staging_erase_pending() is false.
void fw_staging_process_deferred(void) {
    // Proves housekeeping calls this.
    if (s_process_deferred_calls != UINT16_MAX) s_process_deferred_calls++;

    if (s_stage != FW_STAGE_ERASING) return;

    if (s_erase_sector_next >= s_erase_sector_count) {
        (void)erase_done_transition();
        return;
    }

    // FW_ERASE_GAP_MS after the previous erase ended.
    if (timer_elapsed32(s_last_sector_ms) < FW_ERASE_GAP_MS) return;

    // The blank read runs with IRQs on; the stage recheck, cursor advance and erase
    // with IRQs off, so a finalize on the slave's split thread cannot release core1 in
    // between. ⚠️ s_erase_attempt is re-read too: a new BEGIN meanwhile resets the
    // cursor to 0 with another target, which the cursor alone cannot show.
    const uint32_t attempt = s_erase_attempt;
    const uint32_t unit    = s_erase_sector_next;
    const uint32_t offset  = erase_unit_offset(unit);
    const uint32_t bytes   = erase_unit_bytes(unit, s_erase_sector_count);
    const bool     blank   = flash_range_blank(offset, bytes);
    uint32_t       irq     = save_and_disable_interrupts();
    if (s_stage != FW_STAGE_ERASING || s_erase_attempt != attempt || s_erase_sector_next != unit) {
        restore_interrupts(irq);
        return;
    }
    if (blank) {
        s_erase_units_skipped++;
        s_erase_sector_next += bytes / FLASH_SECTOR_SIZE;
        restore_interrupts(irq);
    } else {
        flash_range_erase(offset, bytes);
        s_erase_units_done++;
        s_erase_sector_next += bytes / FLASH_SECTOR_SIZE;
        restore_interrupts(irq);
        s_last_sector_ms = timer_read32();
    }

    // Proves flash_range_erase returned.
    if (s_process_deferred_advances != UINT16_MAX) s_process_deferred_advances++;

    if (s_erase_sector_next >= s_erase_sector_count && erase_done_transition()) {
#ifdef USE_CORE1
        // core1 back once the erase completes: held across the chunk phase, core0
        // can block on a full SIO FIFO (docs/archive/fw-up-baseline.md).
        stage_hold_drop();
        uprintf("fw_staging_process_deferred: erase complete (%lu sectors: %u erases, %u blank units skipped), core1 restarted\n",
                s_erase_sector_count, s_erase_units_done, s_erase_units_skipped);
#else
        uprintf("fw_staging_process_deferred: erase complete (%lu sectors: %u erases, %u blank units skipped)\n",
                s_erase_sector_count, s_erase_units_done, s_erase_units_skipped);
#endif
    } else {
#ifdef FW_UP_VERBOSE
        uprintf("fw_staging_process_deferred: erased sector %lu/%lu\n", s_erase_sector_next, s_erase_sector_count);
#endif
    }
}

bool fw_staging_write_chunk(uint32_t offset, const uint8_t *data, uint8_t len) {
    s_write_refusal = FW_CHUNK_REFUSAL_NONE;
    if (!s_initialized) {
        uprintf("fw_staging_write_chunk: not initialized\n");
        s_write_refusal = FW_CHUNK_REFUSAL_NOT_INITIALIZED;
        return false;
    }
    if (!fw_stage_accepts_chunk(s_stage, s_erase_cut_short)) {
        if (s_erase_cut_short) {
            uprintf("fw_staging_write_chunk: erase was cut short at sector %lu/%lu, BEGIN again\n", s_erase_sector_next, s_erase_sector_count);
            s_write_refusal = FW_CHUNK_REFUSAL_ERASE_CUT_SHORT;
        } else if (s_stage == FW_STAGE_IDLE) {
            uprintf("fw_staging_write_chunk: no stream is open (offset=%lu), BEGIN first\n", offset);
            s_write_refusal = FW_CHUNK_REFUSAL_NO_STREAM;
        } else {
            uprintf("fw_staging_write_chunk: erase still pending (sector %lu/%lu)\n", s_erase_sector_next, s_erase_sector_count);
            s_write_refusal = FW_CHUNK_REFUSAL_ERASE_PENDING;
        }
        return false;
    }
    if (offset < s_next_offset) {
        // A duplicate (its ACK was lost): ACK again without rewriting.
        // A retry that reaches past the cursor (a longer chunk, or a rewind off a
        // chunk boundary): the part past the cursor is written like a fresh chunk.
        // Not at the end of the image, where those bytes are padding.
        const uint32_t skip = s_next_offset - offset;
        if (skip < len && s_next_offset < s_image_size) {
            uprintf("fw_staging_write_chunk: overlap offset=%lu len=%u (next=%lu) — writing the %u bytes past the cursor\n",
                    offset, len, s_next_offset, (unsigned)(len - skip));
            return fw_staging_write_chunk(s_next_offset, data + skip, (uint8_t)(len - skip));
        }
        uprintf("fw_staging_write_chunk: duplicate offset=%lu (next=%lu) — ack\n", offset, s_next_offset);
        return true;
    }
    if (offset != s_next_offset) {
        uprintf("fw_staging_write_chunk: offset mismatch got=%lu expected=%lu\n", offset, s_next_offset);
        s_write_refusal = FW_CHUNK_REFUSAL_OFFSET_MISMATCH;
        return false;
    }
    if (offset >= s_image_size) {
        uprintf("fw_staging_write_chunk: offset=%lu >= image_size=%lu\n", offset, s_image_size);
        s_write_refusal = FW_CHUNK_REFUSAL_PAST_END;
        return false;
    }

    // Drop the padding past s_image_size in the last chunk.
    if (offset + len > s_image_size) {
        len = (uint8_t)(s_image_size - offset);
    }

    // Running CRC, so finalize is O(1): a flash re-scan overflowed the split window
    // (docs/archive/fw-up-baseline.md run 6).
    s_staged_crc = crc32_1byte(data, len, s_staged_crc);

    const uint8_t *src       = data;
    uint8_t        remaining = len;

    while (remaining > 0) {
        // ⚠️ Wider than uint8_t: an empty page buffer gives 256, which would be 0
        // and spin this loop forever.
        uint32_t space = FLASH_PAGE_SIZE - s_buf_fill;
        uint32_t copy  = (remaining < space) ? remaining : space;

        memcpy(s_page_buf + s_buf_fill, src, copy);
        s_buf_fill    += copy;
        s_next_offset += copy;
        src           += copy;
        remaining     -= copy;

        if (s_buf_fill == FLASH_PAGE_SIZE) {
            flush_page();
        }
    }
    return true;
}

void fw_staging_set_signature(const uint8_t sig[FW_SIG_LEN]) {
    memcpy(s_signature, sig, FW_SIG_LEN);
    s_signature_present = true;
}

// FW-2 confirmation: under FW_REQUIRE_SIGNATURE an unsigned image needs a keypress
// (an invalid signature is refused). ⚠️ Not over HID: an attacker can send anything
// a host can. RAM only, reset by every begin (s_confirm is declared above).

// The last COMMIT was refused for the signature, not the CRC.
static bool s_refused_unsigned = false;

bool fw_staging_awaiting_confirm(void) {
    return s_confirm == CONFIRM_PENDING;
}

bool fw_staging_confirm_in_progress(void) {
    return s_confirm != CONFIRM_IDLE;
}

void fw_staging_confirm_answer(bool accept) {
    if (s_confirm != CONFIRM_PENDING) return;   // first answer wins; ignore stray keys
    s_confirm = accept ? CONFIRM_ACCEPTED : CONFIRM_REJECTED;
    uprintf("FW_UP: unsigned image %s on the keyboard\n", accept ? "ACCEPTED" : "REJECTED");
}

void fw_staging_confirm_tick(void) {
    // timer_elapsed32() is modular: correct across the 49.7-day wrap.
    if (s_confirm == CONFIRM_PENDING && timer_elapsed32(s_confirm_at) >= FW_CONFIRM_WINDOW_MS) {
        s_confirm = CONFIRM_REJECTED;
        uprint("FW_UP: unsigned-image confirmation timed out — refusing\n");
    }
}

bool fw_staging_refused_unsigned(void) {
    return s_refused_unsigned;
}

// Decision and the placeholder-key refusal: base/fw_sig_policy.h (unit-tested).
_Static_assert(sizeof(FW_SIGNING_PUBKEY) == FW_SIG_KEY_LEN, "FW_SIGNING_PUBKEY is an Ed25519 public key");

bool fw_sig_verify(const uint8_t sig[FW_SIG_LEN], const void *msg, size_t len) {
    if (!fw_sig_key_provisioned(FW_SIGNING_PUBKEY)) {
        // INVALID, not UNSIGNED: a signature was supplied.
        uprintf("SIG: no signing key provisioned (placeholder pubkey) — cannot verify\n");
    }
    return fw_sig_verify_with(FW_SIGNING_PUBKEY, crypto_ed25519_check, sig, msg, len);
}

// Ed25519 over the staged image, read from XIP. 1 = valid, -1 = invalid,
// 0 = no signature. ~0.4 s: master only, never in a split transaction.
static int fw_staging_check_signature(void) {
    if (!s_signature_present) return 0;
    const uint8_t *img = (const uint8_t *)(XIP_BASE + FW_STAGING_DATA_OFFSET);
    return fw_sig_verify(s_signature, img, s_image_size) ? 1 : -1;
}

bool fw_staging_finalize(void) {
    return fw_staging_finalize_impl(false);
}

// Slave: like fw_staging_finalize(), but the ~50 ms font-pack reload is deferred
// (the split window is ~20 ms). ACKs on the transport CRC.
bool fw_staging_finalize_defer_reload(void) {
    return fw_staging_finalize_impl(true);
}

// From housekeeping. True if it reloaded now.
bool fw_staging_process_fontpack_reload(void) {
    if (!s_fontpack_reload_pending) return false;
    s_fontpack_reload_pending = false;
    fontpack_reload();
    return true;
}

static bool fw_staging_finalize_impl(bool defer_fontpack_reload) {
    // Per attempt, or a later CRC failure reads as a signature refusal.
    s_refused_unsigned = false;
    if (!s_initialized) return false;

    // Flush any partial final page (padded with 0xFF already from fw_staging_begin/flush_page)
    if (s_buf_fill > 0) {
        flush_page();
    }

    // The running CRC (O(1)). ⚠️ Also require a complete stream: a COMMIT without
    // BEGIN would compare CRC 0 with 0 and pass. A repeated COMMIT still passes.
    bool ok = s_image_size != 0 && s_next_offset == s_image_size && s_staged_crc == s_image_crc;

    if (s_target == FW_TARGET_DOOMPACK) {
        // The slot changed, so the loader's cached verdict is stale. ⚠️ Before the
        // checks and not keyed on `ok`. O(1) (split window on the slave).
        doom_pack_slot_rewritten();
    }

    if (ok && s_target == FW_TARGET_DOOMWAD) {
        // DOOMWAD: check the magic, O(1).
        const uint8_t *whx = (const uint8_t *)(XIP_BASE + FW_RESOURCE_OFFSET + s_fontpack_slot_off);
        ok = whx[0] == 'I' && whx[1] == 'W' && whx[2] == 'H' && whx[3] == 'X';
    } else if (ok && s_target == FW_TARGET_DOOMPACK) {
        // DOOMPACK: magic and size only, O(1) (split window on the slave); the loader
        // checks the rest at game entry (docs/design/doom-pack.md §2).
        const uint8_t  *p   = (const uint8_t *)(XIP_BASE + FW_RESOURCE_OFFSET + s_fontpack_slot_off);
        const uint32_t *hdr = (const uint32_t *)(const void *)p;
        ok = p[0] == 'P' && p[1] == 'l' && p[2] == 'y' && p[3] == 'X' &&
             hdr[2] <= s_fontpack_slot_size - 64u; // image_size fits the slot (64 = DOOM_PACK_HDR_SIZE)
    } else if (ok && !target_has_header()) {
        // FONTPACK: reload from XIP (checks the pack's own CRC, rebuilds g_all_fonts).
        if (defer_fontpack_reload) {
            // Slave: deferred (fw_staging_finalize_defer_reload); ok = transport CRC.
            s_fontpack_reload_pending = true;
        } else {
            fontpack_reload();
            // This slot (a wipe sentinel counts), not fontpack_present(), which is
            // false after a full wipe.
            ok = fontpack_slot_present(s_fontpack_slot_off);
        }
    } else if (ok) {
        // Signature on the master only: SHA-512 does not fit the slave's split window,
        // and the master gates the apply.
        if (is_keyboard_master()) {
            int sig = fw_staging_check_signature();
            if (sig == 1) {
                uprintf("FW_UP: image signature OK\n");
            } else if (sig == -1) {
                uprintf("FW_UP: image signature INVALID\n");
            } else {
                uprintf("FW_UP: image UNSIGNED (no signature supplied)\n");
            }
#ifdef FW_REQUIRE_SIGNATURE
            // An unsigned image needs a keypress: the first COMMIT raises the prompt
            // and answers '?'; the host re-polls. ⚠️ No busy-wait: the matrix is
            // scanned by this same main loop.
            // ⚠️ Only for no signature (sig == 0). An invalid one (-1) means corruption
            // or tampering and is refused, with no prompt.
            if (sig == -1) {
                s_refused_unsigned = true;
                uprint("FW_UP: REJECTED — signature does not verify (corrupt or tampered image). "
                       "No confirmation is offered for this case.\n");
                ok = false;
                s_confirm = CONFIRM_IDLE;
            } else if (sig == 0) {
                switch (s_confirm) {
                    case CONFIRM_IDLE:
                        s_confirm    = CONFIRM_PENDING;
                        s_confirm_at = timer_read32();
                        uprintf("FW_UP: image UNSIGNED — confirm on the keyboard "
                                "(A = accept, R = reject) within %lus\n",
                                (unsigned long)(FW_CONFIRM_WINDOW_MS / 1000));
                        ok = false;
                        break;
                    case CONFIRM_PENDING:
                        ok = false;                 // still waiting; COMMIT answers '?'
                        break;
                    case CONFIRM_ACCEPTED:
                        // One confirmation authorises one image.
                        s_confirm = CONFIRM_IDLE;
                        uprint("FW_UP: unsigned image ALLOWED by physical confirmation\n");
                        break;
                    case CONFIRM_REJECTED:
                        s_confirm          = CONFIRM_IDLE;
                        s_refused_unsigned = true;
                        uprint("FW_UP: REJECTED — unsigned image, not confirmed\n");
                        ok = false;
                        break;
                }
            } else if (s_confirm != CONFIRM_IDLE) {
                s_confirm = CONFIRM_IDLE;           // signed image: nothing left to ask
            }
#endif
        }
        // FIRMWARE: stamp the header for fw_staging_apply_and_reboot().
        if (ok) {
            write_staging_header(s_image_size, s_image_crc);
        }
    }

    // COMMIT does not apply; only FW_UP_APPLY arms it (fw_staging_arm_apply).
    s_commit_pending = false;
    if (s_stage == FW_STAGE_ERASING) {
        s_erase_cut_short = true;
    }
    s_stage          = fw_stage_next(s_stage, FW_EV_FINALIZED);
#ifdef USE_CORE1
    // No reboot here, so core1 must be restarted.
    stage_hold_drop();
#endif
    return ok;
}

bool fw_staging_erase_pending(void) {
    return s_stage == FW_STAGE_ERASING;
}

bool fw_staging_fw_up_active(void) {
    return s_stage != FW_STAGE_IDLE;
}

// 0xFF when idle, else the FW_TARGET_* of the in-progress flash (for a UI label).
uint8_t fw_staging_active_target(void) {
    return s_stage != FW_STAGE_IDLE ? s_target : 0xFFu;
}

// Total bytes of the image currently being staged (for a progress bar). 0 if idle.
uint32_t fw_staging_image_size(void) {
    return s_stage != FW_STAGE_IDLE ? s_image_size : 0u;
}

uint32_t fw_staging_next_offset(void) {
    return s_next_offset;
}

bool fw_staging_written(void) {
    return s_next_offset > 0 || s_erase_cut_short;
}

uint8_t fw_staging_begin_retry(void) {
    return (uint8_t)fw_stage_begin_retry(s_stage, fw_staging_written());
}

bool fw_staging_commit_pending(void) {
    return s_commit_pending;
}

bool fw_staging_has_valid_staged_image(void) {
    const uint32_t *hdr = (const uint32_t *)(XIP_BASE + FW_STAGING_OFFSET);
    return (hdr[0] == FW_STAGING_MAGIC) && (hdr[1] > 0) && (hdr[1] <= FW_UP_MAX_SIZE);
}

void fw_staging_arm_apply(void) {
    s_commit_pending = true;
}

void fw_staging_arm_reboot(void) {
    s_reboot_pending = true;
}

bool fw_staging_reboot_pending(void) {
    return s_reboot_pending;
}

uint32_t fw_staging_get_own_fw_size(void) {
    return (uint32_t)(&__flash_binary_end - &__flash_binary_start);
}

uint32_t fw_staging_get_own_fw_crc(void) {
    return crc32_large(&__flash_binary_start, fw_staging_get_own_fw_size(), 0);
}

const uint8_t *fw_staging_get_fw_base(void) {
    return &__flash_binary_start;
}

void fw_staging_get_status(fw_staging_status_t *out) {
    if (!out) return;
    out->initialized          = s_initialized ? 1 : 0;
    out->fw_up_active         = s_stage != FW_STAGE_IDLE ? 1 : 0;
    out->erase_pending        = s_stage == FW_STAGE_ERASING ? 1 : 0;
    out->last_chunk_ack       = s_last_chunk_ack;
    out->last_commit_ack      = s_last_commit_ack;
    out->erase_sector_next    = (uint16_t)s_erase_sector_next;
    out->erase_sector_count   = (uint16_t)s_erase_sector_count;
    out->next_offset          = s_next_offset;
    out->last_chunk_offset    = s_last_chunk_offset;
    out->begin_handler_calls  = s_begin_handler_calls;
    out->chunk_handler_calls  = s_chunk_handler_calls;
    out->chunk_handler_errors      = s_chunk_handler_errors;
    out->process_deferred_calls    = s_process_deferred_calls;
    out->process_deferred_advances = s_process_deferred_advances;
    out->last_chunk_refusal        = s_last_chunk_refusal;
}

void fw_staging_note_begin_call(void) {
    if (s_begin_handler_calls != UINT16_MAX) s_begin_handler_calls++;
}

void fw_staging_note_chunk_call(uint32_t offset, uint8_t ack) {
    if (s_chunk_handler_calls != UINT16_MAX) s_chunk_handler_calls++;
    s_last_chunk_offset = offset;
    s_last_chunk_ack    = ack;
    // A CRC error never reaches the stager, so only a refusal carries a reason.
    s_last_chunk_refusal = (ack == SYNC_NACK_REFUSED) ? s_write_refusal : FW_CHUNK_REFUSAL_NONE;
    s_write_refusal      = FW_CHUNK_REFUSAL_NONE;
    // Anything but SYNC_ACK counts as an error.
    if (ack != 0xCA /* SYNC_ACK */) {
        if (s_chunk_handler_errors != UINT16_MAX) s_chunk_handler_errors++;
    }
}

void fw_staging_note_commit_ack(uint8_t ack) {
    s_last_commit_ack = ack;
}

#ifdef FW_STAGING_HOST_TEST
// Host tests supply this (the applier never returns).
void fw_staging_do_apply(uint32_t image_size);
#else
// ⚠️ Not memcpy: it is in flash, which the apply erases. Inlined into the RAM
// routine; src/dst are word-aligned.
static inline void __attribute__((always_inline))
ram_word_copy(uint32_t *dst, const uint32_t *src, uint32_t nbytes) {
    for (uint32_t i = 0; i < nbytes / 4; i++) dst[i] = src[i];
}

// ---------------------------------------------------------------------------
// RAM-resident apply: copy staging to the running firmware, then reset.
// ⚠️ Invariants (each one bricked the part or would run corrupt code):
//   1. No flash-resident calls: they run erased flash. Use ram_word_copy();
//      flash_range_erase/program are RAM-resident.
//   2. IRQs off for the whole copy: a handler would run from an erased sector.
//   3. Sector 0 (vectors) last.
// ---------------------------------------------------------------------------
static void __no_inline_not_in_flash_func(fw_staging_do_apply)(uint32_t image_size) {
#ifdef USE_CORE1
    // Like core1_hw_force_off(), inlined: no flash call, no lock.
    _PSM_FRCE_OFF |= _PSM_PROC1_BIT;
    __asm volatile ("dsb" ::: "memory");
    // ⚠️ Wait for the reset to land before any flash operation (psm_wait_proc1_off()).
    const uint32_t psm_spins = psm_wait_proc1_off();
    _WD_SCRATCH2 = psm_spins;
#endif
    dma_abort_all();
    // ⚠️ uint32_t, not uint8_t: ram_word_copy() emits ldmia/stmia, and an unaligned
    // one is a HardFault here, i.e. a lockup (qmk#258).
    static uint32_t page_buf[FLASH_PAGE_SIZE / 4];   // static (.bss): never on a moving stack
    uint32_t num_sectors = (image_size + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE;
    uint32_t pages = FLASH_SECTOR_SIZE / FLASH_PAGE_SIZE;

    // IRQs OFF for the entire copy — see invariant (2).  Never restored; we reset.
    (void)save_and_disable_interrupts();

    // One log page: word0 = marker, word1 = a witness value.
    #define LOG_MARK(page, marker, witness)                                               \
        do {                                                                              \
            page_buf[0] = (marker);                                 \
            page_buf[1] = (witness);                                \
            flash_range_program(FW_APPLY_LOG_OFFSET + (page) * FLASH_PAGE_SIZE,           \
                                (const uint8_t *)page_buf, FLASH_PAGE_SIZE);                               \
        } while (0)

    // Erase one unit (FLASH_BLOCK_SIZE or FLASH_SECTOR_SIZE); the first erase is
    // bracketed in the log. Program one sector page by page: each source page is read
    // via XIP into the RAM buffer before program() drops XIP. Staging is never erased
    // here, so it stays readable.
    #define ERASE_UNIT(sec, bytes)                                                        \
        do {                                                                              \
            _WD_SCRATCH0 = FW_APPLY_CRUMB_SECTOR | ((sec) & 0xFFFFu);                     \
            uint32_t _dst = (sec) * FLASH_SECTOR_SIZE;                                    \
            if (_first_erase) LOG_MARK(FW_APPLY_LOG_PAGE_PRE, FW_APPLY_LOG_PRE_ERASE, _dst); \
            flash_range_erase(_dst, (bytes));                                             \
            if (_first_erase) LOG_MARK(FW_APPLY_LOG_POST, FW_APPLY_LOG_POST_ERASE,        \
                                       *(const volatile uint32_t *)(XIP_BASE + _dst));    \
            _first_erase = false;                                                         \
        } while (0)

    #define PROGRAM_SECTOR(sec)                                                           \
        do {                                                                              \
            _WD_SCRATCH0 = FW_APPLY_CRUMB_SECTOR | ((sec) & 0xFFFFu);                     \
            uint32_t _dst = (sec) * FLASH_SECTOR_SIZE;                                    \
            uint32_t _src = XIP_BASE + FW_STAGING_DATA_OFFSET + (sec) * FLASH_SECTOR_SIZE;\
            for (uint32_t _pg = 0; _pg < pages; _pg++) {                                  \
                ram_word_copy(page_buf,                                                   \
                              (const uint32_t *)(_src + _pg * FLASH_PAGE_SIZE),            \
                              FLASH_PAGE_SIZE);                                           \
                uint32_t _w0 = page_buf[0];                                               \
                flash_range_program(_dst + _pg * FLASH_PAGE_SIZE,                          \
                                    (const uint8_t *)page_buf, FLASH_PAGE_SIZE);           \
                if (_first_prog && _pg == 0) LOG_MARK(FW_APPLY_LOG_PAGE_READ,             \
                                                      FW_APPLY_LOG_POST_READ, _w0);       \
                if (_first_prog && _pg == 0) {                                            \
                    LOG_MARK(FW_APPLY_LOG_PAGE_PROG, FW_APPLY_LOG_POST_PROG,              \
                             *(const volatile uint32_t *)(XIP_BASE + _dst));              \
                    _first_prog = false;                                                  \
                }                                                                         \
            }                                                                             \
            _first_prog = false;                                                          \
        } while (0)

    // Safe to erase: the static assert keeps every image clear of it.
    for (uint32_t i = 0; i < FW_APPLY_LOG_SECTORS; i++) {
        flash_range_erase(FW_APPLY_LOG_OFFSET + i * FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
    }
    // ⚠️ Bounded by the log's page count: a >512 KB image has more sectors.
    #define LOG_SECTOR_DONE(sec)                                                          \
        do {                                                                              \
            if ((sec) >= FW_APPLY_LOG_PAGES) break;                                       \
            page_buf[0] = FW_APPLY_LOG_MAGIC | ((sec) & 0xFFFFu);   \
            flash_range_program(FW_APPLY_LOG_OFFSET + (sec) * FLASH_PAGE_SIZE,            \
                                (const uint8_t *)page_buf, FLASH_PAGE_SIZE);                               \
        } while (0)

    // Start marker before the copy: an empty log means the applier never got here.
    bool _first_erase = true;   // bracket only the first erase and the first program
    bool _first_prog  = true;
    page_buf[0] = FW_APPLY_LOG_START;
    flash_range_program(FW_APPLY_LOG_OFFSET + (FW_APPLY_LOG_PAGES - 1) * FLASH_PAGE_SIZE,
                        (const uint8_t *)page_buf, FLASH_PAGE_SIZE);

    // 64 KB blocks where a whole block is in the image, 4 KB sectors for the tail.
    // Order: sectors 16..N-1 (1..N-1 under 64 KB), then block 0 erased and sectors
    // 1..15 programmed, then sector 0 (vectors) last.
    const uint32_t body_first = (num_sectors > (FLASH_BLOCK_SIZE / FLASH_SECTOR_SIZE))
                                    ? (FLASH_BLOCK_SIZE / FLASH_SECTOR_SIZE) : 1u;
    for (uint32_t sec = body_first; sec < num_sectors;) {
        const uint32_t left = num_sectors - sec;
        if ((sec % (FLASH_BLOCK_SIZE / FLASH_SECTOR_SIZE)) == 0 &&
            left >= (FLASH_BLOCK_SIZE / FLASH_SECTOR_SIZE)) {
            ERASE_UNIT(sec, FLASH_BLOCK_SIZE);
            sec += FLASH_BLOCK_SIZE / FLASH_SECTOR_SIZE;
        } else {
            ERASE_UNIT(sec, FLASH_SECTOR_SIZE);
            sec += 1;
        }
    }
    for (uint32_t sec = body_first; sec < num_sectors; sec++) {
        PROGRAM_SECTOR(sec);
        LOG_SECTOR_DONE(sec);
    }
    if (num_sectors > 0) {
        if (body_first > 1) {
            ERASE_UNIT(0, FLASH_BLOCK_SIZE);     // sectors 0..15 in one command
        } else {
            ERASE_UNIT(0, FLASH_SECTOR_SIZE);    // small image: sectors 1..N-1 are already erased
        }
        for (uint32_t sec = 1; sec < body_first; sec++) {
            PROGRAM_SECTOR(sec);
            LOG_SECTOR_DONE(sec);
        }
        PROGRAM_SECTOR(0);   // vectors LAST
        LOG_SECTOR_DONE(0);
    }
    #undef LOG_SECTOR_DONE
    #undef PROGRAM_SECTOR
    #undef ERASE_UNIT
    _WD_SCRATCH1 = FW_APPLY_CRUMB_DONE;   // the copy finished; anything after this is the reset

    // Compare the written image with the (verified) source, so the result survives a
    // BOOTSEL recovery. ⚠️ volatile, so GCC does not emit a flash memcmp() call
    // (invariant 1).
    volatile const uint32_t *wrote = (volatile const uint32_t *)(XIP_BASE);
    volatile const uint32_t *want  = (volatile const uint32_t *)(XIP_BASE + FW_STAGING_DATA_OFFSET);
    uint32_t diff_at = 0xFFFFFFFFu, got_w = 0, want_w = 0;
    for (uint32_t w = 0; w < image_size / 4u; w++) {
        if (wrote[w] != want[w]) {
            diff_at = w * 4u;
            got_w   = wrote[w];
            want_w  = want[w];
            break;
        }
    }

    // The done record in flash too (page 1 of the staging header sector, erased by
    // every BEGIN): the scratch is lost if the half never boots a working image.
    // ⚠️ Do not clear page_buf first: GCC turns a fill loop into a flash memset()
    // call (invariant 1). Only these words are read back.
    page_buf[0] = FW_APPLY_DONE_MAGIC;
    page_buf[1] = num_sectors;
    page_buf[2] = image_size;
    page_buf[3] = psm_spins;
    page_buf[4] = diff_at;
    page_buf[5] = got_w;
    page_buf[6] = want_w;
    flash_range_program(FW_STAGING_OFFSET + FLASH_PAGE_SIZE, (const uint8_t *)page_buf, FLASH_PAGE_SIZE);

    // Full-chip reset via the watchdog, not NVIC_SystemReset() (poly_util.c
    // mcu_reset()), inlined because watchdog_reboot() is in flash:
    //   PSM_WDSEL  = reset everything except ROSC/XOSC   (0x1ffff & ~0x3 = 0x1fffc)
    //   WATCHDOG_SCRATCH4 = 0  → bootrom takes the normal flash boot path
    //   WATCHDOG_CTRL |= TRIGGER → immediate full reset
    // (RP2040 datasheet §4.7; mirrors pico-sdk watchdog_reboot(0,0,0).)
#ifdef USE_CORE1
    // ⚠️ Release core1's FRCE_OFF: the watchdog reset keeps it, and post_init's
    // multicore_launch_core1() would block forever. core1 only returns to the bootrom
    // wait loop.
    *(volatile uint32_t *)(0x40010000u + 0x3000u + 0x04u) = (1u << 16);  // PSM FRCE_OFF CLR, PROC1
    __asm volatile ("dsb" ::: "memory");
#endif
    _PSM_WDSEL    = 0x0001ffffu & ~0x00000003u;   // all blocks except ROSC(0x1)+XOSC(0x2)
    _WD_SCRATCH4  = 0u;                            // normal flash boot, not reboot-to-addr
    _WD_CTRL     |= 0x80000000u;                   // WATCHDOG_CTRL_TRIGGER_BITS
    __asm volatile ("dsb" ::: "memory");
    while (1) { /* wait for the watchdog reset to take effect */ }
}
#endif // FW_STAGING_HOST_TEST

// CRC of the staged bytes in flash (COMMIT only checked them in RAM), before the
// apply erases the working firmware. ~25 ms: fine in housekeeping. ⚠️ Not in
// COMMIT: it overflows the slave's split window.
fw_apply_verdict_t fw_staging_verify_staged_flash(uint32_t *size, uint32_t *expect_crc, uint32_t *actual_crc) {
    const uint32_t *hdr = (const uint32_t *)(XIP_BASE + FW_STAGING_OFFSET);
    if (hdr[0] != FW_STAGING_MAGIC) return FW_APPLY_NO_IMAGE;
    // ⚠️ crc32_large(): crc32_1byte() takes a uint16_t length.
    const uint32_t crc = crc32_large((const uint8_t *)(XIP_BASE + FW_STAGING_DATA_OFFSET),
                                     hdr[1], 0);
    if (size)       *size       = hdr[1];
    if (expect_crc) *expect_crc = hdr[2];
    if (actual_crc) *actual_crc = crc;
    return (crc == hdr[2]) ? FW_APPLY_OK : FW_APPLY_BAD_CRC;
}

void fw_staging_cancel_apply(void) {
    s_commit_pending = false;
}

void fw_staging_apply_and_reboot(void) {
    const uint32_t *hdr = (const uint32_t *)(XIP_BASE + FW_STAGING_OFFSET);
    if (hdr[0] != FW_STAGING_MAGIC) {
        // ⚠️ Disarm, or housekeeping re-enters the whole apply block on every pass.
        uprintf("FWAPPLY refused: no staged image (magic %08lx)\n", (unsigned long)hdr[0]);
        s_commit_pending = false;
        return;
    }

    // The last console output of this build. ⚠️ The filler line that follows is
    // required: QMK sends only full 32-byte reports.
    if (fw_staging_verify_staged_flash(NULL, NULL, NULL) != FW_APPLY_OK) {
        uprintf("FWAPPLY refused: staged image FAILED its flash CRC - not overwriting\n");
        s_commit_pending = false;
        return;
    }

    const uint32_t sectors = (hdr[1] + FLASH_SECTOR_SIZE - 1) / FLASH_SECTOR_SIZE;
    uprintf("FWAPPLY sectors=%lu size=%lu crc=%08lx\n",
            (unsigned long)sectors, (unsigned long)hdr[1], (unsigned long)hdr[2]);
    uprint("FWAPPLY ------------------------------------------------------------\n");

    s_commit_pending = false;
    // ⚠️ Disarm the watchdog: the copy runs for seconds with IRQs off.
    (void)crash_phase_enter(CRASH_PHASE_APPLY, 0);
    crash_watchdog_stop();
    fw_staging_do_apply(hdr[1]);   // never returns
}

#ifdef FW_STAGING_HOST_TEST
// Host tests only: every file-scope variable back to power-on. Add new ones here.
void fw_staging_host_reset(void) {
    s_stage = FW_STAGE_IDLE;
#ifdef USE_CORE1
    stage_hold_drop();
#endif
    s_erase_cut_short    = false;
    s_initialized        = false;
    s_target             = FW_TARGET_FIRMWARE;
    s_fontpack_slot_off  = 0;
    s_fontpack_slot_size = FONTPACK_FLASH_MAX_SIZE;
    s_erase_units_done = s_erase_units_skipped = 0;
    s_image_size = s_image_crc = 0;
    memset(s_page_buf, 0, sizeof(s_page_buf));
    s_next_offset = s_buf_fill = s_staged_crc = 0;
    memset(s_signature, 0, sizeof(s_signature));
    s_signature_present = false;
    s_confirm           = CONFIRM_IDLE;
    s_confirm_at        = 0;
    s_last_sector_ms    = 0;
    s_commit_pending = s_reboot_pending = s_fontpack_reload_pending = false;
    s_erase_sector_count = s_erase_sector_next = s_erase_attempt = 0;
    s_begin_handler_calls = s_chunk_handler_calls = s_chunk_handler_errors = 0;
    s_process_deferred_calls = s_process_deferred_advances = 0;
    s_last_chunk_offset = 0;
    s_last_chunk_ack = s_last_commit_ack = s_write_refusal = s_last_chunk_refusal = 0;
    s_crumb_sector = s_crumb_done = s_crumb_spins = 0;
    s_done_sectors = s_done_size = s_done_spins = 0;
    s_done_diff_at  = 0xFFFFFFFFu;
    s_done_diff_got = s_done_diff_want = 0;
    s_log_max = s_log_min = s_log_count = 0;
    s_log_started = false;
    s_mark_stage = s_mark_addr = s_mark_read_erased = s_mark_read_progd = s_mark_src_word = 0;
    s_refused_unsigned = false;
}
#endif
