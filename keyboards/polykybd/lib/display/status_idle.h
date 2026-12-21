// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Status panel idle screen (split72): plasma bands, "Poly Kybd" typed and erased across
// both panels, then a short poem.
#pragma once

#include <stdbool.h>

// oled_task_user() calls status_idle_screen() on each idle pass and
// status_idle_release() at the top of every pass. No start/stop call.
void status_idle_screen(void);
void status_idle_release(void);
// Every main-loop pass: composes the next frame when due, the previous one is sent and
// Eden is not mid-frame. No-op while the panel is not the idle screen's.
void status_idle_task(void);
// True while our frame is still going out over I2C; Eden waits (bounded by
// SI_HOLD_MAX_MS).
bool status_idle_holds_bus(void);
