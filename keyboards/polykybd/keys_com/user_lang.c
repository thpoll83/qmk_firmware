// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41). Format: base/user_lang_store.h.
// API and the language-number rules: user_lang.h.
//
// RAM: about 55 bytes. A slot is read in place from its flash sector (XIP). RAM holds a
// "valid" bit per slot, the upload and copy counters, and one 32-byte copy chunk on the
// other half. A slot's bit is cleared before its sector is erased, so no lookup reads
// a half-written sector.
// Writing: each program uses a 256 B stack page that is 0xFF except the new bytes (NOR
// only clears bits). BEGIN erases and writes the header without magic and CRCs; DATA
// chunks are programmed as they arrive; COMMIT checks the legends and writes magic and
// CRCs last. The other half gets the same bytes from the master's housekeeping and
// does its flash work in its own housekeeping, never in the split handler.
//
// Sectors: 0..ULANG_SLOTS-1 are the languages (header and legends), ULANG_SLOTS.. what
// each of them types (cmd 51 op 6, base/user_lang_output.h). The flash helpers and the
// copy to the other half take a sector number and treat both the same way.

#include "user_lang.h"
#include "base/user_lang_output.h"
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

_Static_assert(FW_USER_LANG_SLOTS == ULANG_SLOTS, "fw_staging.h and user_lang_store.h agree on the count");
_Static_assert(ULANG_SLOTS <= 16, "one bit per slot in a uint16_t");
_Static_assert(ULANG_KEYS == ALPHA + NUM + ADDITIONAL, "a slot has a legend cell for every key of a built-in language");
_Static_assert(ULANG_VARIANTS == 4 && VAR_SMALL == 0 && VAR_SHIFT == 1 && VAR_CAPS == 2 && VAR_ALTGR == 3,
               "a slot keeps the built-in variant order");
_Static_assert(ULANG_SECTOR_BYTES == FLASH_SECTOR_SIZE && ULANG_PAGE_BYTES == FLASH_PAGE_SIZE,
               "the format's sector and page sizes are the flash's");
_Static_assert(sizeof(ulang_header_t) <= ULANG_PAGE_BYTES, "the header fits page 0");

// ---- The slots, read in place ---------------------------------------------------------

static uint16_t s_valid;   // bit per slot: the sector holds a checked language
// The built-in whose flag each valid slot shows (flag_for, found by load_slot): the
// chosen one (v53), else the override's or one of the tag's country: a
// version 3 header does not store it, a version 2 header stored only 8 bits.
static poly_lang_t s_flag[ULANG_SLOTS];

#define SECTORS       (2u * ULANG_SLOTS)
#define OUT_SECTOR(s) ((uint8_t)((s) + ULANG_SLOTS))
#define SECTOR_BIT(s) ((uint32_t)1u << (s))
_Static_assert(SECTORS <= 32u, "one bit per sector in a uint32_t");

static uint16_t s_out_valid;   // bit per slot: its output sector is undamaged
static uint16_t s_pic_valid;   // bit per slot: it has an own flag picture, undamaged

static bool slot_valid(uint8_t slot) {
    return (s_valid >> slot) & 1u;
}

static void set_valid(uint8_t slot, bool on) {
    if (on) {
        s_valid |= (uint16_t)(1u << slot);
    } else {
        s_valid &= (uint16_t)~(1u << slot);
    }
}

static uint32_t sector_offset(uint8_t sector) {
    return sector < ULANG_SLOTS ? FW_USER_LANG_OFFSET + (uint32_t)sector * FLASH_SECTOR_SIZE
                                : FW_USER_OUT_OFFSET + (uint32_t)(sector - ULANG_SLOTS) * FLASH_SECTOR_SIZE;
}

static const uint8_t* sector_xip(uint8_t sector) {
    return (const uint8_t*)(XIP_BASE + sector_offset(sector));
}

// Word-aligned: the sector is.
static const ulang_header_t* hdr(uint8_t slot) {
    return (const ulang_header_t*)(XIP_BASE + sector_offset(slot));
}

static const ulang_flag_t* flag_xip(uint8_t slot) {
    return (const ulang_flag_t*)(XIP_BASE + sector_offset(slot) + ULANG_FLAG_OFFSET);
}

static const ulang_dir_t* dir_xip(uint8_t slot) {
    return (const ulang_dir_t*)(XIP_BASE + sector_offset(slot) + ULANG_DIR_OFFSET);
}

static const uint8_t* pic_xip(uint8_t slot) {
    return (const uint8_t*)(XIP_BASE + sector_offset(slot) + ULANG_PIC_OFFSET);
}

// The CRC32 stored after the slot's picture; 0 without an undamaged picture.
static uint32_t pic_crc(uint8_t slot) {
    return (s_pic_valid >> slot) & 1u ? uout_u32(pic_xip(slot) + ULANG_PIC_BYTES) : 0u;
}

static const uout_header_t* out_hdr(uint8_t slot) {
    return (const uout_header_t*)(XIP_BASE + sector_offset(OUT_SECTOR(slot)));
}

static const uint8_t* out_section(uint8_t slot) {
    return sector_xip(OUT_SECTOR(slot)) + UOUT_SECTION_OFFSET;
}

static bool out_stored(uint8_t slot) {
    return (s_out_valid >> slot) & 1u;
}

// The slot's outputs apply: undamaged, and made for the legends the slot has now.
static bool out_active(uint8_t slot) {
    return slot_valid(slot) && out_stored(slot) && out_hdr(slot)->legends_crc == hdr(slot)->cells_crc;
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

// The flag the user chose; else an override shows its built-in's, and a new language the
// flag of a built-in from the same country, if any.
static poly_lang_t flag_for(const uint8_t tag[ULANG_TAG_BYTES], poly_lang_t base, poly_lang_t chosen) {
    if (chosen != LANG_NONE) return chosen;
    if (base != ULANG_NO_BASE) return base;
    for (poly_lang_t i = 0; i < NUM_LANG; i++) {
        const uint32_t c = decode_lang(i);
        if ((uint8_t)((c >> 8) & 0xFFu) == tag[7] && (uint8_t)(c & 0xFFu) == tag[8]) return i;
    }
    return ULANG_NO_BASE;
}

// The slot's sector has an own picture, and its CRC32 is right.
static bool pic_ok(uint8_t slot) {
    return ulang_flag_is_picture(flag_xip(slot)) &&
           crc32_1byte(pic_xip(slot), (uint16_t)ULANG_PIC_BYTES, 0) == uout_u32(pic_xip(slot) + ULANG_PIC_BYTES);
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
    s_flag[slot] = ok ? flag_for(h->tag, ulang_base(h), ulang_flag_choice(flag_xip(slot), NUM_LANG)) : LANG_NONE;
    if (ok && pic_ok(slot)) {
        s_pic_valid |= (uint16_t)(1u << slot);
    } else {
        s_pic_valid &= (uint16_t)~(1u << slot);
    }
    set_valid(slot, ok);
}

static uint32_t out_header_crc(const uout_header_t* h) {
    return crc32_1byte(h, (uint16_t)offsetof(uout_header_t, header_crc), 0);
}

// The section has the format and the CRC32 at its end is right.
static bool out_section_valid(uint8_t slot, uint32_t length) {
    const uint8_t* s = out_section(slot);
    return uout_section_ok(s, length) && crc32_1byte(s, (uint16_t)(length - 4u), 0) == uout_u32(s + length - 4u);
}

// Checks a slot's output sector and sets its bit.
static void load_out(uint8_t slot) {
    const uout_header_t* h = out_hdr(slot);
    const bool ok = h->magic == UOUT_MAGIC && h->version == UOUT_VERSION && h->header_crc == out_header_crc(h) &&
                    out_section_valid(slot, h->length) &&
                    h->section_crc == uout_u32(out_section(slot) + h->length - 4u);
    if (ok) {
        s_out_valid |= (uint16_t)(1u << slot);
    } else {
        s_out_valid &= (uint16_t)~(1u << slot);
    }
}

// Before a sector is erased, and after it is written: no lookup reads a half-written one.
static void sector_invalidate(uint8_t sector) {
    if (sector < ULANG_SLOTS) {
        set_valid(sector, false);
    } else {
        s_out_valid &= (uint16_t)~(1u << (sector - ULANG_SLOTS));
    }
}

static void sector_load(uint8_t sector) {
    if (sector < ULANG_SLOTS) {
        load_slot(sector);
    } else {
        load_out((uint8_t)(sector - ULANG_SLOTS));
    }
}

static bool sector_valid(uint8_t sector) {
    return sector < ULANG_SLOTS ? slot_valid(sector) : out_stored((uint8_t)(sector - ULANG_SLOTS));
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

bool user_lang_outputs(poly_lang_t lang, const uint8_t** section, const uint32_t** legends) {
    if (!user_lang_is_slot(lang)) return false;
    const uint8_t slot = user_lang_index(lang);
    if (!out_active(slot) || !uout_types(out_section(slot))) return false;
    *section = out_section(slot);
    *legends = cells_xip(slot);
    return true;
}

bool user_lang_both_cell(poly_lang_t lang, uint16_t index, const uint32_t** legend) {
    if (!user_lang_is_slot(lang) || index >= ULANG_KEYS) return false;
    const uint8_t slot = user_lang_index(lang);
    if (!out_active(slot) || !uout_has_both(out_section(slot))) return false;
    const uint32_t* cell = uout_both_legend(out_section(slot), index);
    *legend = cell[0] != 0u ? cell : NULL;
    return true;
}

static const ulang_header_t* filled(poly_lang_t lang) {
    if (!user_lang_is_slot(lang)) return NULL;
    const uint8_t slot = user_lang_index(lang);
    return slot_valid(slot) ? hdr(slot) : NULL;
}

bool user_lang_filled(poly_lang_t lang) {
    return filled(lang) != NULL;
}

poly_lang_t user_lang_override_of(poly_lang_t builtin) {
    if (builtin == LANG_NONE) return LANG_NONE;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && ulang_base(hdr(s)) == builtin) return user_lang_number(s);
    }
    return LANG_NONE;
}

poly_lang_t user_lang_base(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? ulang_base(h) : LANG_NONE;
}

poly_lang_t user_lang_flag_lang(poly_lang_t lang) {
    if (filled(lang) == NULL) return LANG_NONE;
    return s_flag[user_lang_index(lang)];
}

const uint32_t* user_lang_cell(poly_lang_t lang, uint8_t index, uint8_t variant) {
    if (filled(lang) == NULL || index >= ULANG_KEYS || variant >= ULANG_VARIANTS) return NULL;
    const uint8_t   slot = user_lang_index(lang);
    const uint32_t* cell = cells_xip(slot) + ((uint32_t)index * ULANG_VARIANTS + variant) * ULANG_CELL_WORDS;
    return cell[0] != 0u ? cell : NULL;
}

const uint32_t* user_lang_code_text(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? h->code_text : U"";
}

bool user_lang_code(poly_lang_t lang, char out[4]) {
    if (filled(lang) == NULL) return false;
    const uint32_t c = slot_code_u32(user_lang_index(lang));
    out[0] = (char)(c >> 24);
    out[1] = (char)(c >> 16);
    out[2] = (char)(c >> 8);
    out[3] = (char)c;
    return true;
}

poly_lang_t user_lang_find_code(uint32_t code) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && slot_code_u32(s) == code) return user_lang_number(s);
    }
    return LANG_NONE;
}

const uint8_t* user_lang_tag(poly_lang_t lang) {
    const ulang_header_t* h = filled(lang);
    return h != NULL ? h->tag : NULL;
}

poly_lang_t user_lang_find_tag(const uint8_t tag[ULANG_TAG_BYTES]) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (slot_valid(s) && memcmp(hdr(s)->tag, tag, ULANG_TAG_BYTES) == 0) return user_lang_number(s);
    }
    return LANG_NONE;
}

uint8_t user_lang_list_codes(char* out, uint8_t slots) {
    uint8_t n = 0;
    for (uint8_t s = 0; s < slots && s < ULANG_SLOTS; s++) {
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
#define OUT_BEGIN_MS       2000u   // how long the other half may refuse an output sector
#define CHECK_AFTER_TRIES  50u     // refused DATA or CHECK messages before the copy starts over

_Static_assert(ULANG_PAGE_BYTES % COPY_CHUNK == 0, "a page is whole copy chunks");
_Static_assert(sizeof(uint32_t) + 5u + COPY_CHUNK <= sizeof(((dynamic_keymap_sync_t*)0)->commands) + sizeof(uint32_t),
               "a copy chunk fits one bridge message");
_Static_assert(ULANG_SECTOR_BYTES / COPY_CHUNK <= 255u, "the copy step fits a uint8_t");

enum { COPY_IDLE, COPY_BEGIN, COPY_DATA, COPY_CHECK };

static uint8_t  s_copy_state  = COPY_IDLE;
static uint8_t  s_copy_slot   = 0;
static uint8_t  s_copy_step   = 0;
static uint8_t  s_copy_tries  = 0;
static uint32_t s_copy_since  = 0;             // when the BEGIN was first sent
static uint8_t  s_check_from  = 0;             // the periodic check: the next sector
static uint32_t s_need_copy   = 0;             // bit per sector
static uint32_t s_other_ok    = 0;             // bit per sector: the last CHECK matched
static uint32_t s_next_check  = CHECK_FIRST_MS;
static uint8_t  s_upload_slot = 0xFF;          // the slot the host is uploading, else 0xFF
static uint8_t  s_out_upload  = 0xFF;          // the slot whose outputs it is uploading, else 0xFF

static void mark_copy(uint8_t sector) {
    s_need_copy |= SECTOR_BIT(sector);
}

// The host is writing this sector: it is copied after the commit.
static bool uploading(uint8_t sector) {
    return sector == s_upload_slot || (s_out_upload != 0xFF && sector == OUT_SECTOR(s_out_upload));
}

static uint32_t flashed_crc(uint8_t sector) {
    if (!sector_valid(sector)) return 0u;
    return sector < ULANG_SLOTS ? ulang_slot_crc(hdr(sector), flag_xip(sector), pic_crc(sector), dir_xip(sector))
                                : out_hdr((uint8_t)(sector - ULANG_SLOTS))->header_crc;
}

static uint32_t image_pages(uint8_t sector) {
    return sector < ULANG_SLOTS ? ulang_slot_pages(flag_xip(sector)) : uout_image_pages(out_hdr((uint8_t)(sector - ULANG_SLOTS))->length);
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
                           (uint8_t)sector_valid(slot)};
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
    s_copy_since = timer_read32();
    s_need_copy &= ~SECTOR_BIT(slot);
    s_other_ok  &= ~SECTOR_BIT(slot);
}

// The other half's copy of `slot` matched: the user language keys on the master's half
// draw it from now on (user_lang_halves_agree()), so redraw when that changes.
static void other_ok_set(uint8_t slot) {
    const uint32_t bit = SECTOR_BIT(slot);
    if (!(s_other_ok & bit)) {
        s_other_ok |= bit;
        request_disp_refresh();
    }
}

static void master_copy_pass(void) {
    if (s_copy_state == COPY_IDLE) {
        for (uint8_t s = 0; s < SECTORS; s++) {
            if ((s_need_copy & SECTOR_BIT(s)) && !uploading(s)) {
                copy_start(s);
                break;
            }
        }
        if (s_copy_state == COPY_IDLE) return;
    }
    const uint8_t slot = s_copy_slot;
    if (uploading(slot)) {              // the host started writing it again
        s_copy_state = COPY_IDLE;
        mark_copy(slot);
        return;
    }
    if (s_copy_state == COPY_BEGIN) {
        const uint8_t op = sector_valid(slot) ? POLY_KEYMAP_OP_ULANG_BEGIN : POLY_KEYMAP_OP_ULANG_CLEAR;
        if (!sync_succeeded(send_msg(op, slot, NULL, 0))) {
            // A half with firmware before v52 refuses every output sector. Give all of
            // them up until the next periodic check, so legends are still copied.
            if (slot >= ULANG_SLOTS && timer_elapsed32(s_copy_since) > OUT_BEGIN_MS) {
                s_copy_state = COPY_IDLE;
                s_need_copy &= SECTOR_BIT(ULANG_SLOTS) - 1u;
            }
            return;
        }
        s_copy_state = sector_valid(slot) ? COPY_DATA : COPY_CHECK;
        s_copy_step  = 0;
        return;
    }
    if (s_copy_state == COPY_DATA) {
        for (uint8_t n = 0; n < COPY_PER_PASS; n++) {
            uint32_t off, len;
            if (!ulang_copy_step(s_copy_step, COPY_CHUNK, image_pages(slot), &off, &len)) {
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
    // Half of the sectors per pass: the languages, then what they type.
    const uint8_t first = s_check_from;
    for (uint8_t s = first; s < first + ULANG_SLOTS; s++) {
        if (uploading(s)) continue;
        const uint8_t ack = send_check(s);
        if (sync_succeeded(ack)) {
            other_ok_set(s);
        } else if (ack == SYNC_NACK_REFUSED) {
            s_other_ok &= ~SECTOR_BIT(s);
            mark_copy(s);
        } else {
            s_next_check = timer_read32() + CHECK_RETRY_MS;   // the link dropped
            ULANG_HIL_LOG("User language check %lu ms: slot %u link dropped (ack %u) after %lu ms\n",
                          (unsigned long)t0, (unsigned)s, (unsigned)ack,
                          (unsigned long)timer_elapsed32(t0));
            return;
        }
    }
    s_check_from = first == 0u ? ULANG_SLOTS : 0u;
    s_next_check = timer_read32() + (first == 0u ? 0u : CHECK_PERIOD_MS);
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
    if (len < 1u || p[0] >= SECTORS) return false;
    const uint8_t slot = p[0];
    switch (op) {
        case POLY_KEYMAP_OP_ULANG_BEGIN:
        case POLY_KEYMAP_OP_ULANG_CLEAR:
            if (s_rx_state != RX_IDLE && s_rx_state != RX_READY) return false;
            sector_invalidate(slot);          // before it is erased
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
            if (off + n > ULANG_SECTOR_BYTES || off % ULANG_PAGE_BYTES + n > ULANG_PAGE_BYTES) {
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
            return (p[5] != 0u) == sector_valid(slot) && crc == flashed_crc(slot);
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
            sector_load(s_rx_slot);
            s_rx_state = RX_IDLE;
            request_disp_refresh();
            break;
        case RX_PROGRAM: {
            const uint16_t off = s_rx_off;
            flash_program_bytes(s_rx_slot, off, s_rx_buf, s_rx_len);
            if (off + s_rx_len == ULANG_PAGE_BYTES) {   // the end of page 0 comes last
                sector_load(s_rx_slot);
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

// Empties a slot's output sector. A blank one is left as it is.
static void out_erase(uint8_t slot) {
    const uint8_t sector = OUT_SECTOR(slot);
    if (s_out_upload == slot) s_out_upload = 0xFF;
    sector_invalidate(sector);
    if (s_copy_state != COPY_IDLE && s_copy_slot == sector) s_copy_state = COPY_IDLE;
    s_other_ok &= ~SECTOR_BIT(sector);
    mark_copy(sector);
    const uint32_t* w = (const uint32_t*)(XIP_BASE + sector_offset(sector));
    for (uint32_t i = 0; i < ULANG_SECTOR_BYTES / 4u; i++) {
        if (w[i] != 0xFFFFFFFFu) {
            flash_erase_slot(sector);
            return;
        }
    }
}

// Leaves a slot that is about to change: the board shows `fallback` meanwhile.
static void leave_slot(uint8_t slot, poly_lang_t fallback) {
    poly_sync_t* ls = access_local_state();
    if (ls->lang == user_lang_number(slot)) {
        ls->lang = fallback;
        mark_settings_dirty();
    }
}

uint8_t user_lang_begin(uint8_t slot, uint8_t flags, const uint8_t tag[ULANG_TAG_BYTES], poly_lang_t builtin,
                        poly_lang_t flag, uint8_t dir) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    if ((flags & ~ULANG_FLAG_OVERRIDE) != 0u || !ulang_tag_ok(tag)) return ULANG_ERR_CODE;
    // The tag and flag rules, checked before anything is erased.
    if (flag != LANG_NONE && flag != ULANG_FLAG_PICTURE && flag >= NUM_LANG) return ULANG_ERR_FLAG;
    if (builtin != LANG_NONE && builtin >= NUM_LANG) return ULANG_ERR_CODE;
    if (flags & ULANG_FLAG_OVERRIDE) {
        if (builtin == LANG_NONE) return ULANG_ERR_NO_BASE;
    } else if (builtin != LANG_NONE) {
        return ULANG_ERR_TAKEN;
    }
    const poly_lang_t other = user_lang_find_tag(tag);
    if (other != LANG_NONE && other != user_lang_number(slot)) return ULANG_ERR_TAKEN;

    if (s_upload_slot != 0xFF && s_upload_slot != slot) {
        // An upload the host never committed: its sector has no magic, so it reads as
        // empty, and the other half is told to clear it.
        mark_copy(s_upload_slot);
    }
    if (s_copy_state != COPY_IDLE && s_copy_slot == slot) s_copy_state = COPY_IDLE;   // the copy restarts after the commit
    const poly_lang_t lang = user_lang_number(slot);
    // A repeated BEGIN (the host lost the reply) keeps the language noted by the first.
    if (s_upload_slot != slot) s_up_was_lang = access_local_state()->lang == lang ? lang : LANG_NONE;
    const poly_lang_t old = slot_valid(slot) ? ulang_base(hdr(slot)) : ULANG_NO_BASE;
    // Another tag is another language: it is not a recent one. The header's tag is
    // read also when the slot is not valid: an upload that stopped after BEGIN left
    // its tag there, and an erased header (0xFF) never matches.
    if (memcmp(hdr(slot)->tag, tag, ULANG_TAG_BYTES) != 0) mru_lang_remove(lang);
    set_valid(slot, false);          // before the erase
    s_other_ok &= ~SECTOR_BIT(slot);
    out_erase(slot);                 // the outputs of the old legends
    leave_slot(slot, old != ULANG_NO_BASE ? old : 0);
    s_upload_slot = slot;
    s_up_next     = 0;
    s_up_last     = 0xFFFF;
    flash_erase_slot(slot);
    // The header without its magic and CRCs (0xFF: COMMIT programs them).
    ulang_header_t h;
    memset(&h, 0xFF, sizeof(h));
    h.version     = ULANG_VERSION;
    // Indices 13..15 are the sectors of the three user languages before v51: their header
    // keeps the old index 0..2, so a downgraded firmware still reads them.
    h.slot        = (uint8_t)(slot >= ULANG_V49_INDEX ? slot - ULANG_V49_INDEX : slot);
    h.flags       = flags;
    memcpy(h.tag, tag, ULANG_TAG_BYTES);
    const poly_lang_t base = (flags & ULANG_FLAG_OVERRIDE) ? builtin : ULANG_NO_BASE;
    h.base_lang   = (uint8_t)(base & 0xFFu);
    h.base_hi     = (uint8_t)(base >> 8);
    h.flag_lang   = (flags & ULANG_FLAG_OVERRIDE) ? h.base_lang : ULANG_NO_BASE_BYTE;
    ulang_tag_text(h.code_text, tag);
    // One write: flash_program_bytes programs the whole page.
    struct {
        ulang_header_t h;
        ulang_flag_t   f;
        ulang_dir_t    d;
    } page = {h, ulang_flag_make(flag), ulang_dir_make(dir)};
    _Static_assert(offsetof(__typeof__(page), f) == ULANG_FLAG_OFFSET, "the flag follows the header");
    _Static_assert(offsetof(__typeof__(page), d) == ULANG_DIR_OFFSET, "the direction follows the flag");
    flash_program_bytes(slot, 0, (const uint8_t*)&page, sizeof(page));
    request_disp_refresh();
    return ULANG_OK;
}

uint8_t user_lang_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (s_upload_slot != slot) return ULANG_ERR_STATE;
    // A host that lost the reply sends the same chunk again: it is already taken.
    if (n != 0u && offset == s_up_last && offset + n == s_up_next) return ULANG_OK;
    if (offset != s_up_next || n == 0u || offset + n > ulang_upload_bytes(flag_xip(slot))) return ULANG_ERR_OFFSET;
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
    if (s_up_next != ulang_upload_bytes(flag_xip(slot))) {
        status = ULANG_ERR_OFFSET;
    } else if (cells_crc(slot) != crc || (ulang_flag_is_picture(flag_xip(slot)) && !pic_ok(slot))) {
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
    mru_lang_remove(user_lang_number(slot));
    out_erase(slot);
    flash_erase_slot(slot);
    mark_copy(slot);
    request_disp_refresh();
    return ULANG_OK;
}

// The master's view: the other half's copy of the slot matched the last CHECK, and no
// copy is pending or running for it.
static bool other_half_matches(uint8_t slot) {
    return (s_other_ok & SECTOR_BIT(slot)) && !(s_need_copy & SECTOR_BIT(slot)) &&
           !(s_copy_state != COPY_IDLE && s_copy_slot == slot);
}

bool user_lang_halves_agree(poly_lang_t lang) {
    if (!user_lang_is_slot(lang)) return true;
    // A slave draws from its own copy and does not act on key presses; a half with no
    // link has no other copy to differ from.
    if (!is_keyboard_master() || !is_transport_connected()) return true;
    return other_half_matches(user_lang_index(lang));
}

bool user_lang_slot_info(uint8_t slot, ulang_header_t* out, bool* other_half) {
    if (slot >= ULANG_SLOTS) return false;
    *other_half = other_half_matches(slot) && other_half_matches(OUT_SECTOR(slot));
    if (!slot_valid(slot)) return false;
    memcpy(out, hdr(slot), sizeof(*out));
    return true;
}

const uint8_t* user_lang_picture(uint8_t slot, uint32_t* crc) {
    if (slot >= ULANG_SLOTS || !slot_valid(slot) || !((s_pic_valid >> slot) & 1u)) return NULL;
    if (crc != NULL) *crc = pic_crc(slot);
    return pic_xip(slot);
}

poly_lang_t user_lang_chosen_flag(uint8_t slot) {
    if (slot >= ULANG_SLOTS || !slot_valid(slot)) return LANG_NONE;
    return ulang_flag_choice(flag_xip(slot), NUM_LANG);
}

uint8_t user_lang_direction(poly_lang_t lang) {
    if (!user_lang_filled(lang)) return ULANG_DIR_AUTO;
    return ulang_dir_choice(dir_xip(user_lang_index(lang)));
}

bool user_lang_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n) {
    if (slot >= ULANG_SLOTS || !slot_valid(slot)) return false;
    // The picture follows the legends in the sector.
    if (offset + n > ULANG_CELLS_BYTES + (user_lang_picture(slot, NULL) != NULL ? ULANG_PIC_BYTES : 0u)) return false;
    memcpy(out, (const uint8_t*)cells_xip(slot) + offset, n);
    return true;
}

// ---- The host's upload of what a language types (cmd 51 op 6..9) ------------------------
// The same steps as the legends: begin erases, the chunks arrive in order, commit checks
// the section and writes the header page. The slot types its physical keys meanwhile.

static uint16_t s_out_len;          // section bytes announced by begin
static uint16_t s_out_next;         // next section byte expected
static uint16_t s_out_last;         // offset of the last chunk taken

uint8_t user_lang_out_begin(uint8_t slot, uint16_t length) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    if (!slot_valid(slot)) return ULANG_ERR_STATE;
    if (length != 0u && (length < UOUT_MIN_BYTES || length > UOUT_MAX_BYTES)) return ULANG_ERR_OUTPUT;
    if (s_out_upload != 0xFF && s_out_upload != slot) mark_copy(OUT_SECTOR(s_out_upload));   // never committed
    out_erase(slot);
    if (length == 0u) return ULANG_OK;
    s_out_upload = slot;
    s_out_len    = length;
    s_out_next   = 0;
    s_out_last   = 0xFFFF;
    return ULANG_OK;
}

uint8_t user_lang_out_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (s_out_upload != slot) return ULANG_ERR_STATE;
    // A host that lost the reply sends the same chunk again: it is already taken.
    if (n != 0u && offset == s_out_last && offset + n == s_out_next) return ULANG_OK;
    if (offset != s_out_next || n == 0u || offset + n > s_out_len) return ULANG_ERR_OFFSET;
    if (flash_busy()) return ULANG_ERR_BUSY;
    flash_program_range(OUT_SECTOR(slot), UOUT_SECTION_OFFSET + offset, bytes, n);
    s_out_last = offset;
    s_out_next = (uint16_t)(offset + n);
    return ULANG_OK;
}

uint8_t user_lang_out_commit(uint8_t slot, uint32_t crc) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    // A repeated commit (the host lost the reply) finds the outputs stored with this CRC.
    if (s_out_upload != slot) return out_active(slot) && out_hdr(slot)->section_crc == crc ? ULANG_OK : ULANG_ERR_STATE;
    if (flash_busy()) return ULANG_ERR_BUSY;
    uint8_t status = ULANG_OK;
    if (s_out_next != s_out_len) {
        status = ULANG_ERR_OFFSET;
    } else if (uout_u32(out_section(slot) + s_out_len - 4u) != crc) {
        status = ULANG_ERR_CRC;
    } else if (!out_section_valid(slot, s_out_len)) {
        status = ULANG_ERR_OUTPUT;
    }
    s_out_upload = 0xFF;
    if (status != ULANG_OK) {
        out_erase(slot);
        return status;
    }
    uout_header_t h = {.magic = UOUT_MAGIC, .version = UOUT_VERSION, .length = s_out_len,
                       .legends_crc = hdr(slot)->cells_crc, .section_crc = crc};
    h.header_crc = out_header_crc(&h);
    flash_program_bytes(OUT_SECTOR(slot), 0, (const uint8_t*)&h, sizeof(h));
    load_out(slot);
    mark_copy(OUT_SECTOR(slot));
    return out_active(slot) ? ULANG_OK : ULANG_ERR_FLASH;
}

uint16_t user_lang_out_info(uint8_t slot, uint32_t* crc) {
    if (slot >= ULANG_SLOTS || !out_active(slot)) return 0;
    *crc = out_hdr(slot)->section_crc;
    return out_hdr(slot)->length;
}

bool user_lang_out_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n) {
    if (slot >= ULANG_SLOTS || !out_active(slot) || offset + n > out_hdr(slot)->length) return false;
    memcpy(out, out_section(slot) + offset, n);
    return true;
}

void user_lang_selected(void) {
    s_up_was_lang = LANG_NONE;       // a choice made during an upload is kept after it
}

// ---- Boot and housekeeping ------------------------------------------------------------

void user_lang_init(void) {
    for (uint8_t s = 0; s < SECTORS; s++) sector_load(s);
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
