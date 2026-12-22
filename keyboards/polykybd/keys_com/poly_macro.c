// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later

#include "poly_macro.h"

#include "quantum.h"
#include "eeprom.h"
#include "dynamic_keymap.h"
#include "nvm_eeprom_eeconfig_internal.h"   // EECONFIG_BASE_SIZE, via the keymap base
#include "send_string.h"

#include "base/macro_decode.h"
#include "lib/split_link/split_sync.h"      // POLY_KEYMAP_OP_MACRO_LABEL, sync_succeeded()
#include "lib/split_link/bridge_helper.h"   // send_to_bridge()
#include <transactions.h>    // USER_SYNC_DYNAMIC_KEYMAP_DATA

// The label array must not overlap the bodies, and both must stay inside the region
// QMK sized. If a later edit to POLY_MACRO_LABEL_LEN or the count breaks either, the
// build stops here rather than the labels quietly eating the last macro.
_Static_assert(POLY_MACRO_LABEL_ADDR == DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE,
               "label array must start exactly where the body buffer ends");
_Static_assert(POLY_MACRO_LABEL_ADDR + POLY_MACRO_LABEL_BYTES - 1 <= DYNAMIC_KEYMAP_EEPROM_MAX_ADDR,
               "label array runs past the end of EEPROM");
_Static_assert(DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE > 256,
               "body buffer has shrunk to the point where the feature is not worth shipping");
_Static_assert(POLY_MACRO_COUNT <= POLY_MACRO_NONE,
               "POLY_MACRO_NONE must not collide with a real macro id");

// ---------------------------------------------------------------------------
// EEPROM plumbing

static uint8_t body_read(uint16_t offset, void *ctx) {
    (void)ctx;
    return eeprom_read_byte((const uint8_t *)(uintptr_t)(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + offset));
}

uint16_t poly_macro_capacity(void) {
    return (uint16_t)DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE;
}

uint16_t poly_macro_bytes_used(void) {
    return poly_macro_used(body_read, NULL, poly_macro_capacity());
}

void poly_macro_read(uint16_t offset, uint16_t size, uint8_t *out) {
    const uint16_t cap = poly_macro_capacity();
    for (uint16_t i = 0; i < size; i++) {
        out[i] = (offset + i < cap) ? body_read(offset + i, NULL) : 0;
    }
}

void poly_macro_write(uint16_t offset, uint16_t size, const uint8_t *data) {
    const uint16_t cap = poly_macro_capacity();
    if (cap == 0 || size == 0) return;

    // A window that does not carry the buffer's final byte invalidates it first, so an
    // interrupted upload reads as not intact and poly_macro_start() refuses it
    // (otherwise the tail of an old macro, maybe a password, could become playable).
    // The host also raises a marker before it streams; both halves are needed.
    // A prefix-only write leaves the buffer unplayable until the tail is written.
    if ((uint32_t)offset + size < cap) {
        eeprom_update_byte((uint8_t *)(uintptr_t)(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + cap - 1),
                           POLY_MACRO_INCOMPLETE);
    }

    for (uint16_t i = 0; i < size; i++) {
        if (offset + i >= cap) return;
        eeprom_update_byte((uint8_t *)(uintptr_t)(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + offset + i), data[i]);
    }
}

// ---------------------------------------------------------------------------
// Labels

// Push one macro's whole look (style, icon, caption as one record) to the slave over
// the dynamic-keymap transaction. Classified with sync_succeeded(): every
// send_to_bridge() return is non-zero. The verdict lets the caller keep it queued.
void poly_macro_look_pack(const poly_macro_look_t *look, uint8_t out[POLY_MACRO_LOOK_LEN]) {
    out[0] = look->style;
    poly_macro_icon_put(&out[1], look->icon);
    uint8_t n = 0;
    for (; n < POLY_MACRO_LABEL_LEN && look->text[n] != '\0'; n++) {
        out[1 + POLY_MACRO_ICON_LEN + n] = (uint8_t)look->text[n];
    }
    for (; n < POLY_MACRO_LABEL_LEN; n++) {
        out[1 + POLY_MACRO_ICON_LEN + n] = 0;
    }
}

void poly_macro_look_unpack(const uint8_t in[POLY_MACRO_LOOK_LEN], poly_macro_look_t *look) {
    look->style = in[0];
    look->icon  = poly_macro_icon_get(&in[1]);
    for (uint8_t n = 0; n < POLY_MACRO_LABEL_LEN; n++) {
        look->text[n] = (char)in[1 + POLY_MACRO_ICON_LEN + n];
    }
    look->text[POLY_MACRO_LABEL_LEN] = '\0';
}

bool poly_macro_look_bridge(uint8_t id, const poly_macro_look_t *look) {
    dynamic_keymap_sync_t msg = {0};
    msg.commands[0] = POLY_KEYMAP_OP_MACRO_LABEL;
    msg.commands[1] = id;
    poly_macro_look_pack(look, &msg.commands[2]);
    // 2 header bytes + the full stride, so the payload size is constant and a shorter
    // caption cannot leave stale bytes from a previous send in the tail.
    const uint8_t payload = (uint8_t)(sizeof(uint32_t) + 2 + POLY_MACRO_LOOK_LEN);
    return sync_succeeded(send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, payload, 3));
}


// RAM cache on both halves: the render path never reads EEPROM, and the slave (whose
// EEPROM never sees a macro) stores what the master pushes. One record per macro, so
// the look crosses the link in one message.
static poly_macro_look_t s_looks[POLY_MACRO_COUNT];
static uint16_t          s_label_dirty;   // one bit per macro, master -> slave queue

_Static_assert(POLY_MACRO_COUNT <= 16, "the dirty mask is 16 bits wide");

static uint16_t label_addr(uint8_t id) {
    return (uint16_t)(POLY_MACRO_LABEL_ADDR + (uint16_t)id * POLY_MACRO_LOOK_LEN);
}

// A style this build does not know draws as INDEX rather than as nothing. The index is
// the one style that needs neither a font pack nor a stored icon, so it is the safe
// floor -- the same reasoning as the glyph script falling back to the normal legend.
static uint8_t style_or_default(uint8_t style) {
    return style < POLY_MACRO_STYLE_COUNT ? style : (uint8_t)POLY_MACRO_STYLE_INDEX;
}

void poly_macro_labels_load(void) {
    for (uint8_t id = 0; id < POLY_MACRO_COUNT; id++) {
        const uint16_t base = label_addr(id);
        uint8_t raw[POLY_MACRO_LOOK_LEN];
        for (uint8_t n = 0; n < POLY_MACRO_LOOK_LEN; n++) {
            raw[n] = eeprom_read_byte((const uint8_t *)(uintptr_t)(base + n));
        }
        // Same layout as the wire. An unwritten record reads as all-zero (wear levelling
        // clears to 0, not 0xFF), which is the default look.
        poly_macro_look_unpack(raw, &s_looks[id]);
        s_looks[id].style = style_or_default(s_looks[id].style);
    }
}

// The stock look of an unclaimed slot: the Mayan numeral for its index, captioned
// "Macro". A counting system gives the slot no implied purpose; base-20 makes 0..15
// single glyphs (zero is the shell), drawn as bars and dots. Codepoints are
// contiguous (U+1D2E0 + value).
// ⚠️ Measured: they ink 4..19 px tall, below the 32 rows a captioned keycap leaves, so
// none is halved. Re-measure after changing the `symbols` category size (PolyKybdHost's
// macro_look.find_glyph() against the committed header, then render the keycap).
// ⚠️ Pack glyphs (`_Mayan_`, `symbol` bundle): without a font pack render_macro_key()
// draws the index instead.
#define POLY_MACRO_ICON_BASE 0x1D2E0u   // MAYAN NUMERAL ZERO
// Base-20, so the numerals run 0..19 as single glyphs. Growing the macro count past
// that would silently seed codepoints outside the emitted range, which resolves to no
// glyph and falls back to the index -- a stock look that quietly stops being stock.
_Static_assert(POLY_MACRO_COUNT <= 20,
               "Mayan numerals are single glyphs only for 0..19");

// True when nothing has claimed slot `id`: no body and no stored look. An empty body
// is a bare NUL (or a slot the buffer never reached), the same test as
// poly_macro_start().
// Does this slot still hold the look an older firmware seeded ("Macro 0".."Macro 15"),
// over an empty body?
// ⚠️ Both tests are required: an empty body (nothing recorded) and a byte-for-byte
// match (a typed caption stays). Delete once no board predates the change; it exists
// because the stock look is stamped into EEPROM on first boot.
static bool slot_holds_legacy_seed(uint8_t id, const uint8_t *rec) {
    static const char legacy[]  = "Macro ";
    typedef char      want_buf[POLY_MACRO_LABEL_LEN + 1];
    if (rec[0] != POLY_MACRO_STYLE_ICON) return false;
    uint32_t icon = 0;
    for (uint8_t n = 0; n < POLY_MACRO_ICON_LEN; n++) {
        icon |= (uint32_t)rec[1 + n] << (8 * n);
    }
    if (icon != POLY_MACRO_ICON_BASE + id) return false;
    // Rebuild the old caption and compare. The longest form is the word plus two digits,
    // so the length is known at build time (also keeps cppcheck from reading the word's
    // 7-byte array through a 12-byte bound).
    _Static_assert(sizeof(legacy) + 1u <= sizeof(want_buf),
                   "the legacy stock caption no longer fits a macro label");
    char    want[sizeof(want_buf)];
    uint8_t n = 0;
    for (; n < sizeof(legacy) - 1u; n++) want[n] = legacy[n];
    if (id >= 10) want[n++] = (char)('0' + id / 10);
    want[n++] = (char)('0' + id % 10);
    want[n]   = '\0';
    const char *text = (const char *)&rec[1 + POLY_MACRO_ICON_LEN];
    for (uint8_t i = 0; i < n; i++) {
        if (text[i] != want[i]) return false;
    }
    return text[n] == '\0';
}

static bool slot_unclaimed(uint8_t id) {
    const uint16_t cap   = poly_macro_capacity();
    const uint16_t start = poly_macro_find(body_read, NULL, id, cap);
    if (start < cap && body_read(start, NULL) != 0) return false;
    uint8_t rec[POLY_MACRO_LOOK_LEN];
    bool    empty = true;
    for (uint8_t n = 0; n < POLY_MACRO_LOOK_LEN; n++) {
        rec[n] = eeprom_read_byte((const uint8_t *)(uintptr_t)(label_addr(id) + n));
        if (rec[n] != 0) empty = false;
    }
    return empty || slot_holds_legacy_seed(id, rec);
}

void poly_macro_seed_defaults(void) {
    // Master only (the slave's EEPROM never sees a macro). Called from post_init and the
    // reset path; an unresolved role early in boot is fixed by the post_init call.
    if (!is_keyboard_master()) return;
    for (uint8_t id = 0; id < POLY_MACRO_COUNT; id++) {
        if (!slot_unclaimed(id)) continue;
        poly_macro_look_t look = {
            .icon  = POLY_MACRO_ICON_BASE + id,
            .style = POLY_MACRO_STYLE_ICON,
        };
        // The caption does not repeat the index: the numeral shows it, and "Macro" fits
        // the _Small_ face in 41 px.
        uint8_t n = 0;
        const char *word = "Macro";
        for (; word[n] != '\0'; n++) look.text[n] = word[n];
        look.text[n] = '\0';
        // Writes EEPROM and queues the look for the slave. Only ever on the first boot
        // that finds the slot empty: afterwards the record is non-zero, so
        // slot_unclaimed() is false and nothing is written again.
        poly_macro_look_set(id, &look);
    }
}

void poly_macro_look_get(uint8_t id, poly_macro_look_t *out) {
    if (out == NULL) return;
    if (id >= POLY_MACRO_COUNT) {
        out->style = POLY_MACRO_STYLE_INDEX;
        out->icon  = 0;
        out->text[0] = '\0';
        return;
    }
    *out = s_looks[id];
    out->text[POLY_MACRO_LABEL_LEN] = '\0';
}

void poly_macro_label_get(uint8_t id, char *out) {
    poly_macro_look_t look;
    poly_macro_look_get(id, &look);
    uint8_t n = 0;
    for (; n < POLY_MACRO_LABEL_LEN && look.text[n] != '\0'; n++) {
        out[n] = look.text[n];
    }
    out[n] = '\0';
}

// Normalises into the cache: ASCII only, NUL-padded to the full stride, style bounded.
// Shared by the master (which then persists) and the slave (which does not), so the two
// halves can never disagree about what a given macro looks like.
static void look_store(uint8_t id, const poly_macro_look_t *look) {
    s_looks[id].style = style_or_default(look != NULL ? look->style
                                                      : (uint8_t)POLY_MACRO_STYLE_INDEX);
    s_looks[id].icon  = look != NULL ? look->icon : 0u;
    uint8_t n = 0;
    if (look != NULL) {
        for (const char *p = look->text; *p && n < POLY_MACRO_LABEL_LEN; ++p) {
            // The _Nano_ face is 0x20..0x7E. Anything else draws nothing, which on a
            // keycap is indistinguishable from a bug -- so it never gets stored.
            if ((uint8_t)*p < 0x20 || (uint8_t)*p > 0x7E) continue;
            s_looks[id].text[n++] = *p;
        }
    }
    for (; n <= POLY_MACRO_LABEL_LEN; n++) {
        s_looks[id].text[n] = '\0';
    }
}

void poly_macro_look_set(uint8_t id, const poly_macro_look_t *look) {
    if (id >= POLY_MACRO_COUNT) return;
    look_store(id, look);
    const uint16_t base = label_addr(id);
    uint8_t rec[POLY_MACRO_LOOK_LEN];
    poly_macro_look_pack(&s_looks[id], rec);
    for (uint8_t n = 0; n < POLY_MACRO_LOOK_LEN; n++) {
        eeprom_update_byte((uint8_t *)(uintptr_t)(base + n), rec[n]);
    }
    s_label_dirty |= (uint16_t)1u << id;
}

void poly_macro_look_adopt(uint8_t id, const poly_macro_look_t *look) {
    if (id >= POLY_MACRO_COUNT) return;
    look_store(id, look);
}

void poly_macro_labels_mark_all_dirty(void) {
    s_label_dirty = (uint16_t)((1u << POLY_MACRO_COUNT) - 1u);
}

bool poly_macro_label_sync_tick(void) {
    if (s_label_dirty == 0) return false;
    for (uint8_t id = 0; id < POLY_MACRO_COUNT; id++) {
        const uint16_t bit = (uint16_t)1u << id;
        if (!(s_label_dirty & bit)) continue;
        poly_macro_look_t look;
        poly_macro_look_get(id, &look);
        // Clear the bit only on a real ACK (classify, every return is non-zero). On a
        // give-up the bit stays set: the dirty mask is the retry queue.
        if (poly_macro_look_bridge(id, &look)) {
            s_label_dirty &= (uint16_t)~bit;
        }
        return true;   // at most one bridge per housekeeping pass
    }
    return false;
}

void poly_macro_reset_all(void) {
    poly_macro_abort();
    for (uint16_t i = 0; i < (uint16_t)DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE; i++) {
        eeprom_update_byte((uint8_t *)(uintptr_t)(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + i), 0);
    }
    for (uint16_t i = 0; i < (uint16_t)POLY_MACRO_LABEL_BYTES; i++) {
        eeprom_update_byte((uint8_t *)(uintptr_t)(POLY_MACRO_LABEL_ADDR + i), 0);
    }
    // Clear the RAM cache too (both halves render from it), and mark all dirty so the
    // cleared looks reach the slave.
    memset(s_looks, 0, sizeof(s_looks));
    poly_macro_labels_mark_all_dirty();
    // Every slot is empty now, so this hands them all the stock look back rather than
    // leaving sixteen blank keycaps until the next boot.
    poly_macro_seed_defaults();
}

// ---------------------------------------------------------------------------
// Playback

static bool     s_active;
static uint16_t s_cursor;
static uint32_t s_resume_ref;
static uint16_t s_resume_ms;

bool poly_macro_active(void) {
    return s_active;
}

void poly_macro_abort(void) {
    if (!s_active) return;
    s_active = false;
    // Same rule as the firmware-confirm prompt and doom_begin(): anything that stops
    // producing key events while a key may be registered has to clear the report, or
    // the host keeps the keycode down and auto-repeats it until USB drops.
    clear_keyboard();
}

bool poly_macro_start(uint8_t id) {
    poly_macro_abort();
    if (id >= POLY_MACRO_COUNT) return false;

    const uint16_t cap = poly_macro_capacity();
    // A buffer whose last byte is not NUL was cut short mid-write. Playing it would
    // type an arbitrary prefix of whatever was being uploaded.
    if (!poly_macro_buffer_intact(body_read, NULL, cap)) return false;

    uint16_t start = poly_macro_find(body_read, NULL, id, cap);
    if (start >= cap) return false;
    if (body_read(start, NULL) == 0) return false; // empty macro: nothing to play

    s_active     = true;
    s_cursor     = start;
    s_resume_ref = timer_read32();
    s_resume_ms  = 0;
    return true;
}

void poly_macro_tick(void) {
    if (!s_active) return;
    if (timer_elapsed32(s_resume_ref) < s_resume_ms) return;

    poly_macro_step_t step = poly_macro_decode(body_read, NULL, s_cursor, poly_macro_capacity());

    switch (step.kind) {
        case POLY_MACRO_STEP_CHAR: {
            // send_char() is the same translation table dynamic_keymap_macro_send()
            // would use, so a body typed here and a body played by QMK agree.
            char s[2] = {(char)step.code, '\0'};
            send_string(s);
            break;
        }
        case POLY_MACRO_STEP_TAP:
            tap_code(step.code);
            break;
        case POLY_MACRO_STEP_DOWN:
            register_code(step.code);
            break;
        case POLY_MACRO_STEP_UP:
            unregister_code(step.code);
            break;
        case POLY_MACRO_STEP_DELAY:
            // The whole reason this is a state machine: the wait is a deadline, not a
            // busy loop, so the main loop keeps scanning while it runs.
            s_cursor     = step.next;
            s_resume_ref = timer_read32();
            s_resume_ms  = step.ms;
            return;
        case POLY_MACRO_STEP_END:
        default:
            // Reached the terminator, or the body is malformed from here on. Either
            // way stop, and release anything a DOWN step left registered.
            poly_macro_abort();
            return;
    }

    s_cursor     = step.next;
    s_resume_ref = timer_read32();
    s_resume_ms  = POLY_MACRO_STEP_MS;
}
