// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#define ENABLE_COMPILE_KEYCODE

#define EECONFIG_USER_DATA_SIZE 197  // = sizeof(poly_eeconf_t), asserted in state.h
// ⚠️ The user datablock's VERSION is fixed at 159 and must never change: when it
// differs QMK zeroes the whole block, and the stored keymap and macros are lost. An
// appended byte reads 0 on a board that never wrote it, so 0 must be its default,
// except on boards older than 2026-08-13, where offsets 128 and up held the keymap.
// A field at offset 159 or later must be covered by tail_fmt (state.h), which resets
// it once. 159 is the size the 1.11.0 release wrote.
#define EECONFIG_USER_DATA_VERSION 159

// Emoji picker: 38 slots/page (rows 2-4; the top row is the MRU, row 1 the tabs).
#define EMJ_SLOTS_PER_PAGE 38
// Emoji search mode (docs/features/emoji-search.md). Result index of each category tab, by
// category: the number row holds cats 0 1 2 4 5 6 | 7 8 9 10 3 11 left to right.
#define EMJ_SEARCH_RESULT_OF_CAT { 0, 1, 2, 10, 3, 4, 5, 6, 7, 8, 9, 11 }
// Language picker: 38 slots/page (rows 1-3 + thumbs; top row = region tabs +
// unicode-mode keys, bottom row = MRU). Mirrors the emoji slot layout.
#define LANG_SLOTS_PER_PAGE 38

#define USB_VBUS_PIN GP24

