// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// API: ime_candidates.h.

#include "ime_candidates.h"

#include <string.h>

#include QMK_KEYBOARD_H
#include "raw_hid.h"
#include "split_util.h"                 // is_transport_connected()
#include "transactions.h"               // USER_SYNC_DYNAMIC_KEYMAP_DATA
#include "ime_convert.h"
#include "user_lang_type.h"
#include "poly_keymap_internal.h"      // poly_keycode_at(), LATIN_PICKER_MOD
#include "keycode_helper.h"            // KC_LAT_PAGE_*
#include "layers.h"
#include "poly_keymap.h"               // render_key_main_only()
#include "base/fontpack.h"             // g_all_fonts
#include "base/overlay.h"
#include "base/update.h"               // request_disp_refresh(), update_performed()
#include "lib/display/fill_overlay.h"  // prc_strip_*
#include "lib/drivers/disp_array.h"     // kdisp_*, BUFFER_X, SCREEN_WIDTH
#include "lib/split_link/bridge_helper.h"
#include "lib/split_link/side.h"
#include "lib/split_link/split_sync.h"
#include "lib/system/state.h"
#include "doom/doom_mode.h"
#include "features/anim/tutorial.h"

// The header of one strip: slot LE (bit 15: clear the slot first), top, left, height, width, length.
#define STRIP_HDR 7u
#define STRIP_FIRST 0x8000u
#define READ_HDR 11u
#define ANSWER_HDR 8u

#ifdef POLY_USER_LANG
#define RELAY_RETRY_MS 100u

typedef struct {
    uint8_t  serial; // of the text the list is for
    uint8_t  count;
    uint8_t  pages;  // page << 4 | number of pages
    uint16_t small[IME_CANDIDATES], large[IME_CANDIDATES];
} list_t;

static list_t        s_list;
static bool          s_relay = true;   // boot: the slave may still show a list
static uint32_t      s_relay_at;
static volatile bool s_staged;         // slave: written by the split thread
static uint8_t       s_staged_report[IME_SHOW_BYTES];

static uint16_t get16(const uint8_t* p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}

static bool parse(const uint8_t* report, list_t* list) {
    list->serial = report[3];
    list->count  = report[4];
    list->pages  = report[5];
    if (list->count > IME_CANDIDATES) return false;
    for (uint8_t i = 0; i < IME_CANDIDATES; i++) {
        list->small[i] = get16(&report[6u + 2u * i]);
        list->large[i] = get16(&report[6u + 2u * (IME_CANDIDATES + i)]);
        if ((list->small[i] >= NUM_OVERLAY_SLOTS && list->small[i] != IME_NO_SLOT) || (list->large[i] >= NUM_OVERLAY_SLOTS && list->large[i] != IME_NO_SLOT)) return false;
    }
    return true;
}

static void adopt(const list_t* list) {
    s_list = *list;
    request_disp_refresh();
}

static void put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static bool relay(void) {
    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof msg);
    uint8_t* r = msg.commands;
    r[0]       = 'P';
    r[1]       = IME_CMD;
    r[2]       = IME_OP_SHOW;
    r[3]       = s_list.serial;
    r[4]       = s_list.count;
    r[5]       = s_list.pages;
    for (uint8_t i = 0; i < IME_CANDIDATES; i++) {
        put16(&r[6u + 2u * i], s_list.small[i]);
        put16(&r[6u + 2u * (IME_CANDIDATES + i)], s_list.large[i]);
    }
    return sync_succeeded(send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, (uint8_t)(sizeof(msg.crc32) + IME_SHOW_BYTES), 3));
}

bool ime_candidates_slave_receive(const uint8_t* report, uint8_t length) {
    list_t list;
    if (length < IME_SHOW_BYTES || report[1] != IME_CMD || report[2] != IME_OP_SHOW || !parse(report, &list)) return false;
    chSysLock();
    memcpy(s_staged_report, report, sizeof s_staged_report);
    s_staged = true;
    chSysUnlock();
    return true;
}

static uint8_t waiting(void) {
    uint8_t n;
    return user_lang_type_text(0, NULL, 0, &n);
}

void ime_candidates_tick(void) {
    if (!is_keyboard_master()) {
        if (!s_staged) return;
        uint8_t report[IME_SHOW_BYTES];
        chSysLock();
        memcpy(report, s_staged_report, sizeof report);
        s_staged = false;
        chSysUnlock();
        list_t list;
        if (parse(report, &list)) adopt(&list);
        return;
    }
    // Typed, dropped or picked: nothing waits any more. Or nobody converts it.
    if (s_list.count && (!waiting() || !ime_convert_host_there())) {
        s_list.count = 0;
        s_relay      = true;
        s_relay_at   = timer_read32();
        request_disp_refresh();
    }
    if (!s_relay || (int32_t)(timer_read32() - s_relay_at) < 0 || !is_transport_connected()) return;
    s_relay = !relay();
    if (s_relay) s_relay_at = timer_read32() + RELAY_RETRY_MS;
}

int8_t ime_candidate_key(uint8_t row, uint8_t col) {
    const poly_layer_t* layer = get_local_layer();
    if (row >= MATRIX_ROWS || col >= MATRIX_COLS) return -1;
    if (get_highest_layer(layer->layer) != _ADDLANG1) {
        // Only the master asks for these: the keycap is the same as while typing. Also before the
        // list is there, because a fast typist does not wait for it: the host knows the candidates.
        if (!user_lang_type_digits_pick() || (get_mods() | get_oneshot_mods())) return -1;
        const uint16_t digit = display_keycode_at(layer, row, col);
        return digit >= KC_1 && digit <= KC_0 ? (int8_t)(digit - KC_1) : -1;
    }
    if (!s_list.count || layer->remap_mode != LATIN_REMAP_OFF || (layer->mods & LATIN_PICKER_MOD)) return -1;
    // The digit is on the layer below, wherever the user put it.
    const uint16_t kc = poly_keycode_at(layer->def_layer, row, col);
    if (kc >= KC_1 && kc <= KC_0) return kc - KC_1 < s_list.count ? (int8_t)(kc - KC_1) : -1;
    if ((s_list.pages & 0x0Fu) < 2u) return -1;
    const uint16_t arrow = poly_keycode_at(_ADDLANG1, row, col);
    return arrow == KC_LAT_PAGE_PREV ? IME_KEY_PAGE_PREV : arrow == KC_LAT_PAGE_NEXT ? IME_KEY_PAGE_NEXT : -1;
}

bool ime_candidates_record(const keyrecord_t* record) {
    if (!record->event.pressed) return false;
    const int8_t key = ime_candidate_key(record->event.key.row, record->event.key.col);
    if (key < 0) return false;
    const uint8_t open = ime_convert_request().kind;
    if (open != IME_ASK_SPACE && open != IME_ASK_PICK) {   // the text of those is as good as typed
        ime_convert_ask(key == IME_KEY_PAGE_PREV ? IME_ASK_PAGE_PREV : key == IME_KEY_PAGE_NEXT ? IME_ASK_PAGE_NEXT : IME_ASK_PICK, (uint8_t)key);
    }
    update_performed();
    return true;
}

bool ime_candidates_render(uint8_t row, uint8_t col, uint16_t keycode, led_t state, uint8_t mods) {
    if (!s_list.count || tutorial_active()) return false;
    const poly_layer_t* layer = get_local_layer();
    if (get_highest_layer(layer->layer) == _ADDLANG1) {
        const int8_t key = ime_candidate_key(row, col);
        if (key < 0) return false;
        kdisp_set_buffer(0x00);
        if (key >= IME_CANDIDATES) {
            kdisp_write_gfx_text(g_all_fonts, g_all_font_count, BUFFER_X, 23,
                                 kdisp_page_key_legend(key == IME_KEY_PAGE_PREV ? ICON_LEFT[0] : ICON_RIGHT[0], s_list.pages >> 4, s_list.pages & 0x0Fu));
        } else if (s_list.large[key] != IME_NO_SLOT) {
            kdisp_draw_bitmap(BUFFER_X, 0, get_overlay(s_list.large[key]), SCREEN_WIDTH, SCREEN_HEIGHT);
        } else if (s_list.small[key] != IME_NO_SLOT) {     // the large one is on its way
            kdisp_draw_bitmap(BUFFER_X, 0, get_overlay(s_list.small[key]), SCREEN_WIDTH, SCREEN_HEIGHT);
        }
        return true;
    }
    // Ctrl, Alt or GUI: the key is a shortcut and shows it.
    if ((mods & (MOD_MASK_CTRL | MOD_MASK_ALT | MOD_MASK_GUI)) || keycode < KC_1 || keycode > KC_0) return false;
    const uint8_t i = (uint8_t)(keycode - KC_1);
    if (i >= s_list.count || s_list.small[i] == IME_NO_SLOT) return false;
    kdisp_set_buffer(0x00);
    render_key_main_only(keycode, state, mods);
    kdisp_clear_rowmajor_courtyard(BUFFER_X, 0, get_overlay(s_list.small[i]), SCREEN_WIDTH, SCREEN_HEIGHT, KDISP_CY_DEFAULT);
    kdisp_draw_bitmap(BUFFER_X, 0, get_overlay(s_list.small[i]), SCREEN_WIDTH, SCREEN_HEIGHT);
    return true;
}

// data[3] offset in characters, [4] what the host converts, bits of ime_script_t (0 ends it).
// Reply [3] flags (bit 0: the keyboard keeps text for it now, bit 1: Intl is held, bits 4 to 7:
// the ime_script_t of the language), [4] serial of the text, [5] what the typist asked for
// (ime_ask_t), [6] id and [7] argument of that request, [8] serial of the list that is shown,
// [9] length of the text, [10] offset, [11..] up to 26 characters, UTF-16LE. With IME_ASK_SPACE
// the text is the one that the Space ended.
static bool op_read(uint8_t* data, uint8_t length) {
    uint8_t        n, open;
    const uint8_t  offset = data[3];
    uint16_t       text[(HID_REPORT_SIZE - READ_HDR) / 2u];
    ime_convert_host_read(doom_mode_active() ? 0u : data[4]);      // first: Chinese needs it
    const bool     kana   = !doom_mode_active() && user_lang_type_kana(NULL, 0, &n, &open);
    const uint8_t       total   = kana ? user_lang_type_text(offset, text, sizeof text / sizeof text[0], &n) : 0u;
    const ime_request_t request = ime_convert_request();
    if (!kana) n = 0;
    memset(&data[3], 0, length - 3u);
    data[3]  = (kana ? 0x01u : 0u) | (get_highest_layer(get_local_layer()->layer) == _ADDLANG1 ? 0x02u : 0u) | (uint8_t)(user_lang_type_script() << 4);
    data[4]  = user_lang_type_text_serial();
    data[5]  = request.kind;
    data[6]  = request.id;
    data[7]  = request.arg;
    data[8]  = s_list.serial;
    data[9]  = total;
    data[10] = offset;
    for (uint8_t i = 0; i < n; i++) put16(&data[READ_HDR + 2u * i], text[i]);
    return true;
}

// Strips back to back from data[3], each STRIP_HDR bytes and its PRC payload; length 0 ends them.
// ⚠️ Not cmd 41: that one goes through the mapping of the app that is active.
static bool op_picture(const uint8_t* data, uint8_t length) {
    if (doom_mode_active()) return false;   // the pool is the game's memory
    uint8_t pos = 3;
    bool    any = false;
    while (pos + STRIP_HDR <= length && data[pos + 6u]) {
        const uint8_t* h   = &data[pos];
        const uint8_t  len = h[6];
        if (pos + STRIP_HDR + len > length) return false;
        const uint16_t slot = (uint16_t)(get16(h) & (uint16_t)~STRIP_FIRST);
        if (!prc_strip_store(slot, (get16(h) & STRIP_FIRST) != 0u, h[2], h[3], h[4], h[5], &h[STRIP_HDR], len)) return false;
        pos = (uint8_t)(pos + STRIP_HDR + len);
        any = true;
    }
    return any;
}

static bool op_show(const uint8_t* data, uint8_t length) {
    list_t list;
    if (length < IME_SHOW_BYTES || !parse(data, &list)) return false;
    if (list.count && !waiting()) return false;            // typed since
    const uint8_t open = ime_convert_request().kind;
    if (open == IME_ASK_PAGE_NEXT || open == IME_ASK_PAGE_PREV) ime_convert_cancel();
    adopt(&list);
    s_relay    = true;
    s_relay_at = timer_read32();
    return true;
}

// data[3] id of the request, [4] characters used, [5] length of the answer, [6] offset,
// [7] units in this report, [8..] UTF-16LE.
static bool op_answer(const uint8_t* data, uint8_t length) {
    return data[7] <= (length - ANSWER_HDR) / 2u && ime_convert_answer(data[3], data[4], data[5], data[6], &data[ANSWER_HDR], data[7]);
}
#endif

void ime_candidates_hid(uint8_t* data, uint8_t length) {
    bool ok = false;
#ifdef POLY_USER_LANG
    if (length >= HID_REPORT_SIZE) {
        switch (data[2]) {
            case IME_OP_READ:    ok = op_read(data, length); break;
            case IME_OP_PICTURE: ok = op_picture(data, length); break;
            case IME_OP_SHOW:    ok = op_show(data, length); break;
            case IME_OP_ANSWER:  ok = op_answer(data, length); break;
            default: break;
        }
    }
#endif
    data[0] = 'P';
    data[1] = IME_CMD;
    data[2] = ok ? '.' : '!';
    raw_hid_send(data, length);
}
