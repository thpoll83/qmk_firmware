// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Intl latin-variation picker, split out of poly_keymap.c. See latin_picker.h.
#include QMK_KEYBOARD_H

#include <string.h>

#include "latin_picker.h"
#include "poly_keymap_internal.h"   // latin_publish()
#include "keycode_helper.h"         // KC_LAT0..KC_LAT11
#include "lib/system/state.h"       // the latin table, access_local_layer()
#include "base/update.h"            // request_disp_refresh()
#include "base/font_lookup.h"       // kdisp_gfx_glyph()
#include "base/fontpack.h"          // g_all_fonts / g_all_font_count
#include "lang/lang_lut_ext.h"      // latin_ex_map, LATIN_EX_VARIATIONS
#include "user_lang_type.h"         // user_lang_type_end_syllable()

// ── Intl latin-variation picker: slots and pages ─────────────────────────────
// The picker row shows LATIN_PICKER_SLOTS variations at a time (12 on split72, 10 on
// split42) and pages through the rest. The stored pick is the absolute variation
// index, so it reads back correctly on either variant.

// ⚠️ KC_LAT0..KC_LAT9 are contiguous but KC_LAT10/KC_LAT11 are not (appended later so
// the dynamic-keymap keycodes kept their values, keycode_helper.h). Resolve a picker
// keycode here; never write `keycode - KC_LAT0` or a `KC_LAT0 ... KC_LAT11` range.
int8_t latin_picker_slot(uint16_t keycode) {
    int8_t slot = -1;
    if (keycode >= KC_LAT0 && keycode <= KC_LAT9) slot = (int8_t)(keycode - KC_LAT0);
    else if (keycode == KC_LAT10)                 slot = 10;
    else if (keycode == KC_LAT11)                 slot = 11;
    // split42 wires only 10 slot keys, so 10/11 are unreachable there — but the
    // shared code is compiled for both, and a slot past the variant's row would
    // index the picker beyond what the keymap can ever show.
    return (slot < LATIN_PICKER_SLOTS) ? slot : -1;
}

// Rows are dense — the cog appends variations left to right and pads the tail with
// NULL — so the first NULL is the end.
uint8_t latin_variation_count(uint8_t row) {
    uint8_t n = 0;
    while (n < LATIN_EX_VARIATIONS && latin_ex_map[row][n] != NULL) {
        n++;
    }
    return n;
}

uint8_t latin_page_count(uint8_t row) {
    const uint8_t n = latin_variation_count(row);
    return (n <= LATIN_PICKER_SLOTS)
               ? 1
               : (uint8_t)((n + LATIN_PICKER_SLOTS - 1) / LATIN_PICKER_SLOTS);
}

// --- target slots and the assignment indirection ------------------------------
// A target is a key that can carry an Intl variation. The slot addresses the storage
// (which key), the letter addresses the table (whose variations); they differ once a
// key is remapped.
int8_t latin_target_slot(uint16_t keycode) {
    if(keycode >= KC_A && keycode <= KC_Z) {
        return (int8_t)(keycode - KC_A);
    }
    // KC_MINUS .. KC_SLASH are the twelve contiguous printable punctuation keycodes. A
    // position masked with KC_NO on _ADDLANG1 simply never produces its keycode.
    if(keycode >= KC_MINUS && keycode <= KC_SLASH) {
        return (int8_t)(LATIN_LETTER_TARGETS + (keycode - KC_MINUS));
    }
    return -1;
}

// The base letter a target key hosts, or -1 for none. A letter defaults to itself;
// a punctuation key defaults to nothing, so it keeps typing its own symbol until
// it is deliberately mapped.
static int8_t latin_slot_letter(int8_t slot) {
    if(slot < 0) {
        return -1;
    }
    return latin_assign_get(get_global_latin_table()->assign, (uint8_t)slot);
}

// True when this key hosts a variation row: every letter, and a punctuation key only
// once mapped (an unmapped one keeps its own symbol). Use this, not `keycode >= KC_A`.
bool latin_has_row(uint16_t keycode) {
    return latin_slot_letter(latin_target_slot(keycode)) >= 0;
}

// The row the picker shows for the key last touched; render and press path both use it.
// ⚠️ Precondition: latin_has_row(last_latin_keycode). The clamp only prevents an
// out-of-bounds index on a stray call.
uint8_t latin_picker_row(uint16_t last_latin_keycode, bool upper_case) {
    const int8_t letter = latin_slot_letter(latin_target_slot(last_latin_keycode));
    return (uint8_t)((upper_case ? 0 : 26) + (letter < 0 ? 0 : letter));
}

// Absolute variation index for a picker slot on the currently-shown page, or -1
// when that slot is past the end of the row.
int8_t latin_picker_index(uint8_t row, uint8_t page, int8_t slot) {
    if (slot < 0) {
        return -1;
    }
    // ⚠️ Clamp here: Shift/Caps can switch to a row with fewer pages while the picker is
    // open, which latin_picker_reset_page() does not cover. An out-of-range page blanks
    // every slot and the arrows, so the picker cannot be left (split42: y has 11
    // variations, Y has 10).
    const uint8_t pages = latin_page_count(row);
    if (page >= pages) {
        page = (uint8_t)(pages - 1);
    }
    const uint16_t idx = (uint16_t)page * LATIN_PICKER_SLOTS + (uint16_t)slot;
    return (idx < latin_variation_count(row)) ? (int8_t)idx : -1;
}

// Leave remap mode without changing anything.
void latin_remap_cancel(void) {
    poly_layer_t* ll = access_local_layer();
    ll->remap_mode   = LATIN_REMAP_OFF;
    ll->remap_target = 0;
    request_disp_refresh();
}

// Point `slot` at `letter`'s variation row, or back at its own letter when the two
// are the same — so re-picking a key's own letter is the per-key reset, with no
// separate gesture to learn.
void latin_remap_apply(uint8_t slot, uint8_t letter) {
    // ⚠️ Different bounds on purpose: any target can be remapped, but only a letter can
    // be the source. Exception: slot == letter, "point this key back at itself", the
    // only per-key way to unmap a punctuation key.
    if(slot >= LATIN_TARGETS) {
        return;
    }
    if(letter >= LATIN_LETTER_TARGETS && letter != slot) {
        return;
    }
    latin_sync_t* table = access_global_latin_table();
    latin_assign_set(table->assign, slot, (slot == letter) ? LATIN_ASSIGN_NONE : letter);
    // The key now indexes a different row, so its stored pick is meaningless there
    // (and may be past the end of a shorter row). Start it at the first variation
    // rather than leaving a stale index for latin_variation() to fall back from.
    latin_pick_set(table->ex, latin_pick_field((int8_t)slot, true),  0);
    latin_pick_set(table->ex, latin_pick_field((int8_t)slot, false), 0);
    latin_publish();
    mark_latin_dirty();
}

// Clear every assignment (tap the remap key on the Intl layer without opening the mode).
// ⚠️ Clears the picks of remapped slots only: an unremapped key's pick is still the
// user's choice, while a remapped slot's pick may be past the end of its own row.
void latin_remap_reset_all(void) {
    latin_sync_t* table = access_global_latin_table();
    for(uint8_t slot = 0; slot < LATIN_TARGETS; slot++) {
        // The RAW field, not latin_assign_get(): the getter substitutes the key's
        // own letter for an unassigned slot, which is exactly the case to skip.
        if(latin_bits_get(table->assign, LATIN_ASSIGN_BYTES, slot) < LATIN_LETTER_TARGETS) {
            latin_pick_set(table->ex, latin_pick_field(slot, true),  0);
            latin_pick_set(table->ex, latin_pick_field(slot, false), 0);
        }
    }
    memset(table->assign, LATIN_ASSIGN_FILL, sizeof(table->assign));
    latin_publish();
    mark_latin_dirty();
    request_disp_refresh();
}

// Back to page 0.  Anything that makes the current page meaningless calls this:
// picking a variation, changing the letter (a one-page letter would otherwise show
// a whole row of blanks while page 1 was still selected), and leaving the layer.
void latin_picker_reset_page(void) {
    access_local_layer()->picker_page = 0;
}

// The latin variation a letter key shows/emits on _ADDLANG1, from the per-case pick in
// latin_sync_t.ex (high nibble = uppercase, low = lowercase).
// Returns NULL when the letter has no variations. A pick on an empty slot (stale
// EEPROM, or a row that shrank) falls back to variation 0: a NULL cell would read
// address 0 (boot ROM on RP2040) and show garbage.
const uint32_t* latin_variation(uint16_t keycode, bool upper_case) {
    const int8_t slot = latin_target_slot(keycode);
    if (slot < 0) {
        return NULL;
    }
    // ⚠️ Two indices: the row comes from the letter this key hosts, the pick from the
    // key's own slot. Two keys assigned to one letter need independent picks.
    const int8_t letter = latin_slot_letter(slot);
    if (letter < 0) {
        return NULL;                        // punctuation key, not mapped to anything
    }
    const uint8_t row = (uint8_t)((upper_case ? 0 : 26) + letter);
    if (latin_ex_map[row][0] == NULL) {
        return NULL;                        // this letter has no variations
    }
    const uint8_t   idx    = latin_pick_get(get_global_latin_table()->ex, latin_pick_field(slot, upper_case));
    const uint32_t* chosen = (idx < LATIN_EX_VARIATIONS) ? latin_ex_map[row][idx] : NULL;
    // Fall back also when the variation's glyph is missing (font-pack bundle absent or
    // older); otherwise the keycap is blank and the key types an unlabelled character.
    if (chosen != NULL && kdisp_gfx_glyph(g_all_fonts, g_all_font_count, chosen[0]) == NULL) {
        chosen = NULL;
    }
    return (chosen != NULL) ? chosen : latin_ex_map[row][0];
}

// ---- the Intl keys in process_record_user() ----------------------------------------
// Each returns true when it decided the event (value for process_record_user() in
// *ret), false to let the event go on.

// True only while the picker's Ctrl was registered by the latch, so leaving the layer
// never releases a Ctrl the user holds.
static bool s_picker_latched = false;
bool latin_picker_latched(void) {
    return s_picker_latched;
}

// Drop the picker's Ctrl latch, if WE hold it. Gated on ownership, never on the key:
// releasing a Ctrl the user is really holding would leave it stuck (docs/features/intl-layer.md).
void latin_picker_latch_release(void) {
    if (s_picker_latched) {
        unregister_mods(MOD_MASK_CTRL);
        s_picker_latched = false;
    }
}

// The remap prompt, the remap key, and the swallowed release of the Ctrl tap that
// armed the latch. process_record_user() calls this before its settings gate.
bool latin_picker_record_early(uint16_t keycode, keyrecord_t *record, bool addlang, bool *ret) {
    // --- Intl letter remap ----------------------------------------------------
    // Runs BEFORE the letter / picker handling below, because in remap mode a
    // letter press means "this one", not "emit your variation".
    if(addlang && access_local_layer()->remap_mode != LATIN_REMAP_OFF) {
        // ⚠️ Modifiers and layer keys must fall through. Swallowing the release of
        // MO(_ADDLANG1) left the layer on with no way out. Gate the swallow on
        // ownership, not on the keycode.
        if(IS_MODIFIER_KEYCODE(keycode) || IS_QK_MOMENTARY(keycode) || IS_QK_TO(keycode)) {
            { *ret = true; return true; }
        }
        if(!record->event.pressed) {
            { *ret = false; return true; }                   // swallow the release of whatever we consumed
        }
        const int8_t slot = latin_target_slot(keycode);
        if(keycode == KC_LAT_REMAP) {
            latin_remap_cancel();           // tap the remap key again to back out
        } else if(slot >= 0) {
            poly_layer_t* ll = access_local_layer();
            if(ll->remap_mode == LATIN_REMAP_PICKKEY) {
                ll->remap_target = (uint8_t)slot;
                ll->remap_mode   = LATIN_REMAP_PICKLTR;
            } else if((uint8_t)slot == ll->remap_target || slot < LATIN_LETTER_TARGETS) {
                // Only a letter can be a source; a punctuation key is inert here and
                // blank, except the target itself, which clears the key. Both store
                // LATIN_ASSIGN_NONE in latin_remap_apply().
                latin_remap_apply(ll->remap_target, (uint8_t)slot);
                latin_remap_cancel();
            }
            request_disp_refresh();
        }
        // Everything else is inert while the prompt is up — the board is a dialog.
        { *ret = false; return true; }
    }
    if(keycode == KC_LAT_REMAP) {
        if(record->event.pressed && addlang) {
            // Shift+remap clears every assignment: the one way back that does not need
            // remembering what was changed. A per-key reset is re-assigning a key to its
            // own letter.
            if((get_mods() & MOD_MASK_SHIFT) != 0) {
                latin_remap_reset_all();
                { *ret = false; return true; }
            }
            // Held with Intl: open remap mode. The Intl layer is the only place the
            // key exists, so there is no "outside the layer" case to guard.
            poly_layer_t* ll = access_local_layer();
            ll->remap_mode   = LATIN_REMAP_PICKKEY;
            ll->remap_target = 0;
            // ⚠️ The prompt swallows every non-modifier release, so release keys QMK
            // already registered (a letter without variations can be down now), or the
            // host auto-repeats them. Same as the confirm prompt and doom_begin().
            clear_keyboard();
            // Drop the variation picker if it was open: the two prompts would
            // otherwise both claim the keycaps.
            latin_picker_latch_release();
            latin_picker_reset_page();
            request_disp_refresh();
        }
        { *ret = false; return true; }
    }
    // The latch toggles on the press, so swallow the release of the arming tap too, or
    // QMK unregisters the modifier at once.
    // ⚠️ Gated on s_picker_latched (we own the modifier), not on the key: a Ctrl held
    // before Intl belongs to QMK, and swallowing its release leaves it stuck.
    if(addlang && !record->event.pressed && s_picker_latched &&
       (keycode == KC_LEFT_CTRL || keycode == KC_RIGHT_CTRL)) {
        { *ret = false; return true; }
    }
    return false;
}

// A press: the letters' variations, the picker latch toggle and the open picker.
// process_record_user() calls this after its QK_BOOTLOADER / QK_REBOOT switch.
bool latin_picker_record_pressed(uint16_t keycode, bool addlang, bool *ret) {
    const poly_layer_t* global_layer = get_global_layer();
    switch (keycode) {
        case KC_A ... KC_Z:
        case KC_MINUS ... KC_SLASH:
            // An unmapped punctuation key behaves as everywhere else and leaves here.
            // No-op for letters.
            if(!latin_has_row(keycode)) {
                break;
            }
            // A different letter may have fewer pages: reset on every letter press,
            // picker open or not.
            if(keycode != get_local_last_latin_keycode()) {
                latin_picker_reset_page();
            }
            set_local_last_latin_keycode(keycode);
            if((get_mods() & LATIN_PICKER_MOD) == 0 && addlang) {
                const bool lshift = get_mods() == MOD_BIT(KC_LEFT_SHIFT);
                const bool rshift = get_mods() == MOD_BIT(KC_RIGHT_SHIFT);
                const bool upper_case = lshift || rshift || global_layer->led_state.caps_lock;
                const uint32_t* variation = latin_variation(keycode, upper_case);
                if(variation!=NULL) {
                    user_lang_type_end_syllable();
                    //this is a work-around (at least for I-Bus on Linux we need to remove the shift, otherwise the Unicode sequence will not be recognized!)
                    if(lshift) unregister_code16(KC_LEFT_SHIFT);
                    if(rshift) unregister_code16(KC_RIGHT_SHIFT);
                    register_unicode(variation[0]);
                    if(lshift) register_code16(KC_LEFT_SHIFT);
                    if(rshift) register_code16(KC_RIGHT_SHIFT);
                    { *ret = false; return true; }
                }
            }
        default:
            break;
    }
    uint16_t last_latin_keycode = get_local_last_latin_keycode();

    // The picker latches: tap Ctrl to open, tap again to close; choosing a variation
    // also closes it. It registers the real modifier because poly_layer_t.mods is
    // already synced (the slave draws the picker digits from it, and base/com.h has no
    // free flag bit). s_picker_latched records that we registered it.
    if(addlang && (keycode == KC_LEFT_CTRL || keycode == KC_RIGHT_CTRL)) {
        if(s_picker_latched) {
            unregister_mods(MOD_MASK_CTRL);
            s_picker_latched = false;
        } else if((get_mods() & LATIN_PICKER_MOD) == 0) {
            register_mods(MOD_BIT(KC_LEFT_CTRL));
            s_picker_latched = true;
        }
        request_disp_refresh();
        { *ret = false; return true; }   // swallow: the tap is the toggle, not a modifier press
    }

    if((get_mods() & LATIN_PICKER_MOD) != 0 && addlang) {
        // A modifier must still reach QMK while the picker is open, so Shift selects the
        // capital; `mods` is in poly_layer_t, so the keycaps redraw the upper-case row.
        if(IS_MODIFIER_KEYCODE(keycode)) {
            { *ret = true; return true; }
        }
        // ⚠️ NOT a `case KC_LAT0 ... KC_LAT11` range — KC_LAT10/11 are appended
        // elsewhere in the enum, so the picker slots are resolved by helper.
        const int8_t pick_slot = latin_picker_slot(keycode);
        if(pick_slot >= 0) {
            if( latin_has_row(last_latin_keycode)) {
                const bool pick_upper = ((get_mods() & MOD_MASK_SHIFT) != 0) || global_layer->led_state.caps_lock;
                const uint8_t pick_row = latin_picker_row(last_latin_keycode, pick_upper);
                // Only existing slots are drawn (render_key returns false for the rest).
                // Ignore a press on an empty one, including the tail of the last page:
                // storing it would point ex[] at a NULL cell.
                const int8_t pick_idx = latin_picker_index(pick_row, get_local_layer()->picker_page, pick_slot);
                if(pick_idx >= 0) {
                    latin_sync_t* global_latin_table = access_global_latin_table();
                    // Store the absolute variation index (page- and variant-independent).
                    // ⚠️ Stored in the key's field, read from the hosted row (pick_row);
                    // writing at pick_row would overwrite another key's pick.
                    const int8_t pick_target = latin_target_slot(last_latin_keycode);
                    latin_pick_set(global_latin_table->ex, latin_pick_field(pick_target, pick_upper), (uint8_t)pick_idx);
                    latin_publish();

                    // "or an alternative character has been selected"
                    latin_picker_latch_release();
                    latin_picker_reset_page();
                    mark_latin_dirty();
                    request_disp_refresh();
                }
            }
            { *ret = false; return true; }
        }
        switch(keycode) {
            case KC_LAT_PAGE_PREV:
            case KC_LAT_PAGE_NEXT:
                if( latin_has_row(last_latin_keycode)) {
                    const bool pg_upper = ((get_mods() & MOD_MASK_SHIFT) != 0) || global_layer->led_state.caps_lock;
                    const uint8_t pages = latin_page_count(latin_picker_row(last_latin_keycode, pg_upper));
                    if(pages > 1) {
                        // Wrap both ways, like the language/emoji layers.
                        poly_layer_t* lyr = access_local_layer();
                        uint8_t page = lyr->picker_page;
                        // Same clamp as latin_picker_index(): the case may have
                        // changed since the page was set, so start the wrap from a
                        // page that exists on THIS row.
                        if(page >= pages) {
                            page = (uint8_t)(pages - 1);
                        }
                        page = (keycode==KC_LAT_PAGE_NEXT) ? (uint8_t)((page + 1) % pages)
                                                           : (uint8_t)((page + pages - 1) % pages);
                        lyr->picker_page = page;
                        request_disp_refresh();
                    }
                }
                break;
            case KC_A ... KC_Z:
            case KC_MINUS ... KC_SLASH:
                // New picker subject (a letter or a mapped punctuation key): redraw.
                request_disp_refresh();
                break;
            default:
                break;
        }

        { *ret = false; return true; }
    } else {
        set_local_last_latin_keycode(0);
    }
    return false;
}
