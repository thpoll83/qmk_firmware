// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replaces the pico-sdk hardware/flash.h for the host build of fw_staging.c.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "fw_staging_host.h"

#define FLASH_PAGE_SIZE 256u
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_BLOCK_SIZE 65536u
// split72/halconf.h and split42/halconf.h.
#define PICO_FLASH_SIZE_BYTES (8 * 1024 * 1024)

// Both XIP windows read the mock's flash array.
#define XIP_BASE ((uintptr_t)fw_host_flash)
#define XIP_NOCACHE_NOALLOC_BASE ((uintptr_t)fw_host_flash)

void flash_range_erase(uint32_t flash_offs, size_t count);
void flash_range_program(uint32_t flash_offs, const uint8_t *data, size_t count);
