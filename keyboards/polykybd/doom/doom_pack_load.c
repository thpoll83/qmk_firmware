// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// DoomPack loader, the firmware half of the executable-pack split
// (docs/design/doom-pack.md; only under POLYKYBD_DOOM_PACK). Validates the PlyX
// pack at FW_DOOMPACK_SLOT_OFF and dispatches every doom_shim_* call through its
// export table. Refusal is always safe: the stub table answers every call with a
// no-op, and doom_mode.c refuses the session.
#include QMK_KEYBOARD_H

#include "doom_mode.h"
#include "doom_arena.h" // doom_arena_at (the pool carve handed to the pack)
#include "doom_pack_abi.h"
#include "doom_pack_gate.h" // the unsigned/invalid x interactive/automatic decision

#include "lib/drivers/fw_staging.h"
#include "lib/split_link/bridge_helper.h"   // is_usb_host_side()
#include "lib/system/state.h"           // get_local_state() -> the synced doom_pack_auth
#include "polymod_crc32.h"

#include <string.h>

// FW-9: a 64-byte Ed25519 signature over (header || image) trails the image at
// slot + DOOM_PACK_HDR_SIZE + image_size. The header is signed too, or entry_off/
// ram_base could be re-targeted. Emitted by dev/tools/sign_doompack.py; release.yml
// signs the .plyx beside the .bin.
#define DOOM_PACK_SIG_SIZE 64u

// ── Stub table: every call safe before a pack is loaded ─────────────────────
static void     stub_void(void) {}
static void     stub_set_role(bool m) { (void)m; }
static bool     stub_false(void) { return false; }
static int      stub_int0(void) { return 0; }
static unsigned stub_uint0(void) { return 0; }
static int      stub_face_index(void) { return -1; }
static void     stub_compose_line(uint8_t *line, unsigned y) { (void)line; (void)y; }
static bool     stub_hud_stats(int *h, int *a, int *m) { (void)h; (void)a; (void)m; return false; }
static bool     stub_weapon_state(uint8_t *o, uint8_t *r) { (void)o; (void)r; return false; }
static bool     stub_glyph(uint8_t g, uint8_t *o, uint8_t *w, uint8_t *h) {
    (void)g; (void)o; (void)w; (void)h;
    return false;
}
static int  stub_menu_snapshot(uint16_t *i, int n, int *s) { (void)i; (void)n; (void)s; return 0; }
static bool stub_menu_key_tile(uint8_t vr, uint8_t vc, uint8_t *t, const uint8_t *l, bool a) {
    (void)vr; (void)vc; (void)t; (void)l; (void)a;
    return false;
}
static bool stub_face_oled(uint8_t *b, const uint8_t *l) { (void)b; (void)l; return false; }
static void stub_engine_main(void) {
    // Never launched (doom_engine_start refuses without a pack); spin rather than
    // return into a dead core1 stack.
    for (;;) {
        __asm volatile("wfe");
    }
}

static volatile uint8_t  s_stub_progress;
static volatile uint32_t s_stub_snd_fire, s_stub_snd_world;

static const doom_pack_api_t s_stub_api = {
    .size            = sizeof(doom_pack_api_t),
    .version         = 0,
    .engine_main     = stub_engine_main,
    .set_role        = stub_set_role,
    .take_frame      = stub_false,
    .release_frame   = stub_void,
    .compose_begin   = stub_void,
    .compose_line    = stub_compose_line,
    .drain_core1_log = stub_void,
    .progress        = &s_stub_progress,
    .gametic         = stub_int0,
    .video_type      = stub_uint0,
    .hud_stats       = stub_hud_stats,
    .weapon_state    = stub_weapon_state,
    .attract_active  = stub_false,
    .quit_requested  = stub_false,
    .slave_view_live = stub_false,
    .slave_wants_map_key = stub_false,
    .mirror_engaged  = stub_false,
    .drone_map_live  = stub_false,
    .tallnum_glyph   = stub_glyph,
    .hufont_glyph    = stub_glyph,
    .menu_snapshot   = stub_menu_snapshot,
    .menu_key_tile   = stub_menu_key_tile,
    .face_index      = stub_face_index,
    .face_oled       = stub_face_oled,
    .snd_fire        = &s_stub_snd_fire,
    .snd_world       = &s_stub_snd_world,
};

// ── Firmware services handed to the pack ────────────────────────────────────
// putchar_ is lib/printf's output funnel: the pack's core0 prints go to the same HID
// console. The pack's core1 never calls this (its printf uses the relay ring,
// drained by drain_core1_log on core0).
extern void putchar_(char c);

static void fw_console_putc(char c) {
    putchar_(c);
}

static const doom_fw_api_t s_fw_api = {
    .size          = sizeof(doom_fw_api_t),
    .version       = 1,
    .arena_at      = doom_arena_at,
    .arena_zone    = doom_arena_zone,
    .pop_key_event = doom_pop_key_event,
    .console_putc  = fw_console_putc,
};

// ── Loader state ─────────────────────────────────────────────────────────────
static const doom_pack_api_t *s_api = &s_stub_api;
static uint32_t               s_arena_off;

const doom_pack_api_t *doom_pack(void) {
    return s_api;
}

bool doom_pack_loaded(void) {
    return s_api != &s_stub_api;
}

uint32_t doom_pack_arena_off(void) {
    return s_arena_off;
}

void doom_pack_unload(void) {
    s_api       = &s_stub_api;
    s_arena_off = 0;
}

// ── FW-9 unsigned-pack prompt ───────────────────────────────────────────────
// A state machine, never a wait: doom_pack_load() runs on the matrix-scan loop, so
// blocking would mean the keypress is never seen (as FW_UP_COMMIT answers '?').
// The window matches FW-2's (FW_CONFIRM_WINDOW_MS). RAM-only, re-armed per attempt.
enum { PACK_CONFIRM_IDLE = 0, PACK_CONFIRM_PENDING, PACK_CONFIRM_ACCEPTED };

static uint8_t          s_pack_confirm    = PACK_CONFIRM_IDLE;
static uint32_t         s_pack_confirm_at = 0;
static uint32_t         s_pack_confirm_crc = 0;   // which pack the dialog is about
static doom_pack_auth_t s_auth             = {0}; // what was accepted this boot

// ── The refusal is STICKY until an input changes ────────────────────────────
// ⚠️ doom_slave_tick() calls this every housekeeping pass while doom_ctl is set, so a
// refusing slave re-derived the same answer every pass: a 210 KB CRC walk plus a
// memset of the whole pool. On hardware that caused ~8 s of split-link failures,
// which also blocked the sync carrying the authorisation. Same pack + same
// authorisation = same verdict, so derive it once and latch it.
static bool                 s_refused_valid = false;
static uint32_t             s_refused_crc   = 0;
static uint32_t             s_refused_auth  = 0;
static enum doom_pack_entry s_refused_entry = DOOM_PACK_ENTRY_INTERACTIVE;

// ⚠️ The key must carry EVERY input doom_pack_gate() reads, including `entry`: an
// unsigned pack is REFUSED automatically and PROMPTED interactively. Without it the
// screensaver's refusal disarmed the KC_IDDQD prompt for the rest of the boot (#298).
static void pack_refusal_latch(uint32_t image_crc, uint32_t auth_crc, enum doom_pack_entry entry) {
    s_refused_valid = true;
    s_refused_crc   = image_crc;
    s_refused_auth  = auth_crc;
    s_refused_entry = entry;
}

static bool pack_refusal_still_stands(uint32_t image_crc, uint32_t auth_crc, enum doom_pack_entry entry) {
    return s_refused_valid && s_refused_crc == image_crc && s_refused_auth == auth_crc &&
           s_refused_entry == entry;
}

static void pack_refusal_clear(void) {
    s_refused_valid = false;
}

// ⚠️ The latch key is the declared image_crc, which excludes the SIGNATURE TRAILER,
// so signing the same image keeps the key and a cached refusal would outlive its
// cause. Anything that rewrites the slot drops the latch; the staging finalize
// calls this on both halves (#298).
void doom_pack_slot_rewritten(void) {
    pack_refusal_clear();
}

void doom_pack_confirm_arm(uint32_t image_crc) {
    if (s_pack_confirm == PACK_CONFIRM_PENDING) return;  // already asking about this one
    s_pack_confirm     = PACK_CONFIRM_PENDING;
    s_pack_confirm_at  = timer_read32();
    s_pack_confirm_crc = image_crc;
}

bool doom_pack_confirm_pending(void) {
    return s_pack_confirm == PACK_CONFIRM_PENDING;
}

void doom_pack_confirm_answer(bool accept) {
    if (s_pack_confirm != PACK_CONFIRM_PENDING) return;  // first answer wins; ignore stray keys
    if (accept) {
        // Bind the authorisation to this pack, so a different unsigned pack asks again.
        s_auth.valid     = true;
        s_auth.image_crc = s_pack_confirm_crc;
        s_pack_confirm   = PACK_CONFIRM_ACCEPTED;
        pack_refusal_clear();   // the answer is exactly the input that changed
    } else {
        s_pack_confirm = PACK_CONFIRM_IDLE;
    }
    printf("doom: unsigned pack %s on the keyboard\n", accept ? "ACCEPTED" : "REJECTED");
}

void doom_pack_confirm_tick(void) {
    // timer_elapsed32() is modular, so this is correct across the 49.7-day wrap.
    if (s_pack_confirm == PACK_CONFIRM_PENDING &&
        timer_elapsed32(s_pack_confirm_at) >= FW_CONFIRM_WINDOW_MS) {
        s_pack_confirm = PACK_CONFIRM_IDLE;
        printf("doom: unsigned-pack confirmation timed out — refusing\n");
    }
}

// 0 means "nothing accepted this boot". A pack whose image_crc is 0 therefore reads
// as unaccepted on the slave and is refused (fail-closed).
uint32_t doom_pack_auth_crc(void) {
    return s_auth.valid ? s_auth.image_crc : 0u;
}

bool doom_pack_confirm_take_accepted(void) {
    if (s_pack_confirm != PACK_CONFIRM_ACCEPTED) return false;
    s_pack_confirm = PACK_CONFIRM_IDLE;   // one-shot: the retry happens once
    return true;
}

// Validate the flashed pack against THIS build's pool and call its init.
// `pool`/`pool_size` are the live borrowed pool; the pack must be linked for exactly
// this range (docs/design/doom-pack.md §4). Each refusal prints its reason once per
// attempt; the caller then refuses the session.
bool doom_pack_load(uint8_t *pool, uint32_t pool_size, enum doom_pack_entry entry) {
    doom_pack_unload();

    const uint8_t         *slot = (const uint8_t *)(XIP_BASE + FW_RESOURCE_OFFSET + FW_DOOMPACK_SLOT_OFF);
    const doom_pack_hdr_t *hdr  = (const doom_pack_hdr_t *)(const void *)slot;

    if (hdr->magic[0] != DOOM_PACK_MAGIC0 || hdr->magic[1] != DOOM_PACK_MAGIC1 ||
        hdr->magic[2] != DOOM_PACK_MAGIC2 || hdr->magic[3] != DOOM_PACK_MAGIC3) {
        printf("doom: no PlyX pack at %p\n", (const void *)slot);
        return false;
    }
    if (hdr->abi != DOOM_PACK_ABI) {
        printf("doom: pack ABI %lu != %u — refuse\n", (unsigned long)hdr->abi, DOOM_PACK_ABI);
        return false;
    }
    if (hdr->image_size > FW_DOOMPACK_SLOT_SIZE - sizeof(*hdr)) {
        printf("doom: pack size %lu overflows the slot — refuse\n", (unsigned long)hdr->image_size);
        return false;
    }
    // The header tests above are constant-time; from here the work scales with the
    // image (CRC walk, signature), so a repeated call stops here. The auth byte is in
    // the key because it can change under an otherwise identical retry.
    const uint32_t auth_crc = is_usb_host_side() ? doom_pack_auth_crc()
                                                : get_local_state()->doom_pack_auth_crc;
    if (pack_refusal_still_stands(hdr->image_crc, auth_crc, entry)) {
        return false;   // same pack, same answer, same entry — logged the first time
    }
    if (hdr->ram_base != (uint32_t)(uintptr_t)pool || hdr->ram_size > pool_size ||
        hdr->arena_off >= hdr->ram_size) {
        // Linked for a different firmware build (the pool moved): flash a matching pack.
        printf("doom: pack RAM %08lx+%lu != pool %p+%lu — stale pack, refuse\n",
               (unsigned long)hdr->ram_base, (unsigned long)hdr->ram_size,
               (void *)pool, (unsigned long)pool_size);
        pack_refusal_latch(hdr->image_crc, auth_crc, entry);
        return false;
    }
    // crc32_large(): the ~230 KB image is past crc32_1byte()'s uint16_t length.
    const uint32_t crc = crc32_large(slot + sizeof(*hdr), hdr->image_size, 0);
    if (crc != hdr->image_crc) {
        printf("doom: pack CRC %08lx != %08lx — refuse\n",
               (unsigned long)crc, (unsigned long)hdr->image_crc);
        pack_refusal_latch(hdr->image_crc, auth_crc, entry);
        return false;
    }

#ifdef FW_REQUIRE_SIGNATURE
    // FW-9: authenticate before branching into the image. The CRC is integrity only;
    // this is the authorship check, over header + image. The outcome is
    // doom_pack_gate()'s table (doom_pack_gate.h): valid loads; TAMPERED is refused on
    // every path; UNSIGNED (a developer build) may raise the A/ACCEPT - R/REJECT
    // dialog, only on a deliberate entry.
    if (hdr->image_size > FW_DOOMPACK_SLOT_SIZE - sizeof(*hdr) - DOOM_PACK_SIG_SIZE) {
        printf("doom: pack leaves no room for its signature — refuse\n");
        return false;
    }
    const uint8_t *sig = slot + sizeof(*hdr) + hdr->image_size;
    // ⚠️ The cheap question first: a blank trailer cannot verify, so the 64-byte scan
    // settles the unsigned case before a SHA-512 over ~210 KB (on the slave, that
    // time is taken from the split-transaction window). Only a written trailer gets
    // the crypto.
    enum doom_pack_sig sig_state = DOOM_PACK_SIG_BLANK;
    if (!doom_pack_trailer_is_blank(sig, DOOM_PACK_SIG_SIZE)) {
        // Same Ed25519 gate as the firmware image, verified at LOAD time, not at
        // COMMIT (flash can be rewritten after it). fw_sig_verify() also refuses the
        // placeholder key.
        sig_state = fw_sig_verify(sig, slot, sizeof(*hdr) + hdr->image_size)
                        ? DOOM_PACK_SIG_VALID
                        : DOOM_PACK_SIG_INVALID;
    }

    // The answer is given on the MASTER's keycaps; the slave hears it over the split
    // link (poly_sync_t.doom_pack_auth). Reasoning in state.h. An INVALID signature is
    // still judged locally on both halves; this only covers the unsigned case.
    doom_pack_auth_t auth = s_auth;
    if (!is_usb_host_side()) {
        // ⚠️ The master's answer names its pack; this half honours it only for the
        // pack IT holds. One host command writes both slots, but it can fail on one
        // half unreported. A mismatch is "not authorised": refused on the slave.
        const uint32_t accepted = get_local_state()->doom_pack_auth_crc;
        auth.valid     = (accepted != 0u && accepted == hdr->image_crc);
        auth.image_crc = hdr->image_crc;
    }

    switch (doom_pack_gate(sig_state, entry, &auth, hdr->image_crc)) {
        case DOOM_PACK_LOAD:
            if (sig_state != DOOM_PACK_SIG_VALID) {
                // Log it every session: an authorised unsigned pack is a developer
                // state that must not be forgotten on a board handed to someone else.
                printf("doom: unsigned pack ACCEPTED on the keyboard this boot — running it\n");
            }
            break;
        case DOOM_PACK_PROMPT:
            // Refuse THIS attempt and raise the dialog; the answer cannot be waited
            // for on the matrix-scan loop. doom_mode.c re-enters once it arrives.
            printf("doom: pack is unsigned — asking on the keycaps (A = accept, R = reject)\n");
            doom_pack_confirm_arm(hdr->image_crc);
            pack_refusal_latch(hdr->image_crc, auth_crc, entry);
            return false;
        case DOOM_PACK_REFUSE:
        default:
            printf("doom: pack %s — refuse (FW-9: flash a release-signed .plyx)\n",
                   sig_state == DOOM_PACK_SIG_BLANK ? "is unsigned" : "signature is INVALID");
            pack_refusal_latch(hdr->image_crc, auth_crc, entry);
            return false;
    }
#else
    (void)entry;
#endif

    // Entry: image offset -> XIP address, Thumb bit set. init runs the pack crt0
    // (.data copy + .bss zero in the pool, so every session gets fresh statics) and
    // returns the export table.
    doom_pack_init_fn init =
        (doom_pack_init_fn)(uintptr_t)((uint32_t)(uintptr_t)(slot + sizeof(*hdr)) + hdr->entry_off + 1u);
    const doom_pack_api_t *api = init(&s_fw_api);
    if (api == NULL || api->size < sizeof(doom_pack_api_t)) {
        printf("doom: pack init refused (api %p size %lu) — stub stays\n",
               (const void *)api, api ? (unsigned long)api->size : 0ul);
        return false;
    }
    s_api       = api;
    s_arena_off = hdr->arena_off;
    pack_refusal_clear();   // it loaded; a later refusal must be derived afresh
    printf("doom: pack v%lu loaded (%lu B, arena_off %lu)\n",
           (unsigned long)hdr->version, (unsigned long)hdr->image_size,
           (unsigned long)s_arena_off);
    return true;
}
