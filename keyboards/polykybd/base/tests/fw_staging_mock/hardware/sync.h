// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replaces the pico-sdk hardware/sync.h for the host build of fw_staging.c.
#pragma once

#include <stdint.h>

uint32_t save_and_disable_interrupts(void);
void     restore_interrupts(uint32_t status);
