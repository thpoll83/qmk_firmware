// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "poly_util.h"

#include "quantum.h"

#include "state.h"
#include "lib/split_link/bridge_helper.h"
#include "base/com.h"
#include "lib/drivers/disp_array.h"
#include "lib/drivers/shift_reg.h"
#include "lib/drivers/helpers.h"
#include "fonts/FreeSansBold24pt7b.h"

#include <print.h>
#include <transactions.h>
#include "hardware/watchdog.h"
#include "keys_com/poly_keymap.h"

// Overrides QMK's weak mcu_reset(). Its NVIC_SystemReset() resets only the core and
// leaves USB and the PLLs as they were, which can hang early boot until a replug.
// watchdog_reboot() resets the whole chip except the oscillators.
void mcu_reset(void) {
    watchdog_reboot(0, 0, 0);   // normal flash boot, immediate
    while (1) { /* wait for the watchdog to fire */ }
}

const uint8_t* get_key_disp_bitmask(uint8_t index);
uint8_t get_disp_bitmask_size(void);


void select_all_displays(void) {
    sr_shift_out_0_latch(NUM_SHIFT_REGISTERS);
}

void clear_all_displays(void) {
    select_all_displays();
    kdisp_set_buffer(0x00);
    kdisp_send_buffer();
}

// The LEDs keep their effect on both halves through the BOOTSEL jump.
void display_bootloader_message(void) {
    clear_all_displays();
    // Contrast 10 → SETCONTRAST 9/255; contrast 1 tested unreadable.
    set_displays(20, false);
    display_message(1, 1, U"BOOT-",   &FreeSansBold24pt7b);
    display_message(3, 0, U"LOADER!", &FreeSansBold24pt7b);
}

// Flags a bootloader jump, syncs the slave so it shows the message too, then shows
// it here. The caller resets afterwards (QK_BOOTLOADER, or hid_cmd_23).
void poly_announce_bootloader(void) {
    uprintf("Bootloader entered. Please copy new Firmware.\n");
    // QMK resets before housekeeping runs.
    access_local_state()->overlay_flags |= BOOTLOADER_DISPLAY;
    uint8_t ack = send_to_bridge(USER_SYNC_POLY_DATA, (void *)access_local_state(), sizeof(poly_sync_t), 10);
    uprintf("Master: BOOTLOADER_DISPLAY sync ack=%d\n", ack);
    display_bootloader_message();
}

const GFXfont *poly_heavy_font(void) { return &FreeSansBold24pt7b; }

void display_message(uint8_t row, uint8_t col, const uint32_t* message, const GFXfont* font) {

    const GFXfont* displayFont[] = { font };
    uint8_t index = 0;
    for (uint8_t c = 0; c < MATRIX_COLS; ++c) {

        uint8_t disp_idx = LAYOUT_TO_INDEX(row, c);

        if (disp_idx != 255) {

            sr_shift_out_buffer_latch(get_key_disp_bitmask(disp_idx), get_disp_bitmask_size());
            kdisp_set_buffer(0x00);

            if (c >= col && message[index] != 0) {
                const uint32_t text[2] = { message[index], 0 };
                kdisp_write_gfx_text(displayFont, 1, 49, 38, text);
                index++;
            }
            kdisp_send_buffer();
        }
    }
}

// Like display_message(), for the boot splash: the first `solid_count` visible
// glyphs (counted from `base_visible`, across rows) are solid, the rest scanline-
// dimmed. Spaces take a keycap but do not count as a reveal step.
void display_message_progressive(uint8_t row, uint8_t col, const uint32_t* message,
                                 const GFXfont* font, uint8_t base_visible, uint8_t solid_count) {

    const GFXfont* displayFont[] = { font };
    uint8_t index   = 0;
    uint8_t visible = base_visible;
    for (uint8_t c = 0; c < MATRIX_COLS; ++c) {

        uint8_t disp_idx = LAYOUT_TO_INDEX(row, c);

        if (disp_idx != 255) {

            sr_shift_out_buffer_latch(get_key_disp_bitmask(disp_idx), get_disp_bitmask_size());
            kdisp_set_buffer(0x00);

            if (c >= col && message[index] != 0) {
                const uint32_t cp = message[index];
                if (cp != U' ') {
                    const uint32_t text[2] = { cp, 0 };
                    // 2-on/2-off scanline: 1-on/1-off flickered on the 24pt glyphs.
                    // Phase 0: a rolling phase would shimmer across the reveal.
                    kdisp_set_gfx_scanline2(visible >= solid_count, 0);
                    kdisp_write_gfx_text(displayFont, 1, 49, 38, text);
                    kdisp_set_gfx_scanline2(false, 0);
                    visible++;
                }
                index++;
            }
            kdisp_send_buffer();
        }
    }
}
