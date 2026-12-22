// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The font-pack bundle `compose`: which character a combining mark forms with a letter
// (´ + e -> é), for every language. Built from the Unicode data by
// features/compose/compose_table.py, whose docstring has the byte layout. Pure: the caller
// passes the slot's XIP pointer. Tests: make test:polykybd_compose.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define COMPOSE_FORMAT 1u

// Validate the bundle at `base` (bounded by `cap`, the slot size). True for a valid table
// and for the header-only wipe sentinel; *out_ver gets its content_version. False leaves
// no table loaded.
bool compose_load_at(const uint8_t *base, uint32_t cap, uint16_t *out_ver);
void compose_unload(void);

// The character of `mark` (U+0300..) on `letter`, or 0. Also 0 without a table.
uint32_t compose_pair(uint32_t mark, uint32_t letter);
