// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Runtime combos and tap dance (HID cmd 48, protocol v33). The record format and
// the tap-dance decision are in base/combo_store.h; this file holds the flash
// sectors, the RAM tables QMK's engines read, and the copy to the other half.
//
// Compiled into every build except the DOOM monolith (POLYKYBD_DOOM without the
// pack flavour, rules.mk): the monolith is a developer build with ~3.3 KB of RAM
// left, and the release workflow still has to link it.
//
// RAM: QMK's combo and tap-dance engines read their tables through the weak hooks
// combo_count()/combo_get() and tap_dance_count()/tap_dance_get(), and both keep
// state inside the entries, so each entry is a full QMK struct in RAM. Measured on
// split72 against the same build without it: 1.26 KB for 16 + 16 entries with both
// engines (engines ~216 B, the stored records 336 B, combo_t + key lists 352 B,
// tap_dance_action_t 320 B, per-dance state 64 B). The shipped pack flavour had
// 8132 B free before and 6876 B after (local gcc; CI's shows ~450 B less).
//
// ⚠️ If RAM gets tight, about 800 B of this can go, at the cost of more code paths:
//   - read the records from the memory-mapped flash sector (XIP) instead of the
//     s_store copy (-336 B); a set then has to write the sector every time, or
//     keep only the slots being edited in RAM until the commit;
//   - point combo_t.keys into that sector instead of s_combo_keys (-160 B); a
//     4-key combo then needs a 0 after its keys, i.e. a format with a terminator;
//   - share ONE tap_dance_action_t across all dances and pick the record by index
//     in the callbacks (-300 B). This relies on QMK never holding two action
//     pointers at once, which is not a documented contract -- check
//     process_tap_dance.c after every upstream merge if this is done.
// The sector is only rewritten from the main loop, the same loop the combo and
// tap-dance engines run in, so pointers into XIP never see a half-written sector.

#include "poly_combos.h"

#include "quantum.h"
#include "base/combo_store.h"
#include "poly_keymap_internal.h"   // kcl_old_lang_index(), kcl_for_lang()
#include "lib/drivers/fw_staging.h"     // FW_COMBO_STORE_OFFSET
#include "polymod_core1_owner.h"    // core1_hold()/core1_release() around the write
#include "lib/drivers/crash_record.h"   // CRASH_PHASE_FLASH breadcrumb
#include "polymod_crc32.h"
#include "lib/split_link/bridge_helper.h"       // send_to_bridge()
#include "lib/split_link/split_sync.h"          // dynamic_keymap_sync_t, POLY_KEYMAP_OP_COMBO_*
#include "transactions.h"        // USER_SYNC_DYNAMIC_KEYMAP_DATA
#include "split_util.h"          // is_transport_connected()

#include "hardware/flash.h"
#include "hardware/sync.h"

#include <stddef.h>
#include <string.h>

// ---- RAM tables ---------------------------------------------------------------

// The records as stored (all slots, empty ones included) -- what cmd 48 reads back.
static poly_combo_store_t s_store;

// What QMK's combo engine reads: the active combos only, compacted. A combo with an
// empty key list would confuse the engine's key counting, so empty slots are left
// out rather than passed as zero-key combos.
static uint16_t s_combo_keys[POLY_COMBO_SLOTS][POLY_COMBO_MAX_KEYS + 1];   // + COMBO_END
static combo_t  s_combos[POLY_COMBO_SLOTS];
static uint8_t  s_combo_count = 0;

// Tap dance: one QMK action per slot, its record in s_store, and the keycode a held
// dance pressed, so on_reset releases exactly that one.
typedef struct {
    uint8_t  index;
    uint16_t held_kc;
} poly_td_state_t;

static tap_dance_action_t s_td_actions[POLY_TAP_DANCE_SLOTS];
static poly_td_state_t    s_td_state[POLY_TAP_DANCE_SLOTS];

// ---- QMK hooks (weak in quantum/keymap_introspection.c) -------------------------

uint16_t combo_count(void) {
    return s_combo_count;
}

combo_t *combo_get(uint16_t combo_idx) {
    return combo_idx < s_combo_count ? &s_combos[combo_idx] : NULL;
}

uint16_t tap_dance_count(void) {
    return POLY_TAP_DANCE_SLOTS;
}

tap_dance_action_t *tap_dance_get(uint16_t tap_dance_idx) {
    return tap_dance_idx < POLY_TAP_DANCE_SLOTS ? &s_td_actions[tap_dance_idx] : NULL;
}

// The per-dance term, or 0 to use the global tapping term (poly_keymap.c).
uint16_t poly_tap_dance_term(uint16_t keycode) {
    if (!IS_QK_TAP_DANCE(keycode)) return 0;
    const uint8_t i = (uint8_t)(keycode - QK_TAP_DANCE);
    return i < POLY_TAP_DANCE_SLOTS ? s_store.tap_dances[i].term_ms : 0;
}

// ---- Tap dance: one generic handler for every slot ------------------------------

static void td_key_down(uint16_t kc) {
    if (kc >= POLY_TD_KC_MO_MIN && kc <= POLY_TD_KC_MO_MAX) {
        layer_on(QK_MOMENTARY_GET_LAYER(kc));
    } else if (kc >= POLY_TD_KC_TO_MIN && kc <= POLY_TD_KC_TO_MAX) {
        layer_move(QK_TO_GET_LAYER(kc));
    } else if (kc >= POLY_TD_KC_TG_MIN && kc <= POLY_TD_KC_TG_MAX) {
        layer_invert(QK_TOGGLE_LAYER_GET_LAYER(kc));
    } else if (kc != 0 && kc <= POLY_TD_KC_BASIC_MAX) {
        register_code16(kc);
    }
}

static void td_key_up(uint16_t kc) {
    if (kc >= POLY_TD_KC_MO_MIN && kc <= POLY_TD_KC_MO_MAX) {
        layer_off(QK_MOMENTARY_GET_LAYER(kc));
    } else if (kc != 0 && kc <= POLY_TD_KC_BASIC_MAX) {
        unregister_code16(kc);
    }
    // TO and TG act on the press only.
}

static void td_finished(tap_dance_state_t *state, void *user_data) {
    poly_td_state_t *st = (poly_td_state_t *)user_data;
    const poly_td_plan_t plan = poly_td_plan(&s_store.tap_dances[st->index], state->count,
                                             state->pressed && !state->interrupted);
    for (uint8_t i = 0; i < plan.taps; i++) {
        td_key_down(plan.tap_kc);
        td_key_up(plan.tap_kc);
    }
    st->held_kc = plan.hold_kc;
    td_key_down(plan.hold_kc);
}

static void td_reset(tap_dance_state_t *state, void *user_data) {
    poly_td_state_t *st = (poly_td_state_t *)user_data;
    td_key_up(st->held_kc);
    st->held_kc = 0;
}

// ---- Building the engine tables from s_store -------------------------------------

static bool s_rebuild_pending = false;

// True while QMK holds a combo's result: its combo_t is what releases the result
// when the trigger keys come up, so it must not be replaced until then.
static bool any_combo_active(void) {
    for (uint8_t i = 0; i < s_combo_count; i++) {
        if (s_combos[i].active) return true;
    }
    return false;
}

static void rebuild_tables_now(void);

// A record change rebuilds the tables at once, or, while a combo result is held,
// at the first housekeeping pass after it is released (poly_combos_drain_pending).
static void rebuild_tables(void) {
    if (any_combo_active()) {
        s_rebuild_pending = true;
        return;
    }
    s_rebuild_pending = false;
    rebuild_tables_now();
}

static void rebuild_tables_now(void) {
    // The combo engine buffers pressed keys and keeps per-combo state; drop both
    // before the table under it changes. combo_disable() clears the buffers.
    const bool was_enabled = is_combo_enabled();
    if (was_enabled) combo_disable();

    s_combo_count = 0;
    for (uint8_t i = 0; i < POLY_COMBO_SLOTS; i++) {
        const poly_combo_rec_t *r = &s_store.combos[i];
        if (!poly_combo_rec_active(r)) continue;
        uint16_t *keys = s_combo_keys[s_combo_count];
        const uint8_t n = poly_combo_key_count(r);
        for (uint8_t k = 0; k < n; k++) keys[k] = r->keys[k];
        keys[n] = COMBO_END;
        memset(&s_combos[s_combo_count], 0, sizeof(combo_t));
        s_combos[s_combo_count].keys    = keys;
        s_combos[s_combo_count].keycode = r->result;
        s_combo_count++;
    }
    if (was_enabled) combo_enable();

    for (uint8_t i = 0; i < POLY_TAP_DANCE_SLOTS; i++) {
        s_td_state[i].index = i;
        // held_kc is kept: a dance that is held right now still releases its key.
        s_td_actions[i].fn.on_each_tap       = NULL;
        s_td_actions[i].fn.on_dance_finished = td_finished;
        s_td_actions[i].fn.on_reset          = td_reset;
        s_td_actions[i].fn.on_each_release   = NULL;
        s_td_actions[i].user_data            = &s_td_state[i];
    }
}

// ---- The flash sector ------------------------------------------------------------

// The records alone: equal on both halves when they hold the same combos and tap
// dances (their seq differs), so this is what POLY_KEYMAP_OP_COMBO_CHECK compares.
static uint32_t records_crc(const poly_combo_store_t *st) {
    return crc32_1byte(&st->combos, (uint16_t)(sizeof(*st) - offsetof(poly_combo_store_t, combos)), 0);
}

// The stored image's CRC: the records, then seq. seq has to be covered too: an
// interrupted erase sets bits to 1, and an old image whose seq rose that way while
// its records survived would otherwise be loaded as the newest.
static uint32_t store_crc(const poly_combo_store_t *st) {
    return crc32_1byte(&st->seq, sizeof(st->seq), records_crc(st));
}

static bool store_valid(const poly_combo_store_t *st) {
    if (st->magic != POLY_COMBO_STORE_MAGIC || st->version != POLY_COMBO_STORE_VERSION
        || st->combo_slots != POLY_COMBO_SLOTS || st->tap_dance_slots != POLY_TAP_DANCE_SLOTS
        || st->crc != store_crc(st)) {
        return false;
    }
    for (uint8_t i = 0; i < POLY_COMBO_SLOTS; i++) {
        if (!poly_combo_rec_valid(&st->combos[i])) return false;
    }
    for (uint8_t i = 0; i < POLY_TAP_DANCE_SLOTS; i++) {
        if (!poly_td_rec_valid(&st->tap_dances[i])) return false;
    }
    return true;
}

// Two sectors of eight 512 B slots each, one image of the store per slot. A commit
// appends to the next erased slot of the sector that holds the newest image, so it
// only programs. When that sector is full, the commit erases the OTHER sector and
// writes its slot 0. The newest valid image is therefore never in the sector being
// erased or programmed, and power lost at any point of a commit leaves the previous
// records in force. Boot loads the valid image with the highest `seq`. An erase
// happens once every STORE_SLOTS_PER_SECTOR commits, so each sector is erased once
// every 16 commits.
#define STORE_SECTORS          POLY_COMBO_STORE_SECTORS
#define STORE_SLOT_BYTES       512u
#define STORE_SLOTS_PER_SECTOR POLY_COMBO_STORE_SLOTS
_Static_assert(STORE_SLOTS_PER_SECTOR * STORE_SLOT_BYTES == FLASH_SECTOR_SIZE, "eight slots fill a sector");
_Static_assert(sizeof(poly_combo_store_t) <= STORE_SLOT_BYTES, "a store image fits its slot");
_Static_assert(STORE_SLOT_BYTES % FLASH_PAGE_SIZE == 0, "a slot is whole flash pages");
_Static_assert(STORE_SECTORS * FLASH_SECTOR_SIZE == FW_COMBO_STORE_BYTES, "the store is two sectors");

static uint32_t sector_offset(uint32_t sector) {
    return FW_COMBO_STORE_OFFSET + sector * FLASH_SECTOR_SIZE;
}

static const poly_combo_store_t *store_slot(uint32_t sector, uint32_t slot) {
    return (const poly_combo_store_t *)(XIP_BASE + sector_offset(sector) + slot * STORE_SLOT_BYTES);
}

// The newest valid image: its sector, or STORE_SECTORS when there is none.
static uint32_t newest_image(const poly_combo_store_t **out) {
    uint32_t sector = STORE_SECTORS;
    *out = NULL;
    for (uint32_t sec = 0; sec < STORE_SECTORS; sec++) {
        for (uint32_t i = 0; i < STORE_SLOTS_PER_SECTOR; i++) {
            const poly_combo_store_t *img = store_slot(sec, i);
            if (store_valid(img) && (*out == NULL || img->seq >= (*out)->seq)) {
                *out   = img;
                sector = sec;
            }
        }
    }
    return sector;
}

// The CRC of the records this half has in flash (of an empty store when it has
// none). The master compares it with its own to see whether the other half has
// stored the same records (POLY_KEYMAP_OP_COMBO_CHECK).
static uint32_t s_flashed_crc;

static void load_from_flash(void) {
    const poly_combo_store_t *found;
    newest_image(&found);
    if (found != NULL) {
        memcpy(&s_store, found, sizeof(s_store));
    } else {
        // Erased (0xFF), an older format or only torn writes: no entries.
        memset(&s_store, 0, sizeof(s_store));
    }
    s_flashed_crc = records_crc(&s_store);
}

// Same shape as hand_stamp.c's stamp_flash(): core1 runs from XIP (Eden, RLE
// decode), so it is held for the erase and the programs.
static bool slot_erased(uint32_t sector, uint32_t slot) {
    const uint32_t *w = (const uint32_t *)store_slot(sector, slot);
    for (uint32_t i = 0; i < STORE_SLOT_BYTES / sizeof(uint32_t); i++) {
        if (w[i] != 0xFFFFFFFFu) return false;
    }
    return true;
}

// Picks the slot for the next image (poly_combo_pick_slot(), base/combo_store.h) and
// programs it. A slot counts as clean only when all of it is erased: a write cut off
// by power loss can leave its first word erased and other bytes programmed, and NOR
// flash cannot program those back.
// `tried` marks the slots this commit has already programmed: a write that did not
// take can leave a slot fully erased, and it must not be picked again.
static void program_next_slot(uint32_t newest_sector, const bool tried[STORE_SECTORS][STORE_SLOTS_PER_SECTOR],
                              uint32_t *out_sector, uint32_t *out_slot) {
    bool clean[STORE_SECTORS][STORE_SLOTS_PER_SECTOR];
    for (uint32_t sec = 0; sec < STORE_SECTORS; sec++) {
        for (uint32_t i = 0; i < STORE_SLOTS_PER_SECTOR; i++) clean[sec][i] = slot_erased(sec, i);
    }
    const poly_combo_slot_pick_t pick = poly_combo_pick_slot(clean, tried, (uint8_t)newest_sector);
    const uint32_t sector = pick.sector;
    const uint32_t slot   = pick.slot;
    const bool     erase  = pick.erase;
    const uint32_t base = sector_offset(sector) + slot * STORE_SLOT_BYTES;

    // flash_range_program() takes whole 256-byte pages from RAM. On the stack, as in
    // hand_stamp.c: this runs from the main loop only.
    uint8_t page[FLASH_PAGE_SIZE];
    const uint32_t pages = (sizeof(s_store) + FLASH_PAGE_SIZE - 1u) / FLASH_PAGE_SIZE;

    uint32_t tag = crash_phase_enter(CRASH_PHASE_FLASH, erase ? 2 : 1);
    core1_hold();
    uint32_t irq = save_and_disable_interrupts();
    if (erase) flash_range_erase(sector_offset(sector), FLASH_SECTOR_SIZE);
    for (uint32_t p = 0; p < pages; p++) {
        const uint32_t off = p * FLASH_PAGE_SIZE;
        const uint32_t n   = (sizeof(s_store) - off) < FLASH_PAGE_SIZE ? (sizeof(s_store) - off) : FLASH_PAGE_SIZE;
        memset(page, 0xFF, sizeof(page));
        memcpy(page, (const uint8_t *)&s_store + off, n);
        flash_range_program(base + off, page, FLASH_PAGE_SIZE);
    }
    restore_interrupts(irq);
    core1_release();
    crash_phase_leave(tag);
    *out_sector = sector;
    *out_slot   = slot;
}

// Writes s_store as a new image and reads it back. false when no attempt produced a
// valid copy; this half then keeps its previous image and s_flashed_crc.
#define STORE_WRITE_TRIES 3u

static bool write_to_flash(void) {
    const poly_combo_store_t *newest;
    const uint32_t newest_sector = newest_image(&newest);

    s_store.magic           = POLY_COMBO_STORE_MAGIC;
    s_store.version         = POLY_COMBO_STORE_VERSION;
    s_store.combo_slots     = POLY_COMBO_SLOTS;
    s_store.tap_dance_slots = POLY_TAP_DANCE_SLOTS;
    s_store.flags           = POLY_COMBO_STORE_FLAG_LANG_A000;
    s_store.seq             = newest != NULL ? newest->seq + 1u : 1u;
    s_store.crc             = store_crc(&s_store);

    bool tried[STORE_SECTORS][STORE_SLOTS_PER_SECTOR];
    memset(tried, 0, sizeof(tried));
    for (uint8_t attempt = 0; attempt < STORE_WRITE_TRIES; attempt++) {
        uint32_t sector, slot;
        // A failed slot is skipped by the next attempt, even if it still reads erased.
        program_next_slot(newest_sector, (const bool (*)[STORE_SLOTS_PER_SECTOR])tried, &sector, &slot);
        tried[sector][slot] = true;
        const poly_combo_store_t *img = store_slot(sector, slot);
        if (store_valid(img) && img->seq == s_store.seq && img->crc == s_store.crc) {
            s_flashed_crc = records_crc(&s_store);
            return true;
        }
        uprintf("Combos: the flash image did not read back (sector %lu slot %lu).\n",
                (unsigned long)sector, (unsigned long)slot);
    }
    return false;
}

// ---- Public API (combo_store.h) --------------------------------------------------

static volatile bool s_commit_pending;
// The boot move of old language keycodes is in RAM but not yet in this half's flash.
// While it is, the flash image holds the old values, so the master does not send it to
// the other half (master_check). The write is tried again on later passes, at most
// MIGRATE_WRITE_TRIES times per boot; after that the sync stays off until a reboot.
static bool    s_migrate_pending;
static uint8_t s_migrate_tries;
#define MIGRATE_WRITE_TRIES 3u

// Protocol 47 moved the language keycodes to KCL_ENUS + n. A combo stored by older
// firmware can name an old one as a trigger or as its result: rewrite those in RAM and
// write the store back from the main loop (poly_combos_drain_pending). Only a store
// without POLY_COMBO_STORE_FLAG_LANG_A000 (written by older firmware) is moved; every
// write sets the flag, so a later keycode in the freed ranges is never rewritten. Each
// half rewrites its own copy by the same rule, so their record CRCs still agree.
static bool migrate_old_lang_keycodes(void) {
    bool changed = false;
    for (uint8_t i = 0; i < POLY_COMBO_SLOTS; i++) {
        poly_combo_rec_t *r = &s_store.combos[i];
        for (uint8_t k = 0; k < POLY_COMBO_MAX_KEYS; k++) {
            const int16_t li = kcl_old_lang_index(r->keys[k]);
            if (li >= 0) { r->keys[k] = kcl_for_lang((poly_lang_t)li); changed = true; }
        }
        const int16_t li = kcl_old_lang_index(r->result);
        if (li >= 0) { r->result = kcl_for_lang((poly_lang_t)li); changed = true; }
    }
    return changed;
}

void poly_combos_init(void) {
    load_from_flash();
    if (!(s_store.flags & POLY_COMBO_STORE_FLAG_LANG_A000) && migrate_old_lang_keycodes()) {
        uprintf("Combos: moved old language keycodes, writing the store\n");
        s_commit_pending  = true;
        s_migrate_pending = true;
    }
    rebuild_tables();
}

bool poly_combo_record_get(uint8_t kind, uint8_t index, uint8_t out[POLY_COMBO_REC_BYTES]) {
    if (kind == POLY_COMBO_KIND_COMBO && index < POLY_COMBO_SLOTS) {
        poly_combo_words_put(out, (const uint16_t *)&s_store.combos[index]);
        return true;
    }
    if (kind == POLY_COMBO_KIND_TAP_DANCE && index < POLY_TAP_DANCE_SLOTS) {
        poly_combo_words_put(out, (const uint16_t *)&s_store.tap_dances[index]);
        return true;
    }
    return false;
}

bool poly_combo_record_set(uint8_t kind, uint8_t index, const uint8_t in[POLY_COMBO_REC_BYTES]) {
    uint16_t w[POLY_COMBO_REC_WORDS];
    poly_combo_words_get(in, w);
    if (kind == POLY_COMBO_KIND_COMBO && index < POLY_COMBO_SLOTS) {
        poly_combo_rec_t r;
        memcpy(&r, w, sizeof(r));
        if (!poly_combo_rec_valid(&r)) return false;
        s_store.combos[index] = r;
    } else if (kind == POLY_COMBO_KIND_TAP_DANCE && index < POLY_TAP_DANCE_SLOTS) {
        poly_tap_dance_rec_t r;
        memcpy(&r, w, sizeof(r));
        if (!poly_td_rec_valid(&r)) return false;
        s_store.tap_dances[index] = r;
    } else {
        return false;
    }
    rebuild_tables();
    return true;
}

// Sends every record of `src`, then the commit, to the slave. `src` NULL sends an
// empty store. Returns false when the link dropped a message or the slave refused
// one; the slave then keeps its previous flash.
static bool bridge_all(const poly_combo_store_t *src) {
    static const poly_combo_store_t s_empty;   // zero-initialised: every slot empty
    if (src == NULL) src = &s_empty;
    dynamic_keymap_sync_t msg;
    for (uint8_t kind = 0; kind < 2; kind++) {
        const uint8_t slots = kind == POLY_COMBO_KIND_COMBO ? POLY_COMBO_SLOTS : POLY_TAP_DANCE_SLOTS;
        for (uint8_t i = 0; i < slots; i++) {
            memset(&msg, 0, sizeof(msg));
            msg.commands[0] = POLY_KEYMAP_OP_COMBO_REC;
            msg.commands[1] = kind;
            msg.commands[2] = i;
            const uint16_t *w = kind == POLY_COMBO_KIND_COMBO ? (const uint16_t *)&src->combos[i]
                                                              : (const uint16_t *)&src->tap_dances[i];
            poly_combo_words_put(&msg.commands[3], w);
            const uint8_t payload = (uint8_t)(sizeof(uint32_t) + 3 + POLY_COMBO_REC_BYTES);
            if (!sync_succeeded(send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, payload, 3))) {
                return false;
            }
        }
    }
    memset(&msg, 0, sizeof(msg));
    msg.commands[0] = POLY_KEYMAP_OP_COMBO_COMMIT;
    return sync_succeeded(send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, sizeof(uint32_t) + 1, 3));
}

// Asks the other half whether its flash holds the records this half has in flash.
// One attempt: the callers retry on their own schedule.
static uint8_t send_check(void) {
    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.commands[0] = POLY_KEYMAP_OP_COMBO_CHECK;
    msg.commands[1] = (uint8_t)(s_flashed_crc & 0xFFu);
    msg.commands[2] = (uint8_t)((s_flashed_crc >> 8) & 0xFFu);
    msg.commands[3] = (uint8_t)((s_flashed_crc >> 16) & 0xFFu);
    msg.commands[4] = (uint8_t)(s_flashed_crc >> 24);
    return send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg, sizeof(uint32_t) + 1 + sizeof(uint32_t), 1);
}

// After a commit the other half writes its flash at its next housekeeping pass. The
// commit reports success only once its flash matches, so "the other half took it"
// means written, not received. Up to ~150 ms; a sector erase takes ~45 ms.
#define COMBO_VERIFY_TRIES   10u
#define COMBO_VERIFY_WAIT_MS 15u

uint8_t poly_combos_commit(void) {
    // Nothing goes to the other half unless this half stored it: the other half
    // must never hold records this half's flash does not.
    if (!write_to_flash()) return 0;
    if (!bridge_all(&s_store)) return POLY_COMBOS_STORED_HERE;   // s_store is what was just written
    for (uint8_t i = 0; i < COMBO_VERIFY_TRIES; i++) {
        wait_ms(COMBO_VERIFY_WAIT_MS);
        if (sync_succeeded(send_check())) return POLY_COMBOS_STORED_HERE | POLY_COMBOS_STORED_OTHER;
    }
    return POLY_COMBOS_STORED_HERE;
}

// ---- The master's periodic check ----------------------------------------------------
//
// The other half can miss a commit: a link that drops during the copy, a restart
// between the ACK and its flash write, a half swapped in from another keyboard. Every
// COMBO_CHECK_PERIOD_MS, and 3 s after boot, the master asks; a mismatch makes it send
// every record and the commit again. One 9-byte message per minute while they match.
#define COMBO_CHECK_FIRST_MS  3000u
#define COMBO_CHECK_PERIOD_MS 60000u
#define COMBO_CHECK_RETRY_MS  2000u

static uint32_t s_next_check = COMBO_CHECK_FIRST_MS;

static void master_check(void) {
    if (!is_keyboard_master() || !is_transport_connected()) return;
    if (timer_read32() - s_next_check > 0x80000000u) return;   // not yet due
    const uint8_t ack = send_check();
    if (sync_succeeded(ack)) {
        s_next_check = timer_read32() + COMBO_CHECK_PERIOD_MS;
        return;
    }
    if (ack == SYNC_NACK_REFUSED) {
        uprintf("Combos: the other half differs; sending them again.\n");
        // What this half has in FLASH, not s_store: RAM can hold a set the host has
        // not committed, and that must not reach the other half before the commit.
        const poly_combo_store_t *flashed;
        newest_image(&flashed);
        bridge_all(flashed);   // checked again at the next retry
    }
    s_next_check = timer_read32() + COMBO_CHECK_RETRY_MS;
}

// ---- The slave side ---------------------------------------------------------------
//
// ⚠️ The split handler runs on the slave's split-protocol thread, concurrently with
// its main loop. It validates each record and writes it into s_store (the slave
// never reads s_store while it is the slave: it processes no keys), and only flags
// the commit; the flash write happens in housekeeping (poly_combos_drain_pending()).
// There is no second copy of the store for the incoming records, to save its 336 B.
// A link that drops before the commit leaves this half's RAM records new and its
// flash old; the flash is what the next boot loads.

// Declared above poly_combos_init(); false until a commit or the boot migration.

// Refused (false) while the previous commit's flash write is still pending: the
// write takes s_store as it is then, and a record of the next transfer must not get
// into that copy. The master then reports that the other half did not take it.
bool poly_combos_slave_record(uint8_t kind, uint8_t index, const uint8_t rec[POLY_COMBO_REC_BYTES]) {
    if (s_commit_pending) return false;
    uint16_t w[POLY_COMBO_REC_WORDS];
    poly_combo_words_get(rec, w);
    if (kind == POLY_COMBO_KIND_COMBO && index < POLY_COMBO_SLOTS) {
        poly_combo_rec_t r;
        memcpy(&r, w, sizeof(r));
        if (!poly_combo_rec_valid(&r)) return false;
        s_store.combos[index] = r;
        return true;
    }
    if (kind == POLY_COMBO_KIND_TAP_DANCE && index < POLY_TAP_DANCE_SLOTS) {
        poly_tap_dance_rec_t r;
        memcpy(&r, w, sizeof(r));
        if (!poly_td_rec_valid(&r)) return false;
        s_store.tap_dances[index] = r;
        return true;
    }
    return false;
}

void poly_combos_slave_commit(void) {
    s_commit_pending = true;
}

// Split handler (slave): true when this half's flash holds the master's records. A
// pending write has not reached the flash yet, so it does not match.
bool poly_combos_slave_check(uint32_t master_crc) {
    return !s_commit_pending && master_crc == s_flashed_crc;
}

void poly_combos_drain_pending(void) {
    if (s_rebuild_pending) rebuild_tables();
    if (s_commit_pending) {
        rebuild_tables();
        const bool ok = write_to_flash();   // on failure s_flashed_crc stays old: the master's check sends again
        if (s_migrate_pending) {
            if (ok) {
                s_migrate_pending = false;
            } else if (++s_migrate_tries < MIGRATE_WRITE_TRIES) {
                return;   // keep the commit pending and try again on the next pass
            }
        }
        s_commit_pending = false;   // after the write, so no record lands in the copy
    }
    if (s_migrate_pending) return;   // the flash still holds old language keycodes
    master_check();
}
