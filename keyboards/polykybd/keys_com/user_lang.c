// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// User language slots (HID cmd 51, protocol v41). Format: base/user_lang_store.h.
// API and the language-number rules: user_lang.h.
//
// RAM: one 256 B page buffer (the master's upload and the other half's copy never
// run on the same half) and the three slot headers. The legends are read from the
// memory-mapped flash (XIP); a slot's `valid` flag is cleared before its sector is
// erased, so no lookup reads an erased or half-written sector.
//
// Writing: the master programs the sector while the host uploads (BEGIN erases,
// each full page is programmed as its chunks arrive, COMMIT programs the header
// page last). The other half gets the same bytes from the master's housekeeping,
// one bridge message at a time, and does its flash work in its own housekeeping:
// the split handler only stores the message (docs: never flash work there).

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
#include "transactions.h"                      // USER_SYNC_DYNAMIC_KEYMAP_DATA
#include "split_util.h"                        // is_transport_connected()
#include "hardware/flash.h"
#include "hardware/sync.h"
#include <stddef.h>
#include <string.h>

_Static_assert(FW_USER_LANG_SLOTS == ULANG_SLOTS, "fw_staging.h and user_lang_store.h agree on the slot count");
_Static_assert(ULANG_KEYS == ALPHA + NUM + ADDITIONAL, "a slot has a legend cell for every key of a built-in language");
_Static_assert(ULANG_VARIANTS == 4 && VAR_SMALL == 0 && VAR_SHIFT == 1 && VAR_CAPS == 2 && VAR_ALTGR == 3,
               "a slot keeps the built-in variant order");
_Static_assert(ULANG_SECTOR_BYTES == FLASH_SECTOR_SIZE && ULANG_PAGE_BYTES == FLASH_PAGE_SIZE,
               "the format's sector and page sizes are the flash's");

// ---- The slots in RAM -----------------------------------------------------------

typedef struct {
    bool           valid;
    ulang_header_t hdr;
    uint32_t       code_text[6];   // U"xx-YY"
    uint8_t        flag_lang;      // the built-in whose flag it shows, 0xFF none
} slot_state_t;

static slot_state_t s_slot[ULANG_SLOTS];

static uint32_t sector_offset(uint8_t slot) {
    return FW_USER_LANG_OFFSET + (uint32_t)slot * FLASH_SECTOR_SIZE;
}

static const uint8_t* sector_xip(uint8_t slot) {
    return (const uint8_t*)(XIP_BASE + sector_offset(slot));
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

// The built-in language with this "xxYY" code, else 0xFF.
static uint8_t builtin_with_code(uint32_t code) {
    for (uint8_t i = 0; i < NUM_LANG; i++) {
        if (decode_lang(i) == code) return i;
    }
    return 0xFF;
}

// A slot with a new code shows the flag of a built-in from the same country, if any.
static uint8_t flag_for(const ulang_header_t* h) {
    if (h->base_lang != ULANG_NO_BASE) return h->base_lang;
    for (uint8_t i = 0; i < NUM_LANG; i++) {
        const uint32_t c = decode_lang(i);
        if ((char)((c >> 8) & 0xFFu) == h->code[2] && (char)(c & 0xFFu) == h->code[3]) return i;
    }
    return 0xFF;
}

// Validates the slot's sector and loads its header into RAM.
static void load_slot(uint8_t slot) {
    slot_state_t* st = &s_slot[slot];
    st->valid = false;
    ulang_header_t h;
    memcpy(&h, sector_xip(slot), sizeof(h));
    if (!ulang_header_fields_ok(&h, slot) || h.header_crc != header_crc(&h)) return;
    if (h.cells_crc != cells_crc(slot) || !ulang_cells_ok(cells_xip(slot))) return;
    if (h.base_lang != ULANG_NO_BASE && h.base_lang >= NUM_LANG) return;
    st->hdr          = h;
    st->code_text[0] = (uint8_t)h.code[0];
    st->code_text[1] = (uint8_t)h.code[1];
    st->code_text[2] = '-';
    st->code_text[3] = (uint8_t)h.code[2];
    st->code_text[4] = (uint8_t)h.code[3];
    st->code_text[5] = 0;
    st->flag_lang    = flag_for(&h);
    st->valid        = true;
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

static void flash_program_page(uint8_t slot, uint32_t page, const uint8_t buf[FLASH_PAGE_SIZE]) {
    uint32_t tag = crash_phase_enter(CRASH_PHASE_FLASH, 4);
    core1_hold();
    uint32_t irq = save_and_disable_interrupts();
    flash_range_program(sector_offset(slot) + page * FLASH_PAGE_SIZE, buf, FLASH_PAGE_SIZE);
    restore_interrupts(irq);
    core1_release();
    crash_phase_leave(tag);
}

// The one page buffer: the master's upload, or the other half's incoming copy.
static uint8_t s_page[FLASH_PAGE_SIZE];

// ---- Language-number queries ----------------------------------------------------------

static const slot_state_t* filled(uint8_t lang) {
    if (!user_lang_is_slot(lang)) return NULL;
    const slot_state_t* st = &s_slot[lang - USER_LANG_FIRST];
    return st->valid ? st : NULL;
}

bool user_lang_filled(uint8_t lang) {
    return filled(lang) != NULL;
}

uint8_t user_lang_override_of(uint8_t builtin) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (s_slot[s].valid && s_slot[s].hdr.base_lang == builtin) return (uint8_t)(USER_LANG_FIRST + s);
    }
    return 0xFF;
}

uint8_t user_lang_base(uint8_t lang) {
    const slot_state_t* st = filled(lang);
    return st != NULL ? st->hdr.base_lang : 0xFF;
}

uint8_t user_lang_flag_lang(uint8_t lang) {
    const slot_state_t* st = filled(lang);
    return st != NULL ? st->flag_lang : 0xFF;
}

const uint32_t* user_lang_cell(uint8_t lang, uint8_t index, uint8_t variant) {
    const slot_state_t* st = filled(lang);
    if (st == NULL || index >= ULANG_KEYS || variant >= ULANG_VARIANTS) return NULL;
    const uint8_t   slot = (uint8_t)(lang - USER_LANG_FIRST);
    const uint32_t* cell = cells_xip(slot) + ((uint32_t)index * ULANG_VARIANTS + variant) * ULANG_CELL_WORDS;
    return cell[0] != 0u ? cell : NULL;
}

const uint32_t* user_lang_code_text(uint8_t lang) {
    const slot_state_t* st = filled(lang);
    return st != NULL ? st->code_text : U"";
}

bool user_lang_code(uint8_t lang, char out[4]) {
    const slot_state_t* st = filled(lang);
    if (st == NULL) return false;
    memcpy(out, st->hdr.code, 4);
    return true;
}

uint8_t user_lang_find_code(uint32_t code) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (s_slot[s].valid && ulang_code_u32(s_slot[s].hdr.code) == code) return (uint8_t)(USER_LANG_FIRST + s);
    }
    return 0xFF;
}

uint8_t user_lang_list_pairs(uint8_t out[ULANG_SLOTS * 2]) {
    uint8_t n = 0;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (!s_slot[s].valid || s_slot[s].hdr.base_lang != ULANG_NO_BASE) continue;
        out[n * 2]     = s_slot[s].hdr.iso_lang;
        out[n * 2 + 1] = s_slot[s].hdr.iso_country;
        n++;
    }
    return n;
}

// ---- The master's copy to the other half ------------------------------------------------
//
// One slot at a time. Messages (POLY_KEYMAP_OP_ULANG_*, split_sync.h):
//   BEGIN slot          the other half erases its sector (or CLEAR: erases and stops)
//   DATA  slot off n …  COPY_CHUNK bytes of the image, legend pages first, header last
//   CHECK slot crc      ACK when its slot's header CRC is `crc` (0: the slot is empty)
// A refused message (the other half still writing flash) is sent again on the next
// pass. After the last DATA the master sends CHECK until it is ACKed, and starts
// over when the other half reports a different slot.

#define COPY_CHUNK         32u
#define COPY_PER_PASS      8u      // one page per housekeeping pass at most
#define CHECK_FIRST_MS     4000u
#define CHECK_PERIOD_MS    60000u
#define CHECK_RETRY_MS     2000u
#define CHECK_AFTER_TRIES  50u     // CHECK refusals after a copy before it starts over

_Static_assert(ULANG_PAGE_BYTES % COPY_CHUNK == 0, "a page is whole copy chunks");
_Static_assert(sizeof(uint32_t) + 5u + COPY_CHUNK <= sizeof(((dynamic_keymap_sync_t*)0)->commands) + sizeof(uint32_t),
               "a copy chunk fits one bridge message");

enum { COPY_IDLE, COPY_BEGIN, COPY_DATA, COPY_CHECK };

static uint8_t  s_copy_state  = COPY_IDLE;
static uint8_t  s_copy_slot   = 0;
static uint32_t s_copy_step   = 0;
static uint32_t s_copy_tries  = 0;
static bool     s_need_copy[ULANG_SLOTS];
static bool     s_other_ok[ULANG_SLOTS];       // the last CHECK of this slot matched
static uint32_t s_next_check  = CHECK_FIRST_MS;
static uint8_t  s_upload_slot = 0xFF;          // the slot the host is uploading, else 0xFF

static uint32_t flashed_crc(uint8_t slot) {
    return s_slot[slot].valid ? s_slot[slot].hdr.header_crc : 0u;
}

static uint8_t send_msg(uint8_t op, uint8_t slot, const uint8_t* extra, uint8_t extra_len) {
    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.commands[0] = op;
    msg.commands[1] = slot;
    if (extra_len) memcpy(&msg.commands[2], extra, extra_len);
    return send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, (uint8_t)(sizeof(uint32_t) + 2u + extra_len), 1);
}

static uint8_t send_check(uint8_t slot) {
    const uint32_t crc = flashed_crc(slot);
    const uint8_t  b[4] = {(uint8_t)crc, (uint8_t)(crc >> 8), (uint8_t)(crc >> 16), (uint8_t)(crc >> 24)};
    return send_msg(POLY_KEYMAP_OP_ULANG_CHECK, slot, b, sizeof(b));
}

static void copy_start(uint8_t slot) {
    s_copy_state = COPY_BEGIN;
    s_copy_slot  = slot;
    s_copy_step  = 0;
    s_copy_tries = 0;
    s_need_copy[slot] = false;
    s_other_ok[slot]  = false;
}

static void master_copy_pass(void) {
    if (s_copy_state == COPY_IDLE) {
        for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
            if (s_need_copy[s] && s != s_upload_slot) {
                copy_start(s);
                break;
            }
        }
        if (s_copy_state == COPY_IDLE) return;
    }
    const uint8_t slot = s_copy_slot;
    if (slot == s_upload_slot) {        // the host started writing it again
        s_copy_state      = COPY_IDLE;
        s_need_copy[slot] = true;
        return;
    }
    if (s_copy_state == COPY_BEGIN) {
        const uint8_t op = s_slot[slot].valid ? POLY_KEYMAP_OP_ULANG_BEGIN : POLY_KEYMAP_OP_ULANG_CLEAR;
        if (!sync_succeeded(send_msg(op, slot, NULL, 0))) return;
        s_copy_state = s_slot[slot].valid ? COPY_DATA : COPY_CHECK;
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
            if (!sync_succeeded(send_msg(POLY_KEYMAP_OP_ULANG_DATA, slot, b, (uint8_t)(3u + len)))) return;
            s_copy_step++;
        }
        return;
    }
    // COPY_CHECK: the other half writes its last page and loads the slot.
    if (sync_succeeded(send_check(slot))) {
        s_other_ok[slot] = true;
        s_copy_state     = COPY_IDLE;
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
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (s == s_upload_slot) continue;
        const uint8_t ack = send_check(s);
        if (sync_succeeded(ack)) {
            s_other_ok[s] = true;
        } else if (ack == SYNC_NACK_REFUSED) {
            s_other_ok[s]  = false;
            s_need_copy[s] = true;
        } else {
            s_next_check = timer_read32() + CHECK_RETRY_MS;   // the link dropped
            return;
        }
    }
    s_next_check = timer_read32() + CHECK_PERIOD_MS;
}

// ---- The other half --------------------------------------------------------------------
//
// The split handler checks a message and records what is to be done; the flash work
// is in user_lang_tick(). While work is pending, every further message is refused
// and the master sends it again on its next pass.

enum { RX_IDLE, RX_ERASE, RX_READY, RX_PROGRAM, RX_CLEAR };

static volatile uint8_t  s_rx_state = RX_IDLE;
static volatile uint8_t  s_rx_slot  = 0;
static volatile uint16_t s_rx_page  = 0;   // image page being filled
static volatile uint16_t s_rx_fill  = 0;   // bytes of it received

bool user_lang_slave_msg(uint8_t op, const uint8_t* p, uint8_t len) {
    if (len < 1u || p[0] >= ULANG_SLOTS) return false;
    const uint8_t slot = p[0];
    switch (op) {
        case POLY_KEYMAP_OP_ULANG_BEGIN:
        case POLY_KEYMAP_OP_ULANG_CLEAR:
            if (s_rx_state != RX_IDLE && s_rx_state != RX_READY) return false;
            s_slot[slot].valid = false;       // before its sector is erased
            s_rx_slot  = slot;
            s_rx_fill  = 0;
            s_rx_state = op == POLY_KEYMAP_OP_ULANG_BEGIN ? RX_ERASE : RX_CLEAR;
            return true;
        case POLY_KEYMAP_OP_ULANG_DATA: {
            if (len < 4u || s_rx_state != RX_READY || slot != s_rx_slot) return false;
            const uint16_t off = (uint16_t)((p[1] << 8) | p[2]);
            const uint8_t  n   = p[3];
            if (n == 0u || n > len - 4u || off + n > ULANG_IMAGE_PAGES * ULANG_PAGE_BYTES) return false;
            const uint16_t page = (uint16_t)(off / ULANG_PAGE_BYTES);
            const uint16_t in   = (uint16_t)(off % ULANG_PAGE_BYTES);
            if (s_rx_fill == 0u) s_rx_page = page;
            if (page != s_rx_page || in != s_rx_fill || in + n > ULANG_PAGE_BYTES) return false;
            memcpy(&s_page[in], &p[4], n);
            s_rx_fill = (uint16_t)(in + n);
            if (s_rx_fill == ULANG_PAGE_BYTES) s_rx_state = RX_PROGRAM;
            return true;
        }
        case POLY_KEYMAP_OP_ULANG_CHECK: {
            if (len < 5u || s_rx_state != RX_IDLE) return false;
            const uint32_t crc = (uint32_t)p[1] | ((uint32_t)p[2] << 8) | ((uint32_t)p[3] << 16) | ((uint32_t)p[4] << 24);
            return crc == flashed_crc(slot);
        }
        default:
            return false;
    }
}

static void slave_flash_work(void) {
    switch (s_rx_state) {
        case RX_ERASE:
            flash_erase_slot(s_rx_slot);
            s_rx_fill  = 0;
            s_rx_state = RX_READY;
            break;
        case RX_CLEAR:
            flash_erase_slot(s_rx_slot);
            load_slot(s_rx_slot);
            s_rx_state = RX_IDLE;
            request_disp_refresh();
            break;
        case RX_PROGRAM: {
            const uint16_t page = s_rx_page;
            flash_program_page(s_rx_slot, page, s_page);
            s_rx_fill = 0;
            if (page == 0u) {                 // the header page comes last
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

static ulang_header_t s_up_hdr;
static uint16_t       s_up_next;          // next legend byte expected
static uint16_t       s_up_last;          // offset of the last chunk taken
static uint8_t        s_up_was_lang;      // the language to return to after the commit, else 0xFF

static bool flash_busy(void) {
    return fw_staging_fw_up_active() || fw_staging_commit_pending() || fw_staging_reboot_pending();
}

// Leaves a slot that is about to change: the board shows `fallback` meanwhile.
static void leave_slot(uint8_t slot, uint8_t fallback) {
    poly_sync_t* ls = access_local_state();
    if (ls->lang == USER_LANG_FIRST + slot) {
        ls->lang = fallback;
        mark_settings_dirty();
    }
}

uint8_t user_lang_begin(uint8_t slot, uint8_t flags, const char code[4], uint8_t iso_lang, uint8_t iso_country) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    if ((flags & ~ULANG_FLAG_OVERRIDE) != 0u || !ulang_code_ok(code)) return ULANG_ERR_CODE;
    if (s_upload_slot != 0xFF && s_upload_slot != slot) {
        // An upload the host never committed: its sector has no header, so it reads
        // as empty, and the other half is told to clear it.
        s_need_copy[s_upload_slot] = true;
    }
    if (s_copy_state != COPY_IDLE && s_copy_slot == slot) s_copy_state = COPY_IDLE;   // the copy restarts after the commit
    const uint8_t lang  = (uint8_t)(USER_LANG_FIRST + slot);
    s_up_was_lang       = access_local_state()->lang == lang ? lang : 0xFF;
    const uint8_t base  = s_slot[slot].valid ? s_slot[slot].hdr.base_lang : ULANG_NO_BASE;
    s_slot[slot].valid  = false;      // before the erase
    leave_slot(slot, base != ULANG_NO_BASE ? base : 0);
    s_upload_slot = slot;
    memset(&s_up_hdr, 0, sizeof(s_up_hdr));
    s_up_hdr.magic       = ULANG_MAGIC;
    s_up_hdr.version     = ULANG_VERSION;
    s_up_hdr.slot        = slot;
    s_up_hdr.flags       = flags;
    memcpy(s_up_hdr.code, code, 4);
    s_up_hdr.iso_lang    = iso_lang;
    s_up_hdr.iso_country = iso_country;
    s_up_next            = 0;
    s_up_last            = 0xFFFF;
    memset(s_page, 0xFF, sizeof(s_page));
    flash_erase_slot(slot);
    request_disp_refresh();
    return ULANG_OK;
}

uint8_t user_lang_chunk(uint8_t slot, uint16_t offset, const uint8_t* bytes, uint8_t n) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (s_upload_slot != slot) return ULANG_ERR_STATE;
    // A host that lost the reply sends the same chunk again: it is already taken.
    if (n != 0u && offset == s_up_last && offset + n == s_up_next) return ULANG_OK;
    if (offset != s_up_next || n == 0u || offset + n > ULANG_CELLS_BYTES) return ULANG_ERR_OFFSET;
    for (uint8_t i = 0; i < n; i++) {
        const uint32_t img = ULANG_CELLS_OFFSET + (uint32_t)offset + i;
        s_page[img % ULANG_PAGE_BYTES] = bytes[i];
        if (img % ULANG_PAGE_BYTES == ULANG_PAGE_BYTES - 1u) {   // a page is complete
            flash_program_page(slot, img / ULANG_PAGE_BYTES, s_page);
            memset(s_page, 0xFF, sizeof(s_page));
        }
    }
    s_up_last = offset;
    s_up_next = (uint16_t)(offset + n);
    return ULANG_OK;
}

static uint8_t commit_checks(uint8_t slot, uint32_t crc) {
    if (s_up_next != ULANG_CELLS_BYTES) return ULANG_ERR_OFFSET;
    if (cells_crc(slot) != crc) return ULANG_ERR_CRC;
    if (!ulang_cells_ok(cells_xip(slot))) return ULANG_ERR_CELL;
    const uint32_t code    = ulang_code_u32(s_up_hdr.code);
    const uint8_t  builtin = builtin_with_code(code);
    if (s_up_hdr.flags & ULANG_FLAG_OVERRIDE) {
        if (builtin == 0xFF) return ULANG_ERR_NO_BASE;
    } else if (builtin != 0xFF) {
        return ULANG_ERR_TAKEN;
    }
    const uint8_t other = user_lang_find_code(code);   // this slot is not valid now, so `other` is another one
    if (other != 0xFF) return ULANG_ERR_TAKEN;
    s_up_hdr.base_lang = (s_up_hdr.flags & ULANG_FLAG_OVERRIDE) ? builtin : ULANG_NO_BASE;
    return ULANG_OK;
}

uint8_t user_lang_commit(uint8_t slot, uint32_t crc) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    // A repeated commit (the host lost the reply) finds the slot stored with this CRC.
    if (s_upload_slot != slot && s_slot[slot].valid && s_slot[slot].hdr.cells_crc == crc) return ULANG_OK;
    if (s_upload_slot != slot) return ULANG_ERR_STATE;
    if (flash_busy()) return ULANG_ERR_BUSY;
    // The last legend page is part-filled: program it before the checks read it.
    if ((ULANG_CELLS_OFFSET + s_up_next) % ULANG_PAGE_BYTES != 0u) {
        flash_program_page(slot, (ULANG_CELLS_OFFSET + s_up_next) / ULANG_PAGE_BYTES, s_page);
        memset(s_page, 0xFF, sizeof(s_page));
    }
    s_upload_slot = 0xFF;
    const uint8_t status = commit_checks(slot, crc);
    if (status != ULANG_OK) {
        flash_erase_slot(slot);           // leave no half-written legends behind
        s_need_copy[slot] = true;
        return status;
    }
    s_up_hdr.cells_crc  = crc;
    s_up_hdr.header_crc = header_crc(&s_up_hdr);
    memset(s_page, 0xFF, sizeof(s_page));
    memcpy(s_page, &s_up_hdr, sizeof(s_up_hdr));
    flash_program_page(slot, 0, s_page);
    load_slot(slot);
    s_need_copy[slot] = true;
    if (!s_slot[slot].valid) return ULANG_ERR_FLASH;
    if (s_up_was_lang != 0xFF) {
        access_local_state()->lang = s_up_was_lang;
        mark_settings_dirty();
    }
    request_disp_refresh();
    return ULANG_OK;
}

uint8_t user_lang_clear(uint8_t slot) {
    if (slot >= ULANG_SLOTS) return ULANG_ERR_SLOT;
    if (flash_busy()) return ULANG_ERR_BUSY;
    const uint8_t base = s_slot[slot].valid ? s_slot[slot].hdr.base_lang : ULANG_NO_BASE;
    s_slot[slot].valid = false;
    if (s_upload_slot == slot) s_upload_slot = 0xFF;
    if (s_copy_state != COPY_IDLE && s_copy_slot == slot) s_copy_state = COPY_IDLE;
    leave_slot(slot, base != ULANG_NO_BASE ? base : 0);
    flash_erase_slot(slot);
    s_need_copy[slot] = true;
    request_disp_refresh();
    return ULANG_OK;
}

bool user_lang_slot_info(uint8_t slot, ulang_header_t* out, bool* other_half) {
    if (slot >= ULANG_SLOTS) return false;
    *other_half = s_other_ok[slot] && !s_need_copy[slot] &&
                  !(s_copy_state != COPY_IDLE && s_copy_slot == slot);
    if (!s_slot[slot].valid) return false;
    *out = s_slot[slot].hdr;
    return true;
}

bool user_lang_read(uint8_t slot, uint16_t offset, uint8_t* out, uint8_t n) {
    if (slot >= ULANG_SLOTS || !s_slot[slot].valid || offset + n > ULANG_CELLS_BYTES) return false;
    memcpy(out, (const uint8_t*)cells_xip(slot) + offset, n);
    return true;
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
