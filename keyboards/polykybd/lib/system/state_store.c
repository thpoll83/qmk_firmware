// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Persistence half of the state module: every function that knows the poly_eeconf_t
// layout and calls eeconfig_*. It reads the values through state.h's getters; state.c
// owns the values and dirty flags.

#include "state.h"

#include <stddef.h>
#include "eeconfig.h"
#include "keys_com/mru.h"           // mru_lang_pack()

// Writes the settings block (lang, brightness, idle_style, auto_brightness) and the
// settings tail bytes.
void save_user_settings(void) {
    const poly_lang_t lang = poly_persisted_lang();
    const poly_eeconf_t ee = { .lang = lang_to_byte(lang), .brightness = (uint8_t)(~get_user_brightness()),
                               .idle_style = get_idle_style(), .auto_brightness = pack_auto_brightness() };
    eeconfig_update_user_datablock(&ee, 0, offsetof(poly_eeconf_t, latin_ex));
    // The 16-bit language (v49) in the spare tail bytes. The marker is cleared before
    // either byte changes and set after both: an interrupted write leaves no marker, so
    // the byte form above is read instead of a mix of two languages.
    const uint8_t lo = (uint8_t)(lang & 0xFFu), hi = (uint8_t)(lang >> 8), lang_marker = TAIL4_FMT_LANG16;
    uint8_t cur_lo = 0, cur_hi = 0;
    eeconfig_read_user_datablock(&cur_lo, offsetof(poly_eeconf_t, lang16_lo), sizeof(cur_lo));
    eeconfig_read_user_datablock(&cur_hi, offsetof(poly_eeconf_t, lang16_hi), sizeof(cur_hi));
    if (cur_lo != lo || cur_hi != hi) {
        const uint8_t no_marker = 0;
        eeconfig_update_user_datablock(&no_marker, offsetof(poly_eeconf_t, tail4_fmt), sizeof(no_marker));
    }
    eeconfig_update_user_datablock(&lo, offsetof(poly_eeconf_t, lang16_lo), sizeof(lo));
    eeconfig_update_user_datablock(&hi, offsetof(poly_eeconf_t, lang16_hi), sizeof(hi));
    eeconfig_update_user_datablock(&lang_marker, offsetof(poly_eeconf_t, tail4_fmt), sizeof(lang_marker));
    // Marker after the block it describes: an interrupted write must not claim a
    // choice that was not stored.
    const uint8_t idle_marker = IDLE_STYLE_FMT_OK;
    eeconfig_update_user_datablock(&idle_marker, offsetof(poly_eeconf_t, idle_style_fmt),
                                   sizeof(idle_marker));
    // Tail byte, biased by one so 0 means "never written" (state.h).
    const uint8_t idle_timeout_stored = idle_timeout_pack(get_idle_timeout());
    eeconfig_update_user_datablock(&idle_timeout_stored, offsetof(poly_eeconf_t, idle_timeout),
                                   sizeof(idle_timeout_stored));
    // Tap-hold terms (cmd 44): adjacent tail bytes, biased (base/tap_terms.h).
    const uint8_t tap_terms_stored[2] = { tap_term_pack(get_poly_tapping_term()),
                                          tap_term_pack(get_poly_flow_tap_term()) };
    _Static_assert(offsetof(poly_eeconf_t, flow_tap_term) == offsetof(poly_eeconf_t, tapping_term) + 1,
                   "tapping_term and flow_tap_term must be adjacent");
    eeconfig_update_user_datablock(tap_terms_stored, offsetof(poly_eeconf_t, tapping_term),
                                   sizeof(tap_terms_stored));
    // Auto Shift (cmd 44): tail2_fmt was stamped at load.
    const uint8_t auto_shift_stored = auto_shift_pack(get_poly_auto_shift(), get_poly_auto_shift_ms());
    eeconfig_update_user_datablock(&auto_shift_stored, offsetof(poly_eeconf_t, auto_shift),
                                   sizeof(auto_shift_stored));
    // Display turn-off (cmd 40): tail3_fmt was stamped at load.
    const uint8_t turn_off_stored = turn_off_pack(get_turn_off());
    eeconfig_update_user_datablock(&turn_off_stored, offsetof(poly_eeconf_t, turn_off),
                                   sizeof(turn_off_stored));
    // Regional flags (cmd 54): tail5_fmt was stamped at load.
    const uint64_t mask = get_regional_mask();
    uint8_t mask_stored[8];
    for (uint8_t i = 0; i < sizeof(mask_stored); i++) {
        mask_stored[i] = (uint8_t)(mask >> (8u * i));
    }
    eeconfig_update_user_datablock(mask_stored, offsetof(poly_eeconf_t, regional_mask),
                                   sizeof(mask_stored));
}

// Writes the packed latin picks and assignments.
// ⚠️ To latin_ex_wide, not the legacy latin_ex: at the old 26-byte offset the 6-bit
// table would overrun mru_emoji.
// ⚠️ EEPROM keeps letters and punctuation in separate blocks; the letter block must
// keep its shipped size and offset (state.h). So each write is explicitly bounded.
void save_user_latin(void) {
    const latin_sync_t* latin = get_global_latin_table();
    eeconfig_update_user_datablock(latin->ex, offsetof(poly_eeconf_t, latin_ex_wide),
                                   LATIN_PICK_BASE_BYTES);
    eeconfig_update_user_datablock(latin->assign, offsetof(poly_eeconf_t, latin_assign),
                                   LATIN_ASSIGN_BASE_BYTES);
    // Picks split on a byte boundary (52 x 6 bits = 39 bytes), so the tail is a slice.
    // Assignments do not (26 x 6 = 156 bits), so they are re-packed from index 0.
    eeconfig_update_user_datablock(latin->ex + LATIN_PICK_BASE_BYTES,
                                   offsetof(poly_eeconf_t, latin_ex_ext),
                                   LATIN_PICK_EXT_BYTES);
    uint8_t assign_ext[LATIN_ASSIGN_EXT_BYTES] = {0};
    for(uint8_t i = 0; i < LATIN_PUNCT_TARGETS; i++) {
        latin_bits_set(assign_ext, LATIN_ASSIGN_EXT_BYTES, i,
                       latin_bits_get(latin->assign, LATIN_ASSIGN_BYTES,
                                      (uint8_t)(LATIN_LETTER_TARGETS + i)));
    }
    eeconfig_update_user_datablock(assign_ext, offsetof(poly_eeconf_t, latin_assign_ext),
                                   sizeof(assign_ext));
    // Format markers last, so an interrupted write cannot claim a layout.
    const uint8_t marker = LATIN_PICK_ASSIGN_OK;
    eeconfig_update_user_datablock(&marker, offsetof(poly_eeconf_t, latin_pick_migrated),
                                   sizeof(marker));
    const uint8_t ext_marker = LATIN_EXT_OK;
    eeconfig_update_user_datablock(&ext_marker, offsetof(poly_eeconf_t, latin_ext_fmt),
                                   sizeof(ext_marker));
}

// Records that the stored keymap matches this build's layer enum. Written at once, not
// on suspend: the keymap is already reset, and a lost stamp would reset it again.
void stamp_keymap_layers_fmt(void) {
    const uint8_t marker = KEYMAP_STORAGE_CURRENT;
    eeconfig_update_user_datablock(&marker, offsetof(poly_eeconf_t, keymap_layers_fmt),
                                   sizeof(marker));
}

// Written at boot. The zeroed bytes may hold leftover keymap data (state.h,
// tail_fmt), so marker and zeros go in one write.
void stamp_tail_fmt(void) {
    const uint8_t tail[4] = {0, 0, 0, TAIL_FMT_OK};
    eeconfig_update_user_datablock(tail, offsetof(poly_eeconf_t, tapping_term), sizeof(tail));
}

// Same as stamp_tail_fmt(), for the bytes after it (state.h, tail2_fmt).
void stamp_tail2_fmt(void) {
    const uint8_t tail[2] = {0, TAIL2_FMT_OK};
    eeconfig_update_user_datablock(tail, offsetof(poly_eeconf_t, auto_shift), sizeof(tail));
}

// Same as stamp_tail_fmt(), for turn_off (state.h, tail3_fmt).
void stamp_tail3_fmt(void) {
    const uint8_t tail[2] = {0, TAIL3_FMT_OK};
    eeconfig_update_user_datablock(tail, offsetof(poly_eeconf_t, turn_off), sizeof(tail));
}

// Same as stamp_tail_fmt(), for regional_mask (state.h, tail5_fmt).
void stamp_tail5_fmt(void) {
    uint8_t tail[10] = {0};
    tail[9] = TAIL5_FMT_OK;
    eeconfig_update_user_datablock(tail, offsetof(poly_eeconf_t, regional_mask), sizeof(tail));
}

// Written at boot after the keymap migration it records (KEYMAP_MIG_*).
void stamp_keymap_mig(uint8_t marker) {
    const uint8_t tail[2] = {0, marker};
    eeconfig_update_user_datablock(tail, offsetof(poly_eeconf_t, keymap_mig_pad), sizeof(tail));
}

void save_user_eeconf(void) {
    save_user_settings();
    save_user_latin();
}

// Only when changed: limits flash wear and the ~50 ms consolidation erase.
void save_user_mru_if_dirty(void) {
    if (!mru_dirty()) {
        return;
    }
    uint8_t packed[MRU_EMOJI_PACKED];
    mru_emoji_pack(packed);
    eeconfig_update_user_datablock(packed, offsetof(poly_eeconf_t, mru_emoji), MRU_EMOJI_PACKED);
    uint8_t lang_lo[MRU_CAP];
    uint8_t lang_hi[MRU_CAP];
    mru_lang_pack(lang_lo, lang_hi);
    // The in-progress marker alone, the CRC, both arrays, then the finished marker alone.
    // A save that stops after the first write leaves TAIL6_FMT_WRITING and the recents
    // start empty (eeconf_mru_lang()). ⚠️ The EEPROM emulation writes even one byte above
    // address 64 as several flash words: a power loss inside the FIRST marker write can
    // leave 0x00, which reads as the byte form before v51 (wrong recents, no lost data).
    const uint8_t writing = TAIL6_FMT_WRITING;
    const uint8_t check   = mru_lang_check(lang_lo, lang_hi);
    const uint8_t done    = TAIL6_FMT_OK;
    eeconfig_update_user_datablock(&writing, offsetof(poly_eeconf_t, tail6_fmt), 1);
    eeconfig_update_user_datablock(&check, offsetof(poly_eeconf_t, mru_lang_check), 1);
    eeconfig_update_user_datablock(lang_lo, offsetof(poly_eeconf_t, mru_lang), MRU_CAP);
    eeconfig_update_user_datablock(lang_hi, offsetof(poly_eeconf_t, mru_lang_hi), MRU_CAP);
    eeconfig_update_user_datablock(&done, offsetof(poly_eeconf_t, tail6_fmt), 1);
    mru_clear_dirty();
}

void load_user_mru(void) {
    poly_eeconf_t ee;
    eeconfig_read_user_datablock(&ee, 0, sizeof(ee));
    const uint8_t *mru_lo, *mru_hi;
    eeconf_mru_lang(&ee, &mru_lo, &mru_hi);
    mru_load(ee.mru_emoji, mru_lo, mru_hi);
}

// The active language stored in `ee`: the 16-bit number since v49 (TAIL4_FMT_LANG16),
// else the byte form a board written before v49 has (252..254: the user slots). The
// 16-bit number counts only while its byte form matches `lang`: a v48 build after a
// downgrade writes `lang` and leaves the marker and the old 16-bit number behind.
poly_lang_t eeconf_lang(const poly_eeconf_t* ee) {
    if (ee->tail4_fmt == TAIL4_FMT_LANG16) {
        const poly_lang_t wide = (poly_lang_t)(ee->lang16_lo | ((uint16_t)ee->lang16_hi << 8));
        if (lang_to_byte(wide) == ee->lang) return wide;
    }
    return lang_from_byte(ee->lang);
}

poly_eeconf_t load_user_eeconf(void) {
    poly_eeconf_t ee;
    eeconfig_read_user_datablock(&ee, 0, sizeof(ee));
    ee.brightness = ~ee.brightness;
    if(ee.brightness>FULL_BRIGHT) {
        ee.brightness = FULL_BRIGHT;
    }
    // ⚠️ Gate on the format byte, not the value: PULSE is 0 and so is an unwritten
    // byte (state.h, idle_style_fmt).
    if(ee.idle_style_fmt != IDLE_STYLE_FMT_OK || ee.idle_style >= IDLE_STYLE_COUNT) {
        ee.idle_style = POLY_DEFAULT_IDLE_STYLE;
    }
    if(ee.glyph_script == 0xFF) {
        ee.glyph_script = GLYPH_STD;        // erased byte
    }
    // An unknown script index is kept: a later font pack may add that script.
    if(ee.glyph_size >= GLYPH_SIZE_COUNT) {
        ee.glyph_size = GLYPH_SIZE_S;
    }
    // Unset (0) or out of range -> POLY_DEFAULT_IDLE_TIMEOUT (2 min).
    ee.idle_timeout = idle_timeout_unpack(ee.idle_timeout);
    return ee;
}

// Tail byte, not in the settings block.
void save_user_os(void) {
    uint8_t packed = pack_os_state();
    eeconfig_update_user_datablock(&packed, offsetof(poly_eeconf_t, os_state), sizeof(packed));
}

// Tail byte, not in the settings block.
void save_user_glyph_script(void) {
    const uint8_t script = get_glyph_script();
    eeconfig_update_user_datablock(&script, offsetof(poly_eeconf_t, glyph_script),
                                   sizeof(script));
}

// Tail byte, not in the settings block.
void save_user_glyph_size(void) {
    const uint8_t size = get_glyph_size();
    eeconfig_update_user_datablock(&size, offsetof(poly_eeconf_t, glyph_size),
                                   sizeof(size));
}

// Tail byte (HID cmd 30).
void save_user_glyph_place(void) {
    const uint8_t place = get_glyph_place();
    eeconfig_update_user_datablock(&place, offsetof(poly_eeconf_t, glyph_place),
                                   sizeof(place));
}

void save_user_emj_search_mode(void) {
    const uint8_t mode = get_emj_search_mode() ? EMJ_SEARCH_MODE_ON : 0;
    eeconfig_update_user_datablock(&mode, offsetof(poly_eeconf_t, emj_search_mode),
                                   sizeof(mode));
}

// Tail byte, not in the settings block.
void save_user_boot_flags(void) {
    const uint8_t flags = get_boot_flags();
    eeconfig_update_user_datablock(&flags, offsetof(poly_eeconf_t, boot_flags),
                                   sizeof(flags));
}
