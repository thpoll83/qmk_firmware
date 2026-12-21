// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "base/overlay.h"

#include <stdint.h>
#include <stdbool.h>

// True while core1 has a DECOMPRESS or ROI_UPDATE in flight. Backpressure: callers
// defer the next packet instead of busy-waiting, which would starve core0.
bool core1_is_busy(void);

// Prints the last core1 stall recovery (raw_hid_pre_receive_kb() relaunches a core1
// that owes a fragment too long): up to three copies, 10 s apart, same recovery ID.
// Called from the HID path, where a host reads the console.
void core1_stall_report(void);

// Holds core1 in reset across a USB suspend and relaunches it at the wake
// (base/core1_suspend.h). core1_suspend_tick() (every suspend tick) holds once core1
// finished its owed work, and records a stall if work is still owed after 500 ms.
// core1_resume() releases at the wake. Master only. No-ops without USE_CORE1.
void core1_suspend_tick(void);
void core1_resume(void);

// ⚠️ An EEPROM write is a flash program/erase, and QMK's RP2040 wear-levelling driver
// masks only core0's interrupts. A core1 XIP fetch while the QSPI is out of XIP never
// completes: core1 stops, or the flash call never returns and core0 hangs until the
// watchdog.
// True when the suspend flush may run: master, once core1_suspend_tick() holds core1;
// slave (may not reset core1 from the main loop), once core1 owes no fragment and no
// Eden job; under DOOM, always.
bool core1_suspend_flush_ready(void);
// Runs `write` (an EEPROM flush) with core1 in reset, then relaunches it. For the HID
// path (cmd 24, cmd 26). Runs `write` directly where core1 is off or not ours to reset.
void core1_off_during(void (*write)(void));

// 1 once core1 has entered core1_entry() (IRQs masked); core0 clears it before launch.
extern volatile uint32_t g_core1_entered;

// True when core1 runs its command loop (entered, not taken over by DOOM).
bool core1_eden_available(void);
// Queues one Eden keycap job (startup_anim_core1_job); the job publishes completion.
void core1_eden_key(uint32_t arg);

// Decompresses on core1; blocks while the previous one runs. Fragments go in order.
// `visible`: this modifier variant is on screen, so core1 requests a refresh
// (overlay_variant_visible). `first`: an image's first fragment; the cursor rewinds.
void core1_decompress_fragment(uint8_t keycode, uint8_t mod, uint16_t overlay_idx, const uint8_t* compressed, bool visible, bool first);

// Queues an ROI update on core1; waits while the previous one runs.
void core1_update_roi(uint8_t keycode, uint8_t mod, uint16_t overlay_idx, const uint8_t* data, const roi_update_data_t* roi, bool visible);

// Resets core1's bit index for the next ROI update.
void core1_roi_start(void);

#if defined(POLYKYBD_CRASH_TEST) && defined(USE_CORE1)
// Test builds only (dev/diag/crash_test.h): asks core1 to fault. Returns once
// queued; the fault handler reboots the chip.
void core1_crash_test(void);
#endif
