// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hid_com.h"
#include "lib/fw_update/hid_fw_up.h"
#include "keys_com/poly_macro.h"
#include "hid_fontpack.h"
#include "lib/fw_update/split_fw_up.h"
#include "lib/drivers/fw_staging.h"

#include QMK_KEYBOARD_H
#include "quantum.h"

#include "raw_hid.h"

#include "lib/system/state.h"
#include "features/anim/startup_anim.h"
#include "lib/split_link/side.h"
#include "dev/profiling/loop_profile.h"
#include "config.h"
#include "lib/split_link/split_sync.h"
#include "lib/split_link/bridge_helper.h"
#include "keys_com/matrix_helper.h"
#include "lib/display/fill_overlay.h"
#include "lang/lang_lut.h"
#include "base/com.h"
#include "base/overlay.h"
#include "base/hand_stamp.h"
#include "lib/drivers/hw_uid.h"
#include "base/glyph_place_op.h"   // cmd 30 placement op byte (protocol v26)
#include "base/host_unicode_mode.h"  // cmd 20 mode values, MacCompose (protocol v38)
#include "mac_compose.h"
#include "doom/doom_mode.h"   // Doom easter egg (inline no-ops unless POLYKYBD_DOOM)
#include "base/fontpack.h"
#include "base/icon_lib.h"   // cmd 42 fills (protocol v20)
#include "fonts/generated/fontpack_layout.h"  // FONTPACK_BUNDLE_COUNT, for the GET_ID size assert
#include "base/update.h"
#include "lib/system/poly_util.h"

#include <print.h>
#include "hal.h"
#ifndef USB_DRIVER
#    define USB_DRIVER USBD1   // usb_main.h's default; that header fails -Werror here
#endif
#include "usb_descriptor.h"  // RAW_IN_EPNUM
#include <transactions.h>
#include <dynamic_keymap.h>

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "keys_com/poly_keymap.h"
#include "keys_com/layer_names.h"
#include "lib/drivers/crash_record.h"
#include "lib/display/multicore_exec.h"   // core1_stall_report
#include "keys_com/poly_combos.h"      // cmd 48 runtime combos / tap dance (v33)
#include "keys_com/user_lang.h"        // cmd 51 user language slots (v41)
#include "keys_com/user_lang_type.h"   // cmd 51 op 10: how they type (v52)
#include "lib/system/boot_diag.h"        // boot_banner_on_host_probe
#include "lib/peripherals/ltr559_policy.h"    // poly_ltr559_drives_brightness
#include "features/modes/ai_mode.h"          // cmd 45 / 46 (protocol v31)
#include "features/anim/key_attention.h"   // cmd 47 (protocol v32)
#include "features/anim/screen_fx.h"       // cmd 52 (protocol v42)
#include "features/anim/host_tutorial.h"   // cmd 49 (protocol v35)
#include "keys_com/regional_flags.h"        // cmd 54 (protocol v50)


/*[[[cog
import cog
import os
from textwrap import wrap
import os, sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(cog.inFile)), "../../lang")))
import lang_table  # the YAML in lang/lut/, read like the old lang_lut.xlsx
# Shared cog constant for all language-list report generators below (mirrors the
# C RAW_EPSIZE macro = raw HID report size). Defined here, in the first cog block,
# so the per-command blocks chunk payloads against one value instead of each
# redefining it.
RAW_EPSIZE = 64
wb = lang_table.load_workbook()
sheet = wb['key_lut']

languages = []
lang_index = 0
lang_key = sheet["B1"].value
while lang_key:
    lang_key = lang_key.replace("-", "")
    languages.append(lang_key)
    lang_index = lang_index + 1
    lang_key = sheet.cell(row = 1, column = 2 + lang_index*4).value
]]]*/
//[[[end]]]

void invert_display(uint8_t r, uint8_t c, bool state);
bool key_has_display(uint8_t r, uint8_t c);
// Set on boot; cleared after the first GET_ID exchange so the host can detect
// a firmware restart even when it never lost the USB connection.
static bool s_fresh_boot = true;

void poly_mark_fresh_boot(void) {
    s_fresh_boot = true;
}


// Notifies RGB/LED matrix of key event for animation effects based on key press state.
void switch_events_poly(uint8_t row, uint8_t col, bool pressed) {
#if defined(LED_MATRIX_ENABLE)
    led_matrix_handle_key_event(row, col, pressed);
#endif
#if defined(RGB_MATRIX_ENABLE)
    rgb_matrix_handle_key_event(row, col, pressed);
#endif
}

// 'P', cmd, '.' (ACK) or '!' (NACK). Callers do the memset and raw_hid_send.
static inline void hid_reply(uint8_t *data, uint8_t cmd, bool ok) {
    data[0] = 'P';
    data[1] = cmd;
    data[2] = ok ? '.' : '!';
}

// Payload bytes present at &data[header]. Every host length is clamped through this
// (SECURITY: FW-3 / FW-5 / FW-7).
static inline uint16_t hid_payload_avail(uint8_t length, uint8_t header) {
    return length > header ? (uint16_t)(length - header) : 0;
}

// A reply before a deliberate reset waits until the host fetches it (71..103 ms on the
// rig); a reset before or during the transfer loses or cuts it. So wait until the
// endpoint is empty, at most this long.
#define RAW_HID_REPLY_BEFORE_RESET_MS 200
void raw_hid_send_before_reset(uint8_t *data, uint8_t length) {
    raw_hid_send(data, length);
    const uint32_t t0 = timer_read32();
    while (timer_elapsed32(t0) < RAW_HID_REPLY_BEFORE_RESET_MS) {
        osalSysLock();
        const bool sending = usbGetTransmitStatusI(&USB_DRIVER, RAW_IN_EPNUM);
        osalSysUnlock();
        if (!sending) return;
    }
}

// VIA's RGB matrix channel, ported from quantum/via.c (VIA_ENABLE is off). Report:
// data[0] id_custom_set_value / id_custom_get_value, data[1] the channel
// (id_qmk_rgb_matrix_channel, 3), data[2] the value id, data[3..] the value. Effect 0
// switches the matrix off. RAM only; value id 5 (ours, v57) stores the current lights,
// because VIA's id_custom_save is a PolyKybd command. The slave follows through
// SPLIT_TRANSPORT_MIRROR. Unknown ids: data[0] = id_unhandled (0xFF).
enum {
    POLY_VIA_RGB_MATRIX_CHANNEL    = 3,   // via.h id_qmk_rgb_matrix_channel
    POLY_VIA_RGB_MATRIX_BRIGHTNESS = 1,   // id_qmk_rgb_matrix_brightness
    POLY_VIA_RGB_MATRIX_EFFECT     = 2,   // id_qmk_rgb_matrix_effect
    POLY_VIA_RGB_MATRIX_SPEED      = 3,   // id_qmk_rgb_matrix_effect_speed
    POLY_VIA_RGB_MATRIX_COLOR      = 4,   // id_qmk_rgb_matrix_color
    POLY_VIA_RGB_MATRIX_SAVE       = 5,   // not VIA's: set only, enum poly_rgb_save
};

#if defined(RGB_MATRIX_ENABLE)
// QMK drops a colour or brightness change while the matrix is off, which it also is while
// the displays are dark. Switched on for the call only: no frame is drawn in between.
static void via_rgb_set_hsv(uint8_t h, uint8_t s, uint8_t v) {
    const bool was_on = rgb_matrix_is_enabled();
    if (!was_on) rgb_matrix_enable_noeeprom();
    rgb_matrix_sethsv_noeeprom(h, s, v);   // clamps v to RGB_MATRIX_MAXIMUM_BRIGHTNESS
    if (!was_on) rgb_matrix_disable_noeeprom();
}
#endif

static bool via_rgb_matrix_value(bool set, uint8_t *value_id_and_data) {
#if defined(RGB_MATRIX_ENABLE)
    uint8_t *value_data = &value_id_and_data[1];
    switch (value_id_and_data[0]) {
        case POLY_VIA_RGB_MATRIX_BRIGHTNESS:
            if (set) {
                // VIA's scale8(v, MAX): lib8tion's (v * (1 + MAX)) >> 8, written out.
                const uint8_t val = (uint8_t)(((uint16_t)value_data[0] * (RGB_MATRIX_MAXIMUM_BRIGHTNESS + 1)) >> 8);
                via_rgb_set_hsv(rgb_matrix_get_hue(), rgb_matrix_get_sat(), val);
            } else {
                // Rounded up, not VIA's floor, so a set of a value a get returned
                // restores the stored level exactly.
                uint16_t v = rgb_matrix_get_val();
                if (v > RGB_MATRIX_MAXIMUM_BRIGHTNESS) v = RGB_MATRIX_MAXIMUM_BRIGHTNESS;
                value_data[0] = (v * UINT8_MAX + RGB_MATRIX_MAXIMUM_BRIGHTNESS - 1) / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
            }
            return true;
        case POLY_VIA_RGB_MATRIX_EFFECT:
            if (set) {
                if (value_data[0] == 0) {
                    rgb_matrix_disable_noeeprom();
                } else {
                    rgb_matrix_enable_noeeprom();
                    rgb_matrix_mode_noeeprom(value_data[0]);   // clamped to the built effects
                }
            } else {
                value_data[0] = rgb_matrix_is_enabled() ? rgb_matrix_get_mode() : 0;
            }
            return true;
        case POLY_VIA_RGB_MATRIX_SPEED:
            if (set) {
                rgb_matrix_set_speed_noeeprom(value_data[0]);
            } else {
                value_data[0] = rgb_matrix_get_speed();
            }
            return true;
        case POLY_VIA_RGB_MATRIX_COLOR:
            if (set) {
                via_rgb_set_hsv(value_data[0], value_data[1], rgb_matrix_get_val());
            } else {
                value_data[0] = rgb_matrix_get_hue();
                value_data[1] = rgb_matrix_get_sat();
            }
            return true;
        case POLY_VIA_RGB_MATRIX_SAVE:
            return set && rgb_save_settings(value_data[0]);
        default:
            return false;
    }
#else
    (void)set;
    (void)value_id_and_data;
    return false;
#endif
}

// VIA's keyboard values (protocol v39), ported from quantum/via.c: uptime on
// id_get_keyboard_value (0x02), device indication on id_set_keyboard_value (0x03).
enum {
    POLY_VIA_UPTIME            = 0x01,   // via.h id_uptime
    POLY_VIA_SWITCH_MATRIX     = 0x03,   // via.h id_switch_matrix_state
    POLY_VIA_DEVICE_INDICATION = 0x05,   // via.h id_device_indication
};

bool legacy_command_kb(uint8_t *data, uint8_t length) {
    uint8_t *command_id   = &(data[0]);
    uint8_t *command_data = &(data[1]);
    uint8_t data_len = 0;

    switch(*command_id) {
        case id_get_keyboard_value: {
            // Uptime: this half's timer_read32(), ms since boot, big-endian in
            // data[2..5] (VIA's layout). Wraps after ~49.7 days.
            if (length >= 6 && command_data[0] == POLY_VIA_UPTIME) {
                const uint32_t value = timer_read32();
                command_data[1] = (value >> 24) & 0xFF;
                command_data[2] = (value >> 16) & 0xFF;
                command_data[3] = (value >> 8) & 0xFF;
                command_data[4] = value & 0xFF;
            } else if (length >= 32 && command_data[0] == POLY_VIA_SWITCH_MATRIX && debug_enable) {
                // Switch matrix (VIA's layout): data[2] the first row, then whole
                // rows in data[3..30], big-endian. SECURITY: a key logger, so only
                // with debug_enable (like cmd 14); otherwise unhandled.
                const uint8_t offset = command_data[1];
                const uint8_t bytes_per_row = (MATRIX_COLS + 7) / 8;
                const uint8_t rows = 28 / bytes_per_row;
                uint8_t i = 2;
                for (uint8_t row = 0; row < rows && row + offset < MATRIX_ROWS; row++) {
                    const matrix_row_t value = matrix_get_row(row + offset);
                    for (int8_t b = bytes_per_row - 1; b >= 0; b--) {
                        command_data[i++] = (value >> (8 * b)) & 0xFF;
                    }
                }
            } else {
                *command_id = id_unhandled;
            }
            raw_hid_send(data, length);
            return true;
        }
        case id_set_keyboard_value: {
            // Device indication: toggles the RGB matrix, RAM only (VIA sends it six
            // times).
            if (length >= 3 && command_data[0] == POLY_VIA_DEVICE_INDICATION) {
#if defined(RGB_MATRIX_ENABLE)
                rgb_matrix_toggle_noeeprom();
#endif
            } else {
                *command_id = id_unhandled;
            }
            raw_hid_send(data, length);
            return true;
        }
        case id_custom_set_value:
        case id_custom_get_value: {
            // A report too short for channel + value id + two value bytes is refused.
            const bool ok = length >= 5 && command_data[0] == POLY_VIA_RGB_MATRIX_CHANNEL
                            && via_rgb_matrix_value(*command_id == id_custom_set_value, &command_data[1]);
            if (!ok) {
                *command_id = id_unhandled;
            }
            raw_hid_send(data, length);
            return true;
        }
        case id_dynamic_keymap_reset:
            dynamic_keymap_reset_poly();
            data_len = 1;
            break;
        case id_dynamic_keymap_set_keycode:
            dynamic_keymap_set_keycode_poly(command_data[0], command_data[1], command_data[2], (command_data[3] << 8) | command_data[4]);
            data_len = 6;
            break;
        case id_dynamic_keymap_set_buffer: {
            uint16_t offset = (command_data[0] << 8) | command_data[1];
            uint16_t size   = command_data[2];
            // SECURITY (FW-5): clamp the host `size` to the report and write it back,
            // so the bridged report has the safe size too.
            uint16_t avail = hid_payload_avail(length, 4);
            if (size > avail) { size = avail; command_data[2] = (uint8_t)size; }
            uprintf("Set dynamic buffer offset: %u, size: %u\n", offset, size);
            dynamic_keymap_set_buffer_poly(offset, size, &command_data[3]);
            data_len = RAW_EPSIZE;
            break;
        }
        case id_dynamic_keymap_get_layer_count:
            command_data[0] = DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT;//dynamic_keymap_get_layer_count();
            uprintf("Get dynamic layer count: %u.\n", command_data[0]);
            raw_hid_send(data, length);
            return true;
        case id_dynamic_keymap_get_buffer: {
            uint16_t offset = (command_data[0] << 8) | command_data[1];
            uint16_t size   = command_data[2];
            // SECURITY (FW-3): clamp `size`; dynamic_keymap_get_buffer has no bound.
            uint16_t avail = hid_payload_avail(length, 4);
            if (size > avail) size = avail;
            uprintf("Get dynamic buffer offset: %u, size: %u\n", offset, size);
            dynamic_keymap_get_buffer(offset, size, &command_data[3]);
            raw_hid_send(data, length);
            return true;
        }
        default:
            return false;
    }
    // Slave did not ACK (link up): answer id_unhandled so the host can retry;
    // keymap_relay_tick() resends the stored keymap.
    if (!keymap_relay_report(data, data_len)) {
        *command_id = id_unhandled;
    }
    request_disp_refresh();
    raw_hid_send(data, length);
    return true;
}

/**
 * Apply a unicode input mode, optionally without the EEPROM write (QMK has no
 * noeeprom variant). Volatile: at Windows logon the host cannot yet tell "WinCompose
 * not installed" from "not started yet", and re-asserts later.
 */
_Static_assert(POLY_QMK_UNICODE_MACOS == UNICODE_MODE_MACOS, "host_unicode_mode.h is out of date");
_Static_assert(POLY_QMK_UNICODE_LINUX == UNICODE_MODE_LINUX, "host_unicode_mode.h is out of date");
_Static_assert(POLY_QMK_UNICODE_WINDOWS == UNICODE_MODE_WINDOWS, "host_unicode_mode.h is out of date");
_Static_assert(POLY_QMK_UNICODE_BSD == UNICODE_MODE_BSD, "host_unicode_mode.h is out of date");
_Static_assert(POLY_QMK_UNICODE_WINCOMPOSE == UNICODE_MODE_WINCOMPOSE, "host_unicode_mode.h is out of date");

// MacCompose (protocol v38): RAM only, master only (the master types).
static bool s_mac_compose = false;

void mac_compose_set(bool on) {
    s_mac_compose = on;
}

bool mac_compose_active(void) {
    return s_mac_compose;
}

// UNICODE_KEY_MAC (config.h): held while the hex digits are typed. Option, or F20 in
// MacCompose (the host posts the character). Above U+FFFF: a surrogate pair.
unsigned char poly_unicode_key_mac(void) {
    return s_mac_compose ? KC_F20 : KC_LEFT_ALT;
}

static void apply_unicode_mode(uint8_t mode, bool persist) {
    if (persist) {
        set_unicode_input_mode(mode);
        return;
    }
    unicode_config.input_mode = mode;
    unicode_input_mode_set_kb(mode);
}

// cmd 11's action, shared with cmd 33's v21 flags so a flagged mapping report
// does exactly what the separate prepare / enable report would have done.
static void overlay_flags_on(poly_sync_t *local_state, uint8_t new_flags) {
    local_state->overlay_flags = flag_on(local_state->overlay_flags, new_flags);
    apply_overlay_action_flags(new_flags);
    const bool needs_force_sync =
        (new_flags & OVERLAY_ACTION_FLAGS) || (new_flags & OVERLAY_SYNCED_STATE_FLAGS);
    if(needs_force_sync) {
        if(!sync_succeeded(send_to_bridge(USER_SYNC_POLY_DATA, (void *)local_state, sizeof(poly_sync_t), 10))) {
            // The action bits are cleared below and never re-sent; the enable-time
            // repair re-pushes the mapping.
            note_overlay_map_sync_lost();
            uprintf("Warning: overlay flags 0x%x did not reach the slave; repairing at enable.\n", new_flags);
        }
        if(new_flags & OVERLAY_ACTION_FLAGS) {
            local_state->overlay_flags &= ~OVERLAY_ACTION_FLAGS;
        }
        request_disp_refresh();
    }
    // End of the app switch: arm the slave mapping repair if a bridge dropped. It
    // sends from housekeeping (fill_overlay.h).
    if(new_flags & DISPLAY_OVERLAYS) {
        arm_overlay_map_repair();
    }
}

// Board name in GET_ID; a variant header may define it.
#ifndef POLY_KB_NAME
#    define POLY_KB_NAME "Split72"
#endif
#define POLY_GET_ID_STR "P\x06." POLY_KB_NAME " " FW_VERSION " P" STR(PROTOCOL_VERSION) " HW" STR(DEVICE_VER) " "
// GET_ID: one 64-byte report with the id string, then after its NUL ['V'][count]
// [u16 x count], ['G'][u16] and ['A'][u8].
// ⚠️ A block that does not fit is dropped; without 'V' the host re-flashes every
// bundle on each connect. sizeof() includes the string's NUL.
_Static_assert(sizeof(POLY_GET_ID_STR) + 2u + FONTPACK_BUNDLE_COUNT * 2u + 3u + 2u
                   <= HID_REPORT_SIZE,
               "the GET_ID reply no longer fits one report - see the block layout above");

// --- Command handlers, one per id, dispatched through s_hid_cmds below ---

// 16 and 18 open a sequence and fall through into 17 and 19.
static void hid_cmd_17(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state);
static void hid_cmd_19(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state);

static void hid_cmd_6(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) {
    const char * name = POLY_GET_ID_STR;
    { //id
    boot_banner_on_host_probe();
    memset(data, 0, length);
    size_t nlen = strlen(name);
    memcpy(data, name, nlen);
    if (s_fresh_boot) {
        data[2] = '*'; // host sees '*' instead of '.' -> firmware just booted
        s_fresh_boot = false;
    }
    // ['V'][count][u16 LE version x count] in bundle order, after the NUL. The host
    // flashes bundles whose version is behind.
    uint8_t bcount = fontpack_bundle_count();
    size_t  off    = nlen + 1;   // skip the NUL
    if (off + 2u + (size_t)bcount * 2u <= length) {
        data[off++] = 'V';
        data[off++] = bcount;
        for (uint8_t b = 0; b < bcount; ++b) {
            // Both halves since v20 (fw_up_combined_bundle_version): a half
            // that missed a flash reads as behind, so the host flashes it again.
            uint16_t v = fw_up_reported_bundle_version(b);
            data[off++] = (uint8_t)(v & 0xFF);
            data[off++] = (uint8_t)(v >> 8);
        }
    }
    // ['G'][u16 LE state generation] (poly_state_touch(); docs/protocol/
    // protocol-history.md, "Telling the host something changed ON THE BOARD").
    // ⚠️ After 'V', never before: the host expects 'V' at exactly nul + 1.
    // Emitted only if it fits.
    const uint16_t gen = poly_state_generation();
    if (off + 3u <= length) {
        data[off++] = 'G';
        data[off++] = (uint8_t)(gen & 0xFFu);
        data[off++] = (uint8_t)(gen >> 8);
    }
    // ['A'][u8]: POLY_ANIM_NONE, POLY_ANIM_INTRO or POLY_ANIM_IDLE. The host holds its
    // connect-time font-pack flash while it is not NONE.
    if (off + 2u <= length) {
        data[off++] = 'A';
        data[off++] = !startup_anim_active() ? POLY_ANIM_NONE
                    : startup_anim_is_loop() ? POLY_ANIM_IDLE : POLY_ANIM_INTRO;
    }
    raw_hid_send(data, length);
    return;
}
}

// The 4-character code ("enUS") per language, indexed by enum lang * 4. One string
// literal: char[N][4] entries drop the NUL, which GCC 15 rejects.
static const char k_lang_codes[] =
    /*[[[cog
    for lang in languages:
        cog.outl(f'"{lang}"')
    ]]]*/
    "enUS"
    "deDE"
    "frFR"
    "esES"
    "ptPT"
    "itIT"
    "trTR"
    "koKR"
    "jaJP"
    "arSA"
    "elGR"
    "ukUA"
    "ruRU"
    "beBY"
    "kkKZ"
    "bgBG"
    "plPL"
    "roRO"
    "zhCN"
    "nlNL"
    "heIL"
    "svSE"
    "fiFI"
    "nnNO"
    "daDK"
    "huHU"
    "csCZ"
    "hrHR"
    "skSK"
    "ltLT"
    "lvLV"
    "etEE"
    "ptBR"
    "srRS"
    "mkMK"
    "faIR"
    "hiIN"
    "mrIN"
    "neNP"
    "mnMN"
    "urPK"
    "enGB"
    "esMX"
    "deCH"
    "frBE"
    "frCA"
    "thTH"
    "bnIN"
    "teIN"
    "taIN"
    "zhTW"
    "kaGE"
    "hyAM"
    "idID"
    "azAZ"
    "isIS"
    "viVN"
    "zhHK"
    "enAU"
    "enNZ"
    "miNZ"
    "smWS"
    "fjFJ"
    "tlPH"
    "hwUS"
    "enZA"
    "afZA"
    "arEG"
    "swKE"
    "amET"
    "yoNG"
    "enNG"
    "arMA"
    "arIQ"
    "kuIQ"
    "msMY"
    "uzUZ"
    "enCA"
    "esAR"
    "enPG"
    "tyPF"
    "esCO"
    "esPE"
    "esVE"
    "esCL"
    "esEC"
    "esGT"
    "esDO"
    "esBO"
    "esPY"
    "esCR"
    "esSV"
    "esHN"
    "esPA"
    "esUY"
    "esNI"
    "deAT"
    "nlBE"
    "caES"
    "enIE"
    "bsBA"
    "frCH"
    "slSI"
    "foFO"
    "arAE"
    "arSY"
    "arJO"
    "arLB"
    "arYE"
    "arKW"
    "arOM"
    "arPS"
    "arQA"
    "arBH"
    "arDZ"
    "arSD"
    "arTN"
    "arLY"
    "frCD"
    "frCI"
    "frCM"
    "frSN"
    "frMG"
    "enGH"
    "enUG"
    "enZM"
    "swTZ"
    "ptAO"
    "ptMZ"
    "bnBD"
    "enIN"
    "enPK"
    "enPH"
    "enSG"
    "enLK"
    "kyKG"
    "tgTJ"
    "enGU"
    "enSB"
    "enVU"
    "enFM"
    "frNC"
    "toTO"
    "euES"
    "glES"
    "rmCH"
    "cyGB"
    "gaIE"
    "mtMT"
    "lbLU"
    "seNO"
    "gnPY"
    "quPE"
    "ayBO"
    "nvUS"
    "nhMX"
    "psAF"
    "iuCA"
    "crCA"
    "ckUS"
    "jaUS"
    "sqAL"
    "brFR"
    "roMD"
    "nbNO"
    "tkTM"
    "ttRU"
    "baRU"
    "kuTR"
    "haNG"
    "igNG"
    "zuZA"
    "xhZA"
    "soSO"
    "woSN"
    "rwRW"
    "jvID"
    "suID"
    "guIN"
    "paIN"
    "asIN"
    "tiER"
    "tiET"
    "sdPK"
    "ugCN"
    "ksIN"
    "yiIL"
    "knIN"
    "mlIN"
    "orIN"
    "siLK"
    "kmKH"
    "loLA"
    "myMM"
    "boCN"
    "dzBT"
    "dvMV"
    "zgMA"
    "nqGN"
    "klGL"
    "gdGB"
    "seSE"
    "seFI"
    "akGH"
    "eeGH"
    "ffGH"
    "kiKE"
    "tnBW"
    "bmML"
    "kbDZ"
    "omET"
    "mgMG"
    "nyMW"
    "snZW"
    "rnBI"
    "stLS"
    "lgUG"
    "lnCD"
    "tpPG"
    "biVU"
    "chGU"
    "mhMH"
    "rrCK"
    "cgME"
    "ocFR"
    "dsDE"
    "cbPL"
    "szPL"
    "atES"
    "fuIT"
    "sxIT"
    "ctUA"
    "cvRU"
    "osRU"
    "fyNL"
    "coFR"
    "scIT"
    "waBE"
    "kwGB"
    "gvIM"
    "pzPL"
    "rlRS"
    "tfTR"
    "bpBG"
    "gpGR"
    "ilCA"
    "utSY"
    "opIR"
    "fkSE"
    "gtUA"
    "ogIE"
    "mnCN"
    "jwID"
    "ffGN"
    "ucUZ"
    "sySY"
    "olIN"
    "faAF"
    "ykRU"
    "acAZ"
    "ozUS"
    "mmIN"
    "mjMY"
    "bcBA"
    "nsZA"
    "ljSE"
    "ajSE"
    "njFI"
    "tjFI"
    "saIN"
    "kqIN"
    "bxIN"
    "dgIN"
    "mqIN"
    "kvRU"
    "maRU"
    "xlRU"
    "umRU"
    "ihRU"
    "abGE"
    "azIR"
    "htHT"
    "cwUS"
    "ciUS"
    "muUS"
    "apUS"
    "npUS"
    "lsUS"
    "mcCA"
    "pqCA"
    "jhIN"
    "jkIN"
    "sdIN"
    "mbIN"
    "gzMD"
    "ryRS"
    "zmLT"
    "eoXW"
    "pjSE"
    "ujSE"
    "djRU"
    "uzAF"
    "mwMM"
    "rhMM"
    //[[[end]]]
    ;
_Static_assert(sizeof(k_lang_codes) == NUM_LANG * 4u + 1u,
               "k_lang_codes must have one 4-character entry per enum lang value");

// The language set (lang/lang_sets.json): which list of built-in languages the board
// has, as a number the host can look up, and a CRC32 of the codes above back to back,
// so a host does not trust a number whose list differs (a fork, a test build). cmd 53
// (protocol v46) reports both. cog fails here when key_lut and the sets differ: add a
// new set with the new languages.
/*[[[cog
import lang_sets
_ver, _crc = lang_sets.check(languages)
cog.outl(f"#define LANG_SET_VERSION {_ver}u")
cog.outl(f"#define LANG_SET_CRC32   0x{_crc:08x}u")
]]]*/
#define LANG_SET_VERSION 15u
#define LANG_SET_CRC32   0x97457efau
//[[[end]]]

// The language tag of each built-in language (protocol v47), 9 bytes each, indexed by
// enum lang * 9: language (ISO 639, 3 bytes), script (ISO 15924, 4 bytes), country
// (ISO 3166, 2 bytes), NUL-padded. A subset of BCP 47 ("de-DE", "haw-US"), so codes
// with three letters fit where k_lang_codes holds a private 2-letter stand-in.
// LANG_SET_TAG_CRC32 is the CRC32 of these records back to back (lang_sets.tag_crc32).
#define LANG_TAG_BYTES 9u
/*[[[cog
_tags = lang_sets.tags_of()
assert len(_tags) == len(languages)
cog.outl("static const char k_lang_tags[] =")
for _t in _tags:
    _r = lang_sets.tag_record(_t)
    cog.outl('    "' + "".join(chr(b) if b else "\\0" for b in _r) + '"  // ' + _t)
cog.outl("    ;")
cog.outl(f"#define LANG_SET_TAG_CRC32 0x{lang_sets.tag_crc32(_tags):08x}u")
]]]*/
static const char k_lang_tags[] =
    "en\0\0\0\0\0US"  // en-US
    "de\0\0\0\0\0DE"  // de-DE
    "fr\0\0\0\0\0FR"  // fr-FR
    "es\0\0\0\0\0ES"  // es-ES
    "pt\0\0\0\0\0PT"  // pt-PT
    "it\0\0\0\0\0IT"  // it-IT
    "tr\0\0\0\0\0TR"  // tr-TR
    "ko\0\0\0\0\0KR"  // ko-KR
    "ja\0\0\0\0\0JP"  // ja-JP
    "ar\0\0\0\0\0SA"  // ar-SA
    "el\0\0\0\0\0GR"  // el-GR
    "uk\0\0\0\0\0UA"  // uk-UA
    "ru\0\0\0\0\0RU"  // ru-RU
    "be\0\0\0\0\0BY"  // be-BY
    "kk\0\0\0\0\0KZ"  // kk-KZ
    "bg\0\0\0\0\0BG"  // bg-BG
    "pl\0\0\0\0\0PL"  // pl-PL
    "ro\0\0\0\0\0RO"  // ro-RO
    "zh\0\0\0\0\0CN"  // zh-CN
    "nl\0\0\0\0\0NL"  // nl-NL
    "he\0\0\0\0\0IL"  // he-IL
    "sv\0\0\0\0\0SE"  // sv-SE
    "fi\0\0\0\0\0FI"  // fi-FI
    "nn\0\0\0\0\0NO"  // nn-NO
    "da\0\0\0\0\0DK"  // da-DK
    "hu\0\0\0\0\0HU"  // hu-HU
    "cs\0\0\0\0\0CZ"  // cs-CZ
    "hr\0\0\0\0\0HR"  // hr-HR
    "sk\0\0\0\0\0SK"  // sk-SK
    "lt\0\0\0\0\0LT"  // lt-LT
    "lv\0\0\0\0\0LV"  // lv-LV
    "et\0\0\0\0\0EE"  // et-EE
    "pt\0\0\0\0\0BR"  // pt-BR
    "sr\0\0\0\0\0RS"  // sr-RS
    "mk\0\0\0\0\0MK"  // mk-MK
    "fa\0\0\0\0\0IR"  // fa-IR
    "hi\0\0\0\0\0IN"  // hi-IN
    "mr\0\0\0\0\0IN"  // mr-IN
    "ne\0\0\0\0\0NP"  // ne-NP
    "mn\0\0\0\0\0MN"  // mn-MN
    "ur\0\0\0\0\0PK"  // ur-PK
    "en\0\0\0\0\0GB"  // en-GB
    "es\0\0\0\0\0MX"  // es-MX
    "de\0\0\0\0\0CH"  // de-CH
    "fr\0\0\0\0\0BE"  // fr-BE
    "fr\0\0\0\0\0CA"  // fr-CA
    "th\0\0\0\0\0TH"  // th-TH
    "bn\0\0\0\0\0IN"  // bn-IN
    "te\0\0\0\0\0IN"  // te-IN
    "ta\0\0\0\0\0IN"  // ta-IN
    "zh\0\0\0\0\0TW"  // zh-TW
    "ka\0\0\0\0\0GE"  // ka-GE
    "hy\0\0\0\0\0AM"  // hy-AM
    "id\0\0\0\0\0ID"  // id-ID
    "az\0\0\0\0\0AZ"  // az-AZ
    "is\0\0\0\0\0IS"  // is-IS
    "vi\0\0\0\0\0VN"  // vi-VN
    "zh\0\0\0\0\0HK"  // zh-HK
    "en\0\0\0\0\0AU"  // en-AU
    "en\0\0\0\0\0NZ"  // en-NZ
    "mi\0\0\0\0\0NZ"  // mi-NZ
    "sm\0\0\0\0\0WS"  // sm-WS
    "fj\0\0\0\0\0FJ"  // fj-FJ
    "tl\0\0\0\0\0PH"  // tl-PH
    "haw\0\0\0\0US"  // haw-US
    "en\0\0\0\0\0ZA"  // en-ZA
    "af\0\0\0\0\0ZA"  // af-ZA
    "ar\0\0\0\0\0EG"  // ar-EG
    "sw\0\0\0\0\0KE"  // sw-KE
    "am\0\0\0\0\0ET"  // am-ET
    "yo\0\0\0\0\0NG"  // yo-NG
    "en\0\0\0\0\0NG"  // en-NG
    "ar\0\0\0\0\0MA"  // ar-MA
    "ar\0\0\0\0\0IQ"  // ar-IQ
    "ku\0\0\0\0\0IQ"  // ku-IQ
    "ms\0\0\0\0\0MY"  // ms-MY
    "uz\0\0\0\0\0UZ"  // uz-UZ
    "en\0\0\0\0\0CA"  // en-CA
    "es\0\0\0\0\0AR"  // es-AR
    "en\0\0\0\0\0PG"  // en-PG
    "ty\0\0\0\0\0PF"  // ty-PF
    "es\0\0\0\0\0CO"  // es-CO
    "es\0\0\0\0\0PE"  // es-PE
    "es\0\0\0\0\0VE"  // es-VE
    "es\0\0\0\0\0CL"  // es-CL
    "es\0\0\0\0\0EC"  // es-EC
    "es\0\0\0\0\0GT"  // es-GT
    "es\0\0\0\0\0DO"  // es-DO
    "es\0\0\0\0\0BO"  // es-BO
    "es\0\0\0\0\0PY"  // es-PY
    "es\0\0\0\0\0CR"  // es-CR
    "es\0\0\0\0\0SV"  // es-SV
    "es\0\0\0\0\0HN"  // es-HN
    "es\0\0\0\0\0PA"  // es-PA
    "es\0\0\0\0\0UY"  // es-UY
    "es\0\0\0\0\0NI"  // es-NI
    "de\0\0\0\0\0AT"  // de-AT
    "nl\0\0\0\0\0BE"  // nl-BE
    "ca\0\0\0\0\0ES"  // ca-ES
    "en\0\0\0\0\0IE"  // en-IE
    "bs\0\0\0\0\0BA"  // bs-BA
    "fr\0\0\0\0\0CH"  // fr-CH
    "sl\0\0\0\0\0SI"  // sl-SI
    "fo\0\0\0\0\0FO"  // fo-FO
    "ar\0\0\0\0\0AE"  // ar-AE
    "ar\0\0\0\0\0SY"  // ar-SY
    "ar\0\0\0\0\0JO"  // ar-JO
    "ar\0\0\0\0\0LB"  // ar-LB
    "ar\0\0\0\0\0YE"  // ar-YE
    "ar\0\0\0\0\0KW"  // ar-KW
    "ar\0\0\0\0\0OM"  // ar-OM
    "ar\0\0\0\0\0PS"  // ar-PS
    "ar\0\0\0\0\0QA"  // ar-QA
    "ar\0\0\0\0\0BH"  // ar-BH
    "ar\0\0\0\0\0DZ"  // ar-DZ
    "ar\0\0\0\0\0SD"  // ar-SD
    "ar\0\0\0\0\0TN"  // ar-TN
    "ar\0\0\0\0\0LY"  // ar-LY
    "fr\0\0\0\0\0CD"  // fr-CD
    "fr\0\0\0\0\0CI"  // fr-CI
    "fr\0\0\0\0\0CM"  // fr-CM
    "fr\0\0\0\0\0SN"  // fr-SN
    "fr\0\0\0\0\0MG"  // fr-MG
    "en\0\0\0\0\0GH"  // en-GH
    "en\0\0\0\0\0UG"  // en-UG
    "en\0\0\0\0\0ZM"  // en-ZM
    "sw\0\0\0\0\0TZ"  // sw-TZ
    "pt\0\0\0\0\0AO"  // pt-AO
    "pt\0\0\0\0\0MZ"  // pt-MZ
    "bn\0\0\0\0\0BD"  // bn-BD
    "en\0\0\0\0\0IN"  // en-IN
    "en\0\0\0\0\0PK"  // en-PK
    "en\0\0\0\0\0PH"  // en-PH
    "en\0\0\0\0\0SG"  // en-SG
    "en\0\0\0\0\0LK"  // en-LK
    "ky\0\0\0\0\0KG"  // ky-KG
    "tg\0\0\0\0\0TJ"  // tg-TJ
    "en\0\0\0\0\0GU"  // en-GU
    "en\0\0\0\0\0SB"  // en-SB
    "en\0\0\0\0\0VU"  // en-VU
    "en\0\0\0\0\0FM"  // en-FM
    "fr\0\0\0\0\0NC"  // fr-NC
    "to\0\0\0\0\0TO"  // to-TO
    "eu\0\0\0\0\0ES"  // eu-ES
    "gl\0\0\0\0\0ES"  // gl-ES
    "rm\0\0\0\0\0CH"  // rm-CH
    "cy\0\0\0\0\0GB"  // cy-GB
    "ga\0\0\0\0\0IE"  // ga-IE
    "mt\0\0\0\0\0MT"  // mt-MT
    "lb\0\0\0\0\0LU"  // lb-LU
    "se\0\0\0\0\0NO"  // se-NO
    "gn\0\0\0\0\0PY"  // gn-PY
    "qu\0\0\0\0\0PE"  // qu-PE
    "ay\0\0\0\0\0BO"  // ay-BO
    "nv\0\0\0\0\0US"  // nv-US
    "nah\0\0\0\0MX"  // nah-MX
    "ps\0\0\0\0\0AF"  // ps-AF
    "iu\0\0\0\0\0CA"  // iu-CA
    "cr\0\0\0\0\0CA"  // cr-CA
    "chr\0\0\0\0US"  // chr-US
    "ja\0\0\0\0\0US"  // ja-US
    "sq\0\0\0\0\0AL"  // sq-AL
    "br\0\0\0\0\0FR"  // br-FR
    "ro\0\0\0\0\0MD"  // ro-MD
    "nb\0\0\0\0\0NO"  // nb-NO
    "tk\0\0\0\0\0TM"  // tk-TM
    "tt\0\0\0\0\0RU"  // tt-RU
    "ba\0\0\0\0\0RU"  // ba-RU
    "ku\0\0\0\0\0TR"  // ku-TR
    "ha\0\0\0\0\0NG"  // ha-NG
    "ig\0\0\0\0\0NG"  // ig-NG
    "zu\0\0\0\0\0ZA"  // zu-ZA
    "xh\0\0\0\0\0ZA"  // xh-ZA
    "so\0\0\0\0\0SO"  // so-SO
    "wo\0\0\0\0\0SN"  // wo-SN
    "rw\0\0\0\0\0RW"  // rw-RW
    "jv\0\0\0\0\0ID"  // jv-ID
    "su\0\0\0\0\0ID"  // su-ID
    "gu\0\0\0\0\0IN"  // gu-IN
    "pa\0\0\0\0\0IN"  // pa-IN
    "as\0\0\0\0\0IN"  // as-IN
    "ti\0\0\0\0\0ER"  // ti-ER
    "ti\0\0\0\0\0ET"  // ti-ET
    "sd\0\0\0\0\0PK"  // sd-PK
    "ug\0\0\0\0\0CN"  // ug-CN
    "ks\0\0\0\0\0IN"  // ks-IN
    "yi\0\0\0\0\0IL"  // yi-IL
    "kn\0\0\0\0\0IN"  // kn-IN
    "ml\0\0\0\0\0IN"  // ml-IN
    "or\0\0\0\0\0IN"  // or-IN
    "si\0\0\0\0\0LK"  // si-LK
    "km\0\0\0\0\0KH"  // km-KH
    "lo\0\0\0\0\0LA"  // lo-LA
    "my\0\0\0\0\0MM"  // my-MM
    "bo\0\0\0\0\0CN"  // bo-CN
    "dz\0\0\0\0\0BT"  // dz-BT
    "dv\0\0\0\0\0MV"  // dv-MV
    "zgh\0\0\0\0MA"  // zgh-MA
    "nqo\0\0\0\0GN"  // nqo-GN
    "kl\0\0\0\0\0GL"  // kl-GL
    "gd\0\0\0\0\0GB"  // gd-GB
    "se\0\0\0\0\0SE"  // se-SE
    "se\0\0\0\0\0FI"  // se-FI
    "ak\0\0\0\0\0GH"  // ak-GH
    "ee\0\0\0\0\0GH"  // ee-GH
    "ff\0\0\0\0\0GH"  // ff-GH
    "ki\0\0\0\0\0KE"  // ki-KE
    "tn\0\0\0\0\0BW"  // tn-BW
    "bm\0\0\0\0\0ML"  // bm-ML
    "kab\0\0\0\0DZ"  // kab-DZ
    "om\0\0\0\0\0ET"  // om-ET
    "mg\0\0\0\0\0MG"  // mg-MG
    "ny\0\0\0\0\0MW"  // ny-MW
    "sn\0\0\0\0\0ZW"  // sn-ZW
    "rn\0\0\0\0\0BI"  // rn-BI
    "st\0\0\0\0\0LS"  // st-LS
    "lg\0\0\0\0\0UG"  // lg-UG
    "ln\0\0\0\0\0CD"  // ln-CD
    "tpi\0\0\0\0PG"  // tpi-PG
    "bi\0\0\0\0\0VU"  // bi-VU
    "ch\0\0\0\0\0GU"  // ch-GU
    "mh\0\0\0\0\0MH"  // mh-MH
    "rar\0\0\0\0CK"  // rar-CK
    "cnr\0\0\0\0ME"  // cnr-ME
    "oc\0\0\0\0\0FR"  // oc-FR
    "dsb\0\0\0\0DE"  // dsb-DE
    "csb\0\0\0\0PL"  // csb-PL
    "szl\0\0\0\0PL"  // szl-PL
    "ast\0\0\0\0ES"  // ast-ES
    "fur\0\0\0\0IT"  // fur-IT
    "scn\0\0\0\0IT"  // scn-IT
    "crh\0\0\0\0UA"  // crh-UA
    "cv\0\0\0\0\0RU"  // cv-RU
    "os\0\0\0\0\0RU"  // os-RU
    "fy\0\0\0\0\0NL"  // fy-NL
    "co\0\0\0\0\0FR"  // co-FR
    "sc\0\0\0\0\0IT"  // sc-IT
    "wa\0\0\0\0\0BE"  // wa-BE
    "kw\0\0\0\0\0GB"  // kw-GB
    "gv\0\0\0\0\0IM"  // gv-IM
    "pol\0\0\0\0PL"  // pol-PL
    "sr\0LatnRS"  // sr-Latn-RS
    "tr\0FkeyTR"  // tr-Fkey-TR
    "bg\0PhonBG"  // bg-Phon-BG
    "el\0PolyGR"  // el-Poly-GR
    "iu\0LatnCA"  // iu-Latn-CA
    "uga\0\0\0\0SY"  // uga-SY
    "peo\0\0\0\0IR"  // peo-IR
    "gem\0\0\0\0SE"  // gem-SE
    "got\0\0\0\0UA"  // got-UA
    "sga\0\0\0\0IE"  // sga-IE
    "mn\0MongCN"  // mn-Mong-CN
    "jv\0JavaID"  // jv-Java-ID
    "ff\0AdlmGN"  // ff-Adlm-GN
    "uz\0CyrlUZ"  // uz-Cyrl-UZ
    "syr\0\0\0\0SY"  // syr-SY
    "sat\0\0\0\0IN"  // sat-IN
    "fa\0\0\0\0\0AF"  // fa-AF
    "sah\0\0\0\0RU"  // sah-RU
    "az\0CyrlAZ"  // az-Cyrl-AZ
    "osa\0\0\0\0US"  // osa-US
    "mniMteiIN"  // mni-Mtei-IN
    "ms\0ArabMY"  // ms-Arab-MY
    "bs\0CyrlBA"  // bs-Cyrl-BA
    "nso\0\0\0\0ZA"  // nso-ZA
    "smj\0\0\0\0SE"  // smj-SE
    "sma\0\0\0\0SE"  // sma-SE
    "smn\0\0\0\0FI"  // smn-FI
    "sms\0\0\0\0FI"  // sms-FI
    "sa\0\0\0\0\0IN"  // sa-IN
    "kok\0\0\0\0IN"  // kok-IN
    "brx\0\0\0\0IN"  // brx-IN
    "doi\0\0\0\0IN"  // doi-IN
    "mai\0\0\0\0IN"  // mai-IN
    "kv\0\0\0\0\0RU"  // kv-RU
    "chm\0\0\0\0RU"  // chm-RU
    "xal\0\0\0\0RU"  // xal-RU
    "udm\0\0\0\0RU"  // udm-RU
    "inh\0\0\0\0RU"  // inh-RU
    "ab\0\0\0\0\0GE"  // ab-GE
    "az\0ArabIR"  // az-Arab-IR
    "ht\0\0\0\0\0HT"  // ht-HT
    "cho\0\0\0\0US"  // cho-US
    "cic\0\0\0\0US"  // cic-US
    "mus\0\0\0\0US"  // mus-US
    "apw\0\0\0\0US"  // apw-US
    "nez\0\0\0\0US"  // nez-US
    "lut\0\0\0\0US"  // lut-US
    "mic\0\0\0\0CA"  // mic-CA
    "pqm\0\0\0\0CA"  // pqm-CA
    "satDevaIN"  // sat-Deva-IN
    "ks\0DevaIN"  // ks-Deva-IN
    "sd\0DevaIN"  // sd-Deva-IN
    "mniBengIN"  // mni-Beng-IN
    "gag\0\0\0\0MD"  // gag-MD
    "rsk\0\0\0\0RS"  // rsk-RS
    "sgs\0\0\0\0LT"  // sgs-LT
    "eo\0\0\0\0\0XW"  // eo-XW
    "sje\0\0\0\0SE"  // sje-SE
    "sju\0\0\0\0SE"  // sju-SE
    "sjd\0\0\0\0RU"  // sjd-RU
    "uz\0ArabAF"  // uz-Arab-AF
    "mnw\0\0\0\0MM"  // mnw-MM
    "rhg\0\0\0\0MM"  // rhg-MM
    ;
#define LANG_SET_TAG_CRC32 0xcee028b3u
//[[[end]]]
_Static_assert(sizeof(k_lang_tags) == NUM_LANG * LANG_TAG_BYTES + 1u,
               "k_lang_tags must have one 9-byte entry per enum lang value");

static void hid_cmd_7(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //lang
    memset(data, 0, length);
    // poly_reported_lang(), not local_state->lang: the host switches the OS
    // layout to this answer, and the tutorial may be previewing another one.
    const poly_lang_t lang = poly_reported_lang();
    char slot_code[4];
    if (lang < NUM_LANG) {
        memcpy(data, "P\x07.", 3);
        memcpy(data + 3, &k_lang_codes[lang * 4u], 4);
    } else if (user_lang_code(lang, slot_code)) {   // a user slot (cmd 51)
        memcpy(data, "P\x07.", 3);
        memcpy(data + 3, slot_code, 4);
    } else {
        hid_reply(data, 0x07, false);
    }
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_8(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { // GET_LANG_LIST (legacy ASCII list) — RETIRED in protocol v2.
    // Replaced by cmd 27: NACK, so an old host fails clearly.
    memset(data, 0, length);
    hid_reply(data, 0x08, false);
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_9(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //change language
    {
        uint8_t* start = &data[HID_DATA_IDX];
        uint32_t decoded = LANG_TO_UI32_ARR(start);
        poly_lang_t new_lang = local_state->lang;
        bool matched = true;

        // A user slot first: one that overrides a built-in has the built-in's code.
        const poly_lang_t slot_lang = user_lang_find_code(decoded);
        if (slot_lang != LANG_NONE) {
            new_lang = slot_lang;
        } else {
            matched = false;
            for(poly_lang_t idx=0;idx<NUM_LANG;++idx) {
                if(decode_lang(idx)==decoded) {
                    new_lang = idx;
                    matched = true;
                    break;
                }
            }
        }

        memset(data, 0, length);
        // A code with no language (or a slot being uploaded) is refused.
        if(matched && (new_lang<NUM_LANG || user_lang_filled(new_lang))) {
            user_lang_selected();
            poly_set_host_lang(new_lang);
            uprintf("Setting lang to %u.\n", new_lang);
            request_disp_refresh();
            update_performed();
            hid_reply(data, 0x09, true);
        } else {
            uprintf("Invalid language index %u.\n", new_lang);
            hid_reply(data, 0x09, false);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_10(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //receive overlay
    {
        reset_fragment_context();
        // Modifier (low nibble) and segment (high nibble) share one byte, so the
        // 60-byte segment fits: 2 + keycode + packed + 60 = 64.
        uint8_t packed  = data[HID_DATA_IDX+1];
        uint8_t segment = packed >> 4;
        set_fragment_context_key(data[HID_DATA_IDX], packed & 0x0F);
        if(get_fragment_context()->keycode>=KC_A && get_fragment_context()->keycode<=KC_RIGHT_GUI && segment<NUM_SEGMENTS_PER_OVERLAY) {
            fill_overlay_buffer(segment, &data[HID_DATA_IDX+2]);
            if(segment==NUM_SEGMENTS_PER_OVERLAY-1) {
                // Not update_performed(): an upload is not user activity
                // (base/update.h).
                request_disp_refresh();
            }
        }
    }
    return;
}

static void hid_cmd_11(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //overlays flags on
    {
        const uint8_t new_flags = data[HID_DATA_IDX];
        overlay_flags_on(local_state, new_flags);
        memset(data, 0, length);
        hid_reply(data, 0x0b, true);
        if (debug_enable) {
            uprintf("Overlay flags 0x%x set.\n", new_flags);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_12(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //overlays flags off
    {
        uint8_t flags_to_clear = data[HID_DATA_IDX];
        uint8_t old_flags = local_state->overlay_flags;
        local_state->overlay_flags = flag_off(old_flags, flags_to_clear);
        if (flags_to_clear & DISPLAY_OVERLAYS) {
            // Also when the board is suspended: the wake must not turn back on
            // overlays the host switched off in the meantime.
            poly_forget_suspended_overlays();
        }
        // Sync and re-render only on a real set->clear of a synced bit: a host may
        // re-assert "overlays off" on every window poll.
        if(old_flags & flags_to_clear & OVERLAY_SYNCED_STATE_FLAGS) {
            send_to_bridge(USER_SYNC_POLY_DATA, (void *)local_state, sizeof(poly_sync_t), 10);
            request_disp_refresh();
        }
        memset(data, 0, length);
        hid_reply(data, 0x0c, true);
        uprintf("Overlay flags 0x%x cleared.\n", flags_to_clear);
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_13(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //set brightness
    if ( data[HID_DATA_IDX] <= FULL_BRIGHT) {
        // data[HID_DATA_IDX]   = brightness level (0..FULL_BRIGHT)
        // data[HID_DATA_IDX+1] = flags (0 = plain stored set)
        uint8_t br_flags = data[HID_DATA_IDX + 1];
        if (br_flags & BR_FLAG_AUTO_OFF) {
            // Leave host-auto; revert to the persisted manual value.
            // The level byte is ignored on an AUTO_OFF message.
            set_brightness_auto_mode(false);
        } else if (br_flags & BR_FLAG_VOLATILE) {
            if (br_flags & BR_FLAG_AUTO_ON) {
                set_brightness_auto_mode(true);
            }
            // Daylight update: auto mode only, not stored. Dropped while the light
            // sensor drives the brightness (it would flicker until the next tick).
            if (!poly_ltr559_drives_brightness()) {
                set_auto_brightness_value(data[HID_DATA_IDX]);
            }
        } else if (br_flags & BR_FLAG_AUTO_ON) {
            // Engage auto mode without turning this packet into a
            // persisted manual write (which would clear auto again).
            set_brightness_auto_mode(true);
        } else {
            // Explicit set (host slider / polyctl): persists and
            // leaves auto mode, exactly like a keyboard key.
            set_user_brightness(data[HID_DATA_IDX]);
        }
        memset(data, 0, length);
        hid_reply(data, 0x0d, true);
        uprintf("Set brightness to: %u (flags 0x%x, auto %u).\n",
                local_state->contrast, br_flags, get_brightness_auto_mode());
    } else {
        uprintf("Refused to set brightness to: %u.\n", data[HID_DATA_IDX]);
        memset(data, 0, length);
        hid_reply(data, 0x0d, false);
    }
    raw_hid_send(data, length);
    return;
}

// Keys cmd 14 holds, with their positions: a release goes to the press's position,
// because the press may have changed the layer.
#define CMD14_HELD_MAX 6
static struct { uint16_t keycode; uint8_t row, col; bool used; } s_cmd14_held[CMD14_HELD_MAX];

static bool cmd14_take_held(uint16_t keycode, uint8_t *row, uint8_t *col) {
    for (uint8_t i = 0; i < CMD14_HELD_MAX; ++i) {
        if (s_cmd14_held[i].used && s_cmd14_held[i].keycode == keycode) {
            *row = s_cmd14_held[i].row;
            *col = s_cmd14_held[i].col;
            s_cmd14_held[i].used = false;
            return true;
        }
    }
    return false;
}

static void cmd14_put_held(uint16_t keycode, uint8_t row, uint8_t col) {
    for (uint8_t i = 0; i < CMD14_HELD_MAX; ++i) {
        if (!s_cmd14_held[i].used) {
            s_cmd14_held[i].keycode = keycode;
            s_cmd14_held[i].row     = row;
            s_cmd14_held[i].col     = col;
            s_cmd14_held[i].used    = true;
            return;
        }
    }
    // Full: the release falls back to the keycode lookup.
}

static void hid_cmd_14(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //key press
    // SECURITY: keystroke injection, so only with debug_enable (DB_TOGG, physical
    // access); otherwise NACK.
    if (debug_enable) {
        uint16_t keycode = ((uint16_t)data[HID_DATA_IDX])<<8 | data[HID_DATA_IDX+1];
        uint8_t r = 0, c = 0;
        const bool pressed = data[HID_DATA_IDX+2] == 0;
        enum key_split_pos pos = POS_NOT_FOUND;
        if (!pressed && cmd14_take_held(keycode, &r, &c)) {
            pos = (r < MATRIX_ROWS_PER_SIDE) ? POS_LEFT : POS_RIGHT;
        } else {
            pos = get_split_matrix_pos(keycode, get_highest_layer(local_layer->layer), &r, &c, is_left_side());
            if(pos==POS_NOT_FOUND) {
                pos = get_split_matrix_pos(keycode, local_layer->def_layer, &r, &c, is_left_side());
            }
        }
        // A keycode on neither layer has no key to press. NACK it: injecting at the
        // (0, 0) the lookup leaves behind pressed whatever that position holds.
        if (pos == POS_NOT_FOUND) {
            memset(data, 0, length);
            hid_reply(data, 0x0e, false);
            raw_hid_send(data, length);
            return;
        }
        // key_has_display(): one key per half has no OLED, so it must
        // not drive a chip-select. See the split72 header.
        if (is_on_current_side(pos) && key_has_display(r, c)) {
            invert_display(r, c, pressed);
        }

        if (is_on_other_side(pos)) {
            const uint8_t data_len = 6;
            dynamic_keymap_sync_t sync_data;
            memcpy(&sync_data.commands, data, data_len);
            send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, (void*)&sync_data, sizeof(sync_data.crc32)+data_len, 3);
        }

        if (pressed) cmd14_put_held(keycode, r, c);
        action_exec(MAKE_KEYEVENT(r, c, pressed));
        switch_events_poly(r,c, pressed);
        memset(data, 0, length);
        hid_reply(data, 0x0e, true);
    } else {
        memset(data, 0, length);
        hid_reply(data, 0x0e, false);   // NACK: key injection requires debug mode
    }
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_15(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //start/stop idle, turn off (v44)
    if (data[HID_DATA_IDX] == HID_IDLE_TURN_OFF_NOW) {
        // Displays off now, like the housekeeping turn-off (for a host awake with its
        // screen off). A key press or "stop idle" wakes it. Older firmware reads this
        // as "start idle", so the host gates it on the protocol version.
        // ⚠️ NACKed while an A/R prompt is up (its keys must stay labelled) and in a
        // DOOM game (it would light the board again).
        if (fw_staging_awaiting_confirm() || doom_pack_confirm_pending()
            || (doom_mode_active() && !doom_mode_screensaver())) {
            uprint("Turn off (host) refused: a prompt or a game owns the displays.\n");
            memset(data, 0, length);
            hid_reply(data, 0x0f, false);
            raw_hid_send(data, length);
            return;
        }
        poly_sync_t* ls = access_local_state();
        if ((ls->flags & STATUS_DISP_ON) || ls->contrast != DISP_OFF) {
            poly_suspend();
            // Past the deadline, so the waking press is only a wake
            // (DEAD_KEY_ON_WAKEUP). backdate_last_update() re-arms idle tracking, so
            // the disable comes after it.
            backdate_last_update(get_turn_off_deadline_ms() + 1u);
            disable_idle_tracking();
            uprint("Turning off (host).\n");
        }
    } else if(data[HID_DATA_IDX]==0) {
        // A wake, including the DOOM screensaver (keys_com/power.c).
        poly_wake_from_idle();
        uprint("Stop idle.\n");
    } else {
        // Backdate by the configured idle timeout (cmd 40), so the fade starts on
        // the next pass (modular, so correct right after boot).
        // ⚠️ An idle board is woken first: the style is chosen only on the way into
        // idle.
        if (access_local_state()->flags & DISP_IDLE) poly_wake_from_idle();
        backdate_last_update(get_idle_timeout_ms());
        uprint("Start idle.\n");
    }
    memset(data, 0, length);
    hid_reply(data, 0x0f, true);
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_16(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //receive RLE compressed overlay
    reset_fragment_context();
    set_fragment_context_key(data[HID_DATA_IDX], data[HID_DATA_IDX+1]);
    uprintf("Start with compressed data for keycode 0x%x (modifiers: 0x%x).\n", get_fragment_context()->keycode, get_fragment_context()->modifier);

    //fall through
    // fall through: the first report of the sequence also carries data
    hid_cmd_17(data, length, local_layer, local_state);
}

static void hid_cmd_17(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //receive RLE compressed overlay
    {
        bool first = data[HID_CMD_IDX]==16;
        if(get_fragment_context()->keycode>=KC_A && get_fragment_context()->keycode<=KC_RIGHT_GUI) {
            decompress_overlay_buffer(first?&data[HID_DATA_IDX+2]:&data[HID_DATA_IDX], first);
        }
    }
    return;
}

static void hid_cmd_18(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //start roi overlay
    if (set_fragment_context_from_buffer(&data[HID_DATA_IDX]) == ROI_BOUNDS_CLAMPED) {
        const overlay_fragment_context_t *fc = get_fragment_context();
        uprintf("ROI overlay: host sent out-of-bounds ROI for keycode %u — "
                "clamped to x=%u y=%u xx=%u yy=%u.\n",
                fc->keycode, fc->roi.x, fc->roi.y, fc->roi.xx, fc->roi.yy);
    }
    //fall through
    // fall through: the first report of the sequence also carries data
    hid_cmd_19(data, length, local_layer, local_state);
}

static void hid_cmd_19(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //receive roi overlay
    {
        bool first = data[HID_CMD_IDX]==18;
        if(get_fragment_context()->keycode>=KC_A && get_fragment_context()->keycode<=KC_RIGHT_GUI) {
            fill_roi_overlay_buffer(&data[HID_DATA_IDX], first);
        }
    }
    return;
}

static void hid_cmd_42(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //fill pool slots from the icon library (protocol v20+)
    {
        // (pool slot, icon id) pairs at the width in data[2], packed like cmd 33
        // (base/map_codec.h). Both halves draw from their own flash (base/icon_lib.h).
        // Replied, unlike the other bulk writes: 'P' 42 '.' when all applied on both
        // halves, else 'P' 42 '!' and data[3] = the first pair the host must upload
        // as a bitmap (0 if the slave missed or refused it).
        const uint8_t width = data[HID_DATA_IDX];
        overlay_map_sync_t fill;
        memset(&fill, 0, sizeof(fill));
        fill.width = (uint8_t)(width | OVERLAY_MAP_ICON_FILL);
        fill.bytes = OVERLAY_MAP_W_BYTES;
        memcpy(fill.mapping, &data[OVERLAY_MAP_W_HDR], OVERLAY_MAP_W_BYTES);
        uint8_t bad = ICONLIB_FILL_OK;
        uint16_t slave_ver = 0;
        const bool slave_known = fw_up_slave_bundle_version(FONTPACK_ICONS_BUNDLE_ID, &slave_ver);
        if (width < OVERLAY_MAP_WIDTH_MIN || width > OVERLAY_MAP_WIDTH_MAX) {
            bad = 0;
        } else if (!iconlib_fill_allowed(fontpack_bundle_version(FONTPACK_ICONS_BUNDLE_ID),
                                         slave_known, slave_ver)) {
            // The slave would draw these ids from its own library, which may be
            // another build (or unknown, in the first second after link-up).
            bad = 0;
        } else {
            bad = iconlib_fill_pairs(fill.mapping, OVERLAY_MAP_W_BYTES, width,
                                     NUM_OVERLAY_SLOTS, get_overlay);
            // Same render-gate bit an upload sets (legacy, non-MRU mode).
            mark_filled_icon_slots(fill.mapping, OVERLAY_MAP_W_BYTES, width, bad);
            if (bad != 0 && !sync_succeeded(send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, (void*)&fill,
                                                           sizeof(overlay_map_sync_t), 10))) {
                bad = 0;
                uprint("Warning: icon fill did not reach the slave (or it refused); host uploads bitmaps.\n");
            }
        }
        memset(data, 0, length);
        hid_reply(data, 42, bad == ICONLIB_FILL_OK);
        data[3] = bad;
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_41(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //PRC overlay images (protocol v19+)
    // Whole images, one or more per report: no fragment context, no
    // reply (a bulk write like 16-19). See base/prc_record.h.
    receive_prc_overlay_report(&data[HID_DATA_IDX], (uint8_t)(length - HID_DATA_IDX));
    return;
}

static void hid_cmd_20(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //set unicode input mode
    // ⚠️ Through the setter (apply_unicode_mode()), not unicode_input_mode_set_user(),
    // which only updates the legend.
    // data[3] non-zero: volatile, RAM only (see apply_unicode_mode()). 0 = store.
    const bool persist = (data[HID_DATA_IDX + 1] == 0);
    // Wire values: base/host_unicode_mode.h. MacCompose applies the macOS mode, then
    // sets the F20 flag; ⚠️ in that order, because applying a mode clears the flag.
    const host_unicode_mode_t m = host_unicode_mode_decode(data[HID_DATA_IDX]);
    if (m.ok) {
        apply_unicode_mode(m.qmk_mode, persist);
        if (m.mac_compose) mac_compose_set(true);
    }
    memset(data, 0, length);
    hid_reply(data, 0x14, m.ok);
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_21(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //receive overlay mapping
    {
        // No ACK, like the other bulk overlay commands. The bridge completes before
        // this returns, so hid_cmd_11 still comes after it.
        overlay_map_sync_t map_sync;
        map_sync.width = OVERLAY_MAP_IDX_BITS;   // cmd 21 is fixed 10-bit
        map_sync.bytes = HID_DATA_MAX;
        memcpy(map_sync.mapping, &data[HID_DATA_IDX], HID_DATA_MAX);
        // Nothing re-sends a chunk: latch the loss so hid_cmd_11 repairs the slave.
        if (!sync_succeeded(send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, (void*)&map_sync,
                                           sizeof(overlay_map_sync_t), 10))) {
            note_overlay_map_sync_lost();
            uprint("Warning: overlay mapping chunk did not reach the slave; repairing at enable.\n");
        }
        // Render only for an on-screen position.
        if (set_packed_overlay_mapping(&data[HID_DATA_IDX], HID_DATA_MAX,
                                       OVERLAY_MAP_IDX_BITS, false)) {
            request_disp_refresh();
        }
        // Routine per-chunk chatter — set_packed_overlay_mapping already
        // logs the decoded pairs under the same gate.
        if (debug_enable) {
            uprint("Overlay mapping data received.\n");
        }
    }
    return;
}

static void hid_cmd_33(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { // receive overlay mapping, host-chosen value width (v12+)
    {
        // Like cmd 21, with the pair width in data[2] (8 bits = 30 pairs/report,
        // 9 = 27, 10 = 24, 11 = 22). No ACK. Bits 5/6: prepare / enable flags. Bit 7:
        // dim every pair; bridged as OVERLAY_MAP_SYNC_DIM (bit 7 is icon fill there).
        const uint8_t flags = data[HID_DATA_IDX];
        const uint8_t width = flags & OVERLAY_MAP_W_WIDTH_MASK;
        const bool    dim   = (flags & OVERLAY_MAP_W_DIM) != 0;
        // Check the width before either flag runs.
        if (width < OVERLAY_MAP_WIDTH_MIN || width > OVERLAY_MAP_WIDTH_MAX) {
            uprintf("REJECTED overlay mapping report: bad width %u\n", (unsigned)width);
            return;
        }
        if (flags & OVERLAY_MAP_W_RESET) {
            overlay_flags_on(local_state, MIRROR_OVERLAYS | USAGE_RESET | MAPPING_RESET);
        }
        overlay_map_sync_t map_sync;
        map_sync.width = (uint8_t)(width | (dim ? OVERLAY_MAP_SYNC_DIM : 0u));
        map_sync.bytes = OVERLAY_MAP_W_BYTES;
        memcpy(map_sync.mapping, &data[OVERLAY_MAP_W_HDR], OVERLAY_MAP_W_BYTES);
        if (!sync_succeeded(send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, (void*)&map_sync,
                                           sizeof(overlay_map_sync_t), 10))) {
            note_overlay_map_sync_lost();
            uprint("Warning: overlay mapping chunk did not reach the slave; repairing at enable.\n");
        }
        if (set_packed_overlay_mapping(&data[OVERLAY_MAP_W_HDR],
                                       OVERLAY_MAP_W_BYTES, width, dim)) {
            request_disp_refresh();
        }
        if (debug_enable) {
            uprintf("Overlay mapping data received (%u-bit).\n", (unsigned)width);
        }
        if (flags & OVERLAY_MAP_W_SHOW) {
            overlay_flags_on(local_state, DISPLAY_OVERLAYS);
        }
    }
    return;
}

static void hid_cmd_22(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { // get default layer
    memset(data, 0, length);
    hid_reply(data, 0x16, true);
    data[3] = (uint8_t)local_layer->def_layer;
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_23(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { // enter bootloader (host-triggered; mirrors a QK_BOOTLOADER press)
    uprint("Host requested bootloader.\n");
    poly_announce_bootloader();
    memset(data, 0, length);
    hid_reply(data, 0x17, true);
    raw_hid_send_before_reset(data, length);
    reset_keyboard();
    return;
}

static void hid_cmd_43(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //reboot both halves (protocol v22+)
    {
        // A plain reboot of both halves for host diagnostics (cmd 25 also writes the
        // handedness). ACK first, then the slave with the hardened handoff.
        memset(data, 0, length);
        hid_reply(data, 0x2b, true);
        raw_hid_send_before_reset(data, length);
        poly_reset_sync_t msg = { .crc32 = 0, .magic = POLY_RESET_MAGIC,
                                  .action = RESET_ACTION_REBOOT };
        uint8_t ack = fw_up_send_slave_reset(&msg);
        uprintf("Host reboot: slave ack=0x%02x\n", ack);
        soft_reset_keyboard();
    }
    return;
}

static void hid_cmd_24(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //display off
    poly_suspend();
    sync_and_refresh_displays();
    // Host display-off: flush dirty state, with core1 off the flash bus.
    core1_off_during(save_all_dirty);
    disable_idle_tracking();
    memset(data, 0, length);
    hid_reply(data, 0x18, true);
    raw_hid_send(data, length);
    return;
}

static void hid_cmd_25(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //set handedness (which half is left / which is right)
    {
        bool master_is_left = (data[HID_DATA_IDX] == 0);
        // Board-flag op for this half's stamp (poly_board_op_t); 0 keeps it. An
        // unknown op is refused before anything changes.
        uint8_t board_op = data[HID_DATA_IDX + 1];
        if (board_op >= POLY_BOARD_OP_COUNT) {
            memset(data, 0, length);
            hid_reply(data, 0x19, false);
            raw_hid_send(data, length);
            return;
        }
        // poly_hand_flush_pending() below writes the EEPROM byte and the flash stamp.
        poly_hand_set_pending(master_is_left);
        poly_hand_set_pending_board_op(board_op);
        poly_hand_flush_pending();   // main loop, so the sector write is safe inline here
        // ACK first, like cmd 43: the reset never returns, and the hardened
        // handoff below can take a couple of seconds on a bad link.
        memset(data, 0, length);
        hid_reply(data, 0x19, true);
        raw_hid_send_before_reset(data, length);
        // Hardened handoff (fw_up_send_slave_reset()): a lost frame also loses the
        // slave's new side.
        poly_reset_sync_t msg = { .crc32 = 0, .magic = POLY_RESET_MAGIC,
                                  .action = RESET_ACTION_REBOOT,
                                  .set_handedness = 1, .is_left = master_is_left ? 0 : 1 };
        uint8_t ack = fw_up_send_slave_reset(&msg);
        uprintf("Set handedness: master=%s, slave ack=0x%02x\n", master_is_left ? "LEFT" : "RIGHT", ack);
        soft_reset_keyboard();
    }
    return;
}

// Host shutdown/suspend: flush dirty state on the master (the slave flushes on its
// own suspend; KC_STORE_EE syncs SAVE_EEPROM instead).
static void hid_cmd_26(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) {
    // Sent while the board may sit in Eden, so core1 can be computing a
    // keycap from flash: keep it off the bus for the write.
    core1_off_during(save_all_dirty);
    memset(data, 0, length);
    hid_reply(data, 0x1A, true);
    raw_hid_send(data, length);
    return;
}

// One (ISO 639, ISO 3166) index pair per built-in language (lang/iso_lang_country.py),
// for the cmd 27 list and the cmd 51 BEGIN check.
static const uint8_t k_lang_pairs[NUM_LANG * 2u] = {
        /*[[[cog
        import sys
        sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(cog.inFile)))), "lang"))
        from iso_lang_country import encode_pair
        for lang in languages:
            a, b = encode_pair(lang)
            cog.outl(f"0x{a:02x}, 0x{b:02x},  // {lang}")
        ]]]*/
        0x25, 0xe8,  // enUS
        0x20, 0x38,  // deDE
        0x2f, 0x4a,  // frFR
        0x27, 0x43,  // esES
        0x82, 0xb7,  // ptPT
        0x48, 0x6d,  // itIT
        0xa4, 0xe0,  // trTR
        0x54, 0x79,  // koKR
        0x4a, 0x71,  // jaJP
        0x07, 0xc0,  // arSA
        0x24, 0x58,  // elGR
        0xaa, 0xe5,  // ukUA
        0x87, 0xbe,  // ruRU
        0x0d, 0x23,  // beBY
        0x50, 0x7c,  // kkKZ
        0x0e, 0x15,  // bgBG
        0x80, 0xb2,  // plPL
        0x86, 0xbc,  // roRO
        0xb6, 0x2f,  // zhCN
        0x73, 0xa5,  // nlNL
        0x38, 0x66,  // heIL
        0x99, 0xc4,  // svSE
        0x2c, 0x45,  // fiFI
        0x74, 0xa6,  // nnNO
        0x1f, 0x3a,  // daDK
        0x3d, 0x63,  // huHU
        0x1b, 0x37,  // csCZ
        0x3b, 0x61,  // hrHR
        0x8f, 0xc9,  // skSK
        0x61, 0x84,  // ltLT
        0x63, 0x86,  // lvLV
        0x28, 0x3f,  // etEE
        0x82, 0x1e,  // ptBR
        0x95, 0xbd,  // srRS
        0x67, 0x8f,  // mkMK
        0x2a, 0x6b,  // faIR
        0x39, 0x68,  // hiIN
        0x6a, 0x68,  // mrIN
        0x71, 0xa7,  // neNP
        0x69, 0x92,  // mnMN
        0xab, 0xb1,  // urPK
        0x25, 0x4c,  // enGB
        0x27, 0x9c,  // esMX
        0x20, 0x2a,  // deCH
        0x2f, 0x13,  // frBE
        0x2f, 0x25,  // frCA
        0x9e, 0xd9,  // thTH
        0x12, 0x68,  // bnIN
        0x9c, 0x68,  // teIN
        0x9b, 0x68,  // taIN
        0xb6, 0xe3,  // zhTW
        0x4c, 0x4e,  // kaGE
        0x3e, 0x06,  // hyAM
        0x41, 0x64,  // idID
        0x0b, 0x0f,  // azAZ
        0x47, 0x6c,  // isIS
        0xae, 0xf0,  // viVN
        0xb6, 0x5e,  // zhHK
        0x25, 0x0c,  // enAU
        0x25, 0xaa,  // enNZ
        0x66, 0xaa,  // miNZ
        0x91, 0xf3,  // smWS
        0x2d, 0x46,  // fjFJ
        0xa1, 0xb0,  // tlPH
        0xb8, 0xe8,  // hwUS
        0x25, 0xf6,  // enZA
        0x03, 0xf6,  // afZA
        0x07, 0x40,  // arEG
        0x9a, 0x72,  // swKE
        0x05, 0x44,  // amET
        0xb4, 0xa3,  // yoNG
        0x25, 0xa3,  // enNG
        0x07, 0x88,  // arMA
        0x07, 0x6a,  // arIQ
        0x57, 0x6a,  // kuIQ
        0x6b, 0x9d,  // msMY
        0xac, 0xea,  // uzUZ
        0x25, 0x25,  // enCA
        0x27, 0x09,  // esAR
        0x25, 0xaf,  // enPG
        0xa8, 0xae,  // tyPF
        0x27, 0x30,  // esCO
        0x27, 0xad,  // esPE
        0x27, 0xed,  // esVE
        0x27, 0x2d,  // esCL
        0x27, 0x3e,  // esEC
        0x27, 0x5a,  // esGT
        0x27, 0x3c,  // esDO
        0x27, 0x1c,  // esBO
        0x27, 0xb9,  // esPY
        0x27, 0x31,  // esCR
        0x27, 0xd1,  // esSV
        0x27, 0x60,  // esHN
        0x27, 0xac,  // esPA
        0x27, 0xe9,  // esUY
        0x27, 0xa4,  // esNI
        0x20, 0x0b,  // deAT
        0x73, 0x13,  // nlBE
        0x16, 0x43,  // caES
        0x25, 0x65,  // enIE
        0x15, 0x10,  // bsBA
        0x2f, 0x2a,  // frCH
        0x90, 0xc7,  // slSI
        0x2e, 0x49,  // foFO
        0x07, 0x01,  // arAE
        0x07, 0xd3,  // arSY
        0x07, 0x70,  // arJO
        0x07, 0x7e,  // arLB
        0x07, 0xf4,  // arYE
        0x07, 0x7a,  // arKW
        0x07, 0xab,  // arOM
        0x07, 0xb6,  // arPS
        0x07, 0xba,  // arQA
        0x07, 0x16,  // arBH
        0x07, 0x3d,  // arDZ
        0x07, 0xc3,  // arSD
        0x07, 0xde,  // arTN
        0x07, 0x87,  // arLY
        0x2f, 0x27,  // frCD
        0x2f, 0x2b,  // frCI
        0x2f, 0x2e,  // frCM
        0x2f, 0xcc,  // frSN
        0x2f, 0x8d,  // frMG
        0x25, 0x51,  // enGH
        0x25, 0xe6,  // enUG
        0x25, 0xf7,  // enZM
        0x9a, 0xe4,  // swTZ
        0x82, 0x07,  // ptAO
        0x82, 0x9e,  // ptMZ
        0x12, 0x12,  // bnBD
        0x25, 0x68,  // enIN
        0x25, 0xb1,  // enPK
        0x25, 0xb0,  // enPH
        0x25, 0xc5,  // enSG
        0x25, 0x81,  // enLK
        0x5a, 0x73,  // kyKG
        0x9d, 0xda,  // tgTJ
        0x25, 0x5b,  // enGU
        0x25, 0xc1,  // enSB
        0x25, 0xf1,  // enVU
        0x25, 0x48,  // enFM
        0x2f, 0xa0,  // frNC
        0xa3, 0xdf,  // toTO
        0x29, 0x43,  // euES
        0x33, 0x43,  // glES
        0x84, 0x2a,  // rmCH
        0x1e, 0x4c,  // cyGB
        0x31, 0x65,  // gaIE
        0x6c, 0x98,  // mtMT
        0x5c, 0x85,  // lbLU
        0x8c, 0xa6,  // seNO
        0x34, 0xb9,  // gnPY
        0x83, 0xad,  // quPE
        0x0a, 0x1c,  // ayBO
        0x77, 0xe8,  // nvUS
        0xb9, 0x9c,  // nhMX
        0x81, 0x02,  // psAF
        0x49, 0x25,  // iuCA
        0x1a, 0x25,  // crCA
        0xba, 0xe8,  // ckUS
        0x4a, 0xe8,  // jaUS
        0x94, 0x05,  // sqAL
        0x14, 0x4a,  // brFR
        0x86, 0x8a,  // roMD
        0x6f, 0xa6,  // nbNO
        0xa0, 0xdd,  // tkTM
        0xa6, 0xbe,  // ttRU
        0x0c, 0xbe,  // baRU
        0x57, 0xe0,  // kuTR
        0x37, 0xa3,  // haNG
        0x43, 0xa3,  // igNG
        0xb7, 0xf6,  // zuZA
        0xb2, 0xf6,  // xhZA
        0x93, 0xcd,  // soSO
        0xb1, 0xcc,  // woSN
        0x88, 0xbf,  // rwRW
        0x4b, 0x64,  // jvID
        0x98, 0x64,  // suID
        0x35, 0x68,  // guIN
        0x7e, 0x68,  // paIN
        0x08, 0x68,  // asIN
        0x9f, 0x42,  // tiER
        0x9f, 0x44,  // tiET
        0x8b, 0xb1,  // sdPK
        0xa9, 0x2f,  // ugCN
        0x56, 0x68,  // ksIN
        0xb3, 0x66,  // yiIL
        0x53, 0x68,  // knIN
        0x68, 0x68,  // mlIN
        0x7c, 0x68,  // orIN
        0x8e, 0x81,  // siLK
        0x52, 0x74,  // kmKH
        0x60, 0x7d,  // loLA
        0x6d, 0x91,  // myMM
        0x13, 0x2f,  // boCN
        0x22, 0x20,  // dzBT
        0x21, 0x9a,  // dvMV
        0xbb, 0x88,  // zgMA
        0xbc, 0x55,  // nqGN
        0x51, 0x53,  // klGL
        0x32, 0x4c,  // gdGB
        0x8c, 0xc4,  // seSE
        0x8c, 0x45,  // seFI
        0x04, 0x51,  // akGH
        0x23, 0x51,  // eeGH
        0x2b, 0x51,  // ffGH
        0x4e, 0x72,  // kiKE
        0xa2, 0x22,  // tnBW
        0x11, 0x90,  // bmML
        0xbd, 0x3d,  // kbDZ
        0x7b, 0x44,  // omET
        0x64, 0x8d,  // mgMG
        0x78, 0x9b,  // nyMW
        0x92, 0xf8,  // snZW
        0x85, 0x17,  // rnBI
        0x97, 0x83,  // stLS
        0x5d, 0xe6,  // lgUG
        0x5f, 0x27,  // lnCD
        0xbe, 0xaf,  // tpPG
        0x10, 0xf1,  // biVU
        0x18, 0x5b,  // chGU
        0x65, 0x8e,  // mhMH
        0xbf, 0x2c,  // rrCK
        0xc3, 0x8b,  // cgME
        0x79, 0x4a,  // ocFR
        0xc4, 0x38,  // dsDE
        0xc5, 0xb2,  // cbPL
        0xc6, 0xb2,  // szPL
        0xc7, 0x43,  // atES
        0xc8, 0x6d,  // fuIT
        0xc9, 0x6d,  // sxIT
        0xca, 0xe5,  // ctUA
        0x1d, 0xbe,  // cvRU
        0x7d, 0xbe,  // osRU
        0x30, 0xa5,  // fyNL
        0x19, 0x4a,  // coFR
        0x8a, 0x6d,  // scIT
        0xb0, 0x13,  // waBE
        0x59, 0x4c,  // kwGB
        0x36, 0x67,  // gvIM
        0xcb, 0xb2,  // pzPL
        0xcc, 0xbd,  // rlRS
        0xcd, 0xe0,  // tfTR
        0xce, 0x15,  // bpBG
        0xcf, 0x58,  // gpGR
        0xd0, 0x25,  // ilCA
        0xd1, 0xd3,  // utSY
        0xd2, 0x6b,  // opIR
        0xd3, 0xc4,  // fkSE
        0xd4, 0xe5,  // gtUA
        0xd5, 0x65,  // ogIE
        0x69, 0x2f,  // mnCN
        0xd6, 0x64,  // jwID
        0x2b, 0x55,  // ffGN
        0xd7, 0xea,  // ucUZ
        0xd8, 0xd3,  // sySY
        0xd9, 0x68,  // olIN
        0x2a, 0x02,  // faAF
        0xda, 0xbe,  // ykRU
        0xdb, 0x0f,  // acAZ
        0xdc, 0xe8,  // ozUS
        0xdd, 0x68,  // mmIN
        0xde, 0x9d,  // mjMY
        0xdf, 0x10,  // bcBA
        0xe0, 0xf6,  // nsZA
        0xe1, 0xc4,  // ljSE
        0xe2, 0xc4,  // ajSE
        0xe3, 0x45,  // njFI
        0xe4, 0x45,  // tjFI
        0x89, 0x68,  // saIN
        0xe5, 0x68,  // kqIN
        0xe6, 0x68,  // bxIN
        0xe7, 0x68,  // dgIN
        0xe8, 0x68,  // mqIN
        0x58, 0xbe,  // kvRU
        0xe9, 0xbe,  // maRU
        0xea, 0xbe,  // xlRU
        0xeb, 0xbe,  // umRU
        0xec, 0xbe,  // ihRU
        0x01, 0x4e,  // abGE
        0x0b, 0x6b,  // azIR
        0x3c, 0x62,  // htHT
        0xed, 0xe8,  // cwUS
        0xee, 0xe8,  // ciUS
        0xef, 0xe8,  // muUS
        0xf0, 0xe8,  // apUS
        0xf1, 0xe8,  // npUS
        0xf2, 0xe8,  // lsUS
        0xf3, 0x25,  // mcCA
        0xf4, 0x25,  // pqCA
        0xf5, 0x68,  // jhIN
        0xf6, 0x68,  // jkIN
        0x8b, 0x68,  // sdIN
        0xf7, 0x68,  // mbIN
        0xf8, 0x8a,  // gzMD
        0xf9, 0xbd,  // ryRS
        0xfa, 0x84,  // zmLT
        0x26, 0xfa,  // eoXW
        0xfb, 0xc4,  // pjSE
        0xfc, 0xc4,  // ujSE
        0xfd, 0xbe,  // djRU
        0xac, 0x02,  // uzAF
        0xfe, 0x91,  // mwMM
        0xff, 0x91,  // rhMM
        //[[[end]]]
    };

#ifdef POLY_USER_LANG
// The frozen ISO 639 and ISO 3166 code lists (lang/iso_lang_country.py), two letters
// per index, for the cmd 27 entries of the user slots ("qaZZ", user_lang_store.h).
static const char k_iso_lang[] =
    /*[[[cog
    import sys
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(cog.inFile)))), "lang"))
    from iso_lang_country import LANG_CODES, COUNTRY_CODES
    for i in range(0, len(LANG_CODES), 24):
        cog.outl('    "' + "".join(LANG_CODES[i:i + 24]) + '"')
    cog.outl("    ;")
    cog.outl("static const char k_iso_country[] =")
    for i in range(0, len(COUNTRY_CODES), 24):
        cog.outl('    "' + "".join(COUNTRY_CODES[i:i + 24]) + '"')
    cog.outl("    ;")
    ]]]*/
        "aaabaeafakamanarasavayazbabebgbhbibmbnbobrbscace"
        "chcocrcscucvcydadedvdzeeeleneoeseteufafffifjfofr"
        "fygagdglgngugvhahehihohrhthuhyhziaidieigiiikiois"
        "itiujajvkakgkikjkkklkmknkokrkskukvkwkylalblgliln"
        "loltlulvmgmhmimkmlmnmrmsmtmynanbndnengnlnnnonrnv"
        "nyocojomorospapiplpsptqurmrnrorurwsascsdsesgsisk"
        "slsmsnsosqsrssstsusvswtatetgthtitktltntotrtstttw"
        "tyugukuruzvevivowawoxhyiyozazhzuhwnhckzgnqkbtprr"
        "qaqbqccgdscbszatfusxctpzrltfbpgpilutopfkgtogjwuc"
        "syolykacozmmmjbcnsljajnjtjkqbxdgmqmaxlumihcwcimu"
        "apnplsmcpqjhjkmbgzryzmpjujdjmwrh"
        ;
    static const char k_iso_country[] =
        "ADAEAFAGAIALAMAOAQARASATAUAWAXAZBABBBDBEBFBGBHBI"
        "BJBLBMBNBOBQBRBSBTBVBWBYBZCACCCDCFCGCHCICKCLCMCN"
        "COCRCUCVCWCXCYCZDEDJDKDMDODZECEEEGEHERESETFIFJFK"
        "FMFOFRGAGBGDGEGFGGGHGIGLGMGNGPGQGRGSGTGUGWGYHKHM"
        "HNHRHTHUIDIEILIMINIOIQIRISITJEJMJOJPKEKGKHKIKMKN"
        "KPKRKWKYKZLALBLCLILKLRLSLTLULVLYMAMCMDMEMFMGMHMK"
        "MLMMMNMOMPMQMRMSMTMUMVMWMXMYMZNANCNENFNGNINLNONP"
        "NRNUNZOMPAPEPFPGPHPKPLPMPNPRPSPTPWPYQARERORSRURW"
        "SASBSCSDSESGSHSISJSKSLSMSNSOSRSSSTSVSXSYSZTCTDTF"
        "TGTHTJTKTLTMTNTOTRTTTVTWTZUAUGUMUSUYUZVAVCVEVGVI"
        "VNVUWFWSYEYTZAZMZWZZXW"
        ;
    //[[[end]]]

// The index of a two-letter code in one of the frozen ISO lists above, else 0xFF.
static uint8_t iso_index(const char *table, size_t len, const char two[2]) {
    for (size_t i = 0; i + 2u <= len; i += 2u) {
        if (table[i] == two[0] && table[i + 1u] == two[1]) return (uint8_t)(i / 2u);
    }
    return 0xFF;
}

_Static_assert(LANG_TAG_BYTES == ULANG_TAG_BYTES, "a slot's tag has the cmd 53 tag format");

// The built-in language with this 9-byte tag (cmd 51 BEGIN), else LANG_NONE.
static poly_lang_t builtin_with_tag(const uint8_t tag[LANG_TAG_BYTES]) {
    for (poly_lang_t i = 0; i < NUM_LANG; i++) {
        if (memcmp(&k_lang_tags[i * LANG_TAG_BYTES], tag, LANG_TAG_BYTES) == 0) return i;
    }
    return LANG_NONE;
}
#endif

static void hid_cmd_27(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //packed lang list: 2 count bytes LE (v49; 1 byte before) + (ISO 639-1 idx, ISO 3166-1 idx) per lang
    // One (ISO 639, ISO 3166) index pair per built-in language
    // (lang/iso_lang_country.py), then one per user language with a new language whose
    // code the table has ("qaZZ".."qcZZ": indices 0..2). An override adds no entry.
    uint8_t slot_pairs[ULANG_LIST_V49 * 2u];
    uint8_t slots = 0;
#ifdef POLY_USER_LANG
    {
        char codes[ULANG_LIST_V49 * 4u];
        const uint8_t n = user_lang_list_codes(codes, ULANG_LIST_V49);
        for (uint8_t i = 0; i < n; i++) {
            const uint8_t a = iso_index(k_iso_lang, sizeof(k_iso_lang) - 1u, &codes[i * 4u]);
            const uint8_t b = iso_index(k_iso_country, sizeof(k_iso_country) - 1u, &codes[i * 4u + 2u]);
            if (a == 0xFF || b == 0xFF) continue;   // not reached: iso_lang_country.py has them
            slot_pairs[slots * 2u]      = a;
            slot_pairs[slots * 2u + 1u] = b;
            slots++;
        }
    }
#endif
    // The count is 16 bits little-endian since v49 (one byte before), so the list can
    // hold more than 255 languages.
    const uint16_t count = (uint16_t)(NUM_LANG + slots);
    const uint16_t total = (uint16_t)(2u + NUM_LANG * 2u + slots * 2u);   // count + pairs
    // 61 payload bytes per report after the 3-byte "P\x1b." header.
    const uint8_t chunk = (uint8_t)(RAW_EPSIZE - 3u);
    for (uint16_t off = 0; off < total; off = (uint16_t)(off + chunk)) {
        memset(data, 0, length);
        hid_reply(data, 0x1b, true);
        const uint16_t n = (uint16_t)((total - off) < chunk ? (total - off) : chunk);
        for (uint16_t i = 0; i < n; i++) {
            const uint16_t pos = (uint16_t)(off + i);
            uint8_t b;
            if (pos == 0u) {
                b = (uint8_t)(count & 0xFFu);
            } else if (pos == 1u) {
                b = (uint8_t)(count >> 8);
            } else if (pos < 2u + NUM_LANG * 2u) {
                b = k_lang_pairs[pos - 2u];
            } else {
                b = slot_pairs[pos - 2u - NUM_LANG * 2u];
            }
            data[3u + i] = b;
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_28(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set idle (anti-burn-in) display style (protocol v4+)
    {
        // 0xFF: query (data[3]). Else set the style (base/idle_style.h); stored at
        // the next flush.
        uint8_t arg = data[HID_DATA_IDX];
        memset(data, 0, length);
        if (arg == 0xFF) {
            hid_reply(data, 0x1c, true);
            data[3] = get_idle_style();
        } else if (arg < IDLE_STYLE_COUNT) {
            set_idle_style(arg);
            // Synced from housekeeping.
            hid_reply(data, 0x1c, true);
            data[3] = arg;
            uprintf("Set idle style to %u.\n", arg);
        } else {
            hid_reply(data, 0x1c, false);
            uprintf("Refused idle style %u.\n", arg);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_29(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set active host-OS identity (protocol v7+)
    {
        // data[HID_DATA_IDX]   = arg:
        //   0xFF -> query (reply data[3] = active OS, data[4] = auto-mode flag)
        //   0xFE -> engage auto mode (clear the manual pin; detection+host resume)
        //   else -> set the OS (enum poly_os); data[HID_DATA_IDX+1] flags:
        //           bit0 = 1 -> manual PIN (wins, persists); 0 -> host-auto push.
        // Synced from housekeeping (active_os).
        uint8_t arg   = data[HID_DATA_IDX];
        uint8_t flags = data[HID_DATA_IDX + 1];
        memset(data, 0, length);
        if (arg == 0xFF) {
            hid_reply(data, 0x1d, true);
            data[3] = get_active_os();
            data[4] = get_os_auto_mode() ? 1 : 0;
        } else if (arg == 0xFE) {
            set_os_auto_mode(true);
            hid_reply(data, 0x1d, true);
            data[3] = get_active_os();
            data[4] = 1;
            uprint("OS auto mode engaged.\n");
        } else if (arg < POLY_OS_COUNT) {
            if (flags & 0x01) {
                set_user_os(arg);     // manual pin
            } else {
                set_host_os(arg);     // host-auto push
            }
            hid_reply(data, 0x1d, true);
            data[3] = get_active_os();
            data[4] = get_os_auto_mode() ? 1 : 0;
            uprintf("Set OS to %u (pin=%u), active=%u.\n", arg, (unsigned)(flags & 0x01), data[3]);
        } else {
            hid_reply(data, 0x1d, false);
            uprintf("Refused OS %u.\n", arg);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_30(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set glyph-script override (protocol v9+)
    {
        // 0xFF: query (data[3]). Else the script index (0 = off, 1 = Tengwar, 2..);
        // any 0..0xFE is accepted, an unknown one renders the normal legend.
        // data[HID_DATA_IDX+1]: placement op, 0 keep, 1 centre, 2 top-left (enum + 1).
        // Script 0xFF with an op changes only the placement; another op is refused
        // first. Reply: data[3] script, data[4] placement (enum value).
        uint8_t arg   = data[HID_DATA_IDX];
        uint8_t place = data[HID_DATA_IDX + 1];
        memset(data, 0, length);
        uint8_t new_place = 0;
        const glyph_place_op_kind_t op = glyph_place_op_decode(place, GLYPH_PLACE_COUNT, &new_place);
        if (op == GLYPH_PLACE_OP_IS_INVALID) {
            hid_reply(data, 0x1e, false);
            raw_hid_send(data, length);
            return;
        }
        if (arg != 0xFF) {
            set_glyph_script(arg);
            uprintf("Set glyph script to %u.\n", arg);
        }
        if (op == GLYPH_PLACE_OP_IS_SET) {
            set_glyph_place(new_place);
            uprintf("Set glyph script placement to %s.\n",
                    new_place == GLYPH_PLACE_TOP_LEFT ? "top-left" : "centre");
        }
        hid_reply(data, 0x1e, true);
        data[3] = get_glyph_script();
        data[4] = get_glyph_place();
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_31(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //replay the startup ("Eden") animation on demand
    {
        // Replay Eden here and bump the nonce for the slave (split_sync.c).
        startup_anim_start();
        access_local_state()->anim_nonce++;
        memset(data, 0, length);
        hid_reply(data, 0x1f, true);
        raw_hid_send(data, length);
        uprint("Replaying startup animation.\n");
    }
    return;
}

static void hid_cmd_34(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set keycap legend size (protocol v13+)
    {
        // 0xFF: query (data[3]). Else enum poly_glyph_size (0 small, 1 medium,
        // 2 large), main legend only.
        // ⚠️ Closed range, unlike cmd 30: an unknown size would be stored but render
        // small. `latinbig` is checked at draw time (glyph_size_remap), not here.
        uint8_t arg = data[HID_DATA_IDX];
        memset(data, 0, length);
        if (arg == 0xFF) {
            hid_reply(data, 0x22, true);
            data[3] = get_glyph_size();
        } else if (arg < GLYPH_SIZE_COUNT) {
            set_glyph_size(arg);
            hid_reply(data, 0x22, true);
            data[3] = arg;
            uprintf("Set glyph size to %s.\n", glyph_size_name(arg));
        } else {
            hid_reply(data, 0x22, false);
            uprintf("Refused glyph size %u.\n", arg);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_35(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //report the host-remappable layers and their names (protocol v14+)
    {
        // Reply: "P\x23." then the payload
        //
        //     [0] total   whole payload length, THIS BYTE INCLUDED
        //     [1] count   number of layers named
        //     [2..] count NUL-terminated ASCII names, <= POLY_LAYER_NAME_MAX each
        //
        // split across as many reports as needed.
        //
        // ⚠️ The total lets the host stop by arithmetic: an unnamed layer (an empty
        // name) cannot be told from the zero fill by scanning.
        // The count is DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT, the same as
        // id_dynamic_keymap_get_layer_count, so every editor tab has a name. Payload:
        // poly_layer_names_payload() (layer_names.c, unit-tested).
        uint8_t        payload[LAYER_NAMES_PAYLOAD_MAX];
        const uint16_t used  = poly_layer_names_payload(payload);
        const uint16_t chunk = hid_payload_avail(length, 3);
        for (uint16_t off = 0; off < used; off += chunk) {
            const uint16_t n = (used - off < chunk) ? (uint16_t)(used - off) : chunk;
            memset(data, 0, length);
            hid_reply(data, 0x23, true);
            memcpy(&data[3], &payload[off], n);
            raw_hid_send(data, length);
        }
    }
    return;
}

static void hid_cmd_36(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //macro info: how many, how big, how much is in use (protocol v15+)
    {
        // Read-only: count, label stride, capacity and `used` (all macros share one
        // buffer).
        memset(data, 0, length);
        hid_reply(data, 0x24, true);
        data[3] = POLY_MACRO_COUNT;
        data[4] = POLY_MACRO_LABEL_LEN;
        uint16_t cap  = poly_macro_capacity();
        uint16_t used = poly_macro_bytes_used();
        data[5] = (uint8_t)(cap & 0xFF);
        data[6] = (uint8_t)(cap >> 8);
        data[7] = (uint8_t)(used & 0xFF);
        data[8] = (uint8_t)(used >> 8);
        // Keycap styles this firmware can draw (an unknown one shows the index).
        data[9] = POLY_MACRO_STYLE_COUNT;
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_37(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //macro body read/write, windowed (protocol v15+)
    {
        // data[2] = 0 read / 1 write, data[3..4] = offset LE, data[5] = count,
        // data[6..] = bytes (a window of the shared buffer).
        const uint8_t  header = 6;
        uint8_t        sub    = data[HID_DATA_IDX];
        uint16_t       offset = (uint16_t)data[3] | ((uint16_t)data[4] << 8);
        uint16_t       want   = data[5];
        const uint16_t avail  = hid_payload_avail(length, header);
        if (want > avail) want = avail;

        if (sub == 0) {
            uint8_t buf[64];
            poly_macro_read(offset, (uint16_t)want, buf);
            memset(data, 0, length);
            hid_reply(data, 0x25, true);
            data[3] = (uint8_t)want;
            memcpy(&data[header], buf, want);
            raw_hid_send(data, length);
        } else if (sub == 1) {
            // ⚠️ poly_macro_start() refuses a buffer whose last byte is not NUL. The
            // host sets that byte before an upload and clears it with the last
            // window, so an interrupted upload never plays.
            poly_macro_write(offset, (uint16_t)want, &data[header]);
            memset(data, 0, length);
            hid_reply(data, 0x25, true);
            raw_hid_send(data, length);
        } else {
            // Any other sub-command NACKs.
            memset(data, 0, length);
            hid_reply(data, 0x25, false);
            raw_hid_send(data, length);
        }
    }
    return;
}

static void hid_cmd_38(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //macro look get/set (protocol v15+)
    {
        // The whole appearance of one macro in one exchange:
        //   data[2]    macro id
        //   data[3]    0xFF query, else the caption byte count
        //   data[4]    style (POLY_MACRO_STYLE_*)
        //   data[5..8] icon codepoint, little-endian
        //   data[9..]  caption text
        // The reply has the same layout. One command, so a keycap never shows half
        // an appearance. ASCII only (the _Nano_ face); an unknown style is stored
        // as STYLE_INDEX (poly_macro.h).
        const uint8_t header = 9;
        uint8_t       id     = data[HID_DATA_IDX];
        uint8_t       n      = data[3];
        if (id >= POLY_MACRO_COUNT) {
            memset(data, 0, length);
            hid_reply(data, 0x26, false);
            raw_hid_send(data, length);
            return;
        }
        if (n != 0xFF) {
            const uint16_t avail = hid_payload_avail(length, header);
            if (n > avail) n = (uint8_t)avail;
            if (n > POLY_MACRO_LABEL_LEN) n = POLY_MACRO_LABEL_LEN;
            poly_macro_look_t look;
            look.style = data[4];
            look.icon  = poly_macro_icon_get(&data[5]);
            memcpy(look.text, &data[header], n);
            look.text[n] = '\0';
            poly_macro_look_set(id, &look);
            request_disp_refresh();
        }
        poly_macro_look_t look;
        poly_macro_look_get(id, &look);
        uint8_t len = (uint8_t)strlen(look.text);
        memset(data, 0, length);
        hid_reply(data, 0x26, true);
        data[3] = len;
        data[4] = look.style;
        poly_macro_icon_put(&data[5], look.icon);
        memcpy(&data[header], look.text, len);
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_39(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //crash record: read the last crash / clear the archive (protocol v16+)
    {
        // data[HID_DATA_IDX]: 0 = this half's archived crash record,
        //                     1 = the slave's record as last pulled over the link,
        //                     2 = clear (erase the flash archive, forget both copies).
        // Reply "P\x27." then [flags][48-byte poly_crash_record_t]
        // (crash_record_hid_body): flags bit0 present, bit1 fresh -- the boot
        // before this one ended in that crash. A clear answers an empty body;
        // anything else NACKs. The record's wire layout is lib/drivers/crash_record.h.
        //
        // The only way to clear the archive. ⚠️ Reading half 1 has a side effect: a
        // fresh slave record reads fresh once, then the slave is told
        // (base/crash_ack.h).
        const uint8_t which = data[HID_DATA_IDX];
        if (which > 2) {
            memset(data, 0, length);
            hid_reply(data, 0x27, false);
            raw_hid_send(data, length);
            return;
        }
        if (which == 2) {
            crash_record_clear();
            uprint("Crash archive cleared.\n");
        }
        memset(data, 0, length);
        hid_reply(data, 0x27, true);
        if (which <= 1) {
            crash_record_hid_body(which, &data[3], (uint8_t)(length - 3));
            // AFTER the body: this read still reports FRESH, later ones
            // do not, and the slave is told (base/crash_ack.h).
            crash_record_note_host_read(which);
        }
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_40(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set the idle timeout preset (protocol v18+)
    {
        // 0xFF: query. Else the preset (enum poly_idle_timeout: 0=15s 1=30s 2=45s
        // 3=1min 4=2min 5=5min). Reply: data[3] preset, data[4..5] duration in s LE
        // (so an older host can label a new preset). Closed range: unknown is NACKed.
        // Turn-off (base/turn_off.h): 0x80 + preset sets it (enum poly_turn_off:
        // 0=5min 1=10min 2=20min 3=30min 4=60min), 0xFE reads it; same reply shape
        // (the preset, not the moved deadline). data[6] echoes the request byte.
        uint8_t arg = data[HID_DATA_IDX];
        uint8_t turn_off = 0;
        memset(data, 0, length);
        if (arg == TURN_OFF_WIRE_QUERY || turn_off_wire_is_set(arg, &turn_off)) {
            if (arg != TURN_OFF_WIRE_QUERY) {
                set_turn_off(turn_off);
                uprintf("Set turn-off to preset %u (%lums, deadline %lums).\n", turn_off,
                        (unsigned long)get_turn_off_ms(), (unsigned long)get_turn_off_deadline_ms());
            }
            hid_reply(data, 0x28, true);
            data[3] = get_turn_off();
            const uint16_t secs = (uint16_t)(get_turn_off_ms() / 1000u);
            data[4] = (uint8_t)(secs & 0xFFu);
            data[5] = (uint8_t)(secs >> 8);
        } else if (arg == IDLE_TIMEOUT_WIRE_QUERY) {
            hid_reply(data, 0x28, true);
            data[3] = get_idle_timeout();
            const uint16_t secs = (uint16_t)(get_idle_timeout_ms() / 1000u);
            data[4] = (uint8_t)(secs & 0xFFu);
            data[5] = (uint8_t)(secs >> 8);
        } else if (arg < IDLE_TIMEOUT_COUNT) {
            set_idle_timeout(arg);
            // last_update is kept, so a shorter timeout can start idle at once.
            hid_reply(data, 0x28, true);
            data[3] = arg;
            const uint16_t secs = (uint16_t)(get_idle_timeout_ms() / 1000u);
            data[4] = (uint8_t)(secs & 0xFFu);
            data[5] = (uint8_t)(secs >> 8);
            uprintf("Set idle timeout to preset %u (%ums).\n", arg,
                    (unsigned int)get_idle_timeout_ms());
        } else {
            hid_reply(data, 0x28, false);
            uprintf("Refused idle timeout %u.\n", arg);
        }
        data[CMD40_REPLY_ECHO_IDX] = arg;
        raw_hid_send(data, length);
    }
    return;
}

// Cmd 44 reply flag: Flow Tap is compiled in (FLOW_TAP_TERM).
#define TAP_TERMS_FLAG_FLOW_TAP     0x01u   // Flow Tap is compiled in
#define TAP_TERMS_FLAG_AUTO_SHIFT   0x02u   // Auto Shift is compiled in (v30)
#define TAP_TERMS_FLAG_AUTO_SHIFT_ON 0x04u  // Auto Shift is on (v30)

static void hid_cmd_44(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //get/set the tap-hold terms (protocol v29+) and Auto Shift (v30+)
    {
        // Request: data[2] = op (0 query, 1 set), data[3..4] = tapping term ms,
        // data[5..6] = Flow Tap term ms, both little-endian; TAP_TERM_KEEP (0xFFFF)
        // leaves that term unchanged. v30: data[7] = Auto Shift op (0 keep, 1 off,
        // 2 on), data[8..9] = Auto Shift timeout ms (0 or 0xFFFF keep). A v29 host
        // zero-pads the report, so its sets keep Auto Shift as it is.
        // Ranges: base/tap_terms.h, closed: out of range is NACKed. All fields are
        // checked before any is applied.
        //
        // Reply (ACK and NACK alike): data[3..4] = tapping term, data[5..6] = Flow
        // Tap term, data[7] = flags (TAP_TERMS_FLAG_*), data[8..9] = Auto Shift
        // timeout. Persisted at the next settings flush (suspend / store key).
        const uint8_t  op       = hid_payload_avail(length, 2) > 0 ? data[2] : 0xFFu;
        const uint16_t tap_ms   = hid_payload_avail(length, 4) > 0 ? (uint16_t)(data[3] | (data[4] << 8)) : TAP_TERM_KEEP;
        const uint16_t flow_ms  = hid_payload_avail(length, 6) > 0 ? (uint16_t)(data[5] | (data[6] << 8)) : TAP_TERM_KEEP;
        const uint8_t  as_op    = hid_payload_avail(length, 7) > 0 ? data[7] : AUTO_SHIFT_OP_KEEP;
        uint16_t       as_ms    = hid_payload_avail(length, 9) > 0 ? (uint16_t)(data[8] | (data[9] << 8)) : AUTO_SHIFT_MS_KEEP;
        if (as_ms == TAP_TERM_KEEP) {
            as_ms = AUTO_SHIFT_MS_KEEP;
        }
        bool ok = false;
        if (op == 0) {
            ok = true;
        } else if (op == 1) {
            const bool tap_ok  = tap_ms == TAP_TERM_KEEP || tapping_term_valid(tap_ms);
            const bool flow_ok = flow_ms == TAP_TERM_KEEP || flow_tap_term_valid(flow_ms);
            const bool as_ok   = as_op <= AUTO_SHIFT_OP_ON
                                 && (as_ms == AUTO_SHIFT_MS_KEEP || auto_shift_ms_valid(as_ms));
            ok = tap_ok && flow_ok && as_ok;
            if (ok) {
                if (tap_ms != TAP_TERM_KEEP) {
                    set_poly_tapping_term(tap_ms);
                }
                if (flow_ms != TAP_TERM_KEEP) {
                    set_poly_flow_tap_term(flow_ms);
                }
                if (as_ms != AUTO_SHIFT_MS_KEEP) {
                    set_poly_auto_shift_ms(as_ms);
                }
                if (as_op != AUTO_SHIFT_OP_KEEP) {
                    set_poly_auto_shift(as_op == AUTO_SHIFT_OP_ON);
                }
                uprintf("Set tapping term %ums, flow tap term %ums, auto shift %s %ums.\n",
                        (unsigned int)get_poly_tapping_term(), (unsigned int)get_poly_flow_tap_term(),
                        get_poly_auto_shift() ? "on" : "off", (unsigned int)get_poly_auto_shift_ms());
            } else {
                uprintf("Refused tap terms %u / %u, auto shift %u / %u.\n", (unsigned int)tap_ms,
                        (unsigned int)flow_ms, (unsigned int)as_op, (unsigned int)as_ms);
            }
        }
        memset(data, 0, length);
        hid_reply(data, 0x2C, ok);
        const uint16_t cur_tap  = get_poly_tapping_term();
        const uint16_t cur_flow = get_poly_flow_tap_term();
        const uint16_t cur_as   = get_poly_auto_shift_ms();
        data[3] = (uint8_t)(cur_tap & 0xFFu);
        data[4] = (uint8_t)(cur_tap >> 8);
        data[5] = (uint8_t)(cur_flow & 0xFFu);
        data[6] = (uint8_t)(cur_flow >> 8);
        uint8_t flags = 0;
#ifdef FLOW_TAP_TERM
        flags |= TAP_TERMS_FLAG_FLOW_TAP;
#endif
#ifdef AUTO_SHIFT_ENABLE
        flags |= TAP_TERMS_FLAG_AUTO_SHIFT;
        if (get_poly_auto_shift()) {
            flags |= TAP_TERMS_FLAG_AUTO_SHIFT_ON;
        }
#endif
        data[7] = flags;
        data[8] = (uint8_t)(cur_as & 0xFFu);
        data[9] = (uint8_t)(cur_as >> 8);
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_45(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //AI mode: query / set keys / read events (protocol v31+)
    ai_hid_cmd(data, length);
}

static void hid_cmd_46(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //AI card segment into a pool slot (protocol v31+)
    ai_hid_card(data, length);
}

static void hid_cmd_47(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //key attention: the focus ripple on a key (protocol v32+)
    key_attention_hid(data, length);
}

#ifdef POLY_HOST_TUTORIAL
static void hid_cmd_49(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //host tutorial: status text, spotlight, reveal, conditions (protocol v35+)
    host_tutorial_hid(data, length);
}
#endif

// Cmd 48 operations (data[2]).
#define COMBO_OP_INFO   0u
#define COMBO_OP_GET    1u
#define COMBO_OP_SET    2u
#define COMBO_OP_COMMIT 3u
#define COMBO_INFO_FLAG_AVAILABLE 0x01u   // this build has runtime combos / tap dance
#define COMBO_COMMIT_FLAG_SLAVE   0x01u   // the other half stored the copy (its flash CRC matches)

static void hid_cmd_48(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //runtime combos and tap dance (protocol v33+)
    {
        // Request: data[2] = op.
        //   0 info    reply data[3] combo slots, data[4] tap-dance slots, data[5] record
        //             bytes, data[6] flags (bit 0: available), data[7..8] combo term ms
        //   1 get     data[3] kind (0 combo, 1 tap dance), data[4] index
        //             reply data[3] kind, data[4] index, data[5..14] the record
        //   2 set     data[3] kind, data[4] index, data[5..14] the record
        //             (RAM only; reply as for get, with the record now in RAM)
        //   3 commit  writes this half's flash sector and copies every record to the
        //             other half; reply data[3] bit 0 = the other half stored it
        // Records: base/combo_store.h. Both kinds are CLOSED: a record that fails
        // validation is NACKed and nothing changes. The DOOM monolith has no
        // runtime combos and NACKs every op (info reports flags 0).
        const uint8_t op    = hid_payload_avail(length, 2) > 0 ? data[2] : 0xFFu;
        const uint8_t kind  = hid_payload_avail(length, 3) > 0 ? data[3] : 0xFFu;
        const uint8_t index = hid_payload_avail(length, 4) > 0 ? data[4] : 0xFFu;
        uint8_t rec[POLY_COMBO_REC_BYTES];
        memset(rec, 0, sizeof(rec));
        bool ok = false;
        bool slave_ok = false;
#ifdef POLY_RUNTIME_COMBOS
        const bool available = true;
#else
        const bool available = false;
#endif
        // Not during a firmware update: the slave's flash write is skipped then.
        const bool fw_busy = fw_staging_fw_up_active() || fw_staging_commit_pending() ||
                             fw_staging_reboot_pending();
        if (op == COMBO_OP_INFO) {
            ok = available;
        } else if (op == COMBO_OP_GET) {
            ok = poly_combo_record_get(kind, index, rec);
        } else if (op == COMBO_OP_SET) {
            if (!fw_busy && hid_payload_avail(length, 5) >= POLY_COMBO_REC_BYTES) {
                memcpy(rec, &data[5], POLY_COMBO_REC_BYTES);
                ok = poly_combo_record_set(kind, index, rec);
                if (!ok) uprintf("Refused combo record kind %u index %u.\n", (unsigned)kind, (unsigned)index);
            }
            if (!ok) memset(rec, 0, sizeof(rec));
            poly_combo_record_get(kind, index, rec);   // the record as it is now
        } else if (op == COMBO_OP_COMMIT) {
            ok = available && !fw_busy;
            if (ok) {
                const uint8_t stored = poly_combos_commit();
                ok       = (stored & POLY_COMBOS_STORED_HERE) != 0;   // NACK: this half's flash failed
                slave_ok = (stored & POLY_COMBOS_STORED_OTHER) != 0;
                uprintf("Combos committed: %s; other half %s.\n", ok ? "stored" : "FLASH WRITE FAILED",
                        slave_ok ? "stored them" : "NOT confirmed");
            }
        }
        memset(data, 0, length);
        hid_reply(data, 0x30, ok);
        if (op == COMBO_OP_INFO) {
            data[3] = available ? POLY_COMBO_SLOTS : 0;
            data[4] = available ? POLY_TAP_DANCE_SLOTS : 0;
            data[5] = POLY_COMBO_REC_BYTES;
            data[6] = available ? COMBO_INFO_FLAG_AVAILABLE : 0;
#ifdef COMBO_TERM
            data[7] = (uint8_t)(COMBO_TERM & 0xFFu);
            data[8] = (uint8_t)(COMBO_TERM >> 8);
#endif
        } else if (op == COMBO_OP_GET || op == COMBO_OP_SET) {
            data[3] = kind;
            data[4] = index;
            memcpy(&data[5], rec, POLY_COMBO_REC_BYTES);
        } else if (op == COMBO_OP_COMMIT) {
            data[3] = slave_ok ? COMBO_COMMIT_FLAG_SLAVE : 0;
        }
        raw_hid_send(data, length);
    }
    return;
}

#ifdef POLYKYBD_LOOP_PROFILE
static void hid_cmd_32(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //main-loop profiler control (POLYKYBD_LOOP_PROFILE builds only)
    {
        // Lets the rig measure one workload: reset, run, read the window. Not
        // protocol-gated; without the profiler it NACKs, which tells the rig so.
        //
        // data[2] = sub-command, data[3] = page (READ only).
        const uint8_t sub  = hid_payload_avail(length, 2) > 0 ? data[2] : 0xFFu;
        const uint8_t page = hid_payload_avail(length, 3) > 0 ? data[3] : 0;
        switch (sub) {
            case 0: // RESET — zero the counters and start a fresh window
                loop_profile_reset();
                memset(data, 0, length);
                hid_reply(data, 32, true);
                raw_hid_send(data, length);
                break;
            case 1: { // READ — binary snapshot of the current window
                uint8_t body[64];
                uint8_t n = loop_profile_snapshot(page, body, (uint8_t)sizeof(body));
                memset(data, 0, length);
                hid_reply(data, 32, n > 0);
                if (n > 0) {
                    data[3] = page;
                    // 4-byte header (P, cmd, status, page).
                    const uint16_t room = hid_payload_avail(length, 4);
                    if ((uint16_t)n > room) n = (uint8_t)room;
                    memcpy(&data[4], body, n);
                }
                raw_hid_send(data, length);
                break;
            }
            case 2: // LOG — dump the console summary block immediately
                loop_profile_log_now();
                memset(data, 0, length);
                hid_reply(data, 32, true);
                raw_hid_send(data, length);
                break;
            default:
                memset(data, 0, length);
                hid_reply(data, 32, false);
                raw_hid_send(data, length);
                break;
        }
    }
    return;
}
#endif

static void hid_cmd_50(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //hardware IDs of both halves (protocol v37+)
    // Reply "P\x32." then:
    //   data[3]      flags: bit0 = data[4..11] valid, bit1 = data[12..19] valid
    //   data[4..11]  this half's flash unique ID (the half the host talks to)
    //   data[12..19] the other half's, read over the split link now
    // An ID is 8 bytes as the flash sends them. No request payload. Always ACKs:
    // a missing ID is a clear flag bit, so a slave that is unplugged or runs older
    // firmware still lets the host read the master's ID.
    (void)local_layer;
    (void)local_state;
    uint8_t own[POLY_HW_UID_LEN];
    uint8_t other[POLY_HW_UID_LEN];
    const bool own_ok   = poly_hw_uid(own);
    const bool other_ok = fw_up_query_slave_hw_uid(other);
    memset(data, 0, length);
    hid_reply(data, 50, true);
    data[3] = (uint8_t)((own_ok ? 0x01u : 0u) | (other_ok ? 0x02u : 0u));
    _Static_assert(4 + 2 * POLY_HW_UID_LEN <= RAW_EPSIZE, "cmd 50 reply must fit one report");
    if (length >= 4 + 2 * POLY_HW_UID_LEN) {
        memcpy(&data[4], own, POLY_HW_UID_LEN);
        memcpy(&data[4 + POLY_HW_UID_LEN], other, POLY_HW_UID_LEN);
    }
    raw_hid_send(data, length);
}

static void hid_cmd_51(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //user language slots (protocol v41+)
    {
        // Request: data[2] = op, data[3] = slot (0 .. ULANG_SLOTS-1).
        //   0 info    reply data[5] slots, [6] keys, [7] variants, [8] words per cell,
        //             [9] flags (bit 0 available, 1 filled, 2 override, 3 the other
        //             half matches), [10..18] the 9-byte tag, [19] the overridden
        //             built-in in the byte form (0xFF none or no byte form), [20..23]
        //             legend CRC32 LE, [24] the slot's language number in the byte
        //             form (252..254 for the numbers 8189..8191, else 0xFF), [25] largest
        //             chunk (v48), [26..27] the overridden built-in LE (0xFFFF none),
        //             [28..29] the language number LE (v49; 8176 + index since v51).
        //             [5] is 16 since v51.
        //   1 begin   [4] flags (bit 0 override), [5..13] the 9-byte tag (v48). An
        //             override has the tag of a built-in, a new language none of a
        //             built-in or another slot. Checks the tag rules, then erases the
        //             slot; the board leaves it meanwhile. v53: with bit 1 of [4],
        //             [14..15] LE is the built-in language whose flag the slot shows;
        //             without it the keyboard chooses the flag (the override's, else one
        //             of the tag's country). Info [37..38] LE: that number, 0xFFFF none.
        //             v54: the number 0xFFFE is an own flag picture: 280 bytes and their
        //             CRC32 LE follow the legends in op 2 (offset 3456 on), and op 5 reads
        //             the 280 bytes there. Info [39..42] LE: that CRC32, else 0.
        //             v56: bit 2 of [4] says the language is written from left to right,
        //             bit 3 from right to left (its brackets are drawn mirrored). Without
        //             both, the letters decide. Info [43]: 0 no choice, 1 left to right,
        //             2 right to left.
        //   2 data    [4..5] offset LE, [6] length (1..56), [7..] legend bytes, in order
        //   3 commit  [4..7] CRC32 LE of all ULANG_CELLS_BYTES legend bytes. Checks the
        //             legends, writes the magic and the CRCs; the copy to the other
        //             half follows in housekeeping (info bit 3 reports it).
        //   4 clear   empties the slot
        //   5 read    [4..5] offset LE, [6] length (1..56); reply [5..6] offset, [7]
        //             length, [8..] the bytes of a filled slot
        // What the keys of a slot type (v52, base/user_lang_output.h), and what they show
        // with Shift + AltGr (v55: a section of version 2):
        //   0 info    also [30..31] the output length LE (0: none), [32..35] the CRC32
        //             LE at the end of the outputs, [36] the typing mode of op 10. Bit 3
        //             of [9] covers the outputs too.
        //   6 begin   [4..5] length LE of the outputs; 0 removes them. The slot must be
        //             filled. A begin of the legends (op 1) and a clear remove them too.
        //   7 data    as op 2
        //   8 commit  [4..7] the last 4 bytes of the outputs (their CRC32)
        //   9 read    as op 5
        //  10 typing  [4] 0 physical keys, 1 remaps only, 2 remaps and Unicode, 3 and 4 also
        //             the legends of a language without outputs (base/legend_typing.h), 3 on
        //             a computer with the US layout; 0xFF asks.
        //             Reply [5] the mode. RAM only, 0 after a boot; for every slot.
        // Reply: data[3] status (ULANG_OK or ULANG_ERR_*, base/user_lang_store.h),
        // data[4] the slot. Format: base/user_lang_store.h. The DOOM monolith has no
        // slots: info reports flags 0 and every other op is NACKed.
        const uint8_t op   = hid_payload_avail(length, 2) > 0 ? data[2] : 0xFFu;
        const uint8_t slot = hid_payload_avail(length, 3) > 0 ? data[3] : 0xFFu;
        uint8_t status = ULANG_ERR_SLOT;
        uint8_t reply[3 + 56];   // the read reply: offset, length, up to 56 bytes
        uint8_t reply_len = 0;
        memset(reply, 0, sizeof(reply));
#ifdef POLY_USER_LANG
        if (op == 0) {
            ulang_header_t h;
            bool other = false;
            if (slot < ULANG_SLOTS) {
                const bool filled = user_lang_slot_info(slot, &h, &other);
                status   = ULANG_OK;
                reply[0] = ULANG_SLOTS;
                reply[1] = ULANG_KEYS;
                reply[2] = ULANG_VARIANTS;
                reply[3] = ULANG_CELL_WORDS;
                reply[4] = (uint8_t)(0x01u | (filled ? 0x02u : 0u) |
                                     (filled && (h.flags & ULANG_FLAG_OVERRIDE) ? 0x04u : 0u) | (other ? 0x08u : 0u));
                const poly_lang_t base = filled ? ulang_base(&h) : LANG_NONE;
                if (filled) {
                    memcpy(&reply[5], h.tag, ULANG_TAG_BYTES);
                    reply[14] = lang_to_byte(base);
                    reply[15] = (uint8_t)h.cells_crc;
                    reply[16] = (uint8_t)(h.cells_crc >> 8);
                    reply[17] = (uint8_t)(h.cells_crc >> 16);
                    reply[18] = (uint8_t)(h.cells_crc >> 24);
                } else {
                    reply[14] = LANG_BYTE_NONE;
                }
                const poly_lang_t num = user_lang_number(slot);
                reply[19] = lang_to_byte(num);
                reply[20] = 56;
                reply[21] = (uint8_t)(base & 0xFFu);
                reply[22] = (uint8_t)(base >> 8);
                reply[23] = (uint8_t)(num & 0xFFu);
                reply[24] = (uint8_t)(num >> 8);
                uint32_t       out_crc = 0;
                const uint16_t out_len = user_lang_out_info(slot, &out_crc);
                reply[25] = (uint8_t)out_len;
                reply[26] = (uint8_t)(out_len >> 8);
                reply[27] = (uint8_t)out_crc;
                reply[28] = (uint8_t)(out_crc >> 8);
                reply[29] = (uint8_t)(out_crc >> 16);
                reply[30] = (uint8_t)(out_crc >> 24);
                reply[31] = user_lang_typing();
                uint32_t          pic_crc = 0;
                const poly_lang_t chosen  = user_lang_picture(slot, &pic_crc) != NULL ? (poly_lang_t)ULANG_FLAG_PICTURE
                                                                                      : user_lang_chosen_flag(slot);
                reply[32] = (uint8_t)(chosen & 0xFFu);
                reply[33] = (uint8_t)(chosen >> 8);
                reply[34] = (uint8_t)pic_crc;
                reply[35] = (uint8_t)(pic_crc >> 8);
                reply[36] = (uint8_t)(pic_crc >> 16);
                reply[37] = (uint8_t)(pic_crc >> 24);
                reply[38] = user_lang_direction(num);
                reply_len = 39;
            }
        } else if (op == 1) {
            if (hid_payload_avail(length, 4) >= 1u + ULANG_TAG_BYTES) {
                // The flag bit without its two bytes keeps the bit: user_lang_begin refuses it.
                const bool        with_flag = (data[4] & ULANG_REQ_FLAG) != 0u &&
                                              hid_payload_avail(length, 4) >= 1u + ULANG_TAG_BYTES + 2u;
                const poly_lang_t flag      = with_flag ? (poly_lang_t)(data[14] | (data[15] << 8)) : LANG_NONE;
                const uint8_t     flags     = ulang_req_strip(with_flag ? (uint8_t)(data[4] & ~ULANG_REQ_FLAG) : data[4]);
                status = with_flag && flag == LANG_NONE
                             ? ULANG_ERR_FLAG
                             : user_lang_begin(slot, flags, &data[5], builtin_with_tag(&data[5]), flag,
                                               ulang_req_dir(data[4]));
            }
        } else if (op == 2 || op == 7) {
            const uint16_t off = (uint16_t)(data[4] | (data[5] << 8));
            const uint8_t  n   = hid_payload_avail(length, 6) > 0 ? data[6] : 0;
            status = ULANG_ERR_OFFSET;
            if (n >= 1 && n <= 56 && hid_payload_avail(length, 7) >= n) {
                status = op == 2 ? user_lang_chunk(slot, off, &data[7], n) : user_lang_out_chunk(slot, off, &data[7], n);
            }
        } else if (op == 3 || op == 8) {
            if (hid_payload_avail(length, 4) >= 4) {
                const uint32_t crc = (uint32_t)data[4] | ((uint32_t)data[5] << 8) |
                                     ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
                status = op == 3 ? user_lang_commit(slot, crc) : user_lang_out_commit(slot, crc);
                uprintf("User language slot %u: %s %s (status %u).\n", (unsigned)slot, op == 3 ? "commit" : "outputs",
                        status == ULANG_OK ? "stored" : "REFUSED", (unsigned)status);
            }
        } else if (op == 4) {
            status = user_lang_clear(slot);
        } else if (op == 6) {
            if (hid_payload_avail(length, 4) >= 2) {
                status = user_lang_out_begin(slot, (uint16_t)(data[4] | (data[5] << 8)));
            }
        } else if (op == 10) {
            const uint8_t typing = hid_payload_avail(length, 4) > 0 ? data[4] : 0xFEu;
            if (typing == 0xFFu || user_lang_set_typing(typing)) {
                status    = ULANG_OK;
                reply[0]  = user_lang_typing();
                reply_len = 1;
            }
        } else if (op == 5 || op == 9) {
            const uint16_t off = (uint16_t)(data[4] | (data[5] << 8));
            const uint8_t  n   = data[6];
            status = ULANG_ERR_OFFSET;
            if (n >= 1 && n <= 56 && (op == 5 ? user_lang_read(slot, off, &reply[3], n) : user_lang_out_read(slot, off, &reply[3], n))) {
                status    = ULANG_OK;
                reply[0]  = (uint8_t)off;
                reply[1]  = (uint8_t)(off >> 8);
                reply[2]  = n;
                reply_len = (uint8_t)(3u + n);
            }
        }
        if (status == ULANG_OK) request_disp_refresh();
#else
        if (op == 0 && slot < ULANG_SLOTS) {
            status    = ULANG_OK;
            reply_len = 18;          // all zero: flags 0 = not available
        }
#endif
        memset(data, 0, length);
        hid_reply(data, 0x33, status == ULANG_OK);
        data[3] = status;
        data[4] = slot;
        memcpy(&data[5], reply, reply_len);
        raw_hid_send(data, length);
    }
    return;
}

static void hid_cmd_unknown(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) {
    if (hid_fw_up_receive(data, length)) {
        return;
    }
    if (hid_fontpack_receive(data, length)) {
        return;
    }
    printf("Unknown command: %u.\n", data[HID_CMD_IDX]);
    data[2] = '!';
    raw_hid_send(data, length);
    return;
}

// One row per command id. A missing row (or an id past the end) goes to
// hid_cmd_unknown(), which offers the report to the firmware-update and font-pack
// transports before NACKing it.
typedef void (*hid_cmd_fn)(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state);

typedef struct {
    hid_cmd_fn fn;
    uint8_t    flags;
} hid_cmd_t;

static void hid_cmd_52(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //screen effect over the keycaps (protocol v42+)
    (void)local_layer;
    (void)local_state;
    screen_fx_hid(data, length);
}

// Language set: a host that knows this set version and CRC (lang_sets.json) needs
// only the user slots; otherwise it pages the codes with op 1. cmd 27 remains.
//   op 0 (info)  reply: [3..4] set version, [5..8] CRC32 of the built-in codes,
//                [9..10] NUM_LANG, [11] count of slot codes, then 4 bytes per slot code
//                (filled slots with a new code; an override has its built-in's code)
//   op 1 (codes) request: [3..4] first index. reply: [3..4] first index, [5] count n,
//                then n 4-character codes (built-ins only), n <= LANG_SET_CODES_PER_REPORT
//   op 2 (tags, v47) request: [3..4] first index. reply: [3..4] first index, [5] count n,
//                then n 9-byte language tags (k_lang_tags), n <= LANG_SET_TAGS_PER_REPORT
//   op 3 (info, v47) reply: as op 0, with [5..8] the CRC32 of the tags
//                (LANG_SET_TAG_CRC32) and 9 bytes per slot tag after [11]
//   ⚠️ op 0 and op 3 list user languages 0..2 only (ULANG_LIST_V49), like cmd 27:
//                the frozen table has codes for those only. op 4 lists every one.
//   op 4 (user languages, v51) request: [3..4] first index. reply: [3] first index,
//                [4] number of user languages (ULANG_SLOTS), [5] count n, then n entries
//                of LANG_SET_SLOT_BYTES: [0] flags (bit 0 filled, bit 1 override), [1..4]
//                the 4-character code (cmd 7 and 9; zeros when empty), [5..13] the 9-byte
//                tag. Index i is language number 8176 + i (base/lang_num.h).
// All numbers little-endian. A first index at or past NUM_LANG, or another op, is NACKed.
#define LANG_SET_CODES_PER_REPORT 14u   // (64 - 3 header - 3 fields) / 4
#define LANG_SET_TAGS_PER_REPORT  6u    // (64 - 3 header - 3 fields) / 9
_Static_assert(6u + LANG_SET_TAGS_PER_REPORT * LANG_TAG_BYTES <= HID_REPORT_SIZE,
               "a cmd 53 tags page no longer fits one report");
_Static_assert(12u + ULANG_LIST_V49 * LANG_TAG_BYTES <= HID_REPORT_SIZE,
               "the cmd 53 op 3 reply no longer fits one report");
#define LANG_SET_SLOT_BYTES       14u   // flags, code, tag
#define LANG_SET_SLOTS_PER_REPORT 4u    // (64 - 3 header - 3 fields) / 14
_Static_assert(6u + LANG_SET_SLOTS_PER_REPORT * LANG_SET_SLOT_BYTES <= HID_REPORT_SIZE,
               "a cmd 53 slots page no longer fits one report");

static void lang_set_info(uint8_t *data, uint32_t crc) {
    data[3]  = (uint8_t)(LANG_SET_VERSION & 0xFFu);
    data[4]  = (uint8_t)(LANG_SET_VERSION >> 8);
    data[5]  = (uint8_t)(crc & 0xFFu);
    data[6]  = (uint8_t)((crc >> 8) & 0xFFu);
    data[7]  = (uint8_t)((crc >> 16) & 0xFFu);
    data[8]  = (uint8_t)(crc >> 24);
    data[9]  = (uint8_t)(NUM_LANG & 0xFFu);
    data[10] = (uint8_t)((uint16_t)NUM_LANG >> 8);
}
_Static_assert(6u + LANG_SET_CODES_PER_REPORT * 4u <= HID_REPORT_SIZE,
               "a cmd 53 codes page no longer fits one report");
_Static_assert(12u + ULANG_LIST_V49 * 4u <= HID_REPORT_SIZE,
               "the cmd 53 info reply no longer fits one report");

static void hid_cmd_53(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //language set (protocol v46+, tags v47+)
    (void)local_layer;
    (void)local_state;
    const uint8_t op    = data[HID_DATA_IDX];
    const uint16_t first = (uint16_t)(data[HID_DATA_IDX + 1] | ((uint16_t)data[HID_DATA_IDX + 2] << 8));
    memset(data, 0, length);
    if (op == 0u) {
        hid_reply(data, 53, true);
        lang_set_info(data, LANG_SET_CRC32);
        data[11] = user_lang_list_codes((char *)&data[12], ULANG_LIST_V49);
    } else if (op == 3u) {
        // The tags of the slots op 0 lists, in the same order (v48: the slot's own tag).
        char codes[ULANG_LIST_V49 * 4u];
        const uint8_t n = user_lang_list_codes(codes, ULANG_LIST_V49);
        hid_reply(data, 53, true);
        lang_set_info(data, LANG_SET_TAG_CRC32);
        data[11] = n;
        for (uint8_t i = 0; i < n; i++) {
            const uint8_t *tag = user_lang_tag(user_lang_find_code(ulang_code_u32(&codes[i * 4u])));
            if (tag != NULL) memcpy(&data[12u + i * LANG_TAG_BYTES], tag, LANG_TAG_BYTES);
        }
    } else if (op == 4u && first < ULANG_SLOTS) {
        const uint8_t left = (uint8_t)(ULANG_SLOTS - first);
        const uint8_t n    = (uint8_t)(left < LANG_SET_SLOTS_PER_REPORT ? left : LANG_SET_SLOTS_PER_REPORT);
        hid_reply(data, 53, true);
        data[3] = (uint8_t)first;
        data[4] = ULANG_SLOTS;
        data[5] = n;
        for (uint8_t i = 0; i < n; i++) {
            uint8_t *e = &data[6u + i * LANG_SET_SLOT_BYTES];
            const poly_lang_t lang = user_lang_number((uint8_t)(first + i));
            const uint8_t *tag = user_lang_tag(lang);
            if (tag == NULL) continue;                       // empty: all zero
            e[0] = (uint8_t)(0x01u | (user_lang_base(lang) != LANG_NONE ? 0x02u : 0u));
            user_lang_code(lang, (char *)&e[1]);
            memcpy(&e[5], tag, LANG_TAG_BYTES);
        }
    } else if (op == 2u && first < NUM_LANG) {
        const uint16_t left = (uint16_t)(NUM_LANG - first);
        const uint8_t  n    = (uint8_t)(left < LANG_SET_TAGS_PER_REPORT ? left : LANG_SET_TAGS_PER_REPORT);
        hid_reply(data, 53, true);
        data[3] = (uint8_t)(first & 0xFFu);
        data[4] = (uint8_t)(first >> 8);
        data[5] = n;
        memcpy(&data[6], &k_lang_tags[first * LANG_TAG_BYTES], (size_t)n * LANG_TAG_BYTES);
    } else if (op == 1u && first < NUM_LANG) {
        const uint16_t left = (uint16_t)(NUM_LANG - first);
        const uint8_t  n    = (uint8_t)(left < LANG_SET_CODES_PER_REPORT ? left : LANG_SET_CODES_PER_REPORT);
        hid_reply(data, 53, true);
        data[3] = (uint8_t)(first & 0xFFu);
        data[4] = (uint8_t)(first >> 8);
        data[5] = n;
        memcpy(&data[6], &k_lang_codes[first * 4u], (size_t)n * 4u);
    } else {
        hid_reply(data, 53, false);
    }
    raw_hid_send(data, length);
}

// The command is part of a bulk overlay or mapping burst (see raw_hid_receive()).
#define HID_CMD_OVERLAY_BURST 0x01u

static void hid_cmd_54(uint8_t *data, uint8_t length, const poly_layer_t *local_layer, poly_sync_t *local_state) { //regional flags mask (protocol v50+)
    (void)local_layer;
    (void)local_state;
    // data[2]: REGIONAL_OP_GET or REGIONAL_OP_SET; for SET data[3..10] the 64-bit mask,
    // little-endian (bit n: the regional flag with bit n in lang/regional_flags.yaml).
    // Reply data[3..10]: the mask now in use. Bits no flag uses are stored as sent.
    const uint8_t op = data[HID_DATA_IDX];
    uint64_t mask = 0;
    for (uint8_t i = 0; i < 8u; i++) mask |= (uint64_t)data[HID_DATA_IDX + 1u + i] << (8u * i);
    memset(data, 0, length);
    if (op == REGIONAL_OP_SET) {
        regional_flags_set(mask);
    } else if (op != REGIONAL_OP_GET) {
        hid_reply(data, REGIONAL_CMD, false);
        raw_hid_send(data, length);
        return;
    }
    hid_reply(data, REGIONAL_CMD, true);
    mask = get_regional_mask();
    for (uint8_t i = 0; i < 8u; i++) data[3u + i] = (uint8_t)(mask >> (8u * i));
    raw_hid_send(data, length);
}

static const hid_cmd_t s_hid_cmds[] = {
    [6] = {hid_cmd_6, 0},
    [7] = {hid_cmd_7, 0},
    [8] = {hid_cmd_8, 0},
    [9] = {hid_cmd_9, 0},
    [10] = {hid_cmd_10, HID_CMD_OVERLAY_BURST},
    [11] = {hid_cmd_11, HID_CMD_OVERLAY_BURST},
    [12] = {hid_cmd_12, HID_CMD_OVERLAY_BURST},
    [13] = {hid_cmd_13, 0},
    [14] = {hid_cmd_14, 0},
    [15] = {hid_cmd_15, 0},
    [16] = {hid_cmd_16, HID_CMD_OVERLAY_BURST},
    [17] = {hid_cmd_17, HID_CMD_OVERLAY_BURST},
    [18] = {hid_cmd_18, HID_CMD_OVERLAY_BURST},
    [19] = {hid_cmd_19, HID_CMD_OVERLAY_BURST},
    [20] = {hid_cmd_20, 0},
    [21] = {hid_cmd_21, HID_CMD_OVERLAY_BURST},
    [22] = {hid_cmd_22, 0},
    [23] = {hid_cmd_23, 0},
    [24] = {hid_cmd_24, 0},
    [25] = {hid_cmd_25, 0},
    [26] = {hid_cmd_26, 0},
    [27] = {hid_cmd_27, 0},
    [28] = {hid_cmd_28, 0},
    [29] = {hid_cmd_29, 0},
    [30] = {hid_cmd_30, 0},
    [31] = {hid_cmd_31, 0},
#ifdef POLYKYBD_LOOP_PROFILE
    [32] = {hid_cmd_32, 0},
#endif
    [33] = {hid_cmd_33, HID_CMD_OVERLAY_BURST},
    [34] = {hid_cmd_34, 0},
    [35] = {hid_cmd_35, 0},
    [36] = {hid_cmd_36, 0},
    [37] = {hid_cmd_37, 0},
    [38] = {hid_cmd_38, 0},
    [39] = {hid_cmd_39, 0},
    [40] = {hid_cmd_40, 0},
    [41] = {hid_cmd_41, HID_CMD_OVERLAY_BURST},
    [42] = {hid_cmd_42, HID_CMD_OVERLAY_BURST},
    [43] = {hid_cmd_43, 0},
    [44] = {hid_cmd_44, 0},
    [45] = {hid_cmd_45, 0},
    [46] = {hid_cmd_46, 0},
    [47] = {hid_cmd_47, 0},
    [48] = {hid_cmd_48, 0},
#ifdef POLY_HOST_TUTORIAL
    [49] = {hid_cmd_49, 0},   // not in the DOOM monolith: NACKed as unknown there
#endif
    [50] = {hid_cmd_50, 0},
    [51] = {hid_cmd_51, 0},
    [52] = {hid_cmd_52, 0},
    [53] = {hid_cmd_53, 0},
    [54] = {hid_cmd_54, 0},
};

void raw_hid_receive(uint8_t *data, uint8_t length) {
    if (length<1) {
        return;
    }
#ifdef USE_CORE1
    // A host report means a host is attached and reading the console, so this is
    // where a core1 stall found while nobody was listening gets reported.
    core1_stall_report();
#endif

    if(data[0] == id_custom_save || data[0] == 'P') {
        hid_usb_watch_note_cmd(data[1]);
        // While DOOM uses the overlay pool, drop the pool-writing bulk commands
        // without a reply (they are ACKless).
        if (doom_hid_frozen(data[1])) {
            return;
        }
        // Crash-record breadcrumb: a watchdog timeout inside a handler names the
        // command. Housekeeping resets the tag to LOOP on its next pass.
        (void)crash_phase_enter(CRASH_PHASE_HID, data[1]);
        const poly_layer_t* local_layer = get_local_layer();
        poly_sync_t* local_state = access_local_state();
        // Bulk overlay/mapping commands (10, 11, 12, 16-19, 21, 33, 41, 42) carry
        // HID_CMD_OVERLAY_BURST. Two markers:
        //  - note_overlay_activity() timestamps the burst so sync_and_refresh_displays()
        //    can coalesce the many per-report renders of a program switch into one.
        //  - loop_profile_note_overlay_cmd() tags the iteration for the timing profiler
        //    (no-op unless POLYKYBD_LOOP_PROFILE).
        const hid_cmd_t *cmd = data[1] < ARRAY_SIZE(s_hid_cmds) ? &s_hid_cmds[data[1]] : NULL;
        if (cmd && (cmd->flags & HID_CMD_OVERLAY_BURST)) {
            note_overlay_activity();
            loop_profile_note_overlay_cmd();
        }
        if (cmd && cmd->fn) {
            cmd->fn(data, length, local_layer, local_state);
        } else {
            hid_cmd_unknown(data, length, local_layer, local_state);
        }
    }
    #ifdef DYNAMIC_KEYMAP_ENABLE
    else {
        legacy_command_kb(data, length);
    }
    #endif
}

#ifdef POLYKYBD_HIL
// ---- HIL-only watch on the raw HID reply endpoint ----
// QMK drops a reply silently when the driver is not USB_ACTIVE, waits 0 ms after a
// timed-out send (until the next completed IN transfer), and queues behind a stuck
// transfer. This logs those cases.
// usb_report_handling.h has `const` return types, refused by -Werror=ignored-qualifiers.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wignored-qualifiers"
#include "usb_driver.h"
#pragma GCC diagnostic pop
#include "usb_endpoints.h"
extern usb_endpoint_in_t usb_endpoints_in[USB_ENDPOINT_IN_COUNT];

#define RAW_WATCH_STUCK_MS 200u

typedef struct {
    uint8_t state;       // usbGetDriverStateI()
    bool    timed_out;   // the raw IN endpoint's flag
    bool    sending;     // an IN transfer is in progress
    bool    queued;      // the output queue holds a report
} raw_watch_t;

static raw_watch_t raw_watch_read(void) {
    usb_endpoint_in_t* ep = &usb_endpoints_in[USB_ENDPOINT_IN_RAW];
    raw_watch_t w;
    osalSysLock();
    w.state     = (uint8_t)usbGetDriverStateI(&USB_DRIVER);
    w.timed_out = ep->timed_out;
    w.sending   = w.state == USB_ACTIVE && usbGetTransmitStatusI(&USB_DRIVER, RAW_IN_EPNUM);
    w.queued    = !obqIsEmptyI(&ep->obqueue);
    osalSysUnlock();
    return w;
}

#define RAW_WATCH_NO_CMD 0xFFFFu

static void raw_watch_print(const char* what, uint16_t cmd, const raw_watch_t* w) {
    uprintf("USB watch %lu ms: %s", (unsigned long)timer_read32(), what);
    if (cmd != RAW_WATCH_NO_CMD) uprintf(" %u", (unsigned)cmd);
    uprintf(": state=%u%s timed_out=%u sending=%u queued=%u\n", (unsigned)w->state,
            w->state == USB_ACTIVE ? " (active)" : "", (unsigned)w->timed_out,
            (unsigned)w->sending, (unsigned)w->queued);
}

void hid_usb_watch_tick(void) {
    static uint8_t  s_last  = 0xFF;   // state | timed_out << 7; 0xFF before the first read
    static uint32_t s_busy0 = 0;      // when sending or queued was first seen
    static bool     s_busy  = false;
    static bool     s_stuck = false;
    if (!is_keyboard_master()) return;
    const raw_watch_t w   = raw_watch_read();
    const uint8_t     key = (uint8_t)(w.state | (w.timed_out ? 0x80u : 0u));
    if (key != s_last) {
        raw_watch_print(s_last == 0xFF ? "start" : "changed", RAW_WATCH_NO_CMD, &w);
        s_last = key;
    }
    const bool busy = w.sending || w.queued;
    if (busy && !s_busy) s_busy0 = timer_read32();
    if (busy && !s_stuck && timer_elapsed32(s_busy0) >= RAW_WATCH_STUCK_MS) {
        s_stuck = true;
        raw_watch_print("reply endpoint busy for 200 ms", RAW_WATCH_NO_CMD, &w);
    }
    if (!busy && s_stuck) {
        s_stuck = false;
        uprintf("USB watch %lu ms: reply endpoint free after %lu ms\n",
                (unsigned long)timer_read32(), (unsigned long)timer_elapsed32(s_busy0));
    }
    s_busy = busy;
}

void hid_usb_watch_note_cmd(uint8_t cmd) {
    const raw_watch_t w = raw_watch_read();
    if (w.state == USB_ACTIVE && !w.timed_out) return;
    raw_watch_print("reply to cmd", cmd, &w);
}
#endif

