// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The text that waits on the keyboard (Japanese kana, Chinese letters) and the host program that
// turns it into kanji or hanzi: what the keyboard asks for and what the host answers (HID cmd 55, protocol
// v62). Master only. The pictures of the candidates: ime_candidates.h.
// Without a host that converts, nothing here is active: Space types the kana, and Chinese keys go
// to the computer, whose own input method can take them.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "base/chinese_typing.h" // ime_script_t

// What the typist asked for. The host reads it with the text (IME_OP_READ).
typedef enum {
    IME_ASK_NOTHING,
    IME_ASK_SPACE,     // the whole text that has ended, as the host's first candidate
    IME_ASK_PICK,      // candidate `arg` of the list that is shown
    IME_ASK_PAGE_NEXT, // another page of candidates
    IME_ASK_PAGE_PREV,
} ime_ask_t;

typedef struct {
    uint8_t kind; // ime_ask_t
    uint8_t id;   // another one for each request; the answer names it
    uint8_t arg;
} ime_request_t;

// The host's last read is older than this: it does not convert. A request that it leaves open
// for so long is dropped, and the kana are typed.
#define IME_HOST_TIMEOUT_MS 1000u
// The longest text for one request, in UTF-16 units: as many as kana can wait (KANA_MAX).
#define IME_TEXT_MAX 64u

// The host read the text and says what it converts: bits of ime_script_t.
void          ime_convert_host_read(uint8_t scripts);
// Does it convert the language that is shown?
bool          ime_convert_host_there(void);
// False: no host converts.
bool          ime_convert_ask(ime_ask_t kind, uint8_t arg);
void          ime_convert_cancel(void);
ime_request_t ime_convert_request(void);
// The text that has ended waits for the host.
bool          ime_convert_holds_text(void);
// Every pass: drops a request that the host did not answer in time.
void          ime_convert_task(void);

// One part of the host's answer: `used` characters at the start of the text are replaced by the
// `total` units, which arrive in order from `offset` 0. The last part types them. total 0: the host
// has nothing, the text stays as it is. False: not the open request, or a bad part.
bool          ime_convert_answer(uint8_t id, uint8_t used, uint8_t total, uint8_t offset, const uint8_t* units_le, uint8_t n);
