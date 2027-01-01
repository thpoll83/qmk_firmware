// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// API: ime_convert.h.

#include "ime_convert.h"

#include "timer.h"
#include "user_lang_type.h"

static ime_request_t s_request;
static uint32_t      s_asked;       // when
static uint32_t      s_read;        // the host's last read
static uint8_t       s_scripts;     // what the host converts

static uint16_t s_answer[IME_TEXT_MAX];
static uint8_t  s_received;         // units of s_answer

bool ime_convert_host_there(void) {
    if (s_scripts && timer_elapsed32(s_read) >= IME_HOST_TIMEOUT_MS) s_scripts = 0;
    return (s_scripts & user_lang_type_script()) != 0u;
}

void ime_convert_host_read(uint8_t scripts) {
    s_scripts = scripts;
    s_read    = timer_read32();
    if (!ime_convert_host_there()) ime_convert_cancel();
}

bool ime_convert_ask(ime_ask_t kind, uint8_t arg) {
    if (!ime_convert_host_there()) return false;
    s_request.kind = kind;
    s_request.arg  = arg;
    s_request.id++;
    s_asked    = timer_read32();
    s_received = 0;
    return true;
}

void ime_convert_cancel(void) {
    s_request.kind = IME_ASK_NOTHING;
}

ime_request_t ime_convert_request(void) {
    return s_request;
}

bool ime_convert_holds_text(void) {
    return s_request.kind == IME_ASK_SPACE;
}

void ime_convert_task(void) {
    if (s_request.kind != IME_ASK_NOTHING && timer_elapsed32(s_asked) >= IME_HOST_TIMEOUT_MS) ime_convert_cancel();
}

bool ime_convert_answer(uint8_t id, uint8_t used, uint8_t total, uint8_t offset, const uint8_t* units_le, uint8_t n) {
    if (s_request.kind == IME_ASK_NOTHING || s_request.id != id) return false;
    if (total == 0u) {
        ime_convert_cancel();
        return true;
    }
    // Pages are shown, not typed. A part that arrived twice is refused: the host starts again at 0.
    if (s_request.kind != IME_ASK_SPACE && s_request.kind != IME_ASK_PICK) return false;
    if (offset == 0u) s_received = 0;
    if (total > IME_TEXT_MAX || n == 0u || offset != s_received || n > (uint8_t)(total - offset)) return false;
    for (uint8_t i = 0; i < n; i++) s_answer[offset + i] = (uint16_t)(units_le[2u * i] | (units_le[2u * i + 1u] << 8));
    s_received = (uint8_t)(s_received + n);
    if (s_received < total) return true;
    const bool space = s_request.kind == IME_ASK_SPACE;
    ime_convert_cancel();
    user_lang_type_converted(space, used, s_answer, total);
    return true;
}
