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

#define USB_VBUS_PIN GP24

// split42 emoji picker: 18 slots/page (right half = 3 rows x 6). split72 uses 38.
#define EMJ_SLOTS_PER_PAGE 18
// split42 language picker: 18 slots/page (right half = 3 rows x 6), paged; left
// half = region tabs + unicode-mode keys + MRU. Mirrors the emoji slot layout.
#define LANG_SLOTS_PER_PAGE 18
#define LANG_USER_KEYS_SHOWN 2     // LUSER(0), LUSER(1): with more user languages, LUSER(1) pages
