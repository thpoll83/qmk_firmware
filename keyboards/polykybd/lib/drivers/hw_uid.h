// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// This half's hardware ID: the 64-bit QSPI flash unique ID (RUID, 0x4B). Cmd 50
// returns both halves' IDs (PolyKybdHost docs/telemetry-internals.md).
//
// ⚠️ The read takes the chip out of XIP, so nothing may run from flash meanwhile.
// It runs once from keyboard_setup() (core1 not launched, IRQs off); the result is
// cached in RAM.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define POLY_HW_UID_LEN 8u

// Call once from keyboard_setup(), before multicore_launch_core1().
void poly_hw_uid_boot_init(void);

// Returns false and zeroes out when the boot read has not run or returned all
// 0x00 / all 0xFF (a chip without the command).
bool poly_hw_uid(uint8_t out[POLY_HW_UID_LEN]);
