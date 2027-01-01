// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Helpers poly_keymap.c shares with latin_picker.c, render_key.c, tutorial_board.c,
// housekeeping.c, custom_keys.c, key_render_helpers.c, display_sync.c and
// board_init.c. Not a public API: only keys_com/ includes this.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "quantum.h"
#include "lib/system/state.h"   // poly_layer_t
#include "base/legend_plan.h"  // legend_plan_env_t
#include "fonts/gfxfont.h"     // GFXfont

// Publish the Intl latin table to the slave half (display_sync.c owns the retry).
void latin_publish(void);

// Shared between poly_keymap.c and render_key.c.
void render_macro_picker_key(uint8_t id, bool armed);
bool render_menu_key(uint16_t keycode, led_t state, poly_lang_t current_lang);
void draw_mru_top_bar(uint16_t keycode);
uint32_t glyph_script_codepoint(uint8_t script, uint16_t keycode);
uint16_t kcl_for_lang(poly_lang_t lang);
int16_t  kcl_lang_index(uint16_t keycode);   // the LANG index of a KCL_ keycode, or -1
int16_t  kcl_old_lang_index(uint16_t keycode);   // the same for a keycode of firmware before protocol 47
void render_lang_flag_key(poly_lang_t idx, const uint32_t* label, poly_lang_t current_lang);
extern const GFXfont* const lang_label_fonts[];
extern const legend_plan_env_t legend_plan_env;
extern const GFXfont* const mid_fonts[];
void plan_main_legend(const uint32_t* text, int8_t small_x, int8_t small_y,
                      uint32_t* scratch, uint8_t scratch_cap, main_legend_t* out);

// The Intl picker opens while this modifier is held on _ADDLANG1.
#define LATIN_PICKER_MOD MOD_MASK_CTRL

// The first-run tutorial's keyboard side, in tutorial_board.c. poly_keymap.c calls these
// from process_record_user() and housekeeping_task_user().
bool poly_tutorial_tour_passes(keyrecord_t* record);
bool poly_tutorial_record(keyrecord_t* record);
void poly_tutorial_forget_passes(void);
void poly_tutorial_skip_reset(void);
void poly_tutorial_skip_if_held(void);
void poly_tutorial_publish_active(void);
void poly_tutorial_push_sync(void);
void poly_tutorial_finish_if_done(void);
void poly_apply_draw_script(void);
// Arms the tutorial to start when Eden ends (display_sync.c). KC_EDEN calls it too.
void arm_tutorial_after_intro(void);

// The settings and utility keycodes, in custom_keys.c. process_record_user() calls it;
// true means the keycode was ours and is swallowed.
bool poly_custom_key_action(uint16_t keycode, keyrecord_t* record);

// Defined in key_render_helpers.c and used by poly_keymap.c and tutorial_board.c.
uint16_t poly_keycode_at(uint8_t layer, uint8_t row, uint8_t col);
uint16_t display_keycode_at(const poly_layer_t* lyr, uint8_t row, uint8_t col);
// The language whose legends the keycaps show: the active one, or en-US while a Korean
// keyboard types Latin letters itself (TYPING_LATIN).
poly_lang_t poly_legend_lang(void);
// `legend`, or the Chinese sign the key types instead while the keyboard makes Chinese.
const uint32_t* poly_sign_legend(const uint32_t* legend);
void     draw_legend_cx_cy(const uint32_t* text, int8_t y, int8_t cy_radius);
void     render_fw_confirm_key(bool accept);
bool     overlay_present(uint16_t keycode, uint8_t mods);
bool     key_overlay_present(uint8_t row, uint8_t col);   // v40: a physical key's own image

// Variant data, defined in each variant's keymaps/default/keymap.c.
extern const uint16_t keymaps[][MATRIX_ROWS][MATRIX_COLS];

// The firmware-update confirm prompt's key: the home-row index finger on both halves.
#if defined(KEYBOARD_polykybd_split42)
#    define FW_CONFIRM_ROW 1   // middle letter row (a s d f g)
#else
#    define FW_CONFIRM_ROW 2   // split72 home row (Fn a s d f g ')
#endif
#define FW_CONFIRM_COL 3

// The base-layer switch: drop every layer, then turn `layer` on. layer_clear() +
// layer_on(index) is deliberate, NOT default_layer_set(), which takes a BITMASK and
// so set the wrong base when handed an index (see KC_L0 ... KC_L4).
static inline void layer_reset_to(uint8_t layer) {
    layer_clear();
    layer_on(layer);
}

// Phases of housekeeping_task_user(), in housekeeping.c. Called in this order.
void macro_rec_sync_tick(void);
void fw_confirm_sync_tick(void);
void ltr559_housekeeping_tick(void);
void idle_fade_tick(void);
void master_state_sync_tick(void);

// Defined in poly_keymap.c (uni.h for process_unicodemap_poly()) and called from the
// key event path in record.c. macro_picker_keycode_at() is declared with the
// key_render_helpers.c block below.
bool     settings_more_hidden(uint16_t keycode);
bool     process_unicodemap_poly(uint16_t keycode, keyrecord_t* record);

// The key-matrix LEDs, in rgb.c (RGB_MATRIX_ENABLE builds only).
#ifdef RGB_MATRIX_ENABLE
void flash_rgb_tick(void);
void rgb_adjust_key_down(uint16_t keycode);
void rgb_adjust_key_up(void);
#endif

// Suspend and wake, in power.c. poly_set_awake_state(), suspend_wakeup_init_kb() and
// poly_prepare_for_flash() call it; true when it switched the overlays back on.
bool restore_suspended_overlays(poly_sync_t* local_state);

// Keycap render helpers in key_render_helpers.c that update_displays() and kdisp_idle()
// in poly_keymap.c call.
void     clear_displayed_slots(void);
void     render_macro_rec_cancel_key(void);
uint16_t macro_picker_keycode_at(uint8_t row, uint8_t col);
bool     render_idle_key(uint16_t keycode, led_t state, uint32_t seed);
void     draw_legend_cx(const uint32_t* text, int8_t y);

// The display sync, in display_sync.c. housekeeping_task_user() calls eden_idle_tick()
// and then housekeeping_display_tick(); keyboard_post_init_user() re-arms the boot
// layer resync. status_oled_level() is in poly_keymap.c.
#define FORCE_LAYER_RESYNC_TRIES 12
extern bool    g_force_layer_resync;
extern uint8_t g_force_resync_tries;
void    eden_idle_tick(void);
void    housekeeping_display_tick(void);
uint8_t status_oled_level(bool idle);

// Board init, in board_init.c. The boot layer resync flags and status_oled_level()
// above are shared with it too. The resident font table: fonts/gfx_used_fonts.h
// defines it, and only poly_keymap.c includes that header (a second include links
// every resident font twice).
extern const GFXfont* const RESIDENT_FONTS[];
extern const uint8_t        resident_font_count;   // RESIDENT_FONT_COUNT
