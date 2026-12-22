// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Regional flags and script badges (regional_flags.h). The tables come from
// lang/regional_flags.yaml through fonts/gen-lang-fonts.sh.

#include "keys_com/regional_flags.h"

#include <string.h>
#include "quantum.h"
#include "print.h"
#include "transactions.h"                        // USER_SYNC_DYNAMIC_KEYMAP_DATA
#include "split_util.h"                          // is_transport_connected
#include "lib/split_link/bridge_helper.h"        // send_to_bridge
#include "lib/split_link/split_sync.h"           // dynamic_keymap_sync_t, sync_succeeded
#include "lib/system/state.h"                    // get/set_regional_mask
#include "base/update.h"                         // request_disp_refresh

#define REGIONAL_RESEND_MS 30000u   // the master's periodic resend to the slave
#define REGIONAL_RETRY_MS  1000u    // after a failed relay

_Static_assert(LANG_REGIONAL_MASK_BITS == 64, "cmd 54 and poly_eeconf_t carry a 64-bit mask");

static const lang_regional_t* find_regional(poly_lang_t lang) {
    for (uint8_t i = 0; i < sizeof(LANG_REGIONAL) / sizeof(LANG_REGIONAL[0]); i++) {
        if (LANG_REGIONAL[i].lang == lang) return &LANG_REGIONAL[i];
        if (LANG_REGIONAL[i].lang > lang) break;     // sorted by lang
    }
    return NULL;
}

static bool regional_on(const lang_regional_t* r) {
    return r != NULL && (get_regional_mask() >> r->bit) & 1u;
}

uint16_t regional_flag_glyph(poly_lang_t lang, uint16_t national) {
    const lang_regional_t* r = find_regional(lang);
    return regional_on(r) ? r->glyph : national;
}

const lang_badge_t* regional_badge(poly_lang_t lang) {
    if (regional_on(find_regional(lang))) return NULL;
    for (uint8_t i = 0; i < sizeof(LANG_BADGE) / sizeof(LANG_BADGE[0]); i++) {
        if (LANG_BADGE[i].lang == lang) return &LANG_BADGE[i];
        if (LANG_BADGE[i].lang > lang) break;        // sorted by lang
    }
    return NULL;
}

static void put_mask(uint8_t* bytes, uint64_t mask) {
    for (uint8_t i = 0; i < 8u; i++) bytes[i] = (uint8_t)(mask >> (8u * i));
}

static uint64_t get_mask(const uint8_t* bytes) {
    uint64_t mask = 0;
    for (uint8_t i = 0; i < 8u; i++) mask |= (uint64_t)bytes[i] << (8u * i);
    return mask;
}

// ---- master: the relay to the slave ----------------------------------------------

static bool     s_pending = true;      // boot: the slave may hold another mask
static uint32_t s_send_at = 0;

void regional_flags_set(uint64_t mask) {
    if (set_regional_mask(mask)) {
        request_disp_refresh();
    }
    s_pending = true;
    s_send_at = timer_read32();
}

static bool relay(uint64_t mask) {
    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof msg);
    msg.commands[0] = 'P';
    msg.commands[1] = REGIONAL_CMD;
    msg.commands[2] = REGIONAL_OP_SET;
    put_mask(&msg.commands[3], mask);
    return sync_succeeded(send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg,
                                         (uint8_t)(sizeof(msg.crc32) + REGIONAL_REPORT_BYTES), 3));
}

// ---- slave: the staged mask ----------------------------------------------------------

static volatile bool s_staged = false;
static uint8_t       s_staged_mask[8];

bool regional_flags_slave_receive(const uint8_t* report, uint8_t length) {
    if (report == NULL || length < REGIONAL_REPORT_BYTES || report[1] != REGIONAL_CMD ||
        report[2] != REGIONAL_OP_SET) {
        return false;
    }
    chSysLock();
    memcpy(s_staged_mask, &report[3], sizeof(s_staged_mask));
    s_staged = true;
    chSysUnlock();
    return true;
}

void regional_flags_tick(void) {
    if (!is_keyboard_master()) {
        if (!s_staged) return;
        uint8_t bytes[8];
        chSysLock();
        memcpy(bytes, s_staged_mask, sizeof(bytes));
        s_staged = false;
        chSysUnlock();
        if (set_regional_mask(get_mask(bytes))) {
            request_disp_refresh();
        }
        return;
    }
    if ((int32_t)(timer_read32() - s_send_at) < 0 || !is_transport_connected()) return;
    if (relay(get_regional_mask())) {
        s_pending = false;
        s_send_at = timer_read32() + REGIONAL_RESEND_MS;
    } else {
        if (s_pending) uprintf("regional flags: relay to the slave failed, retrying\n");
        s_pending = true;
        s_send_at = timer_read32() + REGIONAL_RETRY_MS;
    }
}
