// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The hardware fw_staging.c uses, for a host build (README.md). C, so the googletest
// suite and the libFuzzer harness share it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FW_HOST_FLASH_BYTES (8u * 1024u * 1024u)
#define FW_HOST_SECTOR 4096u
#define FW_HOST_PAGE 256u

extern uint8_t  fw_host_flash[FW_HOST_FLASH_BYTES];
// The watchdog scratch registers 0..2 (fw_staging.c reads and clears them at init).
extern uint32_t fw_host_scratch[3];

typedef struct {
    // Inputs the test sets.
    uint32_t now_ms;           // timer_read32(); fw_host_reset() does not move it back
    bool     is_master;        // is_keyboard_master()
    int      sig_result;       // crypto_ed25519_check(): 0 = the signature is valid
    bool     fontpack_slot_ok; // fontpack_slot_present()
    uint32_t allow_lo;         // erases and programs must be inside [allow_lo, allow_hi)
    uint32_t allow_hi;

    // State of the mocked hardware.
    uint32_t irq_off;     // 1 while interrupts are masked
    uint32_t core1_holds; // core1_hold() minus core1_release()

    // What fw_staging.c did.
    uint32_t       erase_calls;
    uint32_t       erase_bytes;
    uint32_t       program_calls;
    uint32_t       last_erase_offset;
    uint32_t       last_erase_bytes;
    uint32_t       last_program_offset;
    uint32_t       sig_checks;
    const uint8_t *sig_msg;
    size_t         sig_len;
    uint8_t        sig_seen[64];
    uint32_t       fontpack_reloads;
    uint32_t       fontpack_slot_asked;
    uint32_t       doom_rewritten;
    uint32_t       apply_calls;
    uint32_t       apply_size;
    uint32_t       watchdog_stops;

    // Broken rules. Each one is a bug in fw_staging.c (README.md).
    uint32_t bad_align;
    uint32_t bad_range;
    uint32_t bad_window;
    uint32_t bad_unerased;
    uint32_t bad_irq_on;
    uint32_t bad_core1_running;
    uint32_t bad_release;
} fw_host_t;

extern fw_host_t fw_host;

// Flash back to 0xFF, counters to 0, the window to the whole flash, master, a valid
// signature result, and fw_staging.c's own variables to power-on.
void fw_host_reset(void);
// Fill a flash range directly (no rule check), e.g. with old data before a BEGIN.
void fw_host_fill(uint32_t offset, uint32_t bytes, uint8_t value);
void fw_host_write(uint32_t offset, const void *data, uint32_t bytes);
void fw_host_allow(uint32_t lo, uint32_t hi);
uint32_t fw_host_violations(void);

// In fw_staging.c, FW_STAGING_HOST_TEST builds only.
void fw_staging_host_reset(void);

#ifdef __cplusplus
}
#endif
