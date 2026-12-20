// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41): three keycap languages the host
// defines at run time. Slot s is language number NUM_LANG + s, selected like any
// built-in language. A slot either has a new language code (it is added to the
// language list) or overrides the built-in language with the same code (it replaces
// that language while it is filled). The stored format is base/user_lang_store.h;
// the flash, the lookup and the copy to the other half are user_lang.c.
//
// Compiled into every build except the DOOM monolith (rules.mk, as the combos):
// without POLY_USER_LANG the inline stubs below report every slot as empty, so the
// callers need no #ifdef.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "lang/lang_lut.h"   // NUM_LANG
#include "base/user_lang_store.h"

// Fixed numbers (protocol v48): adding built-in languages never moves a slot.
#define USER_LANG_FIRST ((uint8_t)ULANG_FIRST_LANG)
#define USER_LANG_END   ((uint8_t)(ULANG_FIRST_LANG + ULANG_SLOTS))

_Static_assert(NUM_LANG <= ULANG_FIRST_LANG, "the built-in languages end below the user slots (252)");
_Static_assert(ULANG_FIRST_LANG + ULANG_SLOTS <= 255, "language numbers are uint8_t, 0xFF means none");

static inline bool user_lang_is_slot(uint8_t lang) {
    return lang >= USER_LANG_FIRST && lang < USER_LANG_END;
}

#ifdef POLY_USER_LANG

void user_lang_init(void);          // both halves, at boot: load the slots from flash
void user_lang_tick(void);          // housekeeping: the other half's flash work, the master's copy and check

bool user_lang_filled(uint8_t lang);                    // a user slot that holds a language
uint8_t user_lang_override_of(uint8_t builtin);         // the slot language overriding `builtin`, else 0xFF
uint8_t user_lang_base(uint8_t lang);                   // the built-in a slot overrides, else 0xFF
uint8_t user_lang_flag_lang(uint8_t lang);              // the built-in whose flag a slot shows, else 0xFF
const uint32_t* user_lang_cell(uint8_t lang, uint8_t index, uint8_t variant);   // NULL: empty legend
const uint32_t* user_lang_code_text(uint8_t lang);      // U"haw-US", U"" for an empty slot
// The 4-character code of a filled slot on cmd 7 and 9: its built-in's for an
// override, else the slot's fixed code ("qaZZ", ulang_slot_code).
bool user_lang_code(uint8_t lang, char out[4]);
uint8_t user_lang_find_code(uint32_t code);             // the filled slot language with this code, else 0xFF
const uint8_t* user_lang_tag(uint8_t lang);             // the 9-byte tag of a filled slot, else NULL
uint8_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]);   // the filled slot with this tag, else 0xFF
// The fixed codes of the filled slots with a new language (not overrides), back to
// back, for cmd 27 and cmd 53. Returns how many.
uint8_t user_lang_list_codes(char out[ULANG_SLOTS * 4]);

// HID cmd 51 (master only); hid_com.c parses the report. Each returns ULANG_OK or a
// ULANG_ERR_* reason (base/user_lang_store.h).
// `builtin`: the built-in language with the same tag, else 0xFF (hid_com.c looks it up).
uint8_t user_lang_begin(uint8_t slot, uint8_t flags, const uint8_t tag[ULANG_TAG_BYTES], uint8_t builtin);
uint8_t user_lang_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n);
uint8_t user_lang_commit(uint8_t slot, uint32_t cells_crc);
uint8_t user_lang_clear(uint8_t slot);
// The slot's header when it is filled (false: empty). `other_half` is set when the
// other half's copy is confirmed to match this half's.
bool user_lang_slot_info(uint8_t slot, ulang_header_t* out, bool* other_half);
// On the master with the other half connected: true once the other half's copy of the
// slot matched a CHECK (copied, nothing pending). True everywhere else, and for a
// built-in. A key that shows a slot is inert until then, so its display (drawn by the
// half it sits on) and the language the master selects cannot differ.
bool user_lang_halves_agree(uint8_t lang);
// `n` legend bytes from `offset` (0 .. ULANG_CELLS_BYTES) of a filled slot.
bool user_lang_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n);

// Split handler (other half): the copy messages. false refuses the message.
bool user_lang_slave_msg(uint8_t op, const uint8_t* payload, uint8_t len);
// The user or the host chose a language: an upload in progress does not switch back
// to its slot at COMMIT.
void user_lang_selected(void);

#else

static inline void user_lang_init(void) {}
static inline void user_lang_tick(void) {}
static inline bool user_lang_filled(uint8_t lang) { (void)lang; return false; }
static inline bool user_lang_halves_agree(uint8_t lang) { (void)lang; return true; }
static inline uint8_t user_lang_override_of(uint8_t builtin) { (void)builtin; return 0xFF; }
static inline uint8_t user_lang_base(uint8_t lang) { (void)lang; return 0xFF; }
static inline uint8_t user_lang_flag_lang(uint8_t lang) { (void)lang; return 0xFF; }
static inline const uint32_t* user_lang_cell(uint8_t lang, uint8_t index, uint8_t variant) {
    (void)lang; (void)index; (void)variant; return (const uint32_t*)0;
}
static inline const uint32_t* user_lang_code_text(uint8_t lang) { (void)lang; return U""; }
static inline bool user_lang_code(uint8_t lang, char out[4]) { (void)lang; (void)out; return false; }
static inline uint8_t user_lang_find_code(uint32_t code) { (void)code; return 0xFF; }
static inline const uint8_t* user_lang_tag(uint8_t lang) { (void)lang; return (const uint8_t*)0; }
static inline uint8_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]) { (void)tag; return 0xFF; }
static inline uint8_t user_lang_list_codes(char out[ULANG_SLOTS * 4]) { (void)out; return 0; }
static inline bool user_lang_slave_msg(uint8_t op, const uint8_t* payload, uint8_t len) {
    (void)op; (void)payload; (void)len; return false;   // no slots: refused
}
static inline void user_lang_selected(void) {}

#endif

// ---- Language numbers across built-ins and slots (both builds) ---------------------

// A language the board can show: a built-in that no slot overrides, or a filled slot.
static inline bool lang_selectable(uint8_t lang) {
    if (lang < NUM_LANG) return user_lang_override_of(lang) == 0xFF;
    return user_lang_filled(lang);
}

// The language to switch to when `lang` is asked for: the slot that overrides a
// built-in, else `lang` itself. A slot that is empty, or any other number, gives en-US.
static inline uint8_t lang_resolve(uint8_t lang) {
    if (lang < NUM_LANG) {
        const uint8_t over = user_lang_override_of(lang);
        return over != 0xFF ? over : lang;
    }
    return user_lang_filled(lang) ? lang : 0;
}

// The next selectable language after `lang`, in number order, wrapping to en-US.
static inline uint8_t lang_next_selectable(uint8_t lang) {
    for (uint16_t i = 1; i <= USER_LANG_END; i++) {
        const uint8_t next = (uint8_t)((lang + i) % USER_LANG_END);
        if (lang_selectable(next)) return next;
    }
    return 0;
}

// The built-in whose per-language tables (legend offsets, IME family) a language
// uses: itself, the built-in a slot overrides, or en-US for a slot with a new code.
static inline uint8_t lang_table_lang(uint8_t lang) {
    if (lang < NUM_LANG) return lang;
    const uint8_t base = user_lang_base(lang);
    return base != 0xFF ? base : 0;
}
