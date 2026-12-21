// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Regional flags and script badges on the language keys (HID cmd 54, protocol v50).
// lang/regional_flags.yaml is the source; docs/lang/regional-flags.md explains it.
#include <stdbool.h>
#include <stdint.h>
#include "lang/lang_lut.h"                      // poly_lang_t
#include "fonts/generated/lang_regional.h"      // lang_regional_t, lang_badge_t

// The regional flag glyph of `lang` while the host has its bit set, else `national`.
uint16_t regional_flag_glyph(poly_lang_t lang, uint16_t national);

// The script badge of `lang`, or NULL. NULL as well while its regional flag shows.
const lang_badge_t* regional_badge(poly_lang_t lang);

// Cmd 54 on the master: the new mask. Sends it to the slave as well.
void regional_flags_set(uint64_t mask);

// The relayed cmd 54 report on the slave (split thread): stages the mask for
// regional_flags_tick(). False for a malformed report.
bool regional_flags_slave_receive(const uint8_t* report, uint8_t length);

// Housekeeping, both halves: the slave applies a staged mask, the master sends its
// mask to the slave after a change, after a failed relay and every
// REGIONAL_RESEND_MS (a restarted slave may hold an older mask).
void regional_flags_tick(void);

#define REGIONAL_CMD          54u
#define REGIONAL_OP_GET       0u
#define REGIONAL_OP_SET       1u
#define REGIONAL_REPORT_BYTES 11u    // 'P', 54, op, 8 mask bytes (little-endian)
