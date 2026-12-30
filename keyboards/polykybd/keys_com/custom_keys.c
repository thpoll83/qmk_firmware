// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The PolyKybd settings and utility keycodes: poly_custom_key_action(), called from
// process_record_user(), and one handler per keycode family.

#include QMK_KEYBOARD_H

#include <transactions.h>   // USER_SYNC_POLY_DATA

#include "lib/system/state.h"
#include "lib/split_link/bridge_helper.h"
#include "polymod_core1_owner.h"
#include "base/com.h"
#include "base/update.h"
#include "base/idle_style.h"
#include "features/anim/demo_mode.h"
#include "features/anim/startup_anim.h"
#include "keys_com/layers.h"
#include "lang/lang_lut.h"
#include "keycode_helper.h"
#include "lang_layer.h"
#include "mru.h"
#include "user_lang.h"
#include "poly_keymap.h"           // rgb_take_switch_stored()
#include "poly_keymap_internal.h"

// Pick language `li` from the language layer and close it. `push_mru` puts it on the
// recents row; the cycle key and the direct per-language selectors do not.
static void poly_select_lang(poly_sync_t* local_state, poly_lang_t li, bool push_mru) {
    // A built-in that a user slot overrides selects the slot (user_lang.h).
    li = lang_resolve(li);
    user_lang_selected();
    local_state->lang = li;
    if (push_mru) mru_lang_push(li);
    mark_settings_dirty();
    layer_off(_LL);
}

// The press-edge action: KC_LANG opens the language layer, or steps to the next
// language while the layer is open. Returns true when it owned the press.
static bool lang_press_key(uint16_t keycode) {
    switch (keycode) {
        case KC_LANG: {
            poly_sync_t* local_state = access_local_state();
            if (IS_LAYER_ON(_LL)) {
                poly_select_lang(local_state, lang_next_selectable(local_state->lang), false);
            }
            else {
                layer_on(_LL);
            }
            return true;
        }
        default:
            return false;
    }
}

// Settings toggles and the manual EEPROM commit.
static bool settings_flag_key(uint16_t keycode, bool act) {
    poly_sync_t* local_state = access_local_state();
    switch (keycode) {
        case KC_RGB_TOG:
            if (!act) break;
            local_state->flags = toggle_flag(local_state->flags, RGB_ON);
#ifdef RGB_MATRIX_ENABLE
            rgb_take_switch_stored();   // the sync stores the key's change
#endif
            break;
        case KC_DEADKEY:
            if (!act) break;
            local_state->flags = toggle_flag(local_state->flags, DEAD_KEY_ON_WAKEUP);
            request_disp_refresh();
            break;
        case KC_TOGMODS:
            if (!act) break;
            local_state->flags = toggle_flag(local_state->flags, MODS_AS_TEXT);
            request_disp_refresh();
            break;
        case KC_TOGTEXT:
            if (!act) break;
            local_state->flags = toggle_flag(local_state->flags, MORE_TEXT);
            request_disp_refresh();
            break;
        case KC_STORE_EE:
            if (!act) break;
            // Manual "commit everything to EEPROM". Our write is deferred to
            // housekeeping (save_all_if_requested); the slave gets the SAVE_EEPROM sync
            // flag (set, push state, clear locally, as the hid_com case 11 flags).
            request_eeprom_save();
            local_state->overlay_flags |= SAVE_EEPROM;
            send_to_bridge(USER_SYNC_POLY_DATA, (void *)local_state, sizeof(poly_sync_t), 10);
            local_state->overlay_flags &= ~SAVE_EEPROM;
            break;
        case KC_SETTINGS_MORE:
            if (!act) break;
            // Toggle, so a mis-tap is undoable without leaving the layer. The value
            // is synced by the ordinary housekeeping diff — the slave draws its own
            // half of the revealed row and only ever sees poly_sync_t.
            local_state->settings_more = local_state->settings_more ? 0 : 1;
            request_disp_refresh();
            break;
        default:
            return false;
    }
    return true;
}

// The base-layer selectors.
static bool base_layer_key(uint16_t keycode, bool act) {
    poly_layer_t* local_layer = access_local_layer();
    switch (keycode) {
        // Default-layer selectors. `def_layer` is a layer index (_L0.._L4).
        // ⚠️ Use layer_clear() + layer_on(index), as the boot path and KC_BASE do, not
        // default_layer_set(), which takes a bitmask (_L2=2 would select layer 1).
        // Persisted via defer_default_layer_save.
        case KC_L0 ... KC_L4:   // KC_L0..KC_L4 and _L0.._L4 are both contiguous
            if (!act) break;
            local_layer->def_layer = (uint8_t)(_L0 + (keycode - KC_L0));
            defer_default_layer_save(local_layer->def_layer);
            layer_reset_to(local_layer->def_layer);
            request_disp_refresh();
            break;
        case KC_BASE:
            if (!act) break;
            layer_reset_to(local_layer->def_layer);
            break;
        default:
            return false;
    }
    return true;
}

// Keycap brightness: fixed steps, up/down, and the host-driven auto mode.
static bool brightness_key(uint16_t keycode, bool act) {
    switch (keycode) {
        case KC_D1Q:
            if (!act) break;
            set_user_brightness(FULL_BRIGHT/4);
            break;
        case KC_D3Q:
            if (!act) break;
            set_user_brightness((FULL_BRIGHT/4)*3);
            break;
        case KC_DHLF:
            if (!act) break;
            set_user_brightness(FULL_BRIGHT/2);
            break;
        case KC_DMAX:
            if (!act) break;
            set_user_brightness(FULL_BRIGHT);
            break;
        case KC_DMIN:
            if (!act) break;
            set_user_brightness(2);
            break;
        case KC_DDIM:
            if (!act) break;
            dec_brightness();
            break;
        case KC_DBRI:
            if (!act) break;
            inc_brightness();
            break;
        case KC_DAUTO:
            if (!act) break;
            // Toggle host-driven (daylight/auto) brightness vs. manual control. Once per
            // press because poly_custom_key_action() swallows the keycode (a release-edge
            // action on a one-shot layer fires up to three times).
            toggle_brightness_auto_mode();
            request_disp_refresh();
            break;
        default:
            return false;
    }
    return true;
}

// The active-OS selection: the cycle key and the direct selectors.
static bool os_key(uint16_t keycode, bool act) {
    switch (keycode) {
        case KC_OS_ICON:
            if (!act) break;
            // Cycle the active-OS selection: auto -> pin Windows -> macOS -> Linux
            // -> Android -> auto. A manual pin overrides detection/host and survives
            // reboots (the only way to select Android). Runs once on release.
            if (get_os_auto_mode()) {
                set_user_os(POLY_OS_WINDOWS);                 // auto -> first pin
            } else if (get_active_os() >= POLY_OS_ANDROID) {
                set_os_auto_mode(true);                       // last pin (Android) -> back to auto
            } else {
                set_user_os((uint8_t)(get_active_os() + 1));  // next pin
            }
            request_disp_refresh();
            break;
        case KC_OS_SET_AUTO ... KC_OS_SET_END - 1: {
            if (!act) break;
            // Direct OS selection: KC_OS_SET_AUTO clears the pin; the others pin an OS
            // (offset from KC_OS_SET_BASE = poly_os value). Runs once, on release.
            uint8_t sel = (uint8_t)(keycode - KC_OS_SET_BASE);
            if (sel == POLY_OS_UNKNOWN) {
                set_os_auto_mode(true);   // auto: detection / host wins
            } else {
                set_user_os(sel);         // pin this OS (survives reboot)
            }
            request_disp_refresh();
            break;
        }
        default:
            return false;
    }
    return true;
}

// Legend size, glyph script, idle style and idle timeout.
static bool display_style_key(uint16_t keycode, bool act) {
    switch (keycode) {
        case KC_GLYPH_SIZE_UP:
        case KC_GLYPH_SIZE_DOWN: {
            if (!act) break;
            // Step the legend size one tier (as HID cmd 34), on release. The diff sync
            // carries it to the slave. Wraps at the ends. Shift reverses the direction
            // (the keycap swaps its icon); read the live get_mods(), not the synced copy.
            int8_t dir = (keycode == KC_GLYPH_SIZE_UP) ? 1 : -1;
            if (get_mods() & MOD_MASK_SHIFT) dir = (int8_t)-dir;
            step_glyph_size(dir);
            request_disp_refresh();
            break;
        }
        // Cycle the idle style and glyph script (otherwise HID-only, cmds 28 / 30)
        // through the same setters the HID commands use.
        case KC_IDLE_STYLE: {
            if (!act) break;
            // IDDQD is not in the cycle (typing IDDQD arms the doom key, doom_mode.c); a
            // board on that style still cycles out of it. idle_style.c's in_key_cycle
            // column decides; the unit test pins it.
            set_idle_style(idle_style_next_in_cycle(get_idle_style()));
            request_disp_refresh();
            break;
        }
            // Cycle the idle timeout. The activity timestamp is not reset, so a timeout
            // shorter than the time since the last keypress idles the board on the next
            // pass; the press itself then wakes it again.
        case KC_IDLE_TIMEOUT:
            if (!act) break;
            set_idle_timeout((uint8_t)((get_idle_timeout() + 1u) % IDLE_TIMEOUT_COUNT));
            request_disp_refresh();
            break;
        case KC_GLYPH_SCRIPT:
            if (!act) break;
            // Wrap on GLYPH_SCRIPT_COUNT (what THIS firmware can draw), not on 0xFF:
            // the wire accepts any index, but a key that walked past the known set
            // would spend most of its presses showing the plain Latin fallback.
            set_glyph_script((uint8_t)((get_glyph_script() + 1u) % GLYPH_SCRIPT_COUNT));
            request_disp_refresh();
            break;
        default:
            return false;
    }
    return true;
}

// Eden with the tutorial, and the two showroom demos.
static bool show_key(uint16_t keycode, bool act) {
    poly_sync_t* local_state = access_local_state();
    switch (keycode) {
        case KC_EDEN:
            if (!act) break;
            // RESET Eden: clear the boot marker, then play Eden and the tutorial now.
            // docs/features/tutorial.md §3 wants the animation only, with the tutorial at
            // the next boot, but there is no Shift on _SL to choose between them, so the
            // key does both. The cleared marker also makes the next cold boot play the
            // first-run experience if the lesson is interrupted.
            // Only this half's marker: the master's anim_nonce replays Eden on the slave
            // (split_sync.c, the anim_replay guard).
            // ⚠️ EEPROM writes run with the QSPI out of XIP; halt core1 across it.
            core1_hold();
            rearm_boot_intro();
            core1_release();
            arm_tutorial_after_intro();
            // Start Eden on this (master) half and bump the synced nonce so the slave
            // follows (delivered by the bridge send in housekeeping once the transport is
            // up). Input is swallowed while it plays.
            startup_anim_start();
            local_state->anim_nonce++;
            break;
        // Start the showroom demo. On the RELEASE, like every key here, so the
        // demo's swallow never sees this key's own release and leave it half-handled.
        case KC_DEMO:
            if (!act) break;
            demo_start(false);
            break;
        // The key demo: the same loop, and its typing reaches the host (no modifiers).
        case KC_DEMO_KEYS:
            if (!act) break;
            demo_start(true);
            break;
        default:
            return false;
    }
    return true;
}

// Language layer: region tabs, paging, MRU controls, slot/MRU select, and the
// direct per-language selectors.
static bool lang_key(uint16_t keycode, bool act) {
    poly_sync_t* local_state = access_local_state();
    switch (keycode) {
        case KC_LANG_CAT_BASE ... KC_LANG_PAGE_PREV - 1:
            if (!act) break;
            lang_select_region((uint8_t)(keycode - KC_LANG_CAT_BASE));
            break;
        case KC_LANG_PAGE_PREV:
            if (!act) break;
            lang_page_prev();
            request_disp_refresh();
            break;
        case KC_LANG_PAGE_NEXT:
            if (!act) break;
            lang_page_next();
            request_disp_refresh();
            break;
        case KC_LANG_PRESET:
            if (!act) break;
            mru_lang_preset();
            break;
        case KC_LANG_CLEAR:
            if (!act) break;
            mru_lang_clear();
            break;
        case KC_LANG_MRU_BASE ... KC_LANG_SLOT_BASE - 1:
        case KC_LANG_SLOT_BASE ... KC_LANG_END - 1: {
            if (!act) break;
            if (lang_user_key_is_more(keycode)) {   // more user languages than keys: page
                lang_user_page_next();
                break;
            }
            // lang_index_for_keycode() returns -1 for a user key while the other half
            // may show another list (user_keys_settled() in lang_layer.c).
            int16_t li = lang_index_for_keycode(keycode);
            if (li >= 0) {
                poly_select_lang(local_state, (poly_lang_t)li, true);
            }
            break;
        }
        // Direct per-language selectors: KCL_ENUS + LANG index.
        case KCL_ENUS ... KCL_END - 1:
            if (act) poly_select_lang(local_state, (poly_lang_t)(keycode - KCL_ENUS), false);
            break;
        default:
            return false;
    }
    return true;
}

// Every PolyKybd settings/utility keycode is handled here, from process_record_user,
// and swallowed. When process_record_user() returns false, process_record() returns
// before process_action(), so the one-shot layer's synthetic release is never made
// and one press gives one action (in post_process_record_user, a tap on the
// OSL-entered _UL ran three times). QMK still clears the one-shot layer on that path.
// Real keycodes that also want a repaint (shifts, F-keys, RM_NEXT/PREV) stay in
// post_process_record_user: their actions are idempotent.
// Returns true when the keycode was ours.
bool poly_custom_key_action(uint16_t keycode, keyrecord_t* record) {
    // ⚠️ Each handler is entered on both edges and acts only when `act` (release).
    // Owning the press too is required: an unowned press lets process_action() make a
    // synthetic release, and the action runs twice. One switch per handler owns both
    // edges, so there is no separate swallow list to go stale.
    // ⚠️ The families must not share a keycode: a keycode in two handlers runs only the
    // first, with no warning.
    const bool act = !record->event.pressed;
    if (!act && lang_press_key(keycode)) {
        return true;      // a press-edge action (KC_LANG) owned it outright
    }
    return settings_flag_key(keycode, act) || base_layer_key(keycode, act) ||
           brightness_key(keycode, act) || os_key(keycode, act) ||
           display_style_key(keycode, act) || show_key(keycode, act) ||
           lang_key(keycode, act);
}
