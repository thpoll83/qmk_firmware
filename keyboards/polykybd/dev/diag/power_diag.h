// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Power diagnostic build: what the board does when it has USB power but no working
// host (a laptop that is switched off). TEST BUILDS ONLY:
// `qmk compile ... -e POLYKYBD_POWER_DIAG=yes`. A normal build compiles the inline
// no-ops below.
//
// Both halves show live counters on the status OLED instead of the status screen:
// the role, VBUS, the USB driver state and bus line state, the USB interrupt counts,
// how often the main loop and QMK's suspend loop ran, the split-link counters, and
// the keycap contrast and flags (local / last synced). The master also keeps a copy
// of all values from the moment before the host sent its first SETUP, shown every
// other 4 s once a host is there, and prints both as `pdiag` console lines every 5 s.
// Readings: dev/diag/README.md.
#pragma once

#include <stdbool.h>

#ifdef POLYKYBD_POWER_DIAG

// From the top of housekeeping_task_user(): one main-loop pass.
void power_diag_hk_tick(void);

// From the top of suspend_power_down_kb(): one pass of QMK's suspend loop. Draws the
// OLED itself (rate limited), since oled_task() does not run in that loop.
void power_diag_suspend_tick(void);

// Slave: a POLY state frame from the master arrived (split-protocol thread).
void power_diag_note_rx(void);

// From oled_task_user(), below the firmware screens and the macro recorder: draws the
// diagnostic screen. True = the panel is taken.
bool power_diag_oled(void);

#else

static inline void power_diag_hk_tick(void) {}
static inline void power_diag_suspend_tick(void) {}
static inline void power_diag_note_rx(void) {}
static inline bool power_diag_oled(void) { return false; }

#endif
