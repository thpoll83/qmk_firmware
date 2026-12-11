// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// SCREEN EFFECTS (cmd 52, protocol v42): an animation drawn over every keycap of a half
// for a limited time, on top of the legends. Effect 1 is snow: flakes fall through the
// board, drawn on the keys they cross and hidden in the gaps between them.
//
// The master takes the request (screen_fx_hid) into poly_sync_t (fx_seq, fx_effect,
// fx_secs); each half then runs its own flakes and its own timer, so nothing is sent
// per frame. split72 only: split42 has no board geometry and refuses a start.
#pragma once

#include <stdint.h>

#define SCREEN_FX_CMD       52u
#define SCREEN_FX_OFF       0u
#define SCREEN_FX_SNOW      1u
#define SCREEN_FX_MAX_SECS  300u   // one start runs at most 5 minutes (maintainer, 2026-12-11)

// cmd 52, master: [2] effect (0 stops), [3..4] seconds little-endian, 1..SCREEN_FX_MAX_SECS
// for a start. Replies 'P' 52 '.' or '!'.
void screen_fx_hid(uint8_t *data, uint8_t length);

// Housekeeping, both halves; self-gating (one compare while no effect runs).
void screen_fx_tick(void);
// Slave, split-sync receive thread, AFTER the incoming state is copied: the first
// state after boot gives the request number already handled, so a whole-state resend
// after a slave reboot does not start an old or expired run again.
void screen_fx_slave_state(uint8_t incoming_seq);
