// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdint.h>

#define HID_CMD_IDX 1
#define HID_DATA_IDX 2

enum legacy_command_id {
    id_get_protocol_version                 = 0x01, // always 0x01
    id_get_keyboard_value                   = 0x02,
    id_set_keyboard_value                   = 0x03,
    id_dynamic_keymap_get_keycode           = 0x04,
    id_dynamic_keymap_set_keycode           = 0x05,
    id_dynamic_keymap_reset                 = 0x06,
    id_custom_set_value                     = 0x07,
    id_custom_get_value                     = 0x08,
    id_custom_save                          = 0x09,
    id_eeprom_reset                         = 0x0A,
    id_bootloader_jump                      = 0x0B,
    id_dynamic_keymap_macro_get_count       = 0x0C,
    id_dynamic_keymap_macro_get_buffer_size = 0x0D,
    id_dynamic_keymap_macro_get_buffer      = 0x0E,
    id_dynamic_keymap_macro_set_buffer      = 0x0F,
    id_dynamic_keymap_macro_reset           = 0x10,
    id_dynamic_keymap_get_layer_count       = 0x11,
    id_dynamic_keymap_get_buffer            = 0x12,
    id_dynamic_keymap_set_buffer            = 0x13,
    id_dynamic_keymap_get_encoder           = 0x14,
    id_dynamic_keymap_set_encoder           = 0x15,
    id_unhandled                            = 0xFF,
};

// Re-raises the GET_ID "fresh boot" marker ('*'), so the host re-pushes its overlays.
// For when the firmware wiped overlay memory mid-session (doom borrows the arena).
void poly_mark_fresh_boot(void);

// raw_hid_send(), then waits (max 200 ms) until the endpoint sent it. For a reply
// followed by a reset, which would otherwise cut it off.
void raw_hid_send_before_reset(uint8_t *data, uint8_t length);

// POLYKYBD_HIL only: console lines about the raw HID reply endpoint, to find lost
// replies.
#ifdef POLYKYBD_HIL
// Logs USB driver state / timed_out changes and an IN transfer busy for
// RAW_WATCH_STUCK_MS.
void hid_usb_watch_tick(void);
// Logs a command whose reply goes out while the driver is inactive or the endpoint
// is timed out (QMK then drops it or sends it without waiting).
void hid_usb_watch_note_cmd(uint8_t cmd);
#else
static inline void hid_usb_watch_tick(void) {}
static inline void hid_usb_watch_note_cmd(uint8_t cmd) { (void)cmd; }
#endif
