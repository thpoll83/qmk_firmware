// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "fonts/gfxfont.h"

/* Writes a value as UTF-32 digit codepoints. ⚠️ `buffer_len` is the BYTE size,
   i.e. sizeof(the uint32_t array). */
void num_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint8_t value);
void num16_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint16_t value);
void hex_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint8_t value);
void ascii_to_u32_string(uint32_t* buffer, uint8_t buffer_len, const char* s);

/* Default-layout name (Qwerty / Colemak DH / …); shared by both status-OLED variants. */
void oled_draw_layout_name(const GFXfont* const* font, int8_t x, int8_t y, uint8_t def_layer);

/* Board-specific: split72/status_oled.c or split42/status_oled.c */
void oled_update_buffer(void);
void oled_update_buffer_fw_update(void);

/* Shared, in oled_helper.c */
void oled_status_screen(void);
void oled_fw_update_screen(void);
/* "Unsigned firmware! / A = ACCEPT" (left), "R = REJECT" (right). Driven by
   poly_sync_t.fw_confirm. */
void oled_fw_confirm_screen(void);
// First-run tutorial text. See docs/features/tutorial.md.
void oled_tutorial_screen(void);
/* "Booting...." and a percent at each splash milestone: the only evidence of a boot
   hang (post_init runs with the watchdog off). `sub` 0: label over the percent.
   `sub` 1..: the 64 px panel shows label, "<sub> / <sub_total>" (count alone when
   `sub_total` is 0), then the percent; the 32 px panel keeps two bands. The percent
   never changes meaning (see the definition). `note` (sub-step screens only, else
   NULL) replaces the label line, never the numbers. */
void oled_boot_progress(uint8_t step, uint8_t total, uint8_t sub, uint8_t sub_total,
                        const uint32_t* note);
/* "⭯Applying / Firmware⭯", flushed on both halves right before the blocking
   self-flash and reboot. */
void oled_fw_apply_screen(void);
/* "⭯Restarting / Now⭯": the QK_REBOOT / staged-reset path. Never returns. */
void oled_fw_restart_screen(void);
/* "Update / FAILED": the staged image failed its CRC and the old firmware keeps
   running. This path returns, so fw_apply.c holds it (POLY_FW_NOTICE_MS). */
void oled_fw_failed_screen(void);
/* 6 px bar over a 1 px track, top row at `top_y`, full panel width. */
void oled_fw_update_progress_bar(int8_t top_y, int8_t bottom_y, uint8_t pct);
/* Right-aligned: the rightmost lit pixel lands on `right_x`. */
void oled_draw_text_right(const GFXfont *const *font, int8_t right_x, int8_t y, const uint32_t *text);
void oled_draw_num_right(const GFXfont *const *font, int8_t right_x, int8_t y, uint8_t value);
void oled_draw_num16_right(const GFXfont *const *font, int8_t right_x, int8_t y, uint16_t value);
/* Right-aligned to end just before `pct_sign_x`, where the caller draws "%". */
void oled_fw_update_percent(const GFXfont *const *font, int8_t pct_sign_x, int8_t y, uint8_t pct);
uint8_t fw_update_percent(void);   /* 0..100 */
bool    fw_update_erasing(void);   /* staging erase not done, or no chunk written yet */
/* Typing-speed dial (11x6). */
extern const uint8_t wpm_gauge_bitmap[];
/* Status-row role icons (16x16, row-major MSB-first): USB host half and bridged
   half; the role follows is_usb_host_side(). */
extern const uint8_t usb_status_bitmap[];
extern const uint8_t link_status_bitmap[];
#define WPM_ICON_W 11
#define WPM_ICON_H 6
/* Settings -> "More": versions, uptime and split-link health. Driven by
   poly_sync_t.settings_more. */
void oled_telemetry_screen(void);
/* Macro recording: armed slot, buffer use, how to stop. Driven by
   poly_sync_t.rec_state; the only indicator the gesture has
   (docs/design/macro-record.md section 2.4). */
void oled_macro_rec_screen(void);
bool oled_task_user(void);
