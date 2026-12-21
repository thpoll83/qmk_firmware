// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Boot diagnostics: the HID-console banner and the per-milestone splash progress.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Draws the whole splash, then the final dwell and legend handoff.
#define SPLASH_DONE 0xFF
// Steps 1..7 plus SPLASH_DONE; also the CRASH_PHASE_BOOT argument.
#define POLY_SPLASH_STEPS 8

// Prints board, firmware, role and split-link state to the HID console.
void emit_boot_banner(void);
// Re-emits the banner when a GET_ID arrives after a pause in host probes.
void boot_banner_on_host_probe(void);

// Idle style and idle timings. Known only after the EEPROM config load; call once
// from post_init after it.
void emit_idle_config(void);

// Records poly_eeconf_t.keymap_layers_fmt and whether (and how long) a dynamic-keymap
// discard ran.
void note_keymap_storage(uint8_t stored_fmt, bool reset_ran, uint32_t elapsed_ms);

// Records a stored-keymap migration (poly_eeconf_t.keymap_mig): marker, keys changed.
void note_keymap_migration(uint8_t marker, uint8_t keys_changed);

void emit_keymap_storage_line(void);

// What the previous self-apply reached (watchdog-scratch breadcrumb). Silent when
// none preceded this boot.
void emit_apply_breadcrumb_line(void);

// Re-emits the banner BOOT_BANNER_REPEATS times, BOOT_BANNER_INTERVAL_MS apart, for a
// console attached after boot. Once per housekeeping pass.
void boot_banner_housekeeping_tick(void);

// Frame for milestone `step` (1..7); SPLASH_DONE: finished splash, dwell, legends.
void splash_progress(uint8_t step);

// A sub-milestone inside the current step, to localise a hang.
// ⚠️ Never renumber the percentages: "63%" means step 5, and the same number is the
// CRASH_PHASE_BOOT argument in hang reports. The panel shows "2 / 4" between label
// and percent; the breadcrumb becomes step<<8 | sub (0x0502), which a bare
// milestone (0x0005) never produces. `sub_total` is only shown, never stored.
// Repaints the status OLED only, not the keycaps.
void boot_substep(uint8_t sub, uint8_t sub_total);
// Breadcrumb for render call `call` (0-based) of a sub-step or milestone panel paint.
void boot_paint_mark(uint8_t call);

// Final boot render (100%). Called by update_displays() per key; armed only for the
// update_displays(ALL_AT_ONCE) at the SPLASH_DONE tail, where a MacBook cold boot
// was seen to hang.
// ⚠️ That span runs before crash_watchdog_start() and the main loop: no console
// output, no USB event drain. Each keycap is a blocking spiSend() with no timeout,
// so one lost SPI/DMA completion stops the main thread for good.
// When armed, per key: feeds the watchdog (a stall resets, a slow render does not),
// stamps `phase=1:0x08NN` (NN = row*MATRIX_COLS + col + 1), and once per row
// repaints the panel as "NN / <keys on this half>".
void boot_render_mark(uint8_t row, uint8_t col);

// Per-milestone elapsed times for this boot, printed when the boot completes.
// ⚠️ Measure with this before arming a watchdog across post_init: arming it on a
// guess turns an occasional hang into a boot loop.
void emit_boot_timing_line(void);
