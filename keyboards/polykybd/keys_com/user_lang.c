// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41). Format: base/user_lang_store.h.
// API and the language-number rules: user_lang.h.
//
// RAM: about 55 bytes. Like a built-in language, a slot is read in place: the legends,
// the tag, the "haw-US" text and the flag are all in the slot's flash sector (XIP).
// RAM holds a bit per slot for "valid" (checked at boot and after every write), the
// upload and copy counters, and one 32-byte copy chunk on the other half. A slot's
// bit is cleared before its sector is erased, so no lookup reads an erased or
// half-written sector.
//
// Writing: every program goes through a 256 B page on the STACK, 0xFF except the new
// bytes; NOR flash only clears bits, so the 0xFF bytes leave the page as it was. BEGIN
// erases the sector and programs the header without its magic and CRCs; each DATA
// chunk is programmed as it arrives; COMMIT checks the legends and programs the magic
// and CRCs last. The other half gets the same bytes from the master's housekeeping, one
// bridge message at a time, and does its flash work in its own housekeeping: the
// split handler only stores the message (docs: never flash work there).

#include "user_lang.h"
#include "quantum.h"
#include "lib/drivers/fw_staging.h"            // FW_USER_LANG_OFFSET, fw_staging_* busy checks
#include "polymod_core1_owner.h"           // core1_hold()/core1_release() around flash writes
#include "lib/drivers/crash_record.h"          // CRASH_PHASE_FLASH breadcrumb
#include "polymod_crc32.h"
#include "lib/split_link/bridge_helper.h"      // send_to_bridge()
#include "lib/split_link/split_sync.h"         // dynamic_keymap_sync_t, POLY_KEYMAP_OP_ULANG_*
#include "lib/system/state.h"                  // access_local_state(), mark_settings_dirty()
#include "base/update.h"                       // request_disp_refresh()
#include "mru.h"                               // mru_lang_remove()
#include "transactions.h"                      // USER_SYNC_DYNAMIC_KEYMAP_DATA
#include "split_util.h"                        // is_transport_connected()
#include "hardware/flash.h"
#include "hardware/sync.h"
#include <stddef.h>
#include <string.h>

_Static_assert(FW_USER_LANG_SLOTS == ULANG_SLOTS, "fw_staging.h and user_lang_store.h agree on the slot count");
_Static_assert(ULANG_SLOTS <= 8, "one bit per slot in a uint8_t");
_Static_assert(ULANG_KEYS == ALPHA + NUM + ADDITIONAL, "a slot has a legend cell for every key of a built-in language");
_Static_assert(ULANG_VARIANTS == 4 && VAR_SMALL == 0 && VAR_SHIFT == 1 && VAR_CAPS == 2 && VAR_ALTGR == 3,
               "a slot keeps the built-in variant order");
_Static_assert(ULANG_SECTOR_BYTES == FLASH_SECTOR_SIZE && ULANG_PAGE_BYTES == FLASH_PAGE_SIZE,
               "the format's sector and page sizes are the flash's");
_Static_assert(sizeof(ulang_header_t) <= ULANG_PAGE_BYTES, "the header fits page 0");

// ---- The slots, read in place ---------------------------------------------------------

static uint8_t s_valid;   // bit per slot: the sector holds a checked language
// The built-in whose flag each valid slot shows (flag_for, found by load_slot): a
// version 3 header does not store it, a version 2 header stored only 8 bits.
static poly_lang_t s_flag[ULANG_SLOTS];

static bool slot_valid(uint8_t slot) {
    return (s_valid >> slot) & 1u;
}

static void set_valid(uint8_t slot, bool on) {
    if (on) {
        s_valid |= (uint8_t)(1u << slot);
    } else {
        s_valid &= (uint8_t)~(1u << slot);
    }
}

static uint32_t sector_offset(uint8_t slot) {
    return FW_USER_LANG_OFFSET + (uint32_t)slot * FLASH_SECTOR_SIZE;
}

static const uint8_t* sector_xip(uint8_t slot) {
    return (const uint8_t*)(XIP_BASE + sector_offset(slot));
}

// Word-aligned: the sector is.
static const ulang_header_t* hdr(uint8_t slot) {
    return (const ulang_header_t*)(XIP_BASE + sector_offset(slot));
}

// Word-aligned: the sector and ULANG_CELLS_OFFSET are.
static const uint32_t* cells_xip(uint8_t slot) {
    return (const uint32_t*)(XIP_BASE + sector_offset(slot) + ULANG_CELLS_OFFSET);
}

static uint32_t header_crc(const ulang_header_t* h) {
    return crc32_1byte(h, (uint16_t)offsetof(ulang_header_t, header_crc), 0);
}

static uint32_t cells_crc(uint8_t slot) {
    return crc32_1byte(cells_xip(slot), (uint16_t)ULANG_CELLS_BYTES, 0);
}

// A slot with a new language shows the flag of a built-in from the same country, if any.
static poly_lang_t flag_for(const uint8_t tag[ULANG_TAG_BYTES], poly_lang_t base) {
    if (base != ULANG_NO_BASE) return base;
    for (poly_lang_t i = 0; i < NUM_LANG; i++) {
        const uint32_t c = decode_lang(i);
        if ((uint8_t)((c >> 8) & 0xFFu) == tag[7] && (uint8_t)(c & 0xFFu) == tag[8]) return i;
    }
    return ULANG_NO_BASE;
}

// The 4-character code of a filled slot: its built-in's for an override, else the
// slot's fixed code (ulang_slot_code).
static uint32_t slot_code_u32(uint8_t slot) {
    const poly_lang_t base = ulang_base(hdr(slot));
    if (base != ULANG_NO_BASE) return decode_lang(base);
    char code[4];
    ulang_slot_code(slot, code);
    return ulang_code_u32(code);
}

// Checks the slot's sector and sets its valid bit.
static void load_slot(uint8_t slot) {
    const ulang_header_t* h = hdr(slot);
    const bool ok = ulang_header_fields_ok(h, slot) && h->header_crc == header_crc(h) &&
                    (ulang_base(h) == ULANG_NO_BASE || ulang_base(h) < NUM_LANG) &&
                    h->cells_crc == cells_crc(slot) && ulang_cells_ok(cells_xip(slot));
    s_flag[slot] = ok ? flag_for(h->tag, ulang_base(h)) : LANG_NONE;
    set_valid(slot, ok);
}

// ---- Flash writes (main loop only) --------------------------------------------------

static void flash_erase_slot(uint8_t slot) {
    uint32_t tag = crash_phase_enter(CRASH_PHASE_FLASH, 3);
    core1_hold();
    uint32_t irq = save_and_disable_interrupts();
    flash_range_erase(sector_offset(slot), FLASH_SECTOR_SIZE);
    restore_interrupts(irq);
    core1_release();
    crash_phase_leave(tag);
}

// Programs `n` bytes at `off` in the slot image. The page goes through a buffer on the
// stack, 0xFF around the bytes, so the rest of the page keeps what it has. `off .. off+n`
// stays inside one page.
static void flash_program_bytes(uint8_t slot, uint32_t off, const uint8_t* bytes, uint32_t n) {
    uint8_t page[FLASH_PAGE_SIZE];
    memset(page, 0xFF, sizeof(page));
    memcpy(&page[off % FLASH_PAGE_SIZE], bytes, n);
    uint32_t tag = crash_phase_enter(CRASH_PHASE_FLASH, 4);
    core1_hold();
    uint32_t irq = save_and_disable_interrupts();
    flash_range_program(sector_offset(slot) + (off / FLASH_PAGE_SIZE) * FLASH_PAGE_SIZE, page, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    core1_release();
    crash_phase_leave(tag);
}

// The same for a range that may cross pages.
static void flash_program_range(uint8_t slot, uint32_t off, const uint8_t* bytes, uint32_t n) {
    while (n) {
        const uint32_t room = FLASH_PAGE_SIZE - off % FLASH_PAGE_SIZE;
        const uint32_t part = n < room ? n : room;
        flash_program_bytes(slot, off, bytes, part);
        off += part;
        bytes += part;
        n -= part;
    }
}

// ---- Language-number queries ----------------------------------------------------------

static const ulang_header_t* filled(poly_lang_t lang) {
    if (!user_lang_is_slot(lang)) return NULL;
    const uint8_t slot = (uint8_t)(lang - USER_LANG_FIRST);
    return slot_valid(slot) ? hdr(slot) : NULL;
}

bool user_lang_filled(poly_lang_t lang) {
    return filled(lang) != NULL;
}

poly_lang_t user_lang_override_of(poly_lang_t builtin) {
    if (builtin == LANG_NONE) return LANG_NONE;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && ulang_base(hdr(s)) == builtin) return (poly_lang_t)(USER_LANG_FIRST + s);
    }
    return LANG_NONE;
}

poly_lang_t user_lang_base(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? ulang_base(h) : LANG_NONE;
}

poly_lang_t user_lang_flag_lang(poly_lang_t lang) {
    if (filled(lang) == NULL) return LANG_NONE;
    return s_flag[lang - USER_LANG_FIRST];
}

const uint32_t* user_lang_cell(poly_lang_t lang, uint8_t index, uint8_t variant) {
    if (filled(lang) == NULL || index >= ULANG_KEYS || variant >= ULANG_VARIANTS) return NULL;
    const uint8_t   slot = (uint8_t)(lang - USER_LANG_FIRST);
    const uint32_t* cell = cells_xip(slot) + ((uint32_t)index * ULANG_VARIANTS + variant) * ULANG_CELL_WORDS;
    return cell[0] != 0u ? cell : NULL;
}

const uint32_t* user_lang_code_text(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? h->code_text : U"";
}

bool user_lang_code(poly_lang_t lang, char out[4]) {
    if (filled(lang) == NULL) return false;
    const uint32_t c = slot_code_u32((uint8_t)(lang - USER_LANG_FIRST));
    out[0] = (char)(c >> 24);
    out[1] = (char)(c >> 16);
    out[2] = (char)(c >> 8);
    out[3] = (char)c;
    return true;
}

poly_lang_t user_lang_find_code(uint32_t code) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && slot_code_u32(s) == code) return (poly_lang_t)(USER_LANG_FIRST + s);
    }
    return LANG_NONE;
}

const uint8_t* user_lang_tag(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? h->tag : NULL;
}

poly_lang_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && memcmp(hdr(s)->tag, tag, ULANG_TAG_BYTES) == 0) return (poly_lang_t)(USER_LANG_FIRST + s);
    }
    return LANG_NONE;
}

uint8_t user_lang_list_codes(char out[ULANG_SLOTS * 4]) {
    uint8_t n = 0;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (!slot_valid(s) || ulang_base(hdr(s)) != ULANG_NO_BASE) continue;
        ulang_slot_code(s, &out[n * 4]);
        n++;
    }
    return n;
}

// ---- The master's copy to the other half ------------------------------------------------
//
// One slot at a time. Messages (POLY_KEYMAP_OP_ULANG_*, split_sync.h):
//   BEGIN slot          the other half erases its sector (or CLEAR: erases and stops)
//   DATA  slot off n …  COPY_CHUNK bytes of the image, legend pages first, header last
//   CHECK slot crc f    ACK when its slot is filled (f = 1) or empty (f = 0) as the
//                       master's is, and a filled slot has the header CRC `crc`
// A refused message (the other half still writing flash) is sent again on the next
// pass. After the last DATA the master sends CHECK until it is ACKed, and starts
// over when the other half reports a different slot.

#define COPY_CHUNK         32u
#define COPY_PER_PASS      8u      // one page per housekeeping pass at most
#define CHECK_FIRST_MS     4000u
#define CHECK_PERIOD_MS    60000u
#define CHECK_RETRY_MS     2000u
#define CHECK_AFTER_TRIES  50u     // refused DATA or CHECK messages before the copy starts over

_Static_assert(ULANG_PAGE_BYTES % COPY_CHUNK == 0, "a page is whole copy chunks");
_Static_assert(sizeof(uint32_t) + 5u + COPY_CHUNK <= sizeof(((dynamic_keymap_sync_t*)0)->commands) + sizeof(uint32_t),
               "a copy chunk fits one bridge message");
_Static_assert(ULANG_IMAGE_PAGES * (ULANG_PAGE_BYTES / COPY_CHUNK) <= 255u, "the copy step fits a uint8_t");

enum { COPY_IDLE, COPY_BEGIN, COPY_DATA, COPY_CHECK };

static uint8_t  s_copy_state  = COPY_IDLE;
static uint8_t  s_copy_slot   = 0;
static uint8_t  s_copy_step   = 0;
static uint8_t  s_copy_tries  = 0;
static uint8_t  s_need_copy   = 0;             // bit per slot
static uint8_t  s_other_ok    = 0;             // bit per slot: the last CHECK matched
static uint32_t s_next_check  = CHECK_FIRST_MS;
static uint8_t  s_upload_slot = 0xFF;          // the slot the host is uploading, else 0xFF

static void mark_copy(uint8_t slot) {
    s_need_copy |= (uint8_t)(1u << slot);
}

static uint32_t flashed_crc(uint8_t slot) {
    return slot_valid(slot) ? hdr(slot)->header_crc : 0u;
}

static uint8_t send_msg(uint8_t op, uint8_t slot, const uint8_t* extra, uint8_t extra_len) {
    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.commands[0] = op;
    msg.commands[1] = slot;
    if (extra_len) memcpy(&msg.commands[2], extra, extra_len);
    return send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, (uint8_t)(sizeof(uint32_t) + 2u + extra_len), 1);
}

// CHECK: the header CRC and a filled byte, so an empty slot never matches a filled one
// whose CRC happens to be 0.
static uint8_t send_check(uint8_t slot) {
    const uint32_t crc = flashed_crc(slot);
    const uint8_t  b[5] = {(uint8_t)crc, (uint8_t)(crc >> 8), (uint8_t)(crc >> 16), (uint8_t)(crc >> 24),
                           (uint8_t)slot_valid(slot)};
    return send_msg(POLY_KEYMAP_OP_ULANG_CHECK, slot, b, sizeof(b));
}

// HIL builds: one console line per check and per copy, with the time it took, to
// line it up with the USB watch lines (hid_com.c) when a host reply goes missing.
#ifdef POLYKYBD_HIL
#    define ULANG_HIL_LOG(...) uprintf(__VA_ARGS__)
#else
#    define ULANG_HIL_LOG(...) ((void)0)
#endif

static void copy_start(uint8_t slot) {
    ULANG_HIL_LOG("User language copy %lu ms: slot %u starts\n", (unsigned long)timer_read32(), (unsigned)slot);
    s_copy_state = COPY_BEGIN;
    s_copy_slot  = slot;
    s_copy_step  = 0;
    s_copy_tries = 0;
    s_need_copy &= (uint8_t)~(1u << slot);
    s_other_ok  &= (uint8_t)~(1u << slot);
}

// The other half's copy of `slot` matched: the user language keys on the master's half
// draw it from now on (user_lang_halves_agree()), so redraw when that changes.
static void other_ok_set(uint8_t slot) {
    const uint8_t bit = (uint8_t)(1u << slot);
    if (!(s_other_ok & bit)) {
        s_other_ok |= bit;
        request_disp_refresh();
    }
}

static void master_copy_pass(void) {
    if (s_copy_state == COPY_IDLE) {
        for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
            if (((s_need_copy >> s) & 1u) && s != s_upload_slot) {
                copy_start(s);
                break;
            }
        }
        if (s_copy_state == COPY_IDLE) return;
    }
    const uint8_t slot = s_copy_slot;
    if (slot == s_upload_slot) {        // the host started writing it again
        s_copy_state = COPY_IDLE;
        mark_copy(slot);
        return;
    }
    if (s_copy_state == COPY_BEGIN) {
        const uint8_t op = slot_valid(slot) ? POLY_KEYMAP_OP_ULANG_BEGIN : POLY_KEYMAP_OP_ULANG_CLEAR;
        if (!sync_succeeded(send_msg(op, slot, NULL, 0))) return;
        s_copy_state = slot_valid(slot) ? COPY_DATA : COPY_CHECK;
        s_copy_step  = 0;
        return;
    }
    if (s_copy_state == COPY_DATA) {
        for (uint8_t n = 0; n < COPY_PER_PASS; n++) {
            uint32_t off, len;
            if (!ulang_copy_step(s_copy_step, COPY_CHUNK, &off, &len)) {
                s_copy_state = COPY_CHECK;
                s_copy_tries = 0;
                return;
            }
            uint8_t b[3 + COPY_CHUNK];
            b[0] = (uint8_t)(off >> 8);
            b[1] = (uint8_t)off;
            b[2] = (uint8_t)len;
            memcpy(&b[3], sector_xip(slot) + off, len);
            if (!sync_succeeded(send_msg(POLY_KEYMAP_OP_ULANG_DATA, slot, b, (uint8_t)(3u + len)))) {
                if (++s_copy_tries >= CHECK_AFTER_TRIES) {   // the other half lost the copy
                    uprintf("User language %u: the other half refused a chunk; sending it again.\n", (unsigned)slot);
                    copy_start(slot);
                }
                return;
            }
            s_copy_tries = 0;
            s_copy_step++;
        }
        return;
    }
    // COPY_CHECK: the other half writes its last chunk and checks the slot.
    if (sync_succeeded(send_check(slot))) {
        other_ok_set(slot);
        s_copy_state = COPY_IDLE;
        ULANG_HIL_LOG("User language copy %lu ms: slot %u matches\n", (unsigned long)timer_read32(),
                      (unsigned)slot);
        return;
    }
    if (++s_copy_tries >= CHECK_AFTER_TRIES) {
        uprintf("User language %u: the other half did not take the copy; sending it again.\n", (unsigned)slot);
        copy_start(slot);
    }
}

static void master_periodic_check(void) {
    if (s_copy_state != COPY_IDLE) return;
    if (timer_read32() - s_next_check > 0x80000000u) return;   // not yet due
    const uint32_t t0 = timer_read32();
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (s == s_upload_slot) continue;
        const uint8_t ack = send_check(s);
        if (sync_succeeded(ack)) {
            other_ok_set(s);
        } else if (ack == SYNC_NACK_REFUSED) {
            s_other_ok &= (uint8_t)~(1u << s);
            mark_copy(s);
        } else {
            s_next_check = timer_read32() + CHECK_RETRY_MS;   // the link dropped
            ULANG_HIL_LOG("User language check %lu ms: slot %u link dropped (ack %u) after %lu ms\n",
                          (unsigned long)t0, (unsigned)s, (unsigned)ack,
                          (unsigned long)timer_elapsed32(t0));
            return;
        }
    }
    s_next_check = timer_read32() + CHECK_PERIOD_MS;
    ULANG_HIL_LOG("User language check %lu ms: matched 0x%x, copy 0x%x, %lu ms\n",
                  (unsigned long)t0, (unsigned)s_other_ok, (unsigned)s_need_copy,
                  (unsigned long)timer_elapsed32(t0));
    (void)t0;   // used only by the HIL log lines
}

// ---- The other half --------------------------------------------------------------------
//
// The split handler checks a message and stores it; the flash work is in
// user_lang_tick(). While work is pending, every further message is refused and the
// master sends it again on its next pass. A chunk that is programmed twice (its ACK
// was lost) writes the same bytes again, which changes nothing.

enum { RX_IDLE, RX_ERASE, RX_READY, RX_PROGRAM, RX_CLEAR };

static volatile uint8_t  s_rx_state = RX_IDLE;
static volatile uint8_t  s_rx_slot  = 0;
static volatile uint16_t s_rx_off   = 0;   // where the stored chunk goes in the image
static volatile uint8_t  s_rx_len   = 0;
static uint8_t           s_rx_buf[COPY_CHUNK];

bool user_lang_slave_msg(uint8_t op, const uint8_t* p, uint8_t len) {
    if (len < 1u || p[0] >= ULANG_SLOTS) return false;
    const uint8_t slot = p[0];
    switch (op) {
        case POLY_KEYMAP_OP_ULANG_BEGIN:
        case POLY_KEYMAP_OP_ULANG_CLEAR:
            if (s_rx_state != RX_IDLE && s_rx_state != RX_READY) return false;
            set_valid(slot, false);           // before its sector is erased
            s_rx_slot  = slot;
            s_rx_len   = 0;                   // no chunk taken yet
            s_rx_state = op == POLY_KEYMAP_OP_ULANG_BEGIN ? RX_ERASE : RX_CLEAR;
            return true;
        case POLY_KEYMAP_OP_ULANG_DATA: {
            if (len < 4u || slot != s_rx_slot) return false;
            const uint16_t off = (uint16_t)((p[1] << 8) | p[2]);
            const uint8_t  n   = p[3];
            if (n == 0u || n > COPY_CHUNK || n > len - 4u) return false;
            // The master sends a chunk again when its ack was lost. The chunk taken last
            // is acked again without a second write, also after page 0 ended the copy.
            if ((s_rx_state == RX_PROGRAM || s_rx_state == RX_READY || s_rx_state == RX_IDLE) && s_rx_len != 0u
                && off == s_rx_off && n == s_rx_len && memcmp(s_rx_buf, &p[4], n) == 0) {
                return true;
            }
            if (s_rx_state != RX_READY) return false;
            if (off + n > ULANG_IMAGE_PAGES * ULANG_PAGE_BYTES || off % ULANG_PAGE_BYTES + n > ULANG_PAGE_BYTES) {
                return false;
            }
            memcpy(s_rx_buf, &p[4], n);
            s_rx_off   = off;
            s_rx_len   = n;
            s_rx_state = RX_PROGRAM;
            return true;
        }
        case POLY_KEYMAP_OP_ULANG_CHECK: {
            if (len < 6u || s_rx_state != RX_IDLE) return false;
            const uint32_t crc = (uint32_t)p[1] | ((uint32_t)p[2] << 8) | ((uint32_t)p[3] << 16) | ((uint32_t)p[4] << 24);
            return (p[5] != 0u) == slot_valid(slot) && crc == flashed_crc(slot);
        }
        default:
            return false;
    }
}

static void slave_flash_work(void) {
    switch (s_rx_state) {
        case RX_ERASE:
            flash_erase_slot(s_rx_slot);
            s_rx_state = RX_READY;
            request_disp_refresh();          // the slot's keys fall back until the copy ends
            break;
        case RX_CLEAR:
            flash_erase_slot(s_rx_slot);
            load_slot(s_rx_slot);
            s_rx_state = RX_IDLE;
            request_disp_refresh();
            break;
        case RX_PROGRAM: {
            const uint16_t off = s_rx_off;
            flash_program_bytes(s_rx_slot, off, s_rx_buf, s_rx_len);
            if (off + s_rx_len == ULANG_PAGE_BYTES) {   // the end of page 0 comes last
                load_slot(s_rx_slot);
                s_rx_state = RX_IDLE;
                request_disp_refresh();
            } else {
                s_rx_state = RX_READY;
            }
            break;
        }
        default:
            break;
    }
}

// ---- The host's upload (master) --------------------------------------------------------

static uint16_t s_up_next;          // next legend byte expected
static uint16_t s_up_last;          // offset of the last chunk taken
static poly_lang_t s_up_was_lang = LANG_NONE;   // the language to return to after the commit, else LANG_NONE

static bool flash_busy(void) {
    return fw_staging_fw_up_active() || fw_staging_commit_pending() || fw_staging_reboot_pending();
}

// Leaves a slot that is about to change: the board shows `fallback` meanwhile.
static void leave_slot(uint8_t slot, poly_lang_t fallback) {
    poly_sync_t* ls = access_local_state();
    if (ls->lang == USER_LANG_FIRST + slot) {
        ls->lang = fallback;
        mark_settings_dirty();
    }
}

uint8_t user_lang_begin(uint8_t slot, uint8_t flags, const uint8_t tag[ULANG_TAG_BYTES], poly_lang_t builtin) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    if ((flags & ~ULANG_FLAG_OVERRIDE) != 0u || !ulang_tag_ok(tag)) return ULANG_ERR_CODE;
    // The tag rules, checked before anything is erased.
    if (builtin != LANG_NONE && builtin >= NUM_LANG) return ULANG_ERR_CODE;
    if (flags & ULANG_FLAG_OVERRIDE) {
        if (builtin == LANG_NONE) return ULANG_ERR_NO_BASE;
    } else if (builtin != LANG_NONE) {
        return ULANG_ERR_TAKEN;
    }
    const poly_lang_t other = user_lang_find_tag(tag);
    if (other != LANG_NONE && other != USER_LANG_FIRST + slot) return ULANG_ERR_TAKEN;

    if (s_upload_slot != 0xFF && s_upload_slot != slot) {
        // An upload the host never committed: its sector has no magic, so it reads as
        // empty, and the other half is told to clear it.
        mark_copy(s_upload_slot);
    }
    if (s_copy_state != COPY_IDLE && s_copy_slot == slot) s_copy_state = COPY_IDLE;   // the copy restarts after the commit
    const poly_lang_t lang = (poly_lang_t)(USER_LANG_FIRST + slot);
    // A repeated BEGIN (the host lost the reply) keeps the language noted by the first.
    if (s_upload_slot != slot) s_up_was_lang = access_local_state()->lang == lang ? lang : LANG_NONE;
    const poly_lang_t old = slot_valid(slot) ? ulang_base(hdr(slot)) : ULANG_NO_BASE;
    // Another tag is another language: it is not a recent one. The header's tag is
    // read also when the slot is not valid: an upload that stopped after BEGIN left
    // its tag there, and an erased header (0xFF) never matches.
    if (memcmp(hdr(slot)->tag, tag, ULANG_TAG_BYTES) != 0) mru_lang_remove(lang);
    set_valid(slot, false);          // before the erase
    s_other_ok &= (uint8_t)~(1u << slot);
    leave_slot(slot, old != ULANG_NO_BASE ? old : 0);
    s_upload_slot = slot;
    s_up_next     = 0;
    s_up_last     = 0xFFFF;
    flash_erase_slot(slot);
    // The header without its magic and CRCs (0xFF: COMMIT programs them).
    ulang_header_t h;
    memset(&h, 0xFF, sizeof(h));
    h.version     = ULANG_VERSION;
    h.slot        = slot;
    h.flags       = flags;
    memcpy(h.tag, tag, ULANG_TAG_BYTES);
    const poly_lang_t base = (flags & ULANG_FLAG_OVERRIDE) ? builtin : ULANG_NO_BASE;
    h.base_lang   = (uint8_t)(base & 0xFFu);
    h.base_hi     = (uint8_t)(base >> 8);
    h.flag_lang   = (flags & ULANG_FLAG_OVERRIDE) ? h.base_lang : ULANG_NO_BASE_BYTE;
    ulang_tag_text(h.code_text, tag);
    flash_program_bytes(slot, 0, (const uint8_t*)&h, sizeof(h));
    request_disp_refresh();
    return ULANG_OK;
}

uint8_t user_lang_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (s_upload_slot != slot) return ULANG_ERR_STATE;
    // A host that lost the reply sends the same chunk again: it is already taken.
    if (n != 0u && offset == s_up_last && offset + n == s_up_next) return ULANG_OK;
    if (offset != s_up_next || n == 0u || offset + n > ULANG_CELLS_BYTES) return ULANG_ERR_OFFSET;
    if (flash_busy()) return ULANG_ERR_BUSY;     // the host sends the same chunk again
    flash_program_range(slot, ULANG_CELLS_OFFSET + offset, bytes, n);
    s_up_last = offset;
    s_up_next = (uint16_t)(offset + n);
    return ULANG_OK;
}

uint8_t user_lang_commit(uint8_t slot, uint32_t crc) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    // A repeated commit (the host lost the reply) finds the slot stored with this CRC.
    if (s_upload_slot != slot && slot_valid(slot) && hdr(slot)->cells_crc == crc) return ULANG_OK;
    if (s_upload_slot != slot) return ULANG_ERR_STATE;
    if (flash_busy()) return ULANG_ERR_BUSY;
    s_upload_slot = 0xFF;
    uint8_t status = ULANG_OK;
    if (s_up_next != ULANG_CELLS_BYTES) {
        status = ULANG_ERR_OFFSET;
    } else if (cells_crc(slot) != crc) {
        status = ULANG_ERR_CRC;
    } else if (!ulang_cells_ok(cells_xip(slot))) {
        status = ULANG_ERR_CELL;
    }
    if (status != ULANG_OK) {
        // Leave no half-written legends behind, but write the header back without its
        // magic and CRCs: the slot stays empty, and a retry with the same code finds
        // that code there (BEGIN keeps the slot's recent for the same code).
        ulang_header_t keep;
        memcpy(&keep, hdr(slot), sizeof(keep));
        flash_erase_slot(slot);
        flash_program_bytes(slot, offsetof(ulang_header_t, version), (const uint8_t*)&keep.version,
                            offsetof(ulang_header_t, cells_crc) - offsetof(ulang_header_t, version));
        mark_copy(slot);
        return status;
    }
    // The header as it will read once complete, for its CRC; then the magic and the
    // two CRCs, the only bytes still erased.
    ulang_header_t h;
    memcpy(&h, hdr(slot), sizeof(h));
    h.magic      = ULANG_MAGIC;
    h.cells_crc  = crc;
    h.header_crc = header_crc(&h);
    flash_program_bytes(slot, offsetof(ulang_header_t, magic), (const uint8_t*)&h.magic, sizeof(h.magic));
    flash_program_bytes(slot, offsetof(ulang_header_t, cells_crc), (const uint8_t*)&h.cells_crc,
                        sizeof(h.cells_crc) + sizeof(h.header_crc));
    load_slot(slot);
    mark_copy(slot);
    if (!slot_valid(slot)) return ULANG_ERR_FLASH;
    poly_sync_t* ls = access_local_state();
    // Back to the slot when it was selected at BEGIN and nothing else was selected
    // since; else the selection follows the new slot (an override of the selected
    // built-in takes its place).
    const poly_lang_t now = s_up_was_lang != LANG_NONE ? s_up_was_lang : lang_resolve(ls->lang);
    s_up_was_lang = LANG_NONE;
    if (now != ls->lang) {
        ls->lang = now;
        mark_settings_dirty();
    }
    request_disp_refresh();
    return ULANG_OK;
}

uint8_t user_lang_clear(uint8_t slot) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    const poly_lang_t base = slot_valid(slot) ? ulang_base(hdr(slot)) : ULANG_NO_BASE;
    set_valid(slot, false);
    if (s_upload_slot == slot) s_upload_slot = 0xFF;
    if (s_copy_state != COPY_IDLE && s_copy_slot == slot) s_copy_state = COPY_IDLE;
    leave_slot(slot, base != ULANG_NO_BASE ? base : 0);
    mru_lang_remove((poly_lang_t)(USER_LANG_FIRST + slot));
    flash_erase_slot(slot);
    mark_copy(slot);
    request_disp_refresh();
    return ULANG_OK;
}

// The master's view: the other half's copy of the slot matched the last CHECK, and no
// copy is pending or running for it.
static bool other_half_matches(uint8_t slot) {
    return ((s_other_ok >> slot) & 1u) && !((s_need_copy >> slot) & 1u) &&
           !(s_copy_state != COPY_IDLE && s_copy_slot == slot);
}

bool user_lang_halves_agree(poly_lang_t lang) {
    if (!user_lang_is_slot(lang)) return true;
    // A slave draws from its own copy and does not act on key presses; a half with no
    // link has no other copy to differ from.
    if (!is_keyboard_master() || !is_transport_connected()) return true;
    return other_half_matches((uint8_t)(lang - USER_LANG_FIRST));
}

bool user_lang_slot_info(uint8_t slot, ulang_header_t* out, bool* other_half) {
    if (slot >= ULANG_SLOTS) return false;
    *other_half = other_half_matches(slot);
    if (!slot_valid(slot)) return false;
    memcpy(out, hdr(slot), sizeof(*out));
    return true;
}

bool user_lang_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n) {
    if (slot >= ULANG_SLOTS || !slot_valid(slot) || offset + n > ULANG_CELLS_BYTES) return false;
    memcpy(out, (const uint8_t*)cells_xip(slot) + offset, n);
    return true;
}

void user_lang_selected(void) {
    s_up_was_lang = LANG_NONE;       // a choice made during an upload is kept after it
}

// ---- Boot and housekeeping ------------------------------------------------------------

void user_lang_init(void) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) load_slot(s);
}

void user_lang_tick(void) {
    if (flash_busy()) return;
    if (!is_keyboard_master()) {
        slave_flash_work();
        return;
    }
    if (!is_transport_connected()) return;
    master_copy_pass();
    master_periodic_check();
}
