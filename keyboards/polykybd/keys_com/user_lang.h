// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41): keycap languages the host defines at
// run time, 16 since v51. User language i is language number 8176 + i (user_lang_number(),
// base/lang_num.h), selected like a built-in. A slot either adds a new language code or overrides the
// built-in with the same code while it is filled. Format: base/user_lang_store.h;
// flash, lookup and copy to the other half: user_lang.c.
// Not in the DOOM monolith (rules.mk): without POLY_USER_LANG the inline stubs below
// report every slot empty, so callers need no #ifdef.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "lang/lang_lut.h"   // NUM_LANG
#include "base/user_lang_store.h"

// Fixed numbers (protocol v48; 16 bits since v49; 16 slots since v51): adding built-in
// languages never moves a slot. The slot numbers are one range, USER_LANG_FIRST ..
// USER_LANG_END - 1; user_lang_index() / user_lang_number() map them to slot indices.
#define USER_LANG_FIRST ((poly_lang_t)ULANG_FIRST_LANG)
#define USER_LANG_END   ((poly_lang_t)(ULANG_FIRST_LANG + ULANG_SLOTS))

_Static_assert(NUM_LANG <= ULANG_FIRST_LANG, "the built-in languages end below the user slots (8176)");
_Static_assert(ULANG_FIRST_LANG + ULANG_SLOTS < LANG_NONE, "LANG_NONE (0xFFFF) stays no language");
_Static_assert(USER_LANG_END == LANG_KEYCODE_SPAN, "the slots are the top of the language keycode range");

static inline bool user_lang_is_slot(poly_lang_t lang) {
    return lang >= USER_LANG_FIRST && lang < USER_LANG_END;
}

#ifdef POLY_USER_LANG

void user_lang_init(void);          // both halves, at boot: load the slots from flash
void user_lang_tick(void);          // housekeeping: the other half's flash work, the master's copy and check

bool user_lang_filled(poly_lang_t lang);                    // a user slot that holds a language
poly_lang_t user_lang_override_of(poly_lang_t builtin); // the slot language overriding `builtin`, else LANG_NONE
poly_lang_t user_lang_base(poly_lang_t lang);          // the built-in a slot overrides, else LANG_NONE
poly_lang_t user_lang_flag_lang(poly_lang_t lang);     // the built-in whose flag a slot shows, else LANG_NONE
const uint32_t* user_lang_cell(poly_lang_t lang, uint8_t index, uint8_t variant);   // NULL: empty legend
uint8_t user_lang_direction(poly_lang_t lang);          // the writing direction the user chose, ULANG_DIR_*
const uint32_t* user_lang_code_text(poly_lang_t lang);  // U"haw-US", U"" for an empty slot
// The 4-character code of a filled slot on cmd 7 and 9: its built-in's for an
// override, else the slot's fixed code ("qaZZ", ulang_slot_code).
bool user_lang_code(poly_lang_t lang, char out[4]);
poly_lang_t user_lang_find_code(uint32_t code);         // the filled slot language with this code, else LANG_NONE
const uint8_t* user_lang_tag(poly_lang_t lang);         // the 9-byte tag of a filled slot, else NULL
poly_lang_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]);   // the filled slot with this tag, else LANG_NONE
// The fixed codes of the filled user languages below index `slots` with a new language
// (not overrides), back to back. cmd 27 and cmd 53 op 0/3 pass ULANG_LIST_V49: the frozen
// table has codes for "qa".."qc" only, so they list indices 0..2. Returns how many.
uint8_t user_lang_list_codes(char* out, uint8_t slots);

// HID cmd 51 (master only); hid_com.c parses the report. Each returns ULANG_OK or a
// ULANG_ERR_* reason (base/user_lang_store.h).
// `builtin`: the built-in language with the same tag, else LANG_NONE (hid_com.c looks it up).
uint8_t user_lang_begin(uint8_t slot, uint8_t flags, const uint8_t tag[ULANG_TAG_BYTES], poly_lang_t builtin,
                        poly_lang_t flag, uint8_t dir);
poly_lang_t user_lang_chosen_flag(uint8_t slot);   // the built-in whose flag the user chose, else LANG_NONE
// The slot's own flag picture (v54: ULANG_PIC_W x ULANG_PIC_H, base/user_lang_store.h) and
// its CRC32, NULL when it has none. The picture takes priority over every other flag.
const uint8_t* user_lang_picture(uint8_t slot, uint32_t* crc);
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
bool user_lang_halves_agree(poly_lang_t lang);
// `n` legend bytes from `offset` (0 .. ULANG_CELLS_BYTES) of a filled slot; the flag picture, if any,
// follows at ULANG_CELLS_BYTES.
bool user_lang_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n);

// What a user language types, and what it shows with Shift + AltGr (cmd 51 ops 6..9, v52;
// base/user_lang_output.h). Each returns
// ULANG_OK or a ULANG_ERR_* reason. Begin with length 0 removes the outputs.
uint8_t user_lang_out_begin(uint8_t slot, uint16_t length);
uint8_t user_lang_out_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n);
uint8_t user_lang_out_commit(uint8_t slot, uint32_t crc);
uint16_t user_lang_out_info(uint8_t slot, uint32_t* crc);   // the length, 0 without outputs
bool user_lang_out_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n);
// The outputs of a filled slot and its legend cells; false when no key has one.
bool user_lang_outputs(poly_lang_t lang, const uint8_t** section, const uint32_t** legends);
// The Shift + AltGr legend of a key (v55), NULL when it is empty; false when the slot has no
// such level. `index` as in user_lang_cell().
bool user_lang_both_cell(poly_lang_t lang, uint16_t index, const uint32_t** legend);

// Split handler (other half): the copy messages. false refuses the message.
bool user_lang_slave_msg(uint8_t op, const uint8_t* payload, uint8_t len);
// The user or the host chose a language: an upload in progress does not switch back
// to its slot at COMMIT.
void user_lang_selected(void);

#else

static inline void user_lang_init(void) {}
static inline void user_lang_tick(void) {}
static inline bool user_lang_filled(poly_lang_t lang) { (void)lang; return false; }
static inline bool user_lang_halves_agree(poly_lang_t lang) { (void)lang; return true; }
static inline poly_lang_t user_lang_override_of(poly_lang_t builtin) { (void)builtin; return LANG_NONE; }
static inline poly_lang_t user_lang_base(poly_lang_t lang) { (void)lang; return LANG_NONE; }
static inline poly_lang_t user_lang_flag_lang(poly_lang_t lang) { (void)lang; return LANG_NONE; }
static inline poly_lang_t user_lang_chosen_flag(uint8_t slot) { (void)slot; return LANG_NONE; }
static inline const uint8_t* user_lang_picture(uint8_t slot, uint32_t* crc) {
    (void)slot; (void)crc; return (const uint8_t*)0;
}
static inline const uint32_t* user_lang_cell(poly_lang_t lang, uint8_t index, uint8_t variant) {
    (void)lang; (void)index; (void)variant; return (const uint32_t*)0;
}
static inline bool user_lang_both_cell(poly_lang_t lang, uint16_t index, const uint32_t** legend) {
    (void)lang; (void)index; (void)legend; return false;
}
static inline uint8_t user_lang_direction(poly_lang_t lang) { (void)lang; return ULANG_DIR_AUTO; }
static inline const uint32_t* user_lang_code_text(poly_lang_t lang) { (void)lang; return U""; }
static inline bool user_lang_code(poly_lang_t lang, char out[4]) { (void)lang; (void)out; return false; }
static inline poly_lang_t user_lang_find_code(uint32_t code) { (void)code; return LANG_NONE; }
static inline const uint8_t* user_lang_tag(poly_lang_t lang) { (void)lang; return (const uint8_t*)0; }
static inline poly_lang_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]) { (void)tag; return LANG_NONE; }
static inline uint8_t user_lang_list_codes(char* out, uint8_t slots) { (void)out; (void)slots; return 0; }
static inline bool user_lang_slave_msg(uint8_t op, const uint8_t* payload, uint8_t len) {
    (void)op; (void)payload; (void)len; return false;   // no slots: refused
}
static inline void user_lang_selected(void) {}

#endif

// ---- Language numbers across built-ins and slots (both builds) ---------------------

// A language the board can show: a built-in that no slot overrides, or a filled slot.
static inline bool lang_selectable(poly_lang_t lang) {
    if (lang < NUM_LANG) return user_lang_override_of(lang) == LANG_NONE;
    return user_lang_filled(lang);
}

// The language to switch to when `lang` is asked for: the slot that overrides a
// built-in, else `lang` itself. A slot that is empty, or any other number, gives en-US.
static inline poly_lang_t lang_resolve(poly_lang_t lang) {
    if (lang < NUM_LANG) {
        const poly_lang_t over = user_lang_override_of(lang);
        return over != LANG_NONE ? over : lang;
    }
    return user_lang_filled(lang) ? lang : 0;
}

// The next selectable language after `lang`, in number order (the built-ins, then the
// slots), wrapping to en-US. The numbers between NUM_LANG and the slots are skipped.
static inline poly_lang_t lang_next_selectable(poly_lang_t lang) {
    poly_lang_t next = lang;
    for (uint16_t i = 0; i < NUM_LANG + ULANG_SLOTS; i++) {
        if (next < NUM_LANG - 1u) {
            next = (poly_lang_t)(next + 1u);
        } else if (next < USER_LANG_FIRST) {
            next = USER_LANG_FIRST;              // past the built-ins (or out of range)
        } else if (next + 1u < USER_LANG_END) {
            next = (poly_lang_t)(next + 1u);
        } else {
            next = 0;                            // past the last slot
        }
        if (lang_selectable(next)) return next;
    }
    return 0;
}

// The built-in whose per-language tables (legend offsets, IME family) a language
// uses: itself, the built-in a slot overrides, or en-US for a slot with a new code.
static inline poly_lang_t lang_table_lang(poly_lang_t lang) {
    if (lang < NUM_LANG) return lang;
    const poly_lang_t base = user_lang_base(lang);
    return base != LANG_NONE ? base : 0;
}
