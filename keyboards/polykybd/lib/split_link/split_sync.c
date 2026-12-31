// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "split_sync.h"
#include "features/anim/tutorial.h"
#include "features/anim/host_tutorial.h"   // cmd 49 reports forwarded to this half (v35)
#include "keys_com/regional_flags.h"        // cmd 54 reports forwarded to this half (v50)
#include "keys_com/ime_candidates.h"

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

void rgb_matrix_update_pwm_buffers(void);

void invert_display(uint8_t r, uint8_t c, bool state);
bool key_has_display(uint8_t r, uint8_t c);

#include <stddef.h>
#include <string.h>

#include "dev/diag/power_diag.h"   // no-op unless -e POLYKYBD_POWER_DIAG=yes

// The slave's overlay decode runs on core1.
#ifndef USE_CORE1
#    error "split_sync.c requires USE_CORE1"
#endif


// Checks sizes and CRC32: SYNC_CRC32_ERR on a CRC mismatch, reply untouched on a size
// mismatch. The handler body sets the success ack.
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


// An Eden replay the master asked for, waiting for the main thread (see
// user_sync_poly_data_handler). Written by the split-protocol thread.
static volatile bool s_anim_replay_pending = false;

void split_sync_drain_anim_replay(void) {
    if (!s_anim_replay_pending) return;
    s_anim_replay_pending = false;
    // This half may have started its own Eden meanwhile; a restart stutters.
    if (!startup_anim_active()) startup_anim_start();
}

void user_sync_poly_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(poly_sync_t);
    power_diag_note_rx();   // test builds only (POLYKYBD_POWER_DIAG)
    const poly_sync_t* incoming = (const poly_sync_t *)in_data;
    const poly_sync_t* current  = get_local_state();
    if (incoming->lang != current->lang) {
        mark_settings_dirty();
    }
    // The master's awake contrast, RAM only: in host-auto mode it is the auto value,
    // and stored it made the slave boot at a stale level. The master syncs it at boot.
    if (incoming->contrast != current->contrast && incoming->contrast > DISP_OFF &&
        (incoming->flags & ((uint8_t)DISP_IDLE | (uint8_t)IDLE_TRANSITION)) == 0) {
        note_user_brightness(incoming->contrast);
    }
    // Run newly set action flags now, like the master's hid_cmd_11; deferred, they
    // would wipe the bits of a mapping that arrives before housekeeping.
    uint8_t newly_set     = (incoming->overlay_flags & ~current->overlay_flags);
    // Doom control-pad mode or weapon-pad state changed: re-render.
    bool doom_ctl_changed = incoming->doom_ctl != current->doom_ctl ||
                            incoming->doom_wpn_owned != current->doom_wpn_owned ||
                            incoming->doom_wpn_ready != current->doom_wpn_ready;
    // The master bumped the Eden replay nonce. Not while Eden runs here: at boot the
    // slave already plays it from its own marker, and a restart stutters.
    bool anim_replay = (incoming->anim_nonce != current->anim_nonce) && !startup_anim_active();
    // The unsigned-image prompt was raised or cleared: re-render.
    bool fw_confirm_changed = incoming->fw_confirm != current->fw_confirm;
    // Legend size changed: re-render now, not a housekeeping pass later.
    bool glyph_size_changed = incoming->glyph_size != current->glyph_size ||
                              incoming->glyph_place != current->glyph_place;
    // Hangul or Latin letters on the keycaps (KC_IME while the keyboard types Korean).
    bool typing_changed = incoming->typing_flags != current->typing_flags;
    // A move in the idle-screen mine sweeper -> redraw this half's cells.
    bool mines_changed = memcmp(&incoming->mines, &current->mines, sizeof(incoming->mines)) != 0;
    // AI mode, cards, states or flags changed: redraw the number row, ESC, '-' and '+'
    // (ai_mode.h).
    bool ai_changed = incoming->ai_mode != current->ai_mode ||
                      (incoming->ai_mode &&
                       (incoming->ai_flags != current->ai_flags ||
                        memcmp(incoming->ai_state, current->ai_state, sizeof(incoming->ai_state)) != 0 ||
                        memcmp(incoming->ai_slot, current->ai_slot, sizeof(incoming->ai_slot)) != 0));
    copy_local_state(incoming);
    if (doom_ctl_changed || fw_confirm_changed || glyph_size_changed || typing_changed || mines_changed || ai_changed) {
        request_disp_refresh();
    }
    // ⚠️ Record, never start, here: this runs on the split-protocol thread, and
    // startup_anim_start() writes the panels over SPI. During boot that collided with
    // the main thread's SPI and hung the slave. Housekeeping starts it.
    if (anim_replay) {
        s_anim_replay_pending = true;
    }
    // First-run tutorial: arm here too, so this half enters it from its own Eden finish.
    // ⚠️ TUT_SYNC_ARMED is a level held for all of Eden, so one lost push does not
    // leave the slave out of the tutorial.
    if (!is_usb_host_side() && tutorial_sync_says_armed(incoming->tut)) {
        poly_arm_tutorial_after_intro();
    }
    // Adopt the master's tutorial step / ripple, after copy_local_state. The slave
    // times the ripple from receipt (no shared clock).
    if (tutorial_sync_apply(incoming->tut)) {
        request_disp_refresh();
    }
    emj_apply_sync(incoming->emj_category, incoming->emj_page);
    emj_search_apply(incoming->emj_search[0], incoming->emj_search[1], incoming->emj_search[2],
                     incoming->emj_query);
    lang_apply_sync(incoming->lang_page);
    lang_apply_user_mask(incoming->user_lang_mask);
    lang_apply_user_page(incoming->user_lang_page);
    if(newly_set & OVERLAY_ACTION_FLAGS) {
        apply_overlay_action_flags(newly_set);
        // Clear the bits locally so housekeeping has nothing to do.
        access_local_state()->overlay_flags &= ~OVERLAY_ACTION_FLAGS;
        // Local now matches global, so housekeeping's state diff will not refresh.
        request_disp_refresh();
    }
    if(newly_set & BOOTLOADER_DISPLAY) {
        uprint("Slave: BOOTLOADER_DISPLAY received\n");
        display_bootloader_message();
    }
    if(newly_set & SAVE_EEPROM) {
        // Store key: deferred to housekeeping, never in this handler.
        request_eeprom_save();
        // Edge-consumed: clear locally so it doesn't linger as a diff.
        access_local_state()->overlay_flags &= ~SAVE_EEPROM;
    }
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
}

void user_sync_latin_ex_data_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(latin_sync_t);
    copy_global_latin_table((const latin_sync_t *)in_data);
    ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
    // No flash write in a split callback; the next flush stores it.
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
    // FW-6, risk accepted: `ov->segment` is not bounded here (a bad one would write
    // past the 360-byte row). Only a forged peer half could send it, and physical
    // access can flash firmware anyway. hid_cmd_10 bounds it on the master.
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
        // A whole PRC image (cmd 41); the RLE fragment state is untouched.
        uint8_t n = ov->len & (uint8_t)~PRC_BRIDGE_FLAG;
        // Valid CRC but not a valid image: refuse (a retry cannot help).
        if (n < 4 || n > COMPRESSED_MAX) {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_NACK_REFUSED;
            return;
        }
#ifdef USE_CORE1
        // core1 may still decode an RLE fragment into the same slot.
        while (core1_is_busy()) {
        }
#endif
        if (ov->adj_idx & PRC_BRIDGE_STRIP) {
            const bool ok = prc_strip_apply(ov->adj_idx & 0x3FFFu, (ov->adj_idx & PRC_BRIDGE_STRIP_FIRST) != 0,
                                            ov->compressed[0], ov->compressed[1], ov->compressed[2],
                                            ov->compressed[3], &ov->compressed[4], (uint8_t)(n - 4));
            ((poly_sync_reply_t*)out_data)->ack = ok ? SYNC_ACK : SYNC_NACK_REFUSED;
            return;
        }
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
    // KC_NO: the keycode is not bridged. visible=true: the slave has only the pool slot.
    // A first fragment is COMPRESSED_START bytes, a continuation COMPRESSED_MAX.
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

// The reclaim in config.h needs the encoder/macro regions at the write cap, not at
// DYNAMIC_KEYMAP_LAYER_COUNT.
_Static_assert(DYNAMIC_KEYMAP_ENCODER_EEPROM_ADDR ==
                   DYNAMIC_KEYMAP_EEPROM_ADDR +
                       (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2),
               "encoder map must be based on the write cap, not DYNAMIC_KEYMAP_LAYER_COUNT");
_Static_assert(DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR >
                   DYNAMIC_KEYMAP_EEPROM_ADDR +
                       (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2),
               "macro buffer must start above the capped keymap region");
// The labels are carved off the top of the macro region by an unsigned subtraction,
// which wraps instead of failing. Here, not in config.h: the C++ tests read that.
// Order first, so the subtraction is meaningful.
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

// Layers >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT are read-only for the host.
void dynamic_keymap_set_keycode_poly(uint8_t layer, uint8_t row, uint8_t column, uint16_t keycode) {
    if (layer >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT) return;
    dynamic_keymap_set_keycode(layer, row, column, keycode);
    poly_fl_row_cache_invalidate();
}

// Every stored `from` where the default now has `to` becomes `to`; remapped keys stay.
// Returns the count. Runs at boot on each half.
uint8_t dynamic_keymap_migrate_poly(uint16_t from, uint16_t to) {
    return dynamic_keymap_migrate_layers_poly(0, DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT, from, to);
}

// The same, on layers first..last-1 only.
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

// Every keymap mutation goes through a *_poly function, so none misses the cache
// invalidation.
// ⚠️ Not QMK's dynamic_keymap_reset(): it writes all 13 layers, and layers 9..12 would
// overwrite the encoder/macro regions rebased on the 9-layer offset (config.h).
// The encoder map uses the same cap; the macro buffer is zeroed (also the repair for
// QMK's unbounded reset, keys_com/board_init.c).
void dynamic_keymap_reset_poly(void) {
    for (uint8_t layer = 0; layer < DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT; layer++) {
        // ⚠️ Fed per layer: at boot this runs under the watchdog, and each layer is
        // MATRIX_ROWS * MATRIX_COLS EEPROM writes, any of which can erase.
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

// --- Keymap writes relayed to the slave (base/keymap_relay.h) ---
#define POLY_KEYMAP_STORED_BYTES (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2)
// Data bytes of one id_dynamic_keymap_set_buffer frame (report minus command, offset,
// size).
#define POLY_KEYMAP_RESYNC_CHUNK (RAW_EPSIZE - 4)
// Same as SLAVE_VERSIONS_RETRY_MS (split_fw_up.c).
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
    // Not during a transfer: an EEPROM write can stall its chunks.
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

// A bridged keymap reset, waiting for the main thread. Written by the split-protocol
// thread. Inline it took far longer than the response window, and each master retry
// restarted it.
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
                    // A retried frame only sets the flag again.
                    s_keymap_reset_pending = true;
                    break;
                case id_dynamic_keymap_set_keycode:
                    dynamic_keymap_set_keycode_poly(command_data[0], command_data[1], command_data[2], (command_data[3] << 8) | command_data[4]);
                    request_disp_refresh();
                    break;
                case id_dynamic_keymap_set_buffer: {
                    // SECURITY (FW-13): `size` is a peer byte. Refused without writing when
                    // larger than the frame (after crc32, command, offset, size) or
                    // commands[]. A frame too short for offset and size is refused before
                    // reading them: the shared RPC buffer would hold stale bytes.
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
                    // RAM only: the master re-pushes every look at boot.
                    // ⚠️ Own length check: the CRC covers `in_len - 4`, so a short
                    // frame validates and would install stale buffer bytes.
                    if (in_len < sizeof(uint32_t) + 2 + POLY_MACRO_LOOK_LEN) break;
                    {
                        poly_macro_look_t look;
                        poly_macro_look_unpack(&command_data[1], &look);
                        poly_macro_look_adopt(command_data[0], &look);
                        request_disp_refresh();
                    }
                    break;
                case POLY_KEYMAP_OP_COMBO_REC:
                    // RAM here; flash in poly_combos_drain_pending(). Own length check,
                    // as above. Refused while a flash write is pending or for an
                    // invalid record.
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
                    // Flash in user_lang_tick(); user_lang_slave_msg() checks every
                    // field against the frame length.
                    refused = !user_lang_slave_msg(data->commands[0], command_data,
                                                   (uint8_t)(in_len - sizeof(uint32_t) - 1u));
                    break;
                case id_custom_save: //handle the same way
                case 'P':
                    if (command_data[0] == 49) {
                        // Cmd 49, forwarded whole (docs/protocol/split-sync.md, "Host
                        // state goes to the slave as the report"); host_tutorial_tick().
                        refused = !host_tutorial_slave_receive(data->commands,
                                                               (uint8_t)(in_len - sizeof(uint32_t)));
                    } else if (command_data[0] == REGIONAL_CMD) {
                        // Cmd 54, forwarded whole; applied in regional_flags_tick().
                        refused = !regional_flags_slave_receive(data->commands,
                                                                (uint8_t)(in_len - sizeof(uint32_t)));
                    } else if (command_data[0] == IME_CMD) {
                        // Cmd 55, the candidate list; applied in ime_candidates_tick().
                        refused = !ime_candidates_slave_receive(data->commands,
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

// MRU recents share the overlay-map transaction id, dispatched by size (QMK's
// 32-transaction limit), so the sizes must differ.
_Static_assert(MRU_SYNC_BYTES != sizeof(overlay_map_sync_t),
               "MRU and overlay-map payloads must differ in size (shared transaction id)");
#ifdef POLYKYBD_DOOM
// The doom mirror messages too (overlay-map commands are frozen in game mode).
_Static_assert(sizeof(doom_mirror_msg_t) != sizeof(overlay_map_sync_t) &&
               sizeof(doom_mirror_msg_t) != MRU_SYNC_BYTES,
               "doom mirror payload must differ in size (shared transaction id)");
#endif

// Also MRU snapshots and doom mirror messages, by size.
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
        // cmd 42: icons from this half's library (a pool write, no SPI). Refused when
        // any pair failed, so the host uploads bitmaps instead.
#ifdef USE_CORE1
        // core1 may still decode an RLE fragment into the pool.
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
    // Render only for an on-screen position; DISPLAY_OVERLAYS shows the rest later.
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
            mru_apply_sync(data->emoji, data->lang, data->lang_hi);
            request_disp_refresh();   // redraw the recents row on the slave
            ((poly_sync_reply_t*)out_data)->ack = SYNC_ACK;
        } else {
            ((poly_sync_reply_t*)out_data)->ack = SYNC_CRC32_ERR;
        }
    }
}


#ifdef POLYKYBD_DOOM
// Doom lockstep mirror (doom/doom_mirror.h). Without game mode the arena does not
// exist: ACK and drop; the window realigns on the first message of the session.
void user_sync_doom_mirror_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    SYNC_VALIDATE_OR_RETURN(doom_mirror_msg_t);
    const doom_mirror_msg_t* msg = (const doom_mirror_msg_t *)in_data;
    // ⚠️ Widens alignment (qmk#258). Safe: DOOM_ARENA_MIRROR_OFF is asserted 4-aligned
    // (doom_arena.h). doom_arena_at()'s signature is the pack ABI, so the warning is
    // suppressed for this line only.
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
                    // Gap (no session here, or the master's ring reset): realign. A
                    // consumer across the gap sees it via rx_r and freezes.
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
    // SYNC_ACK_SIG: drone engaged; SYNC_ACK: not yet. Both succeed; the master uses
    // it to re-offer a missed START.
    ((poly_sync_reply_t*)out_data)->ack = doom_shim_mirror_engaged() ? SYNC_ACK_SIG : SYNC_ACK;
}
#endif // POLYKYBD_DOOM
