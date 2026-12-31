// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "fill_overlay.h"

#include QMK_KEYBOARD_H
#include "quantum.h"
#include "print.h"

#include "lib/system/state.h"
#include "lib/drivers/disp_array.h"  // SCREEN_WIDTH, SCREEN_HEIGHT
#include "lib/split_link/side.h"
#include "lib/split_link/split_sync.h"
#include "keys_com/matrix_helper.h"
#include "multicore_exec.h"
#include "lib/split_link/bridge_helper.h"
#include "base/com.h"
#include "base/map_codec.h"
#include "base/overlay.h"
#include "base/update.h"
#include "base/prc_record.h"
#include "prc_table_v1.h"
#include "lang/lang_lut.h"

#include <print.h>
#include <transactions.h>
#include "keys_com/poly_keymap.h"

// The overlay decode runs on core1 (USE_CORE1 is set in config.h).
#ifndef USE_CORE1
#    error "fill_overlay.c requires USE_CORE1"
#endif


// Which half gets an upload. MIRROR_OVERLAYS: both, so MRU mappings across the split
// find the bitmap. Else the keycode's side, or both when it is on no active layer.
static enum key_split_pos resolve_upload_side(uint8_t keycode) {
    if (test_flag(get_local_state()->overlay_flags, MIRROR_OVERLAYS)) {
        return POS_ON_BOTH;
    }
    layer_state_t def_layer = get_local_layer()->def_layer;
    enum key_split_pos pos = get_split_matrix_side(keycode, def_layer);
    if (pos == POS_NOT_FOUND) {
        layer_state_t layer = get_function_layer(def_layer);
        if (layer != 0) {
            pos = get_split_matrix_side(keycode, layer);
        } else {
            pos = POS_ON_BOTH;
            uprintf("Warning: Could not locate side for keycode 0x%x, using both as fail-safe option.\n", keycode);
        }
    }
    return pos;
}


// Modifier variant (0..NUM_VARIATIONS_WITH_MAP-1): right mods folded onto left, low
// nibble, so the variant is the bitmask (bit0 Ctrl, bit1 Shift, bit2 Alt, bit3 GUI).
// All 16 combinations are addressable (Mac apps use Cmd+Shift+P and the like).
static uint8_t overlay_mod_variant(uint8_t mods) {
    mods |= mods >> 4;
    return mods & 0x0f;
}

// Maps overlay index to modifier combination offset (see overlay_mod_variant).
uint16_t adjust_overlay_idx_to_mod(uint16_t idx, uint8_t mods) {
    return idx + NUM_OVERLAYS * overlay_mod_variant(mods);
}

// True if slot `base_slot` (0..89) with variant `ctx_mod` is on screen now: its key is
// displayed (overlay_slot_displayed()) and the held variant matches (no fall-down in
// adjust_overlay_idx_to_mod). Otherwise the layer/modifier-change refresh shows it
// later, so no render is needed now. Uses the same state as the display.
static bool overlay_visible(uint16_t base_slot, uint8_t ctx_mod) {
    return overlay_slot_displayed(base_slot) &&
           overlay_mod_variant(ctx_mod) == overlay_mod_variant(get_local_layer()->mods);
}

// The same test for a map "from" index (base_slot + NUM_OVERLAYS*variant), to skip
// rendering an all-off-screen mapping chunk; the enable-overlays refresh (hid_cmd_11,
// DISPLAY_OVERLAYS) shows it. Works on both halves.
static bool overlay_from_index_visible(uint16_t from) {
    if (from >= OVERLAY_MAP_TABLE_CNT) {
        return false;   // out of range
    }
    if (from >= OVERLAY_MAP_IDX_CNT) {
        return true;    // v40: a physical key's own image, shown in every modifier state
    }
    uint16_t base_slot = from % NUM_OVERLAYS;
    uint8_t  variant   = (uint8_t)(from / NUM_OVERLAYS);
    return overlay_slot_displayed(base_slot) &&
           variant == overlay_mod_variant(get_local_layer()->mods);
}

// The keycode an upload is stored under. Outside MRU mode the host addresses the
// letter, and translate_a_to_z() moves it to the key that types it. ⚠️ Under
// MIRROR_OVERLAYS the keycode is a pool slot address: translating it swaps slots
// (de-DE swapped Y and Z).
static uint8_t upload_keycode(uint8_t keycode) {
    if (test_flag(get_local_state()->overlay_flags, MIRROR_OVERLAYS)) {
        return keycode;
    }
    return translate_a_to_z(keycode);
}

// 0..89 slot index; false and a log line when out of range.
static bool overlay_slot_index(uint8_t keycode, uint16_t* out_idx) {
    uint16_t idx = (keycode > KC_APP) ? (keycode - KC_LEFT_CTRL + 82) : (keycode > KC_NUM_LOCK ? keycode - KC_NUBS + 80 : keycode - KC_A);
    if (idx >= 90) {
        uprint("Warning: Calculated index for overlay out of bounds. Dropping overlay.\n");
        return false;
    }
    *out_idx = idx;
    return true;
}

// Fills overlay buffer segment with bitmap data and syncs to bridge if needed.
void fill_overlay_buffer(uint8_t segment_index, uint8_t* buffer) {
    uint8_t keycode = get_fragment_context()->keycode;
    if (keycode > KC_RGUI) {
        uprint("Warning: Supplied overlay keycode not supported.\n");
        return;
    }

    keycode = upload_keycode(keycode);

    uint16_t idx;
    if (!overlay_slot_index(keycode, &idx)) {
        return;
    }

    uint8_t mods = get_fragment_context()->modifier;
    idx = adjust_overlay_idx_to_mod(idx, mods);
    idx = get_display_pool_slot(idx);

    enum key_split_pos pos = resolve_upload_side(keycode);
    if (is_on_current_side(pos)) {
        memcpy(get_overlay(idx) + segment_index * BYTES_PER_SEGMENT, buffer, BYTES_PER_SEGMENT);
    }
    if (is_on_other_side(pos)) {
        overlay_sync_t transfer;
        transfer.segment = segment_index;
        transfer.adj_idx = idx;
        memcpy(&transfer.overlay, buffer, BYTES_PER_SEGMENT);
        // ⚠️ Not recoverable: the master does not store an other-side image, and the
        // host's MRU cache will not re-send it. Log it. Classify the ack, never
        // bool-test it (split_sync.h).
        if (!sync_succeeded(send_to_bridge(USER_SYNC_OVERLAY_DATA, (void*)&transfer, sizeof(transfer), 10))) {
            uprintf("Warning: overlay segment %u for keycode 0x%x (idx %u) did not reach the slave.\n",
                    segment_index, keycode, idx);
        }
    }

    if (segment_index == NUM_SEGMENTS_PER_OVERLAY - 1) {
        mark_display_has_overlay_post_upload(idx);
        uprintf("Received overlay for keycode 0x%x (modifiers: 0x%x): %d bytes, index %d, side: %s.\n",
                keycode, mods, (segment_index+1)*BYTES_PER_SEGMENT, idx, pos_to_str(pos));
    }
}

// Decompresses RLE-compressed overlay data and writes to overlay buffer, syncs to bridge if needed.
void decompress_overlay_buffer(uint8_t* compressed, bool first) {
    uint8_t keycode = get_fragment_context()->keycode;
    if (keycode > KC_RGUI) {
        uprint("Warning: Supplied overlay keycode not supported.\n");
        return;
    }

    keycode = upload_keycode(keycode);
    uint16_t idx;
    if (!overlay_slot_index(keycode, &idx)) {
        return;
    }
    uint8_t ctx_mod = get_fragment_context()->modifier;
    uint16_t base_slot = idx;   // 0..89, before the modifier/mapping resolve — for the visibility gate
    bool visible = overlay_visible(base_slot, ctx_mod);
    idx = adjust_overlay_idx_to_mod(idx, ctx_mod);
    idx = get_display_pool_slot(idx);

    enum key_split_pos pos = resolve_upload_side(keycode);
    uint8_t compressed_len = first?COMPRESSED_START:COMPRESSED_MAX;

    if (is_on_current_side(pos)) {
        core1_decompress_fragment(keycode, ctx_mod, idx, compressed, visible, first);
    }

    if (is_on_other_side(pos)) {
        compressed_overlay_sync_t transfer;
        transfer.len = compressed_len;
        transfer.adj_idx = idx;
        memcpy(&transfer.compressed, compressed, compressed_len);
        // Not recoverable, as above. Log it.
        if (!sync_succeeded(send_to_bridge(USER_SYNC_COMPRESSED_DATA, (void*)&transfer, sizeof(transfer), 10))) {
            uprintf("Warning: compressed overlay fragment for keycode 0x%x (idx %u) did not reach the slave.\n",
                    keycode, idx);
        }
    }
}

// Fills region-of-interest of overlay buffer with data and syncs to bridge when needed.
void fill_roi_overlay_buffer(uint8_t* data, bool first) {
    uint8_t keycode = get_fragment_context()->keycode;
    if (keycode > KC_RGUI) {
        uprint("Warning: Supplied overlay keycode not supported.\n");
        return;
    }

    keycode = upload_keycode(keycode);
    uint16_t idx;
    if (!overlay_slot_index(keycode, &idx)) {
        return;
    }
    uint8_t ctx_mod = get_fragment_context()->modifier;
    uint16_t base_slot = idx;   // 0..89, before the modifier/mapping resolve — for the visibility gate
    bool visible = overlay_visible(base_slot, ctx_mod);
    idx = adjust_overlay_idx_to_mod(idx, ctx_mod);
    idx = get_display_pool_slot(idx);

    enum key_split_pos pos = resolve_upload_side(keycode);

    if (is_on_current_side(pos)) {
        roi_update_data_t ctx_roi = get_fragment_context()->roi;
        if(first) {
            core1_roi_start();
        }
        core1_update_roi(keycode, ctx_mod, idx, first?(&(data[5])):data, &ctx_roi, visible);
    }

    if (is_on_other_side(pos)) {
        roi_overlay_sync_t transfer;
        transfer.adj_idx = idx;
        transfer.msg_idx = get_fragment_context()->msg_count;
        set_fragment_context_msg_count(transfer.msg_idx+1);
        memcpy(&transfer.data, data, ROI_MAX);

        if (send_to_bridge(USER_SYNC_ROI_DATA, (void*)&transfer, sizeof(transfer), 10)==SYNC_ACK_SIG) {
            uprintf("--> Finished ROI update for keycode 0x%x (mod 0x%x), sent to bridge: side %s in %d messages.\n",
                keycode, ctx_mod, pos_to_str(pos), get_fragment_context()->msg_count);
        }
    }
}

// A bridged PRC record (4 box bytes + payload) must fit the compressed transaction.
_Static_assert(4 + HID_DATA_MAX - PRC_RECORD_HDR <= COMPRESSED_MAX,
               "a cmd 41 record does not fit compressed_overlay_sync_t");

// Runs on both halves. False, slot untouched, if the box does not fit the frame.
bool prc_overlay_apply(uint16_t slot, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                       const uint8_t* payload, uint8_t len) {
    return prc_decode_roi(get_overlay(slot), top, left, height, width, payload, len, prc_table_v1);
}

bool prc_strip_apply(uint16_t slot, bool first, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                     const uint8_t* payload, uint8_t len) {
    if (slot >= NUM_OVERLAY_SLOTS || height == 0 || width == 0 || top + height > SCREEN_HEIGHT || left + width > SCREEN_WIDTH) {
        return false;
    }
    uint8_t* image = get_overlay(slot);
    if (first) memset(image, 0, SCREEN_WIDTH * SCREEN_HEIGHT / 8);
    // A row is whole bytes, so the strip is a frame of its own inside the image.
    return prc_decode_roi_in(image + (uint16_t)top * (SCREEN_WIDTH / 8), SCREEN_WIDTH, height, 0, left, height, width,
                             payload, len, prc_table_v1);
}

bool prc_strip_store(uint16_t slot, bool first, uint8_t top, uint8_t left, uint8_t height, uint8_t width,
                     const uint8_t* payload, uint8_t len) {
    if (len > COMPRESSED_MAX - 4 || !prc_strip_apply(slot, first, top, left, height, width, payload, len)) {
        return false;
    }
    compressed_overlay_sync_t transfer;
    memset(&transfer, 0, sizeof(transfer));
    transfer.adj_idx       = slot | PRC_BRIDGE_STRIP | (first ? PRC_BRIDGE_STRIP_FIRST : 0);
    transfer.len           = PRC_BRIDGE_FLAG | (uint8_t)(4 + len);
    transfer.compressed[0] = top;
    transfer.compressed[1] = left;
    transfer.compressed[2] = height;
    transfer.compressed[3] = width;
    memcpy(&transfer.compressed[4], payload, len);
    return sync_succeeded(send_to_bridge(USER_SYNC_COMPRESSED_DATA, (void*)&transfer, sizeof(transfer), 10));
}

// PRC images (cmd 41): whole-image records back to back (base/prc_record.h).
// Addressing, side and visibility as in the RLE path.
// ⚠️ Decoded on core0 in the HID handler; the receive waits for an idle core1
// (raw_hid_pre_receive_kb), so no RLE fragment writes the pool meanwhile. Estimated
// (not measured): ~0.7 ms for a 30x30 icon, ~2 ms for a 72x40 frame.
uint8_t receive_prc_overlay_report(const uint8_t* data, uint8_t avail) {
    uint8_t     pos     = 0;
    uint8_t     images  = 0;
    prc_record_t r;
    uint8_t     n;
    while ((n = prc_parse_record(data + pos, avail - pos, &r)) != 0) {
        pos += n;
        if (r.keycode < KC_A || r.keycode > KC_RGUI) {
            uprintf("Warning: PRC overlay for unsupported keycode 0x%x dropped.\n", r.keycode);
            continue;
        }
        uint8_t  keycode = upload_keycode(r.keycode);
        uint16_t idx;
        if (!overlay_slot_index(keycode, &idx)) {
            continue;
        }
        bool visible = overlay_visible(idx, r.modifier);
        idx = adjust_overlay_idx_to_mod(idx, r.modifier);
        idx = get_display_pool_slot(idx);

        enum key_split_pos side = resolve_upload_side(keycode);
        if (is_on_current_side(side)) {
            (void)prc_overlay_apply(idx, r.top, r.left, r.height, r.width, r.payload, r.len);   // box checked by the parser
            mark_display_has_overlay_post_upload(idx);
            // No update_performed() — see base/update.h.
            if (visible) {
                request_disp_refresh();
            }
        }
        if (is_on_other_side(side)) {
            // On the compressed transaction, flagged in `len` (split_sync.h).
            // Zeroed: the whole struct is CRC'd and sent.
            compressed_overlay_sync_t transfer;
            memset(&transfer, 0, sizeof(transfer));
            transfer.adj_idx       = idx;
            transfer.len           = PRC_BRIDGE_FLAG | (uint8_t)(4 + r.len);
            transfer.compressed[0] = r.top;
            transfer.compressed[1] = r.left;
            transfer.compressed[2] = r.height;
            transfer.compressed[3] = r.width;
            memcpy(&transfer.compressed[4], r.payload, r.len);
            // Not recoverable, as in the RLE path.
            if (!sync_succeeded(send_to_bridge(USER_SYNC_COMPRESSED_DATA, (void*)&transfer, sizeof(transfer), 10))) {
                uprintf("Warning: PRC overlay for keycode 0x%x (idx %u) did not reach the slave.\n",
                        keycode, idx);
            }
        }
        images++;
    }
    if (pos < avail && data[pos] != 0) {
        uprintf("Warning: malformed PRC record at byte %u; rest of the report dropped.\n", pos);
    }
    return images;
}

// `width`-bit pairs (cmd 21: OVERLAY_MAP_IDX_BITS; cmd 33 sends it). `from` indexes
// display_to_pool[] (0..OVERLAY_MAP_IDX_CNT-1), `to` overlay_pool[]
// (0..NUM_OVERLAY_SLOTS-1). ⚠️ A `to` past the pool would read out of bounds in
// copy_overlay_to_buffer. True if any pair is on a displayed position.
bool set_packed_overlay_mapping(const uint8_t* mapping, uint8_t bytes, uint8_t width, bool dim) {
    bool any_visible = false;
    uint16_t from = UNSET_OVERLAY_MAPPING;
    if (width < OVERLAY_MAP_WIDTH_MIN || width > OVERLAY_MAP_WIDTH_MAX) {
        uprintf("REJECTED overlay mapping report: bad width %u\n", (unsigned)width);
        return false;
    }
    // One log line per report of "from>to" pairs.
    char    map_log[220];
    int     map_log_n  = 0;
    uint8_t map_count  = 0;   // pairs accepted (established) this report
    uint8_t map_shown  = 0;   // pairs actually rendered into map_log (may be fewer if it filled)
    map_log[0] = '\0';
    const uint16_t values = OVERLAY_MAP_VALUES(bytes, width);
    for(uint16_t idx=0;idx<values;++idx) {
        // base/map_codec.h (unit-tested): reads stay inside the last data byte.
        uint16_t to = map_codec_read(mapping, idx, width);
        if(from==UNSET_OVERLAY_MAPPING) {
            from = to;
        } else {
            // A physical-key `from` becomes its index past the keycode positions;
            // padding and anything else becomes NO_INDEX.
            const uint16_t wire_from = from;
            from = map_codec_from_index(wire_from, OVERLAY_MAP_IDX_CNT, OVERLAY_MAP_KEY_BASE,
                                        OVERLAY_MAP_KEY_CNT);
            if(from != MAP_CODEC_NO_INDEX) {
                // `to` in NUM_OVERLAY_SLOTS..2*NUM_OVERLAY_SLOTS-1: slot
                // `to - NUM_OVERLAY_SLOTS` without the key legend (config.h).
                bool no_legend;
                to = map_codec_split_to(to, OVERLAY_MAP_NO_LEGEND_OFFSET, &no_legend);
                if(to < NUM_OVERLAY_SLOTS) {
                    set_display_pool_slot(from, to);
                    // After set_display_pool_slot, which clears the bit (overlay.h).
                    set_display_no_legend(from, no_legend);
                    // A mapped display position is "in use".
                    mark_display_has_overlay(from);
                    // Set either way, so a plain report undims a position.
                    set_display_dim(from, dim);
                    if (overlay_from_index_visible(from)) {
                        any_visible = true;
                    }
                    if (debug_enable) {
                        ++map_count;
                        // Only whole pairs; the "(N, M shown)" line flags omissions.
                        int rem = (int)sizeof(map_log) - map_log_n;
                        int w   = snprintf(map_log + map_log_n, rem, " %u>%u", wire_from, to);
                        if (w > 0 && w < rem) {
                            map_log_n += w;
                            ++map_shown;
                        }
                    }
                } else {
                    uprintf("REJECTED overlay mapping from %u to %u (to out of pool, max %u)\n",
                            wire_from, to, NUM_OVERLAY_SLOTS - 1);
                }
            }
            // Anything else (the host's 1440/1440 padding, an unknown index) is silent.
            from = UNSET_OVERLAY_MAPPING;
        }
    }
    if (map_count) {
        if (map_shown == map_count) {
            uprintf("Overlay mapping (%u):%s\n", map_count, map_log);
        } else {
            uprintf("Overlay mapping (%u, %u shown):%s\n", map_count, map_shown, map_log);
        }
    }
    return any_visible;
}

// The repair packs a no-legend `to` with its offset at OVERLAY_MAP_REPAIR_WIDTH.
_Static_assert(OVERLAY_MAP_NO_LEGEND_OFFSET + NUM_OVERLAY_SLOTS - 1 < (1u << OVERLAY_MAP_REPAIR_WIDTH),
               "a no-legend mapping value must fit the repair width");

// --- Slave overlay-mapping repair (fill_overlay.h) ---
static bool s_map_sync_lost = false;

void note_overlay_map_sync_lost(void) {
    s_map_sync_lost = true;
}

// Inverse of set_packed_overlay_mapping's read (base/map_codec.h, unit-tested).
static void pack_map_value(uint8_t *buf, uint16_t idx, uint16_t v, uint8_t width) {
    map_codec_write(buf, idx, v, width);
}

// Repair cursor, two reports per housekeeping tick (see fill_overlay.h for why not
// inline).
#define MAP_REPAIR_REPORTS_PER_TICK 2
static bool     s_repair_active = false;
static bool     s_repair_reset_pending = false;
static uint16_t s_repair_from   = 0;
// Two passes, plain then dimmed: the dim flag belongs to a whole report.
static bool     s_repair_dim_pass = false;
static uint16_t s_repair_pairs  = 0;
static uint8_t  s_repair_reports = 0;

void arm_overlay_map_repair(void) {
    if (!s_map_sync_lost) {
        return;
    }
    s_map_sync_lost  = false;
    s_repair_active  = true;
    s_repair_reset_pending = true;
    s_repair_from    = 0;
    s_repair_dim_pass = false;
    s_repair_pairs   = 0;
    s_repair_reports = 0;
}

void overlay_map_repair_tick(void) {
    if (!s_repair_active) {
        return;
    }
    overlay_map_sync_t msg;
    uint8_t sent_this_tick = 0;

    // The widest width, so any display position fits.
    const uint8_t  width  = OVERLAY_MAP_REPAIR_WIDTH;
    const uint16_t values = OVERLAY_MAP_VALUES(sizeof(msg.mapping), width);

    // Reset the slave's mapping first: the replay has only the positions the master
    // uses. The slave applies newly set action bits (split_sync.c) on the mapping
    // handler's thread, so this lands first. A copy: the master's state must not
    // carry the action bits.
    if (s_repair_reset_pending) {
        poly_sync_t reset = *access_local_state();
        reset.overlay_flags |= USAGE_RESET | MAPPING_RESET;
        if (!sync_succeeded(send_to_bridge(USER_SYNC_POLY_DATA, (void *)&reset,
                                           sizeof(poly_sync_t), 10))) {
            s_repair_active = false;
            note_overlay_map_sync_lost();
            uprint("Overlay mapping repair: slave reset did not land, aborting this pass.\n");
            return;
        }
        s_repair_reset_pending = false;
        ++sent_this_tick;
    }

    while (sent_this_tick < MAP_REPAIR_REPORTS_PER_TICK) {
        uint16_t slot = 0;      // value slot in this report (from,to,from,to,...)
        uint16_t last_from = 0, last_to = 0;
        memset(msg.mapping, 0, sizeof(msg.mapping));
        msg.width = (uint8_t)(width | (s_repair_dim_pass ? OVERLAY_MAP_SYNC_DIM : 0u));
        msg.bytes = (uint8_t)sizeof(msg.mapping);
        // Collect up to one report's worth of used entries from the cursor.
        while (s_repair_from < OVERLAY_MAP_TABLE_CNT && slot + 1 < values) {
            if (display_has_overlay(s_repair_from) &&
                display_is_dim(s_repair_from) == s_repair_dim_pass) {
                // v40: a physical-key entry goes out as its wire `from` again.
                last_from = map_codec_index_from(s_repair_from, OVERLAY_MAP_IDX_CNT,
                                                 OVERLAY_MAP_KEY_BASE);
                last_to   = map_codec_to_value(get_display_pool_slot(s_repair_from),
                                               display_is_no_legend(s_repair_from),
                                               OVERLAY_MAP_NO_LEGEND_OFFSET);   // fits OVERLAY_MAP_REPAIR_WIDTH
                pack_map_value(msg.mapping, slot++, last_from, width);
                pack_map_value(msg.mapping, slot++, last_to,   width);
                ++s_repair_pairs;
            }
            ++s_repair_from;
        }
        if (slot == 0 && !s_repair_dim_pass) {   // plain pairs done -> dimmed ones
            s_repair_dim_pass = true;
            s_repair_from     = 0;
            continue;
        }
        if (slot == 0) {        // cursor ran out with nothing pending -> done
            s_repair_active = false;
            uprintf("Overlay mapping repair: re-pushed %u pairs in %u report(s) to the slave.\n",
                    (unsigned)s_repair_pairs, (unsigned)s_repair_reports);
            return;
        }
        // Pad by repeating the last pair (idempotent; a sentinel would not fit the
        // narrow widths). ⚠️ No count field: a zero left here decodes as pair 0>0.
        while (slot + 1 < values) {
            pack_map_value(msg.mapping, slot++, last_from, width);
            pack_map_value(msg.mapping, slot++, last_to,   width);
        }
        if (!sync_succeeded(send_to_bridge(USER_SYNC_OVERLAY_MAP_DATA, (void *)&msg,
                                           sizeof(overlay_map_sync_t), 10))) {
            // Dead link: stop and re-latch, so the next enable re-arms.
            s_repair_active = false;
            note_overlay_map_sync_lost();
            uprint("Overlay mapping repair: bridge still failing, aborting this pass.\n");
            return;
        }
        ++s_repair_reports;
        ++sent_this_tick;
    }
}

void apply_overlay_action_flags(uint8_t flags) {
    if(test_flag(flags, RESET_BUFFERS))  reset_overlay_pool();
    if(test_flag(flags, USAGE_RESET))    clear_display_has_overlay();
    if(test_flag(flags, MAPPING_RESET))  reset_display_to_pool();
    if(test_flag(flags, MAPPING_ALLSET)) set_all_display_has_overlay();
}

void mark_filled_icon_slots(const uint8_t *pairs, uint8_t bytes, uint8_t width, uint8_t applied) {
    if (width < OVERLAY_MAP_WIDTH_MIN || width > OVERLAY_MAP_WIDTH_MAX) {
        return;   // the fill refused it too; and a width of 0 would divide by zero below
    }
    const uint16_t n = (uint16_t)(((uint16_t)bytes * 8u / width) / 2u);
    for (uint16_t p = 0; p < n && p < applied; ++p) {
        mark_display_has_overlay_post_upload(map_codec_read(pairs, (uint16_t)(2u * p), width));
    }
}

void mark_display_has_overlay_post_upload(uint16_t idx) {
    if (!test_flag(get_local_state()->overlay_flags, MIRROR_OVERLAYS)) {
        mark_display_has_overlay(idx);
    }
}
