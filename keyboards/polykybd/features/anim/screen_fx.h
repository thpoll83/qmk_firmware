// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCREEN EFFECTS (cmd 52, protocol v42): a particle engine that draws small sprites over
// every keycap of a half for a limited time, on top of the legends. The firmware knows no
// effect by name: the host sends the sprites and the motion in one report, and snow, rain
// or stars are host presets.
//
// The master checks the report, sends it to the other half in its own split transaction
// (USER_SYNC_FX_DATA), and both halves run their own particles and timer, so nothing is
// sent per frame. split72 only: split42 has no board geometry and refuses a start.
#pragma once

#include <stdint.h>
#include "base/screen_fx_plan.h"   // the request, its limits and the parse

// cmd 52, master. Start: the whole request; stop: [2] = 0. Replies 'P' 52 '.' or '!'.
void screen_fx_hid(uint8_t *data, uint8_t length);

// Housekeeping, both halves; self-gating (one compare while no effect runs).
void screen_fx_tick(void);

// Slave, split-protocol thread: USER_SYNC_FX_DATA. Records the request; the tick starts it.
void user_sync_fx_data_handler(uint8_t in_len, const void *in_data, uint8_t out_len, void *out_data);
