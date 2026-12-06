// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replaces QMK's quantum.h for the host build of fw_staging.c (README.md).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fw_staging_host.h"

// The arguments are evaluated, so a variable used only in a log line is not unused.
static inline void fw_host_log(const char *fmt, ...) {
    (void)fmt;
}
#define uprintf(...) fw_host_log(__VA_ARGS__)
#define uprint(s) fw_host_log(s)

uint32_t timer_read32(void);
uint32_t timer_elapsed32(uint32_t last);
bool     is_keyboard_master(void);

// keyboards/polykybd/config.h. fw_staging.c asserts it equals FW_EEPROM_RESERVE_SIZE.
#define WEAR_LEVELING_BACKING_SIZE 8192

// The three registers fw_staging_init() reads (FW_STAGING_HOST_TEST in fw_staging.c).
#define _WD_SCRATCH0 (fw_host_scratch[0])
#define _WD_SCRATCH1 (fw_host_scratch[1])
#define _WD_SCRATCH2 (fw_host_scratch[2])
