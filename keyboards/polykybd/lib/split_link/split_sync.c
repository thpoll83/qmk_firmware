// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "split_sync.h"
#include "features/anim/tutorial.h"
#include "features/anim/host_tutorial.h"   // cmd 49 reports forwarded to this half (v35)

#include "quantum.h"

#include "lib/display/multicore_exec.h"
#include "lib/hid/hid_com.h"
#include "features/emoji/emoji_layer.h"
#include "keys_com/lang_layer.h"
#include "keys_com/mru.h"

#include "base/overlay.h"
#include "base/icon_lib.h"   // cmd 42 fills bridged to this half (v20)
#include "eeconfig.h"
#include "eeprom.h"
#include "nvm_eeprom_eeconfig_internal.h"
#include "dynamic_keymap.h"
#include "keymap_introspection.h"   // keycode_at_keymap_location_raw() for the capped reset
#include "keys_com/poly_keymap.h"   // poly_fl_row_cache_invalidate()
#include "keys_com/poly_macro.h"
#include "keys_com/poly_combos.h"   // cmd 48 records bridged to this half (v33)
#include "keys_com/user_lang.h"     // cmd 51 user language slots copied to this half (v41)
#include "base/com.h"
#include "lib/drivers/disp_array.h"
#include "base/update.h"
#include "polymod_crc32.h"
#include "lib/drivers/crash_record.h"   // crash_watchdog_feed() in the keymap discard
#include "lib/display/fill_overlay.h"
#include "lib/system/state.h"
#include "features/anim/startup_anim.h"
#include "side.h"
#include "bridge_helper.h"   // is_usb_host_side()
#include "base/keymap_relay.h" // the host answer and the resend of a relayed keymap write
#include "lib/drivers/fw_staging.h" // fw_staging_fw_up_active(): no keymap resend during a transfer
#include "split_util.h"      // is_transport_connected()
#include "transactions.h"    // USER_SYNC_DYNAMIC_KEYMAP_DATA
#ifdef POLYKYBD_DOOM
#include "doom/doom_arena.h"
#include "doom/doom_mirror.h"
#include "doom/doom_mode.h"   // doom_shim_mirror_engaged (mirror ack status)
#endif
#include "keys_com/matrix_helper.h"
#include "lib/system/poly_util.h"
#include "features/anim/screen_fx.h"   // screen_fx_slave_state()

void rgb_matrix_update_pwm_buffers(void);

void invert_display(uint8_t r, uint8_t c, bool state);
bool key_has_display(uint8_t r, uint8_t c);

#include <stddef.h>
#include <string.h>

// The slave's overlay decode runs on core1. The old core0 fallback was removed: it
// referenced a hid_bit_index that no longer exists, so it could not have compiled.
#ifndef USE_CORE1
#    error "split_sync.c requires USE_CORE1"
#endif


// Validates an incoming split-sync transaction: checks the payload/reply sizes and
// the per-transaction CRC32, NACKing with SYNC_CRC32_ERR on a CRC mismatch. On a
// size mismatch it bails out leaving the reply untouched (a no-op, as before). The
// handler body runs only for a verified frame and sets the success ack itself.
#define SYNC_VALIDATE_OR_RETURN(TYPE)                                            \
    if (!(in_len == sizeof(TYPE) && in_data != NULL &&                           \
          out_len == sizeof(poly_sync_reply_t) && out_data != NULL)) {           \
        return;                                                                  \
    }                                                                            \
    if (crc32_1byte(&((uint8_t *)in_data)[4], in_len - 4, 0) !=                  \
        ((const TYPE *)in_data)->crc32) {                                        \
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;                   \
        return;                                                                  \
    }


// Handles incoming poly_sync data for the bridge with CRC32 validation.
// A startup-animation replay the master asked for, waiting for the main thread (see
// the note in user_sync_poly_data_handler). Written by the split-protocol thread.
static volatile bool s_anim_replay_pending = false;

void split_sync_drain_anim_replay(void) {
    if (!s_anim_replay_pending) return;
    s_anim_replay_pending = false;
    // Re-check: this half may have started its own Eden (its own boot marker) between
    // the request and now, and restarting it shows a frame-0 stutter.
    if (!startup_anim_active()) startup_anim_start();
}

void user_sync_poly_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(poly_sync_t);
    const poly_sync_t* incoming = (const poly_sync_t *)in_data;
    const poly_sync_t* current  = get_local_state();
    if (incoming->lang != current->lang) {
        mark_settings_dirty();
    }
    // Track the master's awake contrast in RAM so the slave's idle/wake
    // restore uses the right level — but do NOT persist it. In host-auto
    // mode the master's contrast IS the auto value, and persisting that as
    // the slave's manual brightness made the slave boot at a stale auto
    // value (e.g. a night-time 2). The master is authoritative and syncs
    // brightness on every boot, so the slave never needs its own EEPROM
    // copy. (Transient suspend/idle/fade levels are still excluded.)
    if (incoming->contrast != current->contrast && incoming->contrast > DISP_OFF &&
        (incoming->flags & ((uint8_t)DISP_IDLE | (uint8_t)IDLE_TRANSITION)) == 0) {
        note_user_brightness(incoming->contrast);
    }
    // Detect action flags newly set in this sync and run them immediately,
    // mirroring the master's case-11 handling. Without this, a mapping
    // bridge transaction arriving before housekeeping runs would have its
    // display_has_overlay_bits bits wiped by a later deferred clear_display_has_overlay().
    uint8_t newly_set     = (incoming->overlay_flags & ~current->overlay_flags);
    // Doom control-pad mode flipped on the master (strip legends down to the
    // game controls / restore the full set), or the weapon-pad state changed
    // (picked up / switched weapon) -> re-render this half's legends.
    bool doom_ctl_changed = incoming->doom_ctl != current->doom_ctl ||
                            incoming->doom_wpn_owned != current->doom_wpn_owned ||
                            incoming->doom_wpn_ready != current->doom_wpn_ready;
    // Master bumped the startup-animation replay nonce -> replay on this half too.
    // Guard on !active: on a fresh boot the slave is already animating from its own
    // boot-intro marker when the master's post_init nonce arrives, so this must NOT
    // restart it (that flashed a visible frame-0 stutter). It only starts the
    // animation when the slave is idle — a genuine HID replay (cmd 31) or a
    // KC_EDEN-rearmed boot where the slave's own marker was already consumed.
    bool anim_replay = (incoming->anim_nonce != current->anim_nonce) && !startup_anim_active();
    // FW-2: the master raised or cleared the unsigned-image confirmation prompt ->
    // re-render this half's keycaps (into the prompt, or back to the legends).
    bool fw_confirm_changed = incoming->fw_confirm != current->fw_confirm;
    // The master changed the keycap legend SIZE -> re-render this half's legends.
    // Explicit rather than left to housekeeping's state-diff refresh so the new
    // size lands on the sync itself instead of a pass later.
    bool glyph_size_changed = incoming->glyph_size != current->glyph_size ||
                              incoming->glyph_place != current->glyph_place;
    // A move in the idle-screen mine sweeper -> redraw this half's cells.
    bool mines_changed = memcmp(&incoming->mines, &current->mines, sizeof(incoming->mines)) != 0;
    // AI mode turned on or off, or the cards, states or flags changed while it is on
    // -> redraw the number row, ESC, '-' and '+' (ai_mode.h). An empty key draws no
    // card and ESC shows "Next" only with more pages, so states and flags count too.
    bool ai_changed = incoming->ai_mode != current->ai_mode ||
                      (incoming->ai_mode &&
                       (incoming->ai_flags != current->ai_flags ||
                        memcmp(incoming->ai_state, current->ai_state, sizeof(incoming->ai_state)) != 0 ||
                        memcmp(incoming->ai_slot, current->ai_slot, sizeof(incoming->ai_slot)) != 0));
    copy_local_state(incoming);
    screen_fx_slave_state(incoming->fx_seq);   // the first state after boot: nothing new to start
    if (doom_ctl_changed || fw_confirm_changed || glyph_size_changed || mines_changed || ai_changed) {
        request_disp_refresh();
    }
    // ⚠️ RECORD, never start, here. This handler runs on the slave's split-protocol
    // THREAD (serial_protocol.c's SlaveThread, HIGHPRIO), concurrently with the main
    // thread — and startup_anim_start() latches the shift registers and writes every
    // panel over SPI. During boot the main thread is in the middle of its own splash /
    // final-render SPI traffic, so the two collided on one SPI bus and the slave wedged
    // with its status panel frozen at "100%" and no render sub-steps (hardware). It only
    // bit once the master bumped the nonce at BOOT (the first-run path), because only then
    // does a nonce arrive while the slave is still inside keyboard_post_init_user().
    // Housekeeping drains the request on the main thread, after post_init.
    if (anim_replay) {
        s_anim_replay_pending = true;
    }
    // First-run tutorial, arming half: the master says the first-run experience is
    // running, so arm the hand-off HERE too and let this half enter the tutorial from
    // its OWN Eden finish edge — the same way a cold boot does, where each half reads
    // its own EEPROM marker and no cross-half message exists at all.
    //
    // ⚠️ This is the local trigger the slave was missing. s_tutorial_armed lives in
    // process_record_user()'s world (master-only) on the KC_EDEN path, so before this
    // the slave's ONLY route into the tutorial was a single 0->1 edge on tut[0]; losing
    // that one push left it dark for the whole session. TUT_SYNC_ARMED is a LEVEL held
    // for the whole of Eden, so it has seconds of chances to land, and the per-step
    // tut[] sync below is demoted from "the mechanism" to "a correction".
    if (!is_usb_host_side() && tutorial_sync_says_armed(incoming->tut)) {
        poly_arm_tutorial_after_intro();
    }
    // First-run tutorial: adopt the master's step / ripple. Applied AFTER
    // copy_local_state so it reads the values that just arrived, and it is a no-op on
    // the master (which is authoritative). The slave times its own ripple from receipt
    // — the two MCUs share no clock.
    if (tutorial_sync_apply(incoming->tut)) {
        request_disp_refresh();
    }
    emj_apply_sync(incoming->emj_category, incoming->emj_page);
    emj_search_apply(incoming->emj_search[0], incoming->emj_search[1], incoming->emj_search[2],
                     incoming->emj_query);
    lang_apply_sync(incoming->lang_page);
    if(newly_set & OVERLAY_ACTION_FLAGS) {
        apply_overlay_action_flags(newly_set);
        // Clear the bits locally so housekeeping has nothing to do.
        access_local_state()->overlay_flags &= ~OVERLAY_ACTION_FLAGS;
        // Housekeeping's state_diff branch (which used to call this at the end)
        // won't fire now that local matches global — trigger the refresh ourselves.
        request_disp_refresh();
    }
    if(newly_set & BOOTLOADER_DISPLAY) {
        uprint("Slave: BOOTLOADER_DISPLAY received\n");
        display_bootloader_message();
    }
    if(newly_set & SAVE_EEPROM) {
        // Master pressed the store key — flush our own EEPROM too, but
        // defer the write to housekeeping (never inside this handler).
        request_eeprom_save();
        // Edge-consumed: clear locally so it doesn't linger as a diff.
        access_local_state()->overlay_flags &= ~SAVE_EEPROM;
    }
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
}

// Handles incoming latin_sync data with CRC32 validation, saves to EEPROM and refreshes display.
// Global variables: g_latin
void user_sync_latin_ex_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(latin_sync_t);
    copy_global_latin_table((const latin_sync_t *)in_data);
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
    // Defer the flash write out of this UART transaction callback — the
    // next flush (suspend / store key, save_all_dirty) persists it.
    mark_latin_dirty();
    request_disp_refresh();
}

// Handles incoming last key data on bridge with CRC32 validation, updates both local and global state.
void user_sync_lastkey_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(poly_last_t);
    copy_local_last_latin((const poly_last_t *)in_data);
    copy_global_last_latin((const poly_last_t *)in_data);
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
    request_disp_refresh();
}

// Handles incoming layer data on bridge with CRC32 validation.
// Global variables: l_layer
void user_sync_layer_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(poly_layer_t);
    const poly_layer_t* incoming = (const poly_layer_t *)in_data;
    if (incoming->def_layer != get_local_layer()->def_layer) {
        defer_default_layer_save(incoming->def_layer);
    }
    copy_local_layer(incoming);
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
    //request_disp_refresh();
}

// Handles incoming overlay segment data on bridge with CRC32 validation, marks as used when complete.
void user_sync_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(overlay_sync_t);
    note_overlay_activity();   // coalesce the slave's per-chunk renders (see update.h)
    const overlay_sync_t* ov = ((const overlay_sync_t *)in_data);
    // NOTE (FW-6, risk accepted): `ov->segment` is not bounded here, so a value
    // outside 0..NUM_SEGMENTS_PER_OVERLAY-1 would offset the memcpy past the
    // 360-byte overlay row. This is deliberately NOT guarded: the only way to
    // inject such a value is a compromised/forged peer half on the UART bridge,
    // which requires physical access to the internal bridge connector — an
    // attacker with that access can already flash arbitrary firmware over the
    // bootloader, so the split link is inside the trust boundary. The master's
    // HID path (hid_com.c case 10) bounds `segment` on the way in, so normal
    // traffic never carries an out-of-range value. (adj_idx is still bounded by
    // get_overlay()/FW-4.)
    // OVERLAY_SEG_RAW_SLOT (an AI card, cmd 46) writes the slot and marks nothing.
    const bool    raw     = (ov->segment & OVERLAY_SEG_RAW_SLOT) != 0;
    const uint8_t segment = (uint8_t)(ov->segment & (uint8_t)~OVERLAY_SEG_RAW_SLOT);
    memcpy(get_overlay(ov->adj_idx) + segment*BYTES_PER_SEGMENT, ov->overlay, BYTES_PER_SEGMENT);
    if(segment==NUM_SEGMENTS_PER_OVERLAY-1) {
        if (!raw) {
            mark_display_has_overlay_post_upload(ov->adj_idx);
            request_disp_refresh();
        } else if (get_local_state()->ai_mode) {
            request_disp_refresh();
        }
    }
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
}

// Handles compressed overlay data on bridge with CRC32 validation; core1 decompresses.
void user_sync_compressed_overlay_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(compressed_overlay_sync_t);
    note_overlay_activity();   // coalesce the slave's per-chunk renders (see update.h)
    const compressed_overlay_sync_t* ov = ((const compressed_overlay_sync_t *)in_data);
    if (ov->len & PRC_BRIDGE_FLAG) {
        // A whole PRC-coded image (cmd 41, see split_sync.h). It never touches
        // the RLE fragment state (hid_bit_index / core1's bit index), so an RLE
        // stream around it is unaffected.
        uint8_t n = ov->len & (uint8_t)~PRC_BRIDGE_FLAG;
        // A frame that passed its CRC but does not describe a valid image: asking
        // again cannot change the answer, so refuse rather than invite retries.
        if (n < 4 || n > COMPRESSED_MAX) {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_NACK_REFUSED;
            return;
        }
#ifdef USE_CORE1
        // core1 may still be decoding an RLE fragment; it could be the same slot
        // if the host reused it. Wait, like core1_decompress_fragment does.
        while (core1_is_busy()) {
        }
#endif
        if (!prc_overlay_apply(ov->adj_idx, ov->compressed[0], ov->compressed[1], ov->compressed[2],
                               ov->compressed[3], &ov->compressed[4], (uint8_t)(n - 4))) {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_NACK_REFUSED;
            return;
        }
        mark_display_has_overlay_post_upload(ov->adj_idx);
        request_disp_refresh();
        ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
        return;
    }
    //keycode info is lost, so KC_NO used (only used for diagnostics)
    // Bridged overlays carry only the pre-resolved pool slot (variant already folded
    // into adj_idx), so the slave can't tell an off-screen variant from a visible one —
    // pass visible=true (always refresh, still coalesced by note_overlay_activity above).
    // The visibility gate is a master-side optimization (see fill_overlay.c).
    // The master bridges a first fragment at COMPRESSED_START bytes, a continuation at
    // COMPRESSED_MAX (fill_overlay.c), so the length says which one this is.
    core1_decompress_fragment(KC_NO, 0, ov->adj_idx, ov->compressed, true, ov->len == COMPRESSED_START);
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
}

void user_sync_roi_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(roi_overlay_sync_t);
    note_overlay_activity();   // coalesce the slave's per-chunk renders (see update.h)
    const roi_overlay_sync_t* roi_ov = ((const roi_overlay_sync_t *)in_data);
    bool first = roi_ov->msg_idx==0;
    const uint8_t* start = roi_ov->data;
    if(first) {
        reset_fragment_context();
        set_fragment_context_key(roi_ov->data[0], roi_ov->data[1]&0x0f);
        uint8_t x = roi_ov->data[3];
        uint8_t y = (roi_ov->data[2]&0x03) | ((roi_ov->data[1]>>2)&0x3c);
        set_fragment_context_roi(x, y, roi_ov->data[4]&0x7f, roi_ov->data[2] >> 2, ((roi_ov->data[4]&0x80)!=0));
        set_fragment_context_bit_index(y * SCREEN_WIDTH + x);
        start = &((roi_ov->data)[5]);
    }
    const overlay_fragment_context_t* ctx = get_fragment_context();

    if(first) {
        core1_roi_start();
    }
    core1_update_roi(ctx->keycode, ctx->modifier, roi_ov->adj_idx, start, &ctx->roi, true);   // slave always refreshes (see compressed handler above)
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK; // we cannot send SIG, we do not know if we are finished
}

_Static_assert(DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT <= DYNAMIC_KEYMAP_LAYER_COUNT, "Maximum cannot exceed DYNAMIC_KEYMAP_LAYER_COUNT");

// The reclaim in config.h is only sound while the encoder/macro regions really do sit
// at the WRITE CAP rather than at DYNAMIC_KEYMAP_LAYER_COUNT. Pin both, so a future
// edit to either constant fails the build instead of silently handing the macro buffer
// back to storage nothing reads.
_Static_assert(DYNAMIC_KEYMAP_ENCODER_EEPROM_ADDR ==
                   DYNAMIC_KEYMAP_EEPROM_ADDR +
                       (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2),
               "encoder map must be based on the write cap, not DYNAMIC_KEYMAP_LAYER_COUNT");
_Static_assert(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR >
                   DYNAMIC_KEYMAP_EEPROM_ADDR +
                       (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2),
               "macro buffer must start above the capped keymap region");
// The label array is carved off the TOP of the macro region by subtraction, which on
// unsigned arithmetic wraps to a vast size instead of erroring. Pin it here rather than
// in config.h: that header is also read by the C++ test harness, where `_Static_assert`
// is not the spelling.
// Order first: the subtraction below is only meaningful once the region is known to
// start inside the EEPROM at all. Whether a reversed pair would wrap or go negative
// depends on the promoted type of two macros defined three headers apart, which is not
// a thing to leave to inspection.
_Static_assert(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR <= DYNAMIC_KEYMAP_EEPROM_MAX_ADDR,
               "macro region starts beyond the end of EEPROM");
_Static_assert(DYNAMIC_KEYMAP_EEPROM_MAX_ADDR - DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + 1 >
                   POLY_MACRO_LABEL_BYTES,
               "macro label carve-out does not fit the reclaimed macro region");

// Writes data to EEPROM at specified offset within the dynamic keymap region with bounds checking.
void dynamic_keymap_set_buffer_poly(uint16_t offset, uint16_t size, const uint8_t *data) {
    uint16_t max = DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2;
    if (offset >= max) return;
    uint16_t clamped = (offset + size > max) ? max - offset : size;
    eeprom_update_block(data, (void *)(POLY_EEPROM_CONFIG_END + offset), clamped);
    poly_fl_row_cache_invalidate();
}

// Same layer cap as dynamic_keymap_set_buffer_poly, but for single-keycode writes:
// the host may only remap layers below DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT, so the
// language/emoji/etc. function layers above it can't be clobbered from the host.
void dynamic_keymap_set_keycode_poly(uint8_t layer, uint8_t row, uint8_t column, uint16_t keycode) {
    if (layer >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT) return;
    dynamic_keymap_set_keycode(layer, row, column, keycode);
    poly_fl_row_cache_invalidate();
}

// One-time migration of the stored keymap: every key that still holds `from` where
// the built-in default now has `to` gets `to`. A key the user remapped (anything but
// `from`) is left as it is. Returns how many keys changed. Runs at boot, before the
// split link, so each half migrates its own copy by the same rule.
uint8_t dynamic_keymap_migrate_poly(uint16_t from, uint16_t to) {
    return dynamic_keymap_migrate_layers_poly(0, DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT, from, to);
}

// The same, on stored layers first..last-1 only: for a default added on one layer,
// where another layer has the same keycode and a user's `from` there must stay.
uint8_t dynamic_keymap_migrate_layers_poly(uint8_t first, uint8_t last, uint16_t from, uint16_t to) {
    uint8_t changed = 0;
    if (last > DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT) last = DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT;
    for (uint8_t layer = first; layer < last; layer++) {
        crash_watchdog_feed();   // under the late-boot guard, as dynamic_keymap_reset_poly()
        for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
            for (uint8_t col = 0; col < MATRIX_COLS; col++) {
                if (keycode_at_keymap_location_raw(layer, row, col) == to &&
                    dynamic_keymap_get_keycode(layer, row, col) == from) {
                    dynamic_keymap_set_keycode(layer, row, col, to);
                    changed++;
                }
            }
        }
    }
    if (changed) poly_fl_row_cache_invalidate();
    return changed;
}

// Reset wrapper, so that EVERY mutation of the dynamic keymap goes through a *_poly
// function and none can forget the cache invalidation. Deliberately a wrapper rather
// than a list of "remember to also call this here" call sites — that is the guard
// shape this codebase keeps getting caught by.
//
// ⚠️ This deliberately does NOT call QMK's dynamic_keymap_reset(). That one loops to
// DYNAMIC_KEYMAP_LAYER_COUNT (13) and writes through nvm_dynamic_keymap_update_keycode(),
// whose bound check is the same 13 — so with the encoder/macro regions rebased on the
// 9-layer offset (config.h) it writes layers 9..12 straight over them. Walking the write
// cap instead is also what the reclaim is FOR: those four layers are served from flash
// by poly_keycode_at(), so storing them was only ever paying rent on unread bytes.
//
// The encoder map is reset over the same capped range for the same reason. The macro
// buffer is zeroed because a keymap reset is exactly when a stale macro body would
// otherwise survive — and because this is the repair path for QMK's unbounded reset
// (eeconfig_init_kb, keys_com/board_init.c).
void dynamic_keymap_reset_poly(void) {
    for (uint8_t layer = 0; layer < DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT; layer++) {
        // ⚠️ Fed per layer: at boot this runs under the late-boot watchdog guard
        // (boot_diag.c), and each layer is 80 wear-levelled EEPROM writes, any of which
        // can trigger a consolidation erase. One feed before the whole discard left
        // all eight layers and the macro clear to share one CRASH_WATCHDOG_MS.
        crash_watchdog_feed();
        for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
            for (uint8_t col = 0; col < MATRIX_COLS; col++) {
                dynamic_keymap_set_keycode(layer, row, col,
                                           keycode_at_keymap_location_raw(layer, row, col));
            }
        }
#ifdef ENCODER_MAP_ENABLE
        for (uint8_t enc = 0; enc < NUM_ENCODERS; enc++) {
            dynamic_keymap_set_encoder(layer, enc, true,
                                       keycode_at_encodermap_location_raw(layer, enc, true));
            dynamic_keymap_set_encoder(layer, enc, false,
                                       keycode_at_encodermap_location_raw(layer, enc, false));
        }
#endif
    }
    crash_watchdog_feed();
    poly_macro_reset_all();   // bodies AND labels — a stale label on a cleared macro
                             // is worse than no label, it names something that is gone
    poly_fl_row_cache_invalidate();
}

// ── Keymap writes relayed to the slave (base/keymap_relay.h) ────────────────
// The stored keymap in bytes: the range dynamic_keymap_set_buffer_poly() accepts.
#define POLY_KEYMAP_STORED_BYTES (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2)
// The data bytes of one id_dynamic_keymap_set_buffer frame: the report without the
// command, the offset (2) and the size. The slave's handler accepts the same count.
#define POLY_KEYMAP_RESYNC_CHUNK (RAW_EPSIZE - 4)
// Wait after a resend frame that was not acknowledged. Not a new value: it is the
// 1 s the master waits between its other housekeeping retries to the slave
// (SLAVE_VERSIONS_RETRY_MS in split_fw_up.c).
#define POLY_KEYMAP_RESYNC_RETRY_MS 1000u
// Tries per resend frame, as the other housekeeping relays use (display_sync.c).
#define POLY_KEYMAP_RESYNC_TRIES 3
_Static_assert(POLY_KEYMAP_STORED_BYTES <= UINT16_MAX, "the resend cursor is a uint16_t");
_Static_assert(POLY_KEYMAP_RESYNC_CHUNK > 0 && POLY_KEYMAP_RESYNC_CHUNK <= UINT8_MAX,
               "the set_buffer size field is one byte");

static keymap_resync_t s_keymap_resync;
static uint32_t        s_keymap_resync_wait_from;
static bool            s_keymap_resync_waiting;

bool keymap_relay_report(const uint8_t *report, uint8_t report_len) {
    dynamic_keymap_sync_t sync_data;
    if (report_len > sizeof(sync_data.commands)) report_len = sizeof(sync_data.commands);
    memcpy(&sync_data.commands, report, report_len);
    const uint8_t ack = send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, (void *)&sync_data,
                                       (uint8_t)(sizeof(sync_data.crc32) + report_len), 10);
    const keymap_relay_verdict_t verdict = keymap_relay_classify(ack, is_transport_connected());
    if (keymap_relay_needs_resync(verdict)) {
        keymap_resync_mark(&s_keymap_resync);
        s_keymap_resync_waiting = false;
        uprintf("Keymap relay: not acknowledged (ack 0x%02x, link %s); the stored keymap is resent\n",
                ack, verdict == KEYMAP_RELAY_FAILED ? "up" : "down");
    }
    return keymap_relay_host_ok(verdict);
}

void keymap_relay_tick(void) {
    uint16_t offset = 0;
    uint8_t  size   = 0;
    if (!keymap_resync_next(&s_keymap_resync, POLY_KEYMAP_STORED_BYTES, POLY_KEYMAP_RESYNC_CHUNK, &offset, &size)) return;
    // Not during a firmware or font-pack transfer: the link carries its chunks, and
    // an EEPROM write on either half can stall them (fw_staging_fw_up_active()).
    if (!is_transport_connected() || fw_staging_fw_up_active()) return;
    if (s_keymap_resync_waiting && timer_elapsed32(s_keymap_resync_wait_from) < POLY_KEYMAP_RESYNC_RETRY_MS) return;
    s_keymap_resync_waiting = false;

    dynamic_keymap_sync_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.commands[0] = id_dynamic_keymap_set_buffer;
    msg.commands[1] = (uint8_t)(offset >> 8);
    msg.commands[2] = (uint8_t)(offset & 0xFFu);
    msg.commands[3] = size;
    // The same address dynamic_keymap_set_buffer_poly() writes.
    eeprom_read_block(&msg.commands[4], (const void *)(POLY_EEPROM_CONFIG_END + offset), size);
    const uint8_t ack = send_to_bridge(USER_SYNC_DYNAMIC_KEYMAP_DATA, &msg,
                                       (uint8_t)(sizeof(msg.crc32) + 4u + size), POLY_KEYMAP_RESYNC_TRIES);
    if (!sync_succeeded(ack)) {
        s_keymap_resync_waiting   = true;
        s_keymap_resync_wait_from = timer_read32();
        return;
    }
    keymap_resync_acked(&s_keymap_resync, size, POLY_KEYMAP_STORED_BYTES);
    if (!s_keymap_resync.stale) {
        uprintf("Keymap relay: the slave has the stored keymap again\n");
    }
}

// A keymap reset the master asked for, waiting for the main thread. Written by the
// split-protocol thread. The reset is 8 layers x 80 wear-levelled EEPROM writes plus
// the macro clear, far past the handler's response window: run inline, the master
// timed out, retried, and each retry made this half start the whole reset again
// (field log 2026-10-09: transport_fail=12 giveup=1 after one reset).
static volatile bool s_keymap_reset_pending = false;

void split_sync_drain_keymap_reset(void) {
    if (!s_keymap_reset_pending) return;
    s_keymap_reset_pending = false;
    dynamic_keymap_reset_poly();
    request_disp_refresh();
}

// Handles dynamic keymap commands on the bridge with CRC32 validation, including keymap resets and key press events.
void user_sync_dynamic_keymap_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len >= (sizeof(uint32_t)+1) && in_data != NULL && out_len == sizeof(poly_sync_reply_t) && out_data!= NULL) {
        uint32_t crc32 = crc32_1byte(&((uint8_t *)in_data)[4], in_len-4, 0);
        const dynamic_keymap_sync_t* data = (const dynamic_keymap_sync_t *)in_data;
        if(crc32 == data->crc32) {
            const uint8_t* command_data = &data->commands[1];
            bool refused = false;
            switch(data->commands[0]) {
                case id_dynamic_keymap_reset:
                    // Deferred to housekeeping (split_sync_drain_keymap_reset). A
                    // retried frame only sets the flag again, so it cannot start a
                    // second reset.
                    s_keymap_reset_pending = true;
                    break;
                case id_dynamic_keymap_set_keycode:
                    dynamic_keymap_set_keycode_poly(command_data[0], command_data[1], command_data[2], (command_data[3] << 8) | command_data[4]);
                    request_disp_refresh();
                    break;
                case id_dynamic_keymap_set_buffer: {
                    // SECURITY (FW-13): `size` is a peer byte (0..255). The master clamps it
                    // (FW-5, hid_com.c), but this side must not rely on that. A frame whose
                    // `size` is more than it holds after crc32 (4), command (1), offset (2)
                    // and size (1), or more than commands[] holds, is refused without writing
                    // anything, so the master sees a NACK instead of an ACK for a partial write.
                    // A frame too short to hold offset and size is refused before they
                    // are read: the RPC buffer is shared, so the missing bytes would be
                    // stale data from an earlier frame.
                    const uint16_t hdr = (uint16_t)(sizeof(uint32_t) + 4u);
                    if (in_len < hdr) { refused = true; break; }
                    const uint16_t offset = (uint16_t)((command_data[0] << 8) | command_data[1]);
                    const uint16_t size   = command_data[2];
                    uint16_t       avail  = (uint16_t)(in_len - hdr);
                    if (avail > sizeof(data->commands) - 4u) avail = sizeof(data->commands) - 4u;
                    if (size > avail) { refused = true; break; }
                    dynamic_keymap_set_buffer_poly(offset, size, &command_data[3]);
                    request_disp_refresh();
                    break;
                }
                case POLY_KEYMAP_OP_MACRO_LABEL:
                    // RAM only on this side. The slave never persists a look: the
                    // master owns the EEPROM copy and re-pushes every one at boot,
                    // so a slave-side write would only be a second thing to go stale.
                    //
                    // The length check is this op's own, because the CRC does not pin
                    // it: the slave computes it over `in_len - 4`, so a short frame
                    // validates against its own truncated payload. This op reads the
                    // most of any here -- a whole POLY_MACRO_LOOK_LEN record -- and a
                    // short one would install a caption built from stale buffer bytes.
                    if (in_len < sizeof(uint32_t) + 2 + POLY_MACRO_LOOK_LEN) break;
                    {
                        poly_macro_look_t look;
                        poly_macro_look_unpack(&command_data[1], &look);
                        poly_macro_look_adopt(command_data[0], &look);
                        request_disp_refresh();
                    }
                    break;
                case POLY_KEYMAP_OP_COMBO_REC:
                    // RAM only here; the flash write is poly_combos_drain_pending(),
                    // in housekeeping. Same own length check as the macro look: the
                    // CRC does not pin the frame length.
                    // Refused while the previous commit's flash write is pending, or
                    // for an invalid record; the master then reports the other half
                    // as not updated.
                    if (in_len < sizeof(uint32_t) + 3 + POLY_COMBO_REC_BYTES) { refused = true; break; }
                    refused = !poly_combos_slave_record(command_data[0], command_data[1], &command_data[2]);
                    break;
                case POLY_KEYMAP_OP_COMBO_COMMIT:
                    poly_combos_slave_commit();
                    break;
                case POLY_KEYMAP_OP_COMBO_CHECK:
                    // Compares only; a mismatch makes the master send everything again.
                    if (in_len < sizeof(uint32_t) + 1 + sizeof(uint32_t)) { refused = true; break; }
                    refused = !poly_combos_slave_check((uint32_t)command_data[0] | ((uint32_t)command_data[1] << 8) |
                                                       ((uint32_t)command_data[2] << 16) | ((uint32_t)command_data[3] << 24));
                    break;
                case POLY_KEYMAP_OP_ULANG_BEGIN:
                case POLY_KEYMAP_OP_ULANG_DATA:
                case POLY_KEYMAP_OP_ULANG_CHECK:
                case POLY_KEYMAP_OP_ULANG_CLEAR:
                    // Stored here, written to flash in user_lang_tick(). The length is
                    // the frame's own (the CRC does not pin it); user_lang_slave_msg()
                    // checks every field against it.
                    refused = !user_lang_slave_msg(data->commands[0], command_data,
                                                   (uint8_t)(in_len - sizeof(uint32_t) - 1u));
                    break;
                case id_custom_save: //handle the same way
                case 'P':
                    if (command_data[0] == 49) {
                        // Cmd 49 (host tutorial), forwarded whole: docs/protocol/split-sync.md ->
                        // "Host state goes to the slave as the report". Staged here,
                        // applied by host_tutorial_tick() on the main loop.
                        refused = !host_tutorial_slave_receive(data->commands,
                                                               (uint8_t)(in_len - sizeof(uint32_t)));
                    } else if(command_data[0]==14) {
                        uint16_t keycode = ((uint16_t)command_data[2])<<8 | command_data[3];
                        uint8_t r = 0, c = 0;
                        enum key_split_pos pos = get_split_matrix_pos(keycode, get_highest_layer(get_local_layer()->layer), &r, &c, is_left_side());
                        if(pos==POS_NOT_FOUND) {
                            //actually it should be the previous layer instead of default, but it worked so far
                            pos = get_split_matrix_pos(keycode, get_local_layer()->def_layer, &r, &c, is_left_side());
                        }
                        // key_has_display(): one key per half has no OLED, so it
                        // must not drive a chip-select. See the split72 header.
                        if (is_on_current_side(pos) && key_has_display(r, c)) {
                            invert_display(r, c, command_data[4] == 0);
                        }
                    }
                    break;
                default: break;
            }
            ((poly_sync_reply_t*)out_data)->ack = refused ? SYNC_NACK_REFUSED : SYNC_ACK;
        } else {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_CRC32_ERR;
        }
    }
}

// The MRU recents ride on the overlay-map transaction id (multiplexed by payload
// size) so we stay within QMK's 32-transaction limit. The two payloads must keep
// distinct sizes for the size-based dispatch in the handler below to work.
_Static_assert(MRU_SYNC_BYTES != sizeof(overlay_map_sync_t),
               "MRU and overlay-map payloads must differ in size (shared transaction id)");
#ifdef POLYKYBD_DOOM
// The doom mirror messages are the third tenant of this id (also size-keyed;
// no cross-talk — the host's overlay-map commands are frozen in game mode).
_Static_assert(sizeof(doom_mirror_msg_t) != sizeof(overlay_map_sync_t) &&
               sizeof(doom_mirror_msg_t) != MRU_SYNC_BYTES,
               "doom mirror payload must differ in size (shared transaction id)");
#endif

// Handles incoming overlay mapping data on bridge with CRC32 validation.
// Also dispatches MRU snapshots (and, in POLYKYBD_DOOM builds, the doom
// mirror messages), which share this transaction id by distinct size.
void user_sync_overlay_map_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len == MRU_SYNC_BYTES) {
        user_sync_mru_data_handler(in_len, in_data, out_len, out_data);
        return;
    }
#ifdef POLYKYBD_DOOM
    if (in_len == sizeof(doom_mirror_msg_t)) {
        user_sync_doom_mirror_handler(in_len, in_data, out_len, out_data);
        return;
    }
#endif
    SYNC_VALIDATE_OR_RETURN(overlay_map_sync_t);
    note_overlay_activity();   // coalesce the slave's per-chunk renders (see update.h)
    const overlay_map_sync_t* data = (const overlay_map_sync_t *)in_data;
    if (data->width & OVERLAY_MAP_ICON_FILL) {
        // cmd 42: draw the icons from THIS half's library. A pool write only, the
        // same class of work as the mapping and PRC handlers on this thread (no
        // SPI, no shift registers). Refused, not acked, when any pair failed --
        // most likely this half lacks the library -- so the master tells the host
        // to upload those images as bitmaps, which reach both halves.
#ifdef USE_CORE1
        // core1 may still be decoding an RLE fragment into the pool; wait, like
        // the PRC branch of the compressed handler.
        while (core1_is_busy()) {
        }
#endif
        const uint8_t width = (uint8_t)(data->width & ~OVERLAY_MAP_ICON_FILL);
        uint8_t bad = iconlib_fill_pairs(data->mapping, data->bytes, width,
                                         NUM_OVERLAY_SLOTS, get_overlay);
        mark_filled_icon_slots(data->mapping, data->bytes, width, bad);
        ((poly_sync_reply_t*)out_data)->ack = (bad == ICONLIB_FILL_OK) ? SYNC_ACK : SYNC_NACK_REFUSED;
        return;
    }
    // Render only if this chunk remapped an on-screen position (the slave has its own
    // displayed-slot set + synced mods); an all-off-screen chunk is shown by the
    // enable-overlays state sync (DISPLAY_OVERLAYS in OVERLAY_SYNCED_STATE_FLAGS).
    if (set_packed_overlay_mapping(data->mapping, data->bytes,
                                   (uint8_t)(data->width & OVERLAY_MAP_W_WIDTH_MASK),
                                   (data->width & OVERLAY_MAP_SYNC_DIM) != 0)) {
        request_disp_refresh();
    }
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
}

// Handles incoming MRU recents (emoji + language) on the bridge with CRC32 validation.
void user_sync_mru_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    if (in_len == MRU_SYNC_BYTES && in_data != NULL && out_len == sizeof(poly_sync_reply_t) && out_data != NULL) {
        uint32_t crc32 = crc32_1byte(&((uint8_t *)in_data)[4], in_len-4, 0);
        const mru_sync_t* data = (const mru_sync_t *)in_data;
        if (crc32 == data->crc32) {
            mru_apply_sync(data->emoji, data->lang);
            request_disp_refresh();   // redraw the recents row on the slave
            ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
        } else {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_CRC32_ERR;
        }
    }
}


#ifdef POLYKYBD_DOOM
// Doom slave lockstep mirror (doom/doom_mirror.h): feed received ticcmds into
// the arena's rolling window / hand control messages to the game core. While
// game mode is not (yet) active on this half the arena does not exist — the
// message is ACKed and dropped (pre-session attract cmds are disposable; the
// window realigns on the first message that lands after the session is up).
void user_sync_doom_mirror_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(doom_mirror_msg_t);
    const doom_mirror_msg_t* msg = (const doom_mirror_msg_t *)in_data;
    // ⚠️ Widens alignment (uint8_t* -> a struct of uint32_t), the shape that
    // bricked the applier (qmk#258). Safe, and asserted rather than assumed:
    // DOOM_ARENA_MIRROR_OFF is _Static_assert'ed 4-aligned in doom_arena.h over
    // a 4-aligned arena base. doom_arena_at() cannot simply return void* — that
    // signature is the pack ABI (doom_pack_abi.h), see rules.mk — so the check
    // is suppressed for this one line, never file-wide, and never by laundering
    // the cast through uintptr_t, which would silence it while proving nothing.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
    doom_mirror_t* m = (doom_mirror_t *)doom_arena_at(DOOM_ARENA_MIRROR_OFF);
#pragma GCC diagnostic pop
    if (m != NULL) {
        switch (msg->kind) {
            case DOOM_MIRROR_MSG_TIC: {
                uint32_t t = msg->tic;
                uint8_t  n = msg->count > DOOM_MIRROR_MSG_MAX_CMDS ? DOOM_MIRROR_MSG_MAX_CMDS
                                                                   : msg->count;
                if (t > m->rx_w) {
                    // Gap: cmds streamed while this half had no session (or the
                    // master's ring reset). Realign the window here — a consumer
                    // engaged across the gap detects it via rx_r and freezes.
                    m->rx_r = m->rx_w = t;
                }
                for (uint8_t i = 0; i < n; ++i, ++t) {
                    if (t < m->rx_w) {
                        continue; // duplicate from a bridge retry
                    }
                    memcpy(m->rx_cmds[t % DOOM_MIRROR_RX_LEN], msg->cmds[i], DOOM_MIRROR_CMD_BYTES);
                    __asm volatile("dmb" ::: "memory");
                    m->rx_w = t + 1;
                    if (m->rx_w - m->rx_r > DOOM_MIRROR_RX_LEN) {
                        m->rx_r = m->rx_w - DOOM_MIRROR_RX_LEN; // roll the window
                    }
                }
                break;
            }
            case DOOM_MIRROR_MSG_START:
                m->start_in_tic   = msg->tic;
                m->start_in_skill = msg->skill;
                m->start_in_epi   = msg->epi;
                m->start_in_map   = msg->map;
                __asm volatile("dmb" ::: "memory");
                m->start_in_seq++;
                break;
            case DOOM_MIRROR_MSG_BREAK:
                m->break_in = 1;
                break;
            case DOOM_MIRROR_MSG_MENU: {
                // Readable menu mirror snapshot (count 0 = menu closed);
                // item vpatch handles travel as raw u16s in the cmds bytes.
                uint8_t n = msg->count > DOOM_MIRROR_MENU_MAX_ITEMS
                                ? DOOM_MIRROR_MENU_MAX_ITEMS : msg->count;
                memcpy(m->menu_in_items, msg->cmds, (size_t)n * sizeof(uint16_t));
                m->menu_in_item_on = msg->skill;
                __asm volatile("dmb" ::: "memory");
                m->menu_in_count = n;
                m->menu_in_seq++;
                break;
            }
            default:
                break;
        }
    }
    // The ack byte doubles as the slave's mirror status: SYNC_ACK_SIG = the
    // drone is engaged, plain SYNC_ACK = not (yet). Both count as success
    // (sync_succeeded); the master pump reads it to re-offer a missed START
    // and to log engagement transitions (round 24).
    ((poly_sync_reply_t*)out_data)->ack = doom_shim_mirror_engaged() ? SYNC_ACK_SIG : SYNC_ACK;
}
#endif // POLYKYBD_DOOM
