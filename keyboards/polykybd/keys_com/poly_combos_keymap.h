// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Included by each variant's keymap.c: quantum/keymap_introspection.c needs
// key_combos[] and tap_dance_actions[] to exist. QMK reads the real tables through
// combo_get() / tap_dance_get() (poly_combos.c), so these one-entry arrays are unused.

#pragma once

#ifdef POLY_RUNTIME_COMBOS
const uint16_t PROGMEM poly_combo_stub_keys[] = {COMBO_END};
combo_t key_combos[] = {COMBO(poly_combo_stub_keys, KC_NO)};
tap_dance_action_t tap_dance_actions[] = {{.fn = {NULL, NULL, NULL, NULL}, .user_data = NULL}};
#endif
