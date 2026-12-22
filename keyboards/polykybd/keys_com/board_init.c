// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Board init: keyboard_pre_init_user(), keyboard_post_init_user() and its post_init_*()
// steps in boot order, eeconfig_init_kb() / eeconfig_init_user() and oled_init_user().
// The splash steps and boot sub-steps are what a hang report names.

#include QMK_KEYBOARD_H

#include <string.h>
#include <transactions.h>

#include "print.h"
#include "eeprom.h"
#include "nvm_eeprom_eeconfig_internal.h"   // EECONFIG_BASE_SIZE in DYNAMIC_KEYMAP_EEPROM_ADDR
#if defined(RGB_MATRIX_ENABLE) && defined(WS2812_VENDOR)
#    include "ws2812.h"
#endif

#include "poly_keymap.h"
#include "base/com.h"
#include "base/fontpack.h"
#include "base/hand_stamp.h"
#include "base/overlay.h"
#include "dev/diag/crash_test.h"
#include "dev/diag/usb_stress.h"
#include "features/anim/startup_anim.h"
#include "features/emoji/emoji_layer.h"
#include "lang/lang_lut.h"
#include "lang/lang_lut_ext.h"
#include "lib/display/multicore_exec.h"
#include "lib/drivers/crash_record.h"
#include "lib/drivers/disp_array.h"
#include "lib/drivers/e2prom.h"
#include "lib/drivers/fw_staging.h"
#include "lib/drivers/helpers.h"
#include "lib/drivers/hw_uid.h"
#include "lib/fw_update/split_fw_up.h"
#include "lib/split_link/bridge_helper.h"
#include "lib/split_link/side.h"
#include "lib/split_link/slave_data.h"
#include "lib/split_link/split_sync.h"
#include "lib/system/boot_diag.h"
#include "lib/system/poly_util.h"
#include "lib/system/state.h"
#include "polymod_core1.h"
#ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
#    include "polymod_ltr559.h"
#endif
#include "keys_com/layers.h"
#include "keycode_helper.h"
#include "lang_layer.h"
#include "mru.h"
#include "poly_combos.h"
#include "keys_com/user_lang.h"
#include "keys_com/poly_keymap_internal.h"   // kcl_lang_index(), kcl_for_lang()
#include "features/anim/screen_fx.h"   // user_sync_fx_data_handler() (cmd 52, v42)
#include "poly_macro.h"
#include "poly_keymap_internal.h"

static enum lang_layer g_lang_init = INIT_LANG;

#ifdef POLY_DUMMY_TXN_TEST
// split42 experiment: no-op handlers that grow NUM_TOTAL_TRANSACTIONS by 3 without the
// pointing device. Never invoked.
static void user_sync_dummy_handler(uint8_t in_len, const void* in_data, uint8_t out_len, void* out_data) {
    (void)in_len; (void)in_data; (void)out_len; (void)out_data;
}
#endif

#ifdef FW_UP_BOOT_TRACE
// Diagnostic only (build with -DFW_UP_BOOT_TRACE): overwrite the keycaps with a
// single digit at boot milestones so a hang in early boot is visible — the last
// digit shown on each half tells us how far that half got before it stopped.
static void boot_trace(const uint32_t* digit) {
    clear_all_displays();
    display_message(1, 1, digit, poly_heavy_font());
}
#endif

// ---- keyboard_post_init_user(), in the order it runs -----------------------------

// Tables from flash and EEPROM before anything draws: MIDI octave, handedness repair,
// combos, macro labels.
static void post_init_tables(void) {
#ifdef MIDI_ENABLE
    // QMK starts at octave index 4 (OCTAVE_2), where MI_C plays MIDI note 48, C3. One
    // index higher puts MI_C on middle C (60, C4), which is what the MIDI layer's home
    // row is drawn as. setup_midi() already ran from protocol_pre_init().
    midi_config.octave = QK_MIDI_OCTAVE_3 - MIDI_OCTAVE_MIN;
#endif
    // Put the EEPROM handedness byte back when the flash stamp outvoted it, so a
    // downgrade to firmware without the stamp picks the right side. Not in pre_init:
    // quantum_init() runs in between and may erase the store. Before
    // emit_boot_banner(), which reports the repair.
    poly_hand_post_init();
    poly_combos_init();   // cmd 48: this half's flash sector into QMK's tables
    user_lang_init();     // cmd 51: this half's user language slots
    // Labels are in RAM on both halves. Each half loads its own EEPROM copy, then the
    // master overwrites the slave's over the link.
    poly_macro_labels_load();
    // Give the slots nothing has claimed their stock look, so a keyboard that has never
    // met the host app still shows sixteen tellable-apart macro keycaps rather than
    // sixteen "M<n>" ones. Writes EEPROM only on the boot that finds a slot empty.
    poly_macro_seed_defaults();
    // Queue them all; a label's bit clears only on a real ACK, so the queue drains once
    // the slave answers.
    poly_macro_labels_mark_all_dirty();
#ifdef FW_UP_BOOT_TRACE
    boot_trace(U"1");
#endif
}

// QMK debug flags (debug_enable: POLYKYBD_DEBUG builds start with it on) and the
// pointing device CPI.
static void post_init_debug_flags(void) {
    // SECURITY: default off. debug_enable gates keystroke logging to the HID console
    // (process_record_user), cmd 14 key injection and VIA switch matrix state. Turn it
    // on with DB_TOGG (physical access). POLYKYBD_DEBUG test builds start with it on.
#ifdef POLYKYBD_DEBUG
    debug_enable = true;
#else
    debug_enable = false;
#endif
    debug_matrix = false;
    debug_keyboard = false;
    debug_mouse = false;

    //pointing_device_set_cpi(20000);
#if defined(POINTING_DEVICE_ENABLE)
    pointing_device_set_cpi(650);
#endif
    //pimoroni_trackball_set_rgbw(0,0,255,100);
}

// The default layer, this half's role and side, the boot banner (splash step 2) and
// the LTR-559 report.
static void post_init_layers_and_side(void) {
    layer_state_t default_layer = persistent_default_layer_get();
    access_local_layer()->def_layer = default_layer;
    access_local_state()->unicode_mode = get_unicode_input_mode();
    layer_reset_to(default_layer);
    g_force_layer_resync = true;   // push this boot's default layer to the slave
    g_force_resync_tries = FORCE_LAYER_RESYNC_TRIES;  // (re-arm the bounded budget)

    //set these values, they will never change
    set_com_state(is_keyboard_master() ? USB_HOST : BRIDGE);
    set_side(is_keyboard_left() ? LEFT_SIDE : RIGHT_SIDE);

    emit_boot_banner();   // one-shot at boot; housekeeping re-emits for a late console
    crash_record_emit_lines();   // `crash: side=master ...` when this boot followed a crash
    crash_test_announce();       // TEST BUILDS ONLY: list the deliberate-crash chords

    // Boot-splash progress: reaching post_init proves QMK's split/USB init got
    // past the point where the fw-apply "slave not rebooted" hang stalls. Reveal
    // the next glyph here (right after set_side, so is_left_side() is valid).
    splash_progress(2);

#ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
    // The module's post_init hook has already probed the sensor (QMK runs
    // keyboard_post_init_modules() first). Both halves probe; the half that finds it
    // uses it.
    if (ltr559_available()) {
        uprint("LTR-559 sensor detected.\n");
    }
#endif
}

// Encoder pins, the emoji/language/MRU tables, the overlay pool, and core1 (splash
// steps 3 to 5).
static void post_init_peripherals_and_core1(void) {
    //encoder pins
    gpio_set_pin_input_high(GP25);
    gpio_set_pin_input_high(GP29);

    //srand(halGetCounterValue());

    emj_init();
    lang_init();
    mru_init();
    splash_progress(3);                 // language/emoji/MRU init done

    reset_overlay_pool();
    clear_display_has_overlay();
    //standard mapping is 1:1
    reset_display_to_pool();

#ifdef FW_UP_BOOT_TRACE
    boot_trace(U"2");
#endif
    splash_progress(4);                 // before core1 launch
#ifdef USE_CORE1
    g_core1_entered = 0u;
    multicore_launch_core1();
#endif
#ifdef FW_UP_BOOT_TRACE
    boot_trace(U"3");
#endif
    splash_progress(5);                 // core1 up
}

// The split-link RPCs and fw-staging (boot sub-steps 1 to 4, splash step 6).
static void post_init_split_rpcs(void) {
    // ⚠️ Sub-steps: boot hangs have repeatedly landed between 63% and 75%, right after
    // core1 is launched. The sub-step names the call.
    boot_substep(1, 4);                    // core1 launched, about to register RPCs
    transaction_register_rpc(USER_SYNC_POLY_DATA,           user_sync_poly_data_handler);
    transaction_register_rpc(USER_SYNC_LAYER_DATA,          user_sync_layer_data_handler);
    transaction_register_rpc(USER_SYNC_LASTKEY_DATA,        user_sync_lastkey_data_handler);
    transaction_register_rpc(USER_SYNC_LATIN_EX_DATA,       user_sync_latin_ex_data_handler);
    transaction_register_rpc(USER_SYNC_OVERLAY_DATA,        user_sync_overlay_data_handler);
    transaction_register_rpc(USER_SYNC_COMPRESSED_DATA,     user_sync_compressed_overlay_data_handler);
    transaction_register_rpc(USER_SYNC_ROI_DATA,            user_sync_roi_data_handler);
    transaction_register_rpc(USER_SYNC_DYNAMIC_KEYMAP_DATA, user_sync_dynamic_keymap_data_handler);
    transaction_register_rpc(USER_SYNC_OVERLAY_MAP_DATA,    user_sync_overlay_map_data_handler);
    transaction_register_rpc(USER_SYNC_FLASH_STAGE,         user_sync_flash_stage_handler);
    transaction_register_rpc(USER_SYNC_RESET,               user_sync_reset_handler);
    transaction_register_rpc(USER_SYNC_FX_DATA,             user_sync_fx_data_handler);   // cmd 52 (v42)
    boot_substep(2, 4);         // the 11 poly RPCs are registered
    slave_data_register();   // USER_SYNC_SLAVE_DATA: LTR-559 sensor pull + the slave crash record
#ifdef POLY_DUMMY_TXN_TEST
    // Root-cause experiment: register 3 no-op transactions so NUM_TOTAL_TRANSACTIONS
    // grows by 3 (matching the working pointing build) without the pointing device.
    // They are never executed — only their existence changes the transaction count.
    transaction_register_rpc(USER_SYNC_DUMMY1, user_sync_dummy_handler);
    transaction_register_rpc(USER_SYNC_DUMMY2, user_sync_dummy_handler);
    transaction_register_rpc(USER_SYNC_DUMMY3, user_sync_dummy_handler);
#endif

    boot_substep(3, 4);                    // slave_data_register() returned
    fw_staging_init();
    boot_substep(4, 4);                    // fw_staging_init() returned (apply-log + done-record read)
    splash_progress(6);                 // split RPCs registered, fw-staging up
}
// Writes one stored keycode (big-endian, as QMK stores it) with one 2-byte EEPROM
// write; QMK's setters write the bytes separately, and a reset in between leaves an
// unknown keycode. With wear levelling a write of up to 5 bytes is one log entry.
// Falls back to QMK's setter when the read-back differs.
// ⚠️ Known limit: the RP2040 log entry is three 16-bit flash programs; a reset between
// the second and third reads back as KCL_ENUS. First boot only.
static void migrate_word(uintptr_t addr, uint16_t keycode, bool is_key, uint8_t layer, uint8_t a, uint8_t b) {
    const uint8_t be[2] = {(uint8_t)(keycode >> 8), (uint8_t)(keycode & 0xFFu)};
    eeprom_update_block(be, (void *)addr, sizeof(be));
    if (is_key) {
        if (dynamic_keymap_get_keycode(layer, a, b) != keycode) dynamic_keymap_set_keycode_poly(layer, a, b, keycode);
    }
#if defined(ENCODER_MAP_ENABLE) && defined(NUM_ENCODERS)
    else if (dynamic_keymap_get_encoder(layer, a, b != 0u) != keycode) {
        dynamic_keymap_set_encoder(layer, a, b != 0u, keycode);
    }
#endif
}

// KEYMAP_MIG_LANG_A000: rewrite every stored old language keycode (keymap layers and
// the encoder map) to KCL_ENUS + LANG index. Returns how many keys changed, at most 255.
static uint8_t migrate_lang_keycodes(void) {
    uint8_t moved = 0;
    for (uint8_t layer = 0; layer < DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT; layer++) {
        crash_watchdog_feed();
        for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
            for (uint8_t col = 0; col < MATRIX_COLS; col++) {
                const int16_t li = kcl_old_lang_index(dynamic_keymap_get_keycode(layer, row, col));
                if (li >= 0) {
                    const uintptr_t addr = (uintptr_t)DYNAMIC_KEYMAP_EEPROM_ADDR
                        + ((uintptr_t)layer * MATRIX_ROWS * MATRIX_COLS + (uintptr_t)row * MATRIX_COLS + col) * 2u;
                    migrate_word(addr, kcl_for_lang((poly_lang_t)li), true, layer, row, col);
                    if (moved < 255) moved++;
                }
            }
        }
#if defined(ENCODER_MAP_ENABLE) && defined(NUM_ENCODERS)
        for (uint8_t e = 0; e < NUM_ENCODERS; e++) {
            for (uint8_t cw = 0; cw < 2; cw++) {
                const int16_t li = kcl_old_lang_index(dynamic_keymap_get_encoder(layer, e, cw));
                if (li >= 0) {
                    // dynamic_keymap_encoder_to_eeprom_address(): clockwise first.
                    const uintptr_t addr = (uintptr_t)DYNAMIC_KEYMAP_ENCODER_EEPROM_ADDR
                        + ((uintptr_t)layer * NUM_ENCODERS + e) * 4u + (cw ? 0u : 2u);
                    migrate_word(addr, kcl_for_lang((poly_lang_t)li), false, layer, e, cw);
                    if (moved < 255) moved++;
                }
            }
        }
#endif
    }
    poly_fl_row_cache_invalidate();
    return moved;
}


// The persisted settings from the user EEPROM block: language, brightness, idle,
// tap terms, Auto Shift, glyph script and size, emoji search mode.
static void post_init_load_settings(poly_eeconf_t* ee) {
    poly_sync_t* local_state = access_local_state();
    // Checked: a stored number past the built-ins is a user slot that may have been
    // cleared since, and a built-in may now be overridden by a slot (user_lang.h).
    local_state->lang = lang_resolve(eeconf_lang(ee));
    local_state->contrast = ee->brightness;
    note_user_brightness(ee->brightness);
    // If host-auto brightness was on before the reboot, come up in auto mode at the
    // last auto value (overrides local_state->contrast).
    load_auto_brightness(ee->auto_brightness);
    note_idle_style(ee->idle_style);
    note_idle_timeout(ee->idle_timeout);   // BEFORE the banner below, which prints it
    // The tail bytes (tapping_term..emj_search_mode) may hold old keymap data on a
    // board older than 2026-08-13 (state.h, tail_fmt): use their "never chosen"
    // value and stamp the marker, once.
    if (ee->tail_fmt != TAIL_FMT_OK) {
        uprintf("Settings tail unmarked (tail_fmt 0x%02X): tap terms and emoji search mode reset to defaults\n",
                (unsigned)ee->tail_fmt);
        ee->tapping_term    = 0;
        ee->flow_tap_term   = 0;
        ee->emj_search_mode = 0;
        stamp_tail_fmt();
    }
    note_poly_tap_terms(tapping_term_unpack(ee->tapping_term), flow_tap_term_unpack(ee->flow_tap_term));
    // auto_shift is after tail_fmt, so it has its own marker (state.h, tail2_fmt).
    if (ee->tail2_fmt != TAIL2_FMT_OK) {
        ee->auto_shift = 0;
        stamp_tail2_fmt();
    }
    note_poly_auto_shift(auto_shift_unpack_on(ee->auto_shift), auto_shift_unpack_ms(ee->auto_shift));
    // turn_off has its own marker too (state.h, tail3_fmt). BEFORE the banner,
    // which prints the turn-off deadline.
    if (ee->tail3_fmt != TAIL3_FMT_OK) {
        ee->turn_off = 0;
        stamp_tail3_fmt();
    }
    note_turn_off(turn_off_unpack(ee->turn_off));
    // The regional flag mask has its own marker too (state.h, tail5_fmt).
    if (ee->tail5_fmt != TAIL5_FMT_OK) {
        memset(ee->regional_mask, 0, sizeof(ee->regional_mask));
        stamp_tail5_fmt();
    }
    uint64_t regional = 0;
    for (uint8_t i = 0; i < sizeof(ee->regional_mask); i++) {
        regional |= (uint64_t)ee->regional_mask[i] << (8u * i);
    }
    note_regional_mask(regional);
    emit_idle_config();   // the style is only known here — the banner tick re-emits it
    note_glyph_script(ee->glyph_script);
    note_glyph_size(ee->glyph_size);
    note_glyph_place(ee->glyph_place);
    note_emj_search_mode(ee->emj_search_mode);
}

// The stored keymap's format check and its one-time migrations.
static void post_init_keymap_storage(poly_eeconf_t* ee) {
    // The dynamic keymap is stored by layer index and QMK does not version it, so a
    // build with a shifted layer enum would read the wrong layers. Discard it once and
    // stamp the revision. Here, not in eeconfig_init_user(): the keymap survives a
    // user-data re-init.
    // ⚠️ The discard writes a few kB while USB enumerates; a wear-levelling erase masks
    // the USB interrupt for tens of ms (docs/build/upstream-patches.md -> "ChibiOS-Contrib
    // RP2040 USB driver"). No console yet, so it is timed and reported on the banner
    // tick (note_keymap_storage).
    const uint8_t  stored_fmt = ee->keymap_layers_fmt;
    const bool     need_reset = (stored_fmt != KEYMAP_STORAGE_CURRENT);
    const uint32_t reset_t0   = timer_read32();
    if (need_reset) {
        uprintf("Keymap layer enum changed (fmt %u) - resetting dynamic keymap\n",
                (unsigned)stored_fmt);
        // The late-boot watchdog guard is armed here (boot_diag.c, from step 5): give
        // this one-time rewrite of a few kB of EEPROM the full CRASH_WATCHDOG_MS.
        crash_watchdog_feed();
        dynamic_keymap_reset_poly();
        stamp_keymap_layers_fmt();
    }
    note_keymap_storage(stored_fmt, need_reset,
                        need_reset ? timer_elapsed32(reset_t0) : 0);
    // split72 defaults have the AI key where Hyper was. A stored keymap gets it once:
    // only keys still holding Hyper there change (state.h, keymap_mig).
    if (ee->keymap_mig < KEYMAP_MIG_AI_KEY) {
        const uint8_t moved = dynamic_keymap_migrate_poly(KC_HYPR, KC_AI);
        stamp_keymap_mig(KEYMAP_MIG_AI_KEY);
        note_keymap_migration(KEYMAP_MIG_AI_KEY, moved);   // printed on the banner tick
    }
    // Fn + the key above the right Shift opens the MIDI layer. Change a stored _FL once,
    // only where that key is still transparent; the utility layer is not touched.
    if (ee->keymap_mig < KEYMAP_MIG_FN_MIDI) {
        const uint8_t moved = dynamic_keymap_migrate_layers_poly(_FL, _FL + 1, KC_TRNS, TO(_ML));
        stamp_keymap_mig(KEYMAP_MIG_FN_MIDI);
        note_keymap_migration(KEYMAP_MIG_FN_MIDI, moved);
    }
    // The language keycodes moved to KCL_ENUS (0xA000) + LANG index (protocol 47).
    // Every stored old value is rewritten to its new one once. The firmware no longer
    // reads the old values, and their ranges are free for new keycodes.
    if (ee->keymap_mig < KEYMAP_MIG_LANG_A000) {
        const uint8_t moved = migrate_lang_keycodes();
        stamp_keymap_mig(KEYMAP_MIG_LANG_A000);
        note_keymap_migration(KEYMAP_MIG_LANG_A000, moved);
    }
}

// The OS state and the synced fields the first render reads.
static void post_init_seed_state(poly_eeconf_t* ee) {
    poly_sync_t* local_state = access_local_state();
    // Restore the active-OS state (auto by default; a manual pin sticks) and seed
    // local_state->active_os for the first render.
    load_os_state(ee->os_state);
    // Seed with the same OS|auto-flag encoding housekeeping uses, so the first
    // render/sync before housekeeping runs shows the correct auto/pin badge.
    local_state->active_os = (uint8_t)(get_active_os() | (get_os_auto_mode() ? POLY_OS_AUTO_FLAG : 0));
    // Seed the glyph-script override so the first render reflects the persisted script.
    local_state->glyph_script = get_glyph_script();
    local_state->idle_style   = get_idle_style();
    local_state->idle_timeout = get_idle_timeout();
    // Same for the legend size, so the first render is already at the chosen size.
    local_state->glyph_size = get_glyph_size();
    local_state->glyph_place = get_glyph_place();
#ifdef RGB_MATRIX_ENABLE
    local_state->flags = set_flag(STATUS_DISP_ON, RGB_ON, rgb_matrix_is_enabled());
#else
    local_state->flags = STATUS_DISP_ON;   // no RGB on this variant
#endif
}

// The persisted Intl latin picks and assignments: migrate and normalise.
static void post_init_latin_table(poly_eeconf_t* ee) {
    // Normalise the persisted variation picks: a nibble can name an empty or missing
    // slot. latin_variation() falls back to slot 0 anyway; rewriting stops a dead index
    // from being carried forward.
    latin_sync_t* latin_table = access_global_latin_table();
    bool latin_normalised = false;
    // ⚠️ Gate the assignment map on the version byte, never on the bytes: wear levelling
    // returns cleared bytes as zero, not 0xFF, so an unwritten map reads as "every key
    // hosts letter 0". LATIN_PICK_ASSIGN_OK is stamped only together with the field.
    // ⚠️ The letter block is copied at LATIN_*_BASE_BYTES, not sizeof() (state.h). The
    // punctuation half is filled from the ext block below unconditionally: 26 x 6 bits
    // is not byte-aligned, so the last base byte has four bits of punctuation.
    if(ee->latin_pick_migrated == LATIN_PICK_ASSIGN_OK) {
        memcpy(latin_table->assign, ee->latin_assign, LATIN_ASSIGN_BASE_BYTES);
    } else {
        // Includes LATIN_PICK_INTERLEAVED, whose stored map is the persisted
        // all-zero garbage described in state.h — discarding it is the recovery.
        memset(latin_table->assign, LATIN_ASSIGN_FILL, sizeof(latin_table->assign));
        latin_normalised = true;           // re-stamp at the next flush
    }
    if(ee->latin_pick_migrated == LATIN_PICK_ASSIGN_OK ||
       ee->latin_pick_migrated == LATIN_PICK_INTERLEAVED) {
        memcpy(latin_table->ex, ee->latin_ex_wide, LATIN_PICK_BASE_BYTES);
    } else if(ee->latin_pick_migrated == LATIN_PICK_MIGRATED) {
        // Re-index case-BLOCKED (case*26 + letter) to case-INTERLEAVED (slot*2 +
        // case). Same 52 values, same width -- only the field numbering moves, so
        // every pick is preserved.
        memset(latin_table->ex, 0, sizeof(latin_table->ex));
        for(uint8_t i = 0; i < 26; i++) {
            latin_pick_set(latin_table->ex, latin_pick_field(i, true),  latin_bits_get(ee->latin_ex_wide, LATIN_PICK_BASE_BYTES, i));
            latin_pick_set(latin_table->ex, latin_pick_field(i, false), latin_bits_get(ee->latin_ex_wide, LATIN_PICK_BASE_BYTES, (uint8_t)(26 + i)));
        }
        latin_normalised = true;           // force the flush that stamps the new version
    } else {
        // One-time widening of the legacy nibble pairs (one byte per letter, high
        // nibble = uppercase) into the 6-bit fields. Every legacy value is < 16 so
        // it lands in the wider field unchanged and the user keeps their picks.
        memset(latin_table->ex, 0, sizeof(latin_table->ex));
        for(uint8_t i = 0; i < 26; i++) {
            latin_pick_set(latin_table->ex, latin_pick_field(i, true),  (uint8_t)(ee->latin_ex[i] >> 4));
            latin_pick_set(latin_table->ex, latin_pick_field(i, false), (uint8_t)(ee->latin_ex[i] & 0x0F));
        }
        latin_normalised = true;
    }
    // The punctuation targets, from their own block, gated on the format byte for the
    // same reason (cleared EEPROM reads as zeros).
    if(ee->latin_ext_fmt == LATIN_EXT_OK) {
        memcpy(latin_table->ex + LATIN_PICK_BASE_BYTES, ee->latin_ex_ext, LATIN_PICK_EXT_BYTES);
        for(uint8_t i = 0; i < LATIN_PUNCT_TARGETS; i++) {
            latin_assign_set(latin_table->assign, (uint8_t)(LATIN_LETTER_TARGETS + i),
                             latin_bits_get(ee->latin_assign_ext, LATIN_ASSIGN_EXT_BYTES, i));
        }
    } else {
        memset(latin_table->ex + LATIN_PICK_BASE_BYTES, 0, LATIN_PICK_EXT_BYTES);
        for(uint8_t i = 0; i < LATIN_PUNCT_TARGETS; i++) {
            latin_assign_set(latin_table->assign, (uint8_t)(LATIN_LETTER_TARGETS + i), LATIN_ASSIGN_NONE);
        }
        latin_normalised = true;           // stamp the ext block at the next flush
    }
    // ⚠️ Validate each pick against the row its key hosts, not the field index.
    for(uint8_t slot = 0; slot < LATIN_TARGETS; slot++) {
        const int8_t letter = latin_assign_get(latin_table->assign, slot);
        for(uint8_t c = 0; c < 2; c++) {
            const bool    upper = (c == 0);
            const uint8_t field = latin_pick_field(slot, upper);
            const uint8_t idx   = latin_pick_get(latin_table->ex, field);
            // An unassigned punctuation key hosts no row at all, so there is nothing
            // to validate against — its pick must simply be 0, ready for whatever it
            // is later mapped to.
            const bool bad = (letter < 0)
                                 ? (idx != 0)
                                 : (idx >= LATIN_EX_VARIATIONS ||
                                    latin_ex_map[(uint8_t)((upper ? 0 : 26) + letter)][idx] == NULL);
            if(bad) {
                latin_pick_set(latin_table->ex, field, 0);
                latin_normalised = true;
            }
        }
    }
    if(latin_normalised) {
        // The normalised bytes are already in g_latin; schedule a flush only on a real
        // change, to avoid an EEPROM write on every boot.
        mark_latin_dirty();
    }
}

// QMK calls this once after reset. It runs the post_init_*() steps above in boot
// order, then the displays, the first-run intro and the watchdog.
void keyboard_post_init_user(void) {
    post_init_tables();
    post_init_debug_flags();
    post_init_layers_and_side();
    post_init_peripherals_and_core1();
    post_init_split_rpcs();
    poly_eeconf_t ee = load_user_eeconf();
    post_init_load_settings(&ee);
    post_init_keymap_storage(&ee);
    post_init_seed_state(&ee);
    post_init_latin_table(&ee);
    poly_sync_t* local_state = access_local_state();
    // Restore the MRU recents and schedule a one-time push to the slave half.
    const uint8_t *mru_lo, *mru_hi;
    eeconf_mru_lang(&ee, &mru_lo, &mru_hi);
    mru_load(ee.mru_emoji, mru_lo, mru_hi);
    splash_progress(7);                 // EEPROM config (brightness/lang/OS/MRU) loaded

    set_displays(local_state->contrast, false);   // active brightness (auto value if restored, else manual)
    // Bring the status panel to the stored brightness: QMK's oled_init() sets
    // OLED_BRIGHTNESS unconditionally.
    oled_set_brightness(status_oled_level(false));

    // One-time startup animation: on the very first boot (fresh EEPROM), play the
    // procedural intro once, then persist BOOT_INTRO_DONE (in the housekeeping
    // finish edge). Each half reads its own flag and animates its own keycaps.
    note_boot_flags(ee.boot_flags);
#ifdef FW_UP_BOOT_TRACE
    boot_trace(U"4");
#endif
    splash_progress(SPLASH_DONE);       // boot complete: full splash, dwell, then legends
    // First-run experience: Eden, then the tutorial. boot_intro_pending() reads the
    // EEPROM marker, stamped when the tutorial is seen or skipped; it survives a
    // firmware flash. On by default (`-e POLYKYBD_BOOT_INTRO=no` opts out; HIL images
    // default off, rules.mk).
    // ⚠️ The slave's poly-sync handler only records the Eden request; housekeeping
    // starts it (split_sync_drain_anim_replay()). Starting it on the split-protocol
    // thread raced the keycap SPI bus and hung the slave in spiSend().
#if defined(POLYKYBD_BOOT_INTRO) || defined(POLYKYBD_TUTORIAL_TEST)
    // The test build respects the marker too, keyed to the build (boot_done_value() in
    // state.c), so each new image plays once. It uses the Eden hand-off (ARMED set
    // here), never a start from each half's own timer.
    const bool first_run = boot_intro_pending();
#    ifdef POLYKYBD_TUTORIAL_TEST
    uprintf("Tutorial TEST build: first-run %s\n", first_run ? "pending" : "already played");
#    endif
    if (first_run) {
        arm_tutorial_after_intro();
        startup_anim_start();
        // ⚠️ The master's marker decides for both halves: the nonce replays Eden on the
        // slave (split_sync.c's anim_replay). is_keyboard_master(), not
        // is_usb_host_side(): the bridge role is not known this early.
        if (is_keyboard_master()) local_state->anim_nonce++;
    }
#endif
    // LAST: arm the hardware watchdog. Everything above may block for seconds
    // (the keymap discard, the splash dwell); from here on housekeeping feeds it
    // every pass and a hang becomes a reset with a `kind=watchdog` crash record.
    crash_watchdog_start();
}

// Pre-initialization setup: initializes display hardware, loads EEPROM config, shows splash screen.
void keyboard_pre_init_user(void) {
    // First, before any init: did the previous run crash? Captures the NOLOAD record
    // and reset cause and stamps phase BOOT. ⚠️ Its flash write takes no core1 lockout,
    // which is safe only before multicore_launch_core1() (crash_record.h).
    crash_record_init();

#if defined(RGB_MATRIX_ENABLE) && defined(WS2812_VENDOR)
    // Blank the LEDs now: QMK's rgb_matrix_init() runs after split_pre_init(), where a
    // Rev.2 slave waits 2 s for USB, so the apply cue stayed on longer there.
    ws2812_init();
    ws2812_set_color_all(0, 0, 0);
    ws2812_flush();
#endif

    // Resolve handedness while the EEPROM's verdict is readable: keyboard_init() later
    // runs quantum_init(), which may erase the store, and then a wipe is invisible to
    // poly_hand_decide(). No core1 lockout needed yet.
    // Provisioning build (-e POLYKYBD_FORCE_HAND=left|right): stamp the side first, so
    // poly_hand_boot_init() reads it back as SRC_STAMP. Plain #ifs: OPT_DEFS passes
    // these without a value.
#if defined(POLYKYBD_FORCE_HAND_LEFT)
    poly_hand_force_stamp(true);
#elif defined(POLYKYBD_FORCE_HAND_RIGHT)
    poly_hand_force_stamp(false);
#endif
    poly_hand_boot_init();

    // The flash unique ID for cmd 50. A flash command, so it runs here, before
    // core1 exists (lib/drivers/hw_uid.h).
    poly_hw_uid_boot_init();

    // Load the external-flash font pack and assemble g_all_fonts = resident ++
    // pack BEFORE the first render (show_splash_screen() below draws keycaps).
    // No valid pack (erased/corrupt/ABI mismatch) -> resident-only fonts.
    fontpack_init(RESIDENT_FONTS, resident_font_count);

    kdisp_hw_setup();
    kdisp_init(NUM_SHIFT_REGISTERS);
    peripherals_reset();
    kdisp_setup(true);

    select_all_displays();
    kdisp_scroll_vlines(47);
    kdisp_scroll_modehv(true, 3, 1);
    kdisp_scroll(false);

    reset_all_states_and_layers();

    set_displays(50, false);
    set_local_last_latin_keycode(0);
    // Resolve the side before the splash so each half shows its own logo.
    // poly_hand_is_left() is a cached read here. ⚠️ No eeconfig access this early: it
    // can see eeconfig as "not enabled" and format the whole emulated EEPROM.
    set_side(poly_hand_is_left() ? LEFT_SIDE : RIGHT_SIDE);
    show_splash_screen();
#ifdef FW_UP_BOOT_TRACE
    boot_trace(U"0");
#endif

    gpio_set_pin_input_high(I2C1_SDA_PIN);

    // Test builds only (-e POLYKYBD_USB_STRESS=yes): last in pre_init, so its
    // interrupt-masked windows start just before protocol_pre_init() connects USB
    // and never overlap the flash writes above.
    usb_stress_start();
}

// Runs right after QMK's dynamic_keymap_reset() in eeconfig_init_quantum(), which
// writes layers 9..12 over the encoder map and macros (config.h). We repair it here:
// dynamic_keymap_reset_poly() rewrites layers 0..8 and the encoder map from flash and
// zeroes the macro buffer. eeprom_update_byte() writes only changed bytes.
void eeconfig_init_kb(void) {
    // Replicate what the weak default does before adding the repair -- overriding it
    // replaces the whole body, and dropping either half here would be silent
    // (eeconfig.c, EECONFIG_KB_DATA_SIZE == 0 branch).
    eeconfig_update_kb(0);
    dynamic_keymap_reset_poly();
    eeconfig_init_user();
}

// Initializes EEPROM configuration with default language, brightness, and latin extension settings.
void eeconfig_init_user(void) {
    uprint("Init EE config\n");
    // Zero the WHOLE struct: the write below is a full-struct write, but not every
    // field is assigned here (os_state, glyph_script, boot_flags are not), so an
    // uninitialised local would persist stack garbage into a fresh EEPROM for those.
    poly_eeconf_t ee = {0};
    ee.lang = lang_to_byte((poly_lang_t)g_lang_init);
    ee.lang16_lo = (uint8_t)((poly_lang_t)g_lang_init & 0xFFu);
    ee.lang16_hi = (uint8_t)((poly_lang_t)g_lang_init >> 8);
    ee.tail4_fmt = TAIL4_FMT_LANG16;
    ee.brightness = ~FULL_BRIGHT;
    ee.auto_brightness = 0;   // host-auto off on a fresh EEPROM
    // Store the default as a real choice (0 means PULSE, not unset).
    ee.idle_style     = POLY_DEFAULT_IDLE_STYLE;
    ee.idle_style_fmt = IDLE_STYLE_FMT_OK;
    // ⚠️ Through idle_timeout_pack(): the stored form is biased by one, and 0 means
    // "never written".
    ee.idle_timeout   = idle_timeout_pack(POLY_DEFAULT_IDLE_TIMEOUT);
    // Biased like idle_timeout, for the same reason (base/tap_terms.h).
    ee.tapping_term   = tap_term_pack(POLY_DEFAULT_TAPPING_TERM_MS);
    ee.flow_tap_term  = tap_term_pack(POLY_DEFAULT_FLOW_TAP_TERM_MS);
    ee.tail_fmt       = TAIL_FMT_OK;
    ee.auto_shift     = auto_shift_pack(false, POLY_DEFAULT_AUTO_SHIFT_MS);
    ee.tail2_fmt      = TAIL2_FMT_OK;
    ee.turn_off       = turn_off_pack(POLY_DEFAULT_TURN_OFF);   // biased, like idle_timeout
    ee.tail3_fmt      = TAIL3_FMT_OK;
    ee.tail5_fmt      = TAIL5_FMT_OK;   // regional_mask: zero, national flags only
    ee.keymap_mig     = KEYMAP_MIG_LANG_A000;  // the keymap was just written from the defaults
    memset(ee.latin_ex, 0, sizeof(ee.latin_ex));
    // A fresh EEPROM is born already widened: zeroed picks (every letter on its
    // first variation) plus the sentinel, so it never runs the legacy conversion.
    memset(ee.latin_ex_wide, 0, sizeof(ee.latin_ex_wide));
    ee.latin_pick_migrated = LATIN_PICK_ASSIGN_OK;
    // ⚠️ LATIN_ASSIGN_FILL, NOT the struct-wide {0}: a zeroed map reads as "every
    // key assigned to A" and the whole Intl layer shows A's variations.
    memset(ee.latin_assign, LATIN_ASSIGN_FILL, sizeof(ee.latin_assign));
    // Same for the punctuation block, and for the same reason — plus its own format
    // byte, so a fresh EEPROM is born with the extension already valid.
    memset(ee.latin_ex_ext, 0, sizeof(ee.latin_ex_ext));
    memset(ee.latin_assign_ext, LATIN_ASSIGN_FILL, sizeof(ee.latin_assign_ext));
    ee.latin_ext_fmt = LATIN_EXT_OK;
    // Empty MRU recents: the serialised form uses 0 == empty for both lists, so
    // a zeroed block reads back as "no recent" (no stray category-0 / lang-0).
    memset(ee.mru_emoji, 0, sizeof(ee.mru_emoji));
    memset(ee.mru_lang, 0, sizeof(ee.mru_lang));
    memset(ee.mru_lang_hi, 0, sizeof(ee.mru_lang_hi));
    ee.tail6_fmt = TAIL6_FMT_OK;
    ee.mru_lang_check = mru_lang_check(ee.mru_lang, ee.mru_lang_hi);
    eeconfig_update_user_datablock(&ee, 0, sizeof(ee));
}


// Initializes OLED display: turns off, clears buffer, sets the scroll speed (the DOOM
// attract logo's hardware scroll), then enables.
oled_rotation_t oled_init_user(oled_rotation_t rotation){
    oled_off();
    oled_clear();
    oled_render();
    oled_scroll_set_speed(0);
    oled_on();
    return rotation;
}
