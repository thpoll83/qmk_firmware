// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdint.h>
#include <stdbool.h>

// ── Region-grouped language selection layer (_LL) ─────────────────────────────
// Like the emoji layer: one top-row tab per continent region (as in the PolyHost
// "Select language" menu), page-relative slot keys (KC_LANG_SLOT_BASE + n) for the
// region's languages, and an MRU recents row. Paging wraps. This module owns the
// region and page state and the slot <-> LANG_* mapping.

// Number of continent regions (LANG_REGION_ORDER in the host's
// services/lang_regions.py). REGION_OFFSET in lang_layer.c has the counts.
#define NUM_LANG_REGIONS 6

#ifndef LANG_SLOTS_PER_PAGE
#  define LANG_SLOTS_PER_PAGE 38
#endif

void lang_init(void);

// Active region tab and the page within it.
uint8_t lang_active_region(void);
uint8_t lang_active_page(void);

// Number of languages in a region, and the number of pages it spans.
uint16_t lang_region_count(uint8_t region);
uint8_t lang_region_page_count(uint8_t region);

// Region tab press: switch to `region` (clamped) and reset its page to 0.
void lang_select_region(uint8_t region);

// Paging within the active region (wraps in both directions).
void lang_page_next(void);
void lang_page_prev(void);

// Region + page packed into one byte for split sync (poly_sync_t.lang_page):
// high nibble = region, low nibble = page.
uint8_t lang_pack_state(void);
void    lang_apply_sync(uint8_t packed);

// Tab label for a region (e.g. U"Europe"), or U"" for an out-of-range region.
const uint32_t* lang_region_label(uint8_t region);

// Maps a language slot/MRU keycode to a LANG_* index for rendering/activation.
// Returns -1 when the keycode is not a language key, is an empty MRU slot, or a
// slot beyond the end of the active region's current page.
int16_t lang_index_for_keycode(uint16_t keycode);

// Returns the page-arrow display string for KC_LANG_PAGE_PREV/NEXT (blank when
// the active region fits on a single page), or NULL for unrelated keycodes.
const uint32_t* lang_display_text(uint16_t keycode);

// Draws the active region tab's 3-px frame (mirror of emj_draw_tab_indicator),
// or the inactive tab's bottom bar. Call after the label but before send_buffer.
void lang_draw_tab_indicator(uint16_t keycode);

// The user languages the user keys list (bit i = index i). The candidate (master): the
// filled ones with a new language whose copy on the other half matches; the master
// sends it as poly_sync_t.user_lang_mask. lang_user_mask(): what the keys use, the
// mask both halves have (the slave's received copy, the master's acknowledged one).
uint16_t lang_user_mask_candidate(void);
uint16_t lang_user_mask(void);
void     lang_apply_user_mask(uint16_t mask);
// A failed state sync (display_sync.c): the slave may hold a state the master does not
// know it holds. The user keys stay inert and the state is sent again, even without a
// difference, until lang_user_sync_delivered() after a successful send.
void lang_user_sync_failed(void);
void lang_user_sync_delivered(void);
bool lang_user_sync_uncertain(void);
// The user-key page (poly_sync_t.user_lang_page).
uint8_t  lang_user_page(void);
void     lang_apply_user_page(uint8_t page);

// The user language key index of a keycode (0 .. LANG_USER_KEYS-1), or -1.
int8_t lang_user_key(uint16_t keycode);
// The last user key pages when more slots hold a new language than there are keys.
bool lang_user_key_is_more(uint16_t keycode);
void lang_user_page_next(void);
void lang_draw_tab_bottom(uint16_t keycode);
