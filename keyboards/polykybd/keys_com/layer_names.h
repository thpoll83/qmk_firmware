// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>

#include "config.h"

// The one place that names layers, in one record per layout with every width:
//   - split72's status OLED  -> the full name  ("Qwerty Stag!")
//   - split42's status OLED  -> <= 5 chars, its panel is 32 px wide ("Stag!")
//   - HID cmd 35             -> <= 8 chars, the host layout editor's tab labels ("Stag!")
#define POLY_LAYER_NAME_MAX 8   // wire form, excluding the NUL

// Worst case for HID cmd 35: a total byte, a count byte, then one full-width name
// plus its terminator per layer. The total is reported in ONE byte, so the whole
// payload has to stay addressable by it.
#define LAYER_NAMES_PAYLOAD_MAX \
    (2 + DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * (POLY_LAYER_NAME_MAX + 1))
#ifdef __cplusplus
static_assert(LAYER_NAMES_PAYLOAD_MAX <= 255,
              "the layer-name payload no longer fits its one-byte total length");
#else
_Static_assert(LAYER_NAMES_PAYLOAD_MAX <= 255,
               "the layer-name payload no longer fits its one-byte total length");
#endif

// def_layer (_L0.._L4) -> the status-OLED forms.
const uint32_t* poly_layout_name(uint8_t def_layer);        // split72, full width
const uint32_t* poly_layout_name_short(uint8_t def_layer);  // split42, <= 5 chars

// Layer index (_L0.._UL) -> the <= POLY_LAYER_NAME_MAX ASCII name reported over
// HID cmd 35. Layers 0..4 are the base layouts, so they answer with the wire form
// of the table above; the rest are fixed. NULL for a layer with no name.
const char* poly_layer_name_wire(uint8_t layer);

// Builds the HID cmd 35 payload ([total][count] then `count` NUL-terminated names,
// `total` including itself) into `payload` (LAYER_NAMES_PAYLOAD_MAX bytes). Returns the
// bytes used (== payload[0]). Pure, unit-tested (make test:polykybd_layer_names).
// The count is DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT, as id_dynamic_keymap_get_layer_count
// answers. An unnamed layer emits a bare terminator.
uint16_t poly_layer_names_payload(uint8_t* payload);
