// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mock behind fw_staging_host.h (README.md).

#include "fw_staging_host.h"

#include <string.h>

#include "hardware/flash.h"
#include "hardware/sync.h"
#include "monocypher-ed25519.h"
#include "polymod_core1_owner.h"
#include "lib/drivers/crash_record.h"
#include "base/fontpack.h"
#include "doom/doom_mode.h"

// fw_staging.c reads words from XIP_BASE through uint32_t pointers, so the array
// has at least that alignment.
_Alignas(FW_HOST_SECTOR) uint8_t fw_host_flash[FW_HOST_FLASH_BYTES];
uint32_t  fw_host_scratch[3];
fw_host_t fw_host;

// One flag per sector that may differ from 0xFF, so a reset does not clear 8 MB.
static uint8_t s_dirty[FW_HOST_FLASH_BYTES / FW_HOST_SECTOR];
static bool    s_flash_ready;

static void mark_dirty(uint32_t offset, uint32_t bytes) {
    if (bytes == 0) return;
    for (uint32_t s = offset / FW_HOST_SECTOR; s <= (offset + bytes - 1) / FW_HOST_SECTOR; s++) {
        s_dirty[s] = 1;
    }
}

void fw_host_reset(void) {
    if (!s_flash_ready) {
        memset(fw_host_flash, 0xFF, sizeof(fw_host_flash));
        s_flash_ready = true;
    }
    for (uint32_t s = 0; s < sizeof(s_dirty); s++) {
        if (s_dirty[s]) {
            memset(&fw_host_flash[s * FW_HOST_SECTOR], 0xFF, FW_HOST_SECTOR);
            s_dirty[s] = 0;
        }
    }
    // The clock starts at 0 too, and fw_staging_host_reset() clears the stager's
    // timestamps, so an input gives the same result alone and after other inputs.
    memset(&fw_host, 0, sizeof(fw_host));
    fw_host.is_master        = true;
    fw_host.fontpack_slot_ok = true;
    fw_host.allow_hi         = FW_HOST_FLASH_BYTES;
    memset(fw_host_scratch, 0, sizeof(fw_host_scratch));
    fw_staging_host_reset();
    fw_host.core1_holds = 0;
    fw_host.bad_release = 0;
}

void fw_host_fill(uint32_t offset, uint32_t bytes, uint8_t value) {
    memset(&fw_host_flash[offset], value, bytes);
    mark_dirty(offset, bytes);
}

void fw_host_write(uint32_t offset, const void *data, uint32_t bytes) {
    memcpy(&fw_host_flash[offset], data, bytes);
    mark_dirty(offset, bytes);
}

void fw_host_allow(uint32_t lo, uint32_t hi) {
    fw_host.allow_lo = lo;
    fw_host.allow_hi = hi;
}

uint32_t fw_host_violations(void) {
    return fw_host.bad_align + fw_host.bad_range + fw_host.bad_window + fw_host.bad_unerased + fw_host.bad_irq_on + fw_host.bad_core1_running + fw_host.bad_release;
}

// Returns whether the range is inside the flash; counts every other broken rule.
static bool check_flash_op(uint32_t offset, size_t count, uint32_t align) {
    if (offset % align != 0 || count % align != 0 || count == 0) fw_host.bad_align++;
    if (!fw_host.irq_off) fw_host.bad_irq_on++;
    if (fw_host.core1_holds == 0) fw_host.bad_core1_running++;
    if (offset > FW_HOST_FLASH_BYTES || count > FW_HOST_FLASH_BYTES - offset) {
        fw_host.bad_range++;
        return false;
    }
    if (offset < fw_host.allow_lo || offset + count > fw_host.allow_hi) fw_host.bad_window++;
    return true;
}

void flash_range_erase(uint32_t flash_offs, size_t count) {
    fw_host.erase_calls++;
    fw_host.last_erase_offset = flash_offs;
    fw_host.last_erase_bytes  = (uint32_t)count;
    if (!check_flash_op(flash_offs, count, FW_HOST_SECTOR)) return;
    fw_host.erase_bytes += (uint32_t)count;
    memset(&fw_host_flash[flash_offs], 0xFF, count);
    mark_dirty(flash_offs, (uint32_t)count);
}

void flash_range_program(uint32_t flash_offs, const uint8_t *data, size_t count) {
    fw_host.program_calls++;
    fw_host.last_program_offset = flash_offs;
    if (!check_flash_op(flash_offs, count, FW_HOST_PAGE)) return;
    bool unerased = false;
    for (size_t i = 0; i < count; i++) {
        // The rule: a program does not change a byte that is not erased (0xFF), also
        // where the change would only clear bits. Writing the value the byte already
        // has is allowed: a repeated COMMIT programs the same header again.
        if (fw_host_flash[flash_offs + i] != 0xFFu && fw_host_flash[flash_offs + i] != data[i]) unerased = true;
        // NOR flash: a program clears bits and cannot set one.
        fw_host_flash[flash_offs + i] &= data[i];
    }
    if (unerased) fw_host.bad_unerased++;
    mark_dirty(flash_offs, (uint32_t)count);
}

uint32_t save_and_disable_interrupts(void) {
    const uint32_t was = fw_host.irq_off;
    fw_host.irq_off    = 1;
    return was;
}

void restore_interrupts(uint32_t status) {
    fw_host.irq_off = status;
}

uint32_t timer_read32(void) {
    return fw_host.now_ms;
}

uint32_t timer_elapsed32(uint32_t last) {
    return fw_host.now_ms - last;
}

bool is_keyboard_master(void) {
    return fw_host.is_master;
}

void core1_hw_lock(void) {}
void core1_hw_unlock(void) {}

void core1_hold(void) {
    fw_host.core1_holds++;
}

bool core1_release(void) {
    if (fw_host.core1_holds == 0) {
        fw_host.bad_release++;
        return true;
    }
    fw_host.core1_holds--;
    return true;
}

int crypto_ed25519_check(const uint8_t signature[64], const uint8_t public_key[32], const uint8_t *message, size_t message_size) {
    (void)public_key;
    fw_host.sig_checks++;
    fw_host.sig_msg = message;
    fw_host.sig_len = message_size;
    memcpy(fw_host.sig_seen, signature, 64);
    return fw_host.sig_result;
}

void fontpack_reload(void) {
    fw_host.fontpack_reloads++;
}

bool fontpack_slot_present(uint32_t slot_off) {
    fw_host.fontpack_slot_asked = slot_off;
    return fw_host.fontpack_slot_ok;
}

void doom_pack_slot_rewritten(void) {
    fw_host.doom_rewritten++;
}

uint32_t crash_phase_enter(uint16_t phase, uint16_t arg) {
    (void)phase;
    (void)arg;
    return 0;
}

void crash_watchdog_stop(void) {
    fw_host.watchdog_stops++;
}

// The RAM applier (FW_STAGING_HOST_TEST in fw_staging.c). The real one never returns.
void fw_staging_do_apply(uint32_t image_size) {
    fw_host.apply_calls++;
    fw_host.apply_size = image_size;
}

// The linker's image bounds, for fw_staging_get_own_fw_size() and _crc().
uint8_t __flash_binary_start;
uint8_t __flash_binary_end;
