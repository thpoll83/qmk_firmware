// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdint.h>
#include <stdbool.h>

void fill_overlay_buffer(uint8_t segment_index, uint8_t* buffer);

void decompress_overlay_buffer(uint8_t* compressed, bool first);

void fill_roi_overlay_buffer(uint8_t* data, bool first);

// Decodes the PRC images of one cmd 41 report into their pool slots and bridges
// the ones the other half shows. Returns the number accepted.
uint8_t receive_prc_overlay_report(const uint8_t* data, uint8_t avail);

// False, slot untouched, if the box does not fit the frame.
bool prc_overlay_apply(uint16_t slot, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                       const uint8_t* payload, uint8_t len);
// One strip of a picture (cmd 55) straight into pool slot `slot`, not through the active mapping:
// full rows top..top+height-1 are replaced, `first` clears the whole slot before. _apply: this
// half. _store: the master, both halves; false when the strip is bad or the slave has not got it.
bool prc_strip_apply(uint16_t slot, bool first, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                     const uint8_t* payload, uint8_t len);
bool prc_strip_store(uint16_t slot, bool first, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                     const uint8_t* payload, uint8_t len);

// Unpacks `width`-wide mapping pairs into display_to_pool (cmd 21 and cmd 33 differ
// in `bytes`/`width`). True if any pair maps a displayed position; else the caller
// skips the refresh.
bool set_packed_overlay_mapping(const uint8_t* mapping, uint8_t bytes, uint8_t width, bool dim);

// Runs RESET_BUFFERS / USAGE_RESET / MAPPING_RESET / MAPPING_ALLSET per `flags`.
// Called at once at HID receive (master) and bridge sync (slave), before later
// commands can race ahead.
void apply_overlay_action_flags(uint8_t flags);

// Sets display_has_overlay_bits[idx] only without MIRROR_OVERLAYS (pool_idx ==
// display_idx). In MRU mode the upload address is a pool slot, so only
// set_packed_overlay_mapping sets the bits.
void mark_display_has_overlay_post_upload(uint16_t idx);
// After a cmd 42 icon fill: the above for the first `applied` pairs' pool slots.
void mark_filled_icon_slots(const uint8_t *pairs, uint8_t bytes, uint8_t width, uint8_t applied);

uint16_t adjust_overlay_idx_to_mod(uint16_t idx, uint8_t mods);

// Slave overlay-mapping repair. A cmd 21 mapping chunk is bridged once, with no
// retry queue, so a bridge give-up loses those positions on the slave (a keycap
// shows its plain legend). The master's display_to_pool[] and
// display_has_overlay_bits[] are complete, so it rebuilds the slave's view:
// note_..._lost() latches the failure, arm_...() starts a repair at the end of the
// app switch (hid_cmd_11), overlay_map_repair_tick() sends a bounded number
// of reports per housekeeping tick. A repair first sends USAGE_RESET |
// MAPPING_RESET, because the replay has only the positions the master uses.
// ⚠️ Not inline in the HID handler: up to 34 reports x 10 retries on a bad link
// would block the main loop for seconds.
void note_overlay_map_sync_lost(void);
void arm_overlay_map_repair(void);
void overlay_map_repair_tick(void);
