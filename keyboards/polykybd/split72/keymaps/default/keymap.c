// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// split72 VARIANT DATA ONLY. All shared keymap behaviour lives in
// keyboards/polykybd/keys_com/poly_keymap.c (compiled for every variant).
// This file defines just the data the linker pulls from the keymap TU:
//   * keymaps[]      — the layer definitions (LAYOUT_left_right_stacked)
//   * g_led_config   — the RGB matrix LED layout (split72 has 72 LEDs)
//   * encoder_map[]  — the rotary-encoder action map
#include QMK_KEYBOARD_H
#include "split72/split72.h"
#include "keys_com/layers.h"
#include "keys_com/keycode_helper.h"
#include "features/emoji/emoji_layer.h"
#include "keys_com/poly_combos_keymap.h"   // QMK needs the tables; the real ones are runtime (cmd 48)
#include "keys_com/lang_layer.h"

const uint16_t keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    //Base Layers
/*
                                                              ┌────────────────┐
                                                              │     QWERTY     │
                                                              └────────────────┘
   ┌────────┬───────┬───────┬───────┬───────┬───────┬───────┐                    ┌───────┬───────┬───────┬───────┬───────┬───────┬────────┐
   │  Esc   │   1   │   2   │   3   │   4   │   5   │  IME  │ ╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮ │   6   │   7   │   8   │   9   │   0   │   -   │ BckSp  │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤ │╰╯╰╯╰╯╰╯╰╯╰╯╰╯╰╯│ ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  TAB   │   q   │   w   │   e   │   r   │   t   │   `   ├─╯                ╰─┤   AI  │   y   │   u   │   i   │   o   │   p   │   \    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤                    ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  FN    │   a   │   s   │   d   │   f   │   g   │   '   │  (MB1)             │  Intl │   h   │   j   │   k   │   l   │   =   │  Ret   │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────╮  ╭────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │ Shift  │   z   │   x   │   c   │   v   │   b   │  Nuhs │  Num!  │  │   [    │   ]   │   n   │   m   │   ,   │   ;   │  Up   │ Shift  │
   └┬───────┼───────┼───────┼───────┼──────┬┴───────┼───────┼────────┤  ├────────┼───────┼───────┴┬──────┼───────┼───────┼───────┼───────┬┘
    │ Ctrl  │  Os   │  Alt  │  Ctx  │      │  Space │  Del  │   Ret  │  │  Lang  │   /   │ Space  │      │   .   │  Left │  Down │ Right │
    └───────┴───────┴───────┴───────┘      └────────┴───────┴────────╯  └────────┴───────┴────────┘      └───────┴───────┴───────┴───────┘
*/
    [_L0] = LAYOUT_left_right_stacked(
        KC_ESC,     KC_1,       KC_2,       KC_3,       KC_4,       KC_5,       KC_IME,
        KC_TAB,     KC_Q,       KC_W,       KC_E,       KC_R,       KC_T,       KC_GRAVE,
        MO(_FL),   KC_A,       KC_S,       KC_D,       KC_F,       KC_G,       KC_QUOTE,   MS_BTN1,
        KC_LSFT,    KC_Z,       KC_X,       KC_C,       KC_V,       KC_B,       TO(_EMJ),   MO(_NL),
        KC_LCTL,    KC_LWIN,    KC_LALT,    KC_APP,                 KC_SPACE,   KC_DEL,     KC_ENTER,

                    KC_6,       KC_7,       KC_8,       KC_9,       KC_0,       KC_MINUS,   KC_BSPC,
                    KC_AI,      KC_Y,       KC_U,       KC_I,       KC_O,       KC_P,       KC_BSLS,
        KC_NO,      MO(_ADDLANG1),KC_H,     KC_J,       KC_K,       KC_L,       KC_EQUAL,   KC_ENTER,
        KC_LBRC,    KC_RBRC,    KC_N,       KC_M,       KC_COMMA,   KC_SCLN,    KC_UP,      KC_RSFT,
        KC_LANG,    KC_SLASH,    KC_SPC,                KC_DOT,     KC_LEFT,    KC_DOWN,    KC_RIGHT
        ),

/*
                                                              ┌────────────────┐
                                                              │     QWERTY!    │
                                                              └────────────────┘
   ┌────────┬───────┬───────┬───────┬───────┬───────┬───────┐                    ┌───────┬───────┬───────┬───────┬───────┬───────┬────────┐
   │  Esc   │   1   │   2   │   3   │   4   │   5   │   6   │ ╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮ │   7   │   8   │   9   │   0   │   -   │   =   │   AI   │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤ │╰╯╰╯╰╯╰╯╰╯╰╯╰╯╰╯│ ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  TAB   │   q   │   w   │   e   │   r   │   t   │   `   ├─╯                ╰─┤   y   │   u   │   i   │   o   │   p   │   [   │  IME   │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤                    ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  FN    │   a   │   s   │   d   │   f   │   g   │   '   │  (MB1)             │   h   │   j   │   k   │   l   │   ;   │   ]   │    \   │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────╮  ╭────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │ Shift  │ Nuhs  │   z   │   x   │   c   │   v   │   b   │  Num!  │  │  Lang  │  Ctx  │   n   │   m   │   ,   │   .   │   /   │ Shift  │
   └┬───────┼───────┼───────┼───────┼──────┬┴───────┼───────┼────────┤  ├────────┼───────┼───────┴┬──────┼───────┼───────┼───────┼───────┬┘
    │ Ctrl  │  Os   │  Alt  │  Intl │      │  Space │  Del  │   Ins  │  │  Ret   │ BckSp │ Space  │      │ Left  │   Up  │  Down │ Right │
    └───────┴───────┴───────┴───────┘      └────────┴───────┴────────╯  └────────┴───────┴────────┘      └───────┴───────┴───────┴───────┘
*/

    [_L1] = LAYOUT_left_right_stacked(
        KC_ESC,     KC_1,       KC_2,       KC_3,       KC_4,       KC_5,       KC_6,
        KC_TAB,     KC_Q,       KC_W,       KC_E,       KC_R,       KC_T,       KC_GRAVE,
        MO(_FL),   KC_A,       KC_S,       KC_D,       KC_F,       KC_G,       KC_QUOTE,   MS_BTN1,
        KC_LSFT,    TO(_EMJ),   KC_Z,       KC_X,       KC_C,       KC_V,       KC_B,       MO(_NL),
        KC_LCTL,    KC_LWIN,    KC_LALT,    MO(_ADDLANG1),          KC_SPACE,   KC_DEL,     KC_ENTER,

                    KC_7,       KC_8,       KC_9,       KC_0,       KC_MINUS,   KC_EQUAL,   KC_AI,
                    KC_Y,       KC_U,       KC_I,       KC_O,       KC_P,       KC_LBRC,    KC_IME,
        KC_NO,      KC_H,       KC_J,       KC_K,       KC_L,       KC_SCLN,    KC_RBRC,    KC_BSLS,
        KC_LANG,    KC_APP,     KC_N,       KC_M,       KC_COMMA,   KC_DOT,     KC_SLASH,   KC_RSFT,
        KC_ENTER,   KC_BSPC,    KC_SPC,                 KC_LEFT,    KC_UP,      KC_DOWN,    KC_RIGHT
        ),
/*
                                                              ┌────────────────┐
                                                              │   Colemak DH   │
                                                              └────────────────┘
   ┌────────┬───────┬───────┬───────┬───────┬───────┬───────┐                    ┌───────┬───────┬───────┬───────┬───────┬───────┬────────┐
   │  Esc   │   1   │   2   │   3   │   4   │   5   │  IME  │ ╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮ │   6   │   7   │   8   │   9   │   0   │   -   │   =    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤ │╰╯╰╯╰╯╰╯╰╯╰╯╰╯╰╯│ ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  TAB   │   q   │   w   │   f   │   p   │   b   │   `   ├─╯                ╰─┤   j   │   l   │   u   │   y   │   ;   │   [   │  Intl  │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤                    ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  FN    │   a   │   r   │   s   │   t   │   g   │   '   │  (MB1)             │   m   │   n   │   e   │   i   │   o   │   ]   │    \   │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────╮  ╭────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │ Shift  │   z   │   x   │   c   │   d   │   v   │  Nuhs |  Num!  │  │  Lang  │   AI  │   k   │   h   │   ,   │   .   │   /   │ Shift  │
   └┬───────┼───────┼───────┼───────┼──────┬┴───────┼───────┼────────┤  ├────────┼───────┼───────┴┬──────┼───────┼───────┼───────┼───────┬┘
    │ Ctrl  │  Os   │  Alt  │  Ctx  │      │  Space │  Del  │   Ret  │  │  Ret   │ BckSp │ Space  │      │ Left  │   Up  │  Down │ Right │
    └───────┴───────┴───────┴───────┘      └────────┴───────┴────────╯  └────────┴───────┴────────┘      └───────┴───────┴───────┴───────┘
*/
    [_L2] = LAYOUT_left_right_stacked(
        KC_ESC,     KC_1,       KC_2,       KC_3,       KC_4,       KC_5,       KC_IME,
        KC_TAB,     KC_Q,       KC_W,       KC_F,       KC_P,       KC_B,       KC_GRAVE,
        MO(_FL),   KC_A,       KC_R,       KC_S,       KC_T,       KC_G,       KC_QUOTE,   MS_BTN1,
        KC_LSFT,    KC_Z,       KC_X,       KC_C,       KC_D,       KC_V,       TO(_EMJ),    MO(_NL),
        KC_LCTL,    KC_LWIN,    KC_LALT,    KC_APP,                 KC_SPACE,   KC_DEL,     KC_ENTER,

                    KC_6,       KC_7,       KC_8,       KC_9,       KC_0,       KC_MINUS,   KC_EQUAL,
                    KC_J,       KC_L,       KC_U,       KC_Y,       KC_SCLN,    KC_LBRC,    MO(_ADDLANG1),
        KC_NO,      KC_M,       KC_N,       KC_E,       KC_I,       KC_O,       KC_RBRC,    KC_BSLS,
        KC_LANG,    KC_AI,      KC_K,       KC_H,       KC_COMMA,   KC_DOT,     KC_SLASH,   KC_RSFT,
        KC_ENTER,   KC_BSPC,    KC_SPC,                 KC_LEFT,    KC_UP,      KC_DOWN,    KC_RIGHT
        ),
        /*
                                                              ┌────────────────┐
                                                              │       Neo      │
                                                              └────────────────┘
   ┌────────┬───────┬───────┬───────┬───────┬───────┬───────┐                    ┌───────┬───────┬───────┬───────┬───────┬───────┬────────┐
   │  Esc   │   1   │   2   │   3   │   4   │   5   │   <   │ ╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮ │   6   │   7   │   8   │   9   │   0   │   -   │   `    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤ │╰╯╰╯╰╯╰╯╰╯╰╯╰╯╰╯│ ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  TAB   │   x   │   v   │   l   │   c   │   w   │   ^   ├─╯                ╰─┤   k   │   h   │   g   │   f   │   q   │   ß   │   ´    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤                    ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  FN    │   u   │   i   │   a   │   e   │   o   │   '   │  (MB1)             │   s   │   n   │   r   │   t   │   d   │   y   │   \    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────╮  ╭────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │ Shift  │   #   │   ü   │   ö   │   ä   │   p   │   z   │  Num!  │  │  Lang  │   +   │   b   │   m   │   ,   │   .   │   j   │ Shift  │
   └┬───────┼───────┼───────┼───────┼──────┬┴───────┼───────┼────────┤  ├────────┼───────┼───────┴┬──────┼───────┼───────┼───────┼───────┬┘
    │ Ctrl  │  Os   │  Alt  │  Ctx  │      │  Space │  Del  │   Ret  │  │  Ret   │ BckSp │ Space  │      │ Left  │   Up  │  Down │ Right │
    └───────┴───────┴───────┴───────┘      └────────┴───────┴────────╯  └────────┴───────┴────────┘      └───────┴───────┴───────┴───────┘
*/
    [_L3] = LAYOUT_left_right_stacked(
        KC_ESC,     KC_1,       KC_2,       KC_3,       KC_4,       KC_5,       DE_LABK,
        KC_TAB,     KC_X,       KC_V,       KC_L,       KC_C,       KC_W,       DE_CIRC,
        MO(_FL),   KC_U,       KC_I,       KC_A,       KC_E,       KC_O,       KC_QUOTE,   MS_BTN1,
        KC_LSFT,    DE_HASH,    DE_UDIA,    DE_ODIA,    DE_ADIA,    KC_P,       DE_Z,       MO(_NL),
        KC_LCTL,    KC_LWIN,    KC_LALT,    KC_APP,                 KC_SPACE,   KC_DEL,     KC_ENTER,

                    KC_6,       KC_7,       KC_8,       KC_9,       KC_0,       DE_MINS,    DE_GRV,
                    KC_K,       KC_H,       KC_G,       KC_F,       KC_Q,       DE_SS,      DE_ACUT,
        KC_NO,      KC_S,       KC_N,       KC_R,       KC_T,       KC_D,       DE_Y,       KC_BSLS,
        KC_LANG,    DE_PLUS,    KC_B,       KC_M,       KC_COMMA,   KC_DOT,     KC_J,       KC_RSFT,
        KC_ENTER,   KC_BSPC,    KC_SPC,                 KC_LEFT,    KC_UP,      KC_DOWN,    KC_RIGHT
        ),
        /*
                                                              ┌────────────────┐
                                                              │    Workman     │
                                                              └────────────────┘
   HOME ROW MODS live on this layout and ONLY on this layout — it is the board's
   demonstrator for them. Tap the key, get the letter; hold it, get the modifier,
   in Miryoku's GACS order (GUI/Alt/Ctrl/Shift, outside in, mirrored). The `x/M`
   cells below read tap/hold.
   Two reasons this is a per-LAYOUT choice rather than a board-wide one:
     * a mod-tap only exists on the layer that declares it, so the other four
       base layouts are untouched and the base-layout switch IS the on/off
       switch — no setting, no timing change anywhere else;
     * the keycap can SAY so. os_hints.c draws the held modifier as a 2x2 mark
       badge at the bottom-right, so unlike every other keyboard the hold is
       visible rather than folklore.
   ⚠️ The right ring finger is LALT_T, not RALT_T as a literal GACS reading would
   give. RALT is AltGr, which on this board is a deliberate, separate function
   with its own keycap legends — a home row mod that silently produced alternate
   characters would be a surprise, not a modifier. Change the one token if you
   want the literal Miryoku behaviour.
   ⚠️ Tuning lives in split72/config.h (TAPPING_TERM / CHORDAL_HOLD /
   PERMISSIVE_HOLD / FLOW_TAP_TERM). Since protocol v29 TAPPING_TERM and
   FLOW_TAP_TERM are only the defaults: the host sets both at runtime (HID cmd
   44, base/tap_terms.h). Besides these eight keys only the AI key reads the
   tapping term (ai_mode.h), so those settings reach them and any key the user maps.
   ┌────────┬───────┬───────┬───────┬───────┬───────┬───────┐                    ┌───────┬───────┬───────┬───────┬───────┬───────┬────────┐
   │  Esc   │   1   │   2   │   3   │   4   │   5   │   `   │ ╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮╭╮ │   6   │   7   │   8   │   9   │   0   │   -   │   =    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤ │╰╯╰╯╰╯╰╯╰╯╰╯╰╯╰╯│ ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  TAB   │   q   │   d   │   r   │   w   │   b   │   AI  ├─╯                ╰─┤   j   │   f   │   u   │   p   │   ;   │   [   │   ]    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┤                    ├───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │  FN    │  a/G  │  s/A  │  h/C  │  t/S  │   g   │ Emoji │  (MB1)             │   y   │  n/S  │  e/C  │  o/A  │  i/G  │   '   │   \    │
   ├────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────╮  ╭────────┼───────┼───────┼───────┼───────┼───────┼───────┼────────┤
   │ Shift  │   z   │   x   │   m   │   c   │   v   │  Intl │  Num!  │  │  Lang  │  IME  │   k   │   l   │   ,   │   .   │   /   │ Shift  │
   └┬───────┼───────┼───────┼───────┼──────┬┴───────┼───────┼────────┤  ├────────┼───────┼───────┴┬──────┼───────┼───────┼───────┼───────┬┘
    │ Ctrl  │  Os   │  Alt  │  Ctx  │      │  Space │  Del  │   Ret  │  │  Ret   │ BckSp │ Space  │      │ Left  │   Up  │  Down │ Right │
    └───────┴───────┴───────┴───────┘      └────────┴───────┴────────╯  └────────┴───────┴────────┘      └───────┴───────┴───────┴───────┘
*/
    [_L4] = LAYOUT_left_right_stacked(
        KC_ESC,     KC_1,       KC_2,       KC_3,       KC_4,       KC_5,       KC_GRAVE,
        KC_TAB,     KC_Q,       KC_D,       KC_R,       KC_W,       KC_B,       KC_AI,
        MO(_FL),   LGUI_T(KC_A), LALT_T(KC_S), LCTL_T(KC_H), LSFT_T(KC_T), KC_G,   TO(_EMJ),     MS_BTN1,
        KC_LSFT,    KC_Z,       KC_X,       KC_M,       KC_C,       KC_V,       MO(_ADDLANG1), MO(_NL),
        KC_LCTL,    KC_LWIN,    KC_LALT,    KC_APP,                 KC_SPACE,   KC_DEL,     KC_ENTER,

                    KC_6,       KC_7,       KC_8,       KC_9,       KC_0,       KC_MINUS,   KC_EQUAL,
                    KC_J,       KC_F,       KC_U,       KC_P,       KC_SCLN,    KC_LBRC,    KC_RBRC,
        KC_NO,      KC_Y,     RSFT_T(KC_N), RCTL_T(KC_E), LALT_T(KC_O), RGUI_T(KC_I), KC_QUOTE, KC_BSLS,
        KC_LANG,    KC_IME,     KC_K,       KC_L,       KC_COMMA,   KC_DOT,     KC_SLASH,   KC_RSFT,
        KC_ENTER,   KC_BSPC,    KC_SPC,                 KC_LEFT,    KC_UP,      KC_DOWN,    KC_RIGHT
        ),
    /* Function Layer (Fn) — ONE layer for all five base layouts, with the F-ROW
       DERIVED AT RUNTIME from whichever base layout is active.
       There used to be two, _FL0 and _FL1, differing only in where the F-row is cut
       between the halves: _FL0 F1..F5 left / F6..F12 right, _FL1 F1..F6 left /
       F7..F12 right. The reason was to line each layout's F-key up with its own
       number key, and only _L1 (Stag) needs the second cut — it carries 1..6 on its
       left half where the other four carry 1..5.
       Two hand-maintained copies drifted, as two hand-maintained copies do: _L2
       (Colemak) and _L4 (Workman) both have the ordinary 1..5 / 6..0 row and were
       both wired to _FL1, so F6 sat over their "-" / "`" key and every F-key from 6
       up was one position off. CAPS/INS had drifted apart too, with no layout reason.
       So the cut is computed instead of copied — see fl_aligned_keycode() in
       poly_keymap.c. Every layout is now aligned, Colemak and Workman included.
       ⚠️ The 14 entries below are NOT dead data. They are the PRISTINE REFERENCE:
       the alignment runs only while the stored row still matches them exactly, and
       switches off for the whole row the moment the host editor changes any of it
       (the editor reads through dynamic_keymap_get_buffer(), which cannot see a
       runtime derivation, so aligning an edited row would show one keycode and type
       another). They are also what a pristine Qwerty board resolves to, so the
       default case is a no-op — verified, not assumed.
       CAPS/INS keep _FL0's placement, the one Qwerty has always used.
       Fn + the key above the right Shift (\ on QWERTY) is TO(_ML), the MIDI layer.
       The host's MIDI guide (cmd 47 op 2) rings Fn and then this key; boards that
       stored a keymap get it once from KEYMAP_MIG_FN_MIDI. */
    [_FL] = LAYOUT_left_right_stacked(
        OSL(_UL),   KC_F1,      KC_F2,      KC_F3,      KC_F4,      KC_F5,     TO(_UL),
        _______,    _______,    _______,    _______,    _______,    _______,    _______,
        _______,    _______,    _______,    _______,    _______,    _______,    _______,    _______,
        KC_CAPS,    _______,    _______,    _______,    _______,    _______,    _______,    _______,
        _______,    _______,    _______,    _______,                _______,    _______,    _______,

                    KC_F6,      KC_F7,      KC_F8,      KC_F9,      KC_F10,      KC_F11,    KC_F12,
                    MS_BTN1,    MS_BTN2,    _______,    _______,    _______,    _______,    TO(_SL),
        _______,    MS_BTN3,    _______,    _______,    _______,   _______,    _______,    TO(_ML),
        TO(_NL),    _______,    _______,    _______,    _______,    _______,    _______,    KC_INS,
        KC_RALT,    KC_RWIN,    KC_RCTL,                KC_HOME,    KC_PGUP,    KC_PGDN,    KC_END
        ),
     //Num Layer
    [_NL] = LAYOUT_left_right_stacked(
        KC_NO,      KC_NUM,     KC_PSLS,    KC_PAST,    KC_PMNS,    KC_NO,      KC_NO,
        MS_BTN1,    KC_KP_7,    KC_KP_8,    KC_KP_9,    KC_PPLS,    KC_INS,     KC_NO,
        KC_NO,      KC_KP_4,    KC_KP_5,    KC_KP_6,    KC_PPLS,    KC_DEL,     KC_NO,     _______,
        KC_NO,      KC_KP_1,    KC_KP_2,    KC_KP_3,    KC_PENT,    KC_NO,      KC_NO,     _______,
        KC_BASE,    KC_KP_0,    KC_PDOT,    KC_PENT,                MS_BTN2, KC_NO,     KC_NO,

                    KC_NO,      KC_NO,      KC_NUM,     KC_PSLS,    KC_PAST,    KC_PMNS,   KC_NO,
                    KC_NO,      KC_INS,     KC_KP_7,    KC_KP_8,    KC_KP_9,    KC_PPLS,   KC_NO,
        _______,    KC_NO,      KC_DEL,     KC_KP_4,    KC_KP_5,    KC_KP_6,    KC_PPLS,   KC_NO,
        _______,    _______,    KC_NO,      KC_KP_1,    KC_KP_2,    KC_KP_3,    KC_PENT,   KC_NO,
        _______,    KC_NO,      KC_NO,                  KC_KP_0,    KC_PDOT,    KC_PENT,   KC_BASE
        ),
    //Util Layer
    [_UL] = LAYOUT_left_right_stacked(
        // MACRO ROW. F13..F24 used to live here; they are a set almost nobody presses,
        // and this is the only place on the board where sixteen macros can be reached
        // without the host app. Shift reaches M12..M15 on the first four (see
        // poly_macro_banked_id); the other eight draw blank when shifted, which on a
        // keyboard whose keycaps are displays needs no explaining. F13..F24 remain
        // assignable to any key from the host's layout editor.
        // REC heads its own row, on the outer column the macros deliberately left
        // free: the gesture is tap REC, pick a slot from the row beside it, tap REC
        // again to stop. Nothing else on the board records a macro.
        KC_MACRO_REC, QK_MACRO_0, QK_MACRO_1, QK_MACRO_2, QK_MACRO_3, QK_MACRO_4, QK_MACRO_5,
        // Shifted one column INWARD so the outer column (Tab on the base layers)
        // stays free, and each key lines up under an F-key above it.
        KC_NO,      KC_MYCM,    KC_CALC,    KC_PSCR,    KC_SCRL,    KC_BRK,     KC_IDDQD,
        KC_NO,      KC_DMIN,    KC_D1Q,     KC_DHLF,    KC_D3Q,     KC_DMAX,    KC_NO,      _______,
        // Centred under the five presets above (cols 1-5): three keys centre on col 3.
        // Auto/manual sits BETWEEN - and +, so the row reads dimmer / mode / brighter.
        KC_LSFT,    KC_NO,      KC_DDIM,    KC_DAUTO,   KC_DBRI,    KC_NO,      KC_NO,      KC_NO,
        KC_BASE,    KC_NO,      KC_NO,      KC_NO,                  KC_NO,      KC_NO,      KC_NO,

                    QK_MACRO_6, QK_MACRO_7, QK_MACRO_8, QK_MACRO_9, QK_MACRO_10, QK_MACRO_11, KC_NO,
                    KC_NO,      KC_MPRV,    KC_MPLY,    KC_MSTP,    KC_MNXT,    KC_IDDQD,   TO(_SL),
        // Sound sits directly under the transport row so the whole media block reads as
        // one group: MRWD/MFFD bracket the volume trio, each under its transport key.
        // Shifted one column OUTWARD to make that alignment true - MRWD now sits under
        // MPRV, MUTE under MPLY, and so on to MFFD under the IDDQD slot.
        // TO(_ML) sits directly under TO(_SL), so both layer switches share the outer column.
        _______,    KC_NO,      KC_MRWD,    KC_MUTE,    KC_VOLD,    KC_VOLU,    KC_MFFD,    TO(_ML),
        // KC_GLYPH_SIZE_UP is the SINGLE legend-size key - Shift reverses the direction
        // and the legend carries the current tier as a digit, so no second key is needed.
        // It sits where Ctx (KC_APP) lives on the base layers.
        KC_NO,      KC_GLYPH_SIZE_UP, KC_NO, KC_NO,     KC_NO,      KC_NO,      KC_NO,      KC_RSFT,
        KC_NO,      KC_NO,      KC_NO,                  KC_NO,      KC_NO,      KC_NO,      KC_BASE
        ),
    // MIDI layer (USB MIDI, send-only; reached with TO(_ML) on _UL, left with KC_BASE on
    // the lower-left corner key, where Ctrl sits on the base layers). Esc is All Notes Off,
    // the panic key; the number row's inner key returns to the home octave (OCT 4).
    // The piano follows the computer-keyboard mode of Ableton Live and Logic Pro: white
    // keys C4..F5 on the home row, black keys above them, and blank keys where a piano
    // has no black key (B-C, E-F). Z/X octave and C/V velocity are the same in both
    // DAWs; Tab sustain and 1/2 pitch bend are Logic's. MI_C plays C4 because
    // keyboard_post_init_user() starts the octave one above QMK's default.
    // No function appears twice on one half; each half has its own pedals, octave,
    // channel and panic keys, so one hand can use them while the other plays.
    // The arguments follow the LAYOUT macro's order, not the visual rows: the two
    // encoder positions (3,7) and (8,0) are transparent.
    [_ML] = LAYOUT_left_right_stacked(
        MI_AOFF, MI_BNDD, MI_BNDU, MI_MOD, MI_CHND, MI_CHNU, MI_OC3,
        MI_SUST, KC_NO, MI_Cs, MI_Ds, KC_NO, MI_Fs, MI_TR0,
        MI_LEG, MI_C, MI_D, MI_E, MI_F, MI_G, MI_PORT,
        _______, MI_CH1, MI_OCTD, MI_OCTU, MI_VELD, MI_VELU, MI_TRSD, MI_TRSU,
        KC_NO, KC_BASE, MI_MODD, MI_MODU, MI_OC2, MI_SOST, MI_SOFT, MI_VL6,

        MI_VL2, MI_VL3, MI_VL5, MI_VL6, MI_VL8, MI_VL10, MI_AOFF,
        MI_MOD, MI_Gs, MI_As, KC_NO, MI_Cs1, MI_Ds1, KC_NO,
        _______,
        MI_PORT, MI_A, MI_B, MI_C1, MI_D1, MI_E1, MI_F1,
        MI_CHND,
        MI_CHNU, MI_OC1, MI_OC2, MI_OC3, MI_OC4, MI_OCTU, MI_LEG,
        MI_SOFT, MI_SOST, MI_SUST, MI_OC5, MI_BNDD, MI_OCTD, MI_BNDU
        ),
    //Settings Layer — row 2 hosts the OS selection keys: KC_OS_SET_AUTO returns to
    // auto (host/USB detection) and the rest pin a specific OS. They are radio-style
    // (the active choice shows a lit toggle in its legend). This replaces the single
    // cycling KC_OS_ICON; the per-OS semantic action keys are not mapped here.
    //
    // ⚠️ EE_CLR and KC_STORE_EE are deliberately NOT mapped. Both cost more than they
    // give on a board whose persistence is automatic: KC_STORE_EE only forces a flush
    // the next suspend/shutdown would do anyway (save_all_dirty() runs on suspend, on
    // the host shutdown signal and before a firmware apply), so its whole value is
    // saving a few seconds — while EE_CLR wipes every stored setting AND the dynamic
    // keymap, with no confirmation and no undo, from a layer reached by two taps.
    // A destructive key that near-duplicates a no-op key is the wrong trade; both stay
    // reachable from PolyKybdHost, where a mis-click can be reconsidered.
    [_SL] = LAYOUT_left_right_stacked(
        // ROW 3 (both halves) is the ADVANCED row: every key on it is blank and inert
        // until KC_SETTINGS_MORE is tapped, and re-hides itself on leaving the layer
        // (see settings_key_is_gated / layer_state_set_user). Rows 0-2 keep the
        // everyday settings — OS pins, base-layer picks — visible at all times.
        //
        // The gated keys were scattered across rows 0 and 4 before; collecting them
        // on one row is what makes "these are the ones behind the button" legible
        // from the board rather than from this file. QK_MAKE is gone entirely — it
        // rebuilds firmware from a keypress, which is a developer affordance that has
        // no business one tap from the layer a user opens to change the OS pin.
        KC_NO,      KC_NO,      KC_NO,      KC_NO,      KC_NO,      KC_NO,      KC_NO,
        KC_NO,      KC_OS_SET_AUTO, KC_OS_SET_WINDOWS, KC_OS_SET_MACOS, KC_OS_SET_LINUX, KC_OS_SET_ANDROID, KC_NO,
        KC_NO,      KC_L0,      KC_L1,      KC_L2,      KC_L3,      KC_L4,      KC_NO,      _______,
        // More sits on the OUTER edge, where the row starts reading.
        // KC_IDLE_TIMEOUT sits NEXT TO KC_IDLE_STYLE, not at the row's far end: the two
        // are one setting split in half ("which animation" / "after how long"), and the
        // row fills inward from the outer edge with its slack at the far end, so this
        // is the next slot either rule would pick. KC_DEMO takes the next free slot after
        // the toggles: it swallows every key until Esc is held, so it belongs behind More
        // with the other keys a stray tap should not reach. KC_DEMO_KEYS (the same loop,
        // typing into the host) takes the last slot beside it.
        KC_SETTINGS_MORE, KC_IDLE_STYLE, KC_IDLE_TIMEOUT, KC_GLYPH_SCRIPT, KC_TOGMODS, KC_TOGTEXT, KC_DEMO, KC_DEMO_KEYS,
        KC_BASE,    KC_NO,      KC_NO,      KC_NO,                  KC_NO,      KC_NO,      KC_NO,


        //             RM_PREV,    RGB_M_SW,   RGB_M_R,    KC_RGB_TOG, RGB_M_P,    RGB_M_B,    RM_NEXT,
        //             KC_NO,      RM_SPDD,    RM_SPDU,    KC_NO,      RM_HUED,    RM_HUEU,    KC_NO,
        // _______,    KC_NO,      RM_VALD,    RM_VALU,    KC_NO,      RM_SATD,    RM_SATU,    KC_NO,
                    RM_PREV,   RGB_M_SW,   RGB_M_R,    KC_RGB_TOG, RGB_M_P,    RGB_M_B,    RM_NEXT,
                    KC_NO,      RM_SPDD,    RM_SPDU,    KC_NO,      RM_HUED,    RM_HUEU,    KC_NO,
        _______,    KC_NO,      RM_VALD,    RM_VALU,    KC_NO,      RM_SATD,    RM_SATU,    KC_NO,
        // EE_CLR and KC_STORE_EE are deliberately UNMAPPED — see the note above [_SL].
        // Row 3 again: the two IRREVERSIBLE keys (Restart, Boot) sit at the OUTER end,
        // away from the toggles, so a slip while reaching for Dbg cannot land on them —
        // but with no GAP before them. A blank key mid-row reads as a key that failed to
        // render rather than as spacing, which is the one thing a row of keys that are
        // blank until revealed must not look like; the row's slack sits at the far edge
        // instead, where the left half already puts its own.
        KC_NO,      KC_NO,      DB_TOGG,    KC_DEADKEY, KC_EDEN,    QK_RBT,     QK_BOOT,    KC_NO,
        KC_NO,      KC_NO,      KC_NO,                  KC_NO,      KC_NO,      KC_NO,      KC_BASE
        ),
    // Language Selection Layer — mirrors the emoji picker. TOP row of the LEFT
    // block = the six continent region tabs (LCAT) with the wrapping page-prev
    // arrow on the outer end; TOP row of the RIGHT block = the six unicode-input
    // mode keys with page-next on the outer end. The active region's language
    // slots (LSLOT) fill the middle rows; the 12 MRU recents sit on the BOTTOM
    // row of each block (top-bar marked). No Preset key — Clear is on the right
    // thumb (former right base key); the left base key still exits.
    //
    // Slot numbering is ROW-MAJOR ACROSS BOTH HALVES: each physical row is filled
    // left-half then right-half before moving down, so languages read
    // left-to-right across the whole keyboard rather than down the left half and
    // then down the right. Per-row counts are 6+6, 6+6, 7+7 (= 38 slots):
    //   row 1  left 0..5   right 6..11
    //   row 2  left 12..17 right 18..23
    //   row 3  left 24..30 right 31..37
    // The left outer column below the page arrow holds the user language keys
    // (LUSER(n) = slot n): each shows its slot's language unless the slot is empty
    // or an override, else blank.
    [_LL] = LAYOUT_left_right_stacked(
        KC_LANG_PAGE_PREV, LCAT(0),    LCAT(1),    LCAT(2),    LCAT(3),    LCAT(4),    LCAT(5),
        LUSER(0),          LSLOT(0),   LSLOT(1),   LSLOT(2),   LSLOT(3),   LSLOT(4),   LSLOT(5),
        LUSER(1),   LSLOT(12),  LSLOT(13),  LSLOT(14),  LSLOT(15),  LSLOT(16),  LSLOT(17),  MS_BTN1,
        LUSER(2),   LSLOT(24),  LSLOT(25),  LSLOT(26),  LSLOT(27),  LSLOT(28),  LSLOT(29),  LSLOT(30),
        KC_BASE,    LMRU(0),    LMRU(1),    LMRU(2),                LMRU(3),    LMRU(4),    LMRU(5),

                    QK_UNICODE_MODE_MACOS, QK_UNICODE_MODE_WINCOMPOSE, QK_UNICODE_MODE_EMACS, QK_UNICODE_MODE_WINDOWS, QK_UNICODE_MODE_LINUX, QK_UNICODE_MODE_BSD, KC_LANG_PAGE_NEXT,
                    LSLOT(6),   LSLOT(7),   LSLOT(8),   LSLOT(9),   LSLOT(10),  LSLOT(11),  KC_NO,
        KC_NO,      LSLOT(18),  LSLOT(19),  LSLOT(20),  LSLOT(21),  LSLOT(22),  LSLOT(23),  KC_NO,
        LSLOT(31),  LSLOT(32),  LSLOT(33),  LSLOT(34),  LSLOT(35),  LSLOT(36),  LSLOT(37),  KC_NO,
        LMRU(6),    LMRU(7),    LMRU(8),                LMRU(9),    LMRU(10),   LMRU(11),   KC_LANG_CLEAR
        ),
    [_ADDLANG1] = LAYOUT_left_right_stacked(
        // Page arrows on the OUTER ENDS — prev at the far left of this block, next at
        // the far right of the other one — with the 12 variation slots between them.
        // That is the same arrangement as the emoji and language layers below
        // (KC_EMJ_PAGE_PREV / _NEXT, KC_LANG_PAGE_PREV / _NEXT), so paging is the same
        // gesture everywhere; split42 matches it too.
        KC_LAT_PAGE_PREV, KC_LAT0, KC_LAT1, KC_LAT2, KC_LAT3, KC_LAT4, KC_LAT5,
        KC_NO,      _______,    _______,    _______,    _______,    _______,    _______,
        KC_NO,      _______,    _______,    _______,    _______,    _______,    _______,    _______,
        _______,    _______,    _______,    _______,    _______,    _______,    _______,    _______,
        // Ctrl is the variation-picker modifier (LATIN_PICKER_MOD), so it MUST fall
        // through to the base layer here -- it used to be KC_NO, which is why the
        // picker was on Alt.  Alt is now KC_NO instead: the picker swallows the keys
        // it handles, so the host saw a bare Alt tap and Windows moved focus to the
        // menu bar, right in the middle of typing an accented letter.
        // [4,1] (GUI on the base layers) carries KC_LAT_REMAP: it is dead on this
        // layer and sits directly beside the Ctrl at [4,0], so the two picker
        // gestures -- Ctrl picks another FORM, this picks another LETTER -- are
        // adjacent on the same hand.
        _______,    KC_LAT_REMAP, KC_NO,    _______,                _______,    _______,    _______,

                    KC_LAT6,    KC_LAT7,    KC_LAT8,    KC_LAT9,    KC_LAT10,   KC_LAT11,   KC_LAT_PAGE_NEXT,
                    _______,    _______,    _______,    _______,    _______,    _______,    KC_NO,
        _______,    _______,    _______,    _______,    _______,    _______,    _______,    KC_NO,
        _______,    _______,    _______,    _______,    _______,    _______,    _______,    _______,
        _______,    _______,    _______,                _______,    _______,    _______,    _______
        ),
    // Emoji picker. The tab order is set here, not by the category number: the two
    // symbol tabs (10 Marks & Icons, 3 Symbols & Math) sit together before Latin (11).
    // TOP row = the 12 category tabs with the wrapping page arrows
    // on the outer ends; the 38 emoji slots of the current category/page fill the
    // middle rows; the 12 MRU recents sit on the BOTTOM row of each block
    // (top-bar marked). No Preset key — Clear is on the right thumb (former right
    // base key); the left base key still exits.
    [_EMJ] = LAYOUT_left_right_stacked(
        KC_EMJ_PAGE_PREV, KC_EMJ_CAT(0),  KC_EMJ_CAT(1),  KC_EMJ_CAT(2),  KC_EMJ_CAT(4),  KC_EMJ_CAT(5),  KC_EMJ_CAT(6),
        KC_EMJ_MODE,      ESLOT(0),       ESLOT(1),       ESLOT(2),       ESLOT(3),       ESLOT(4),       ESLOT(5),
        KC_EMJ_S_CLEAR, ESLOT(6),   ESLOT(7),       ESLOT(8),       ESLOT(9),       ESLOT(10),      ESLOT(11),      KC_NO,
        KC_EMJ_S_SPACE, ESLOT(12),  ESLOT(13),      ESLOT(14),      ESLOT(15),      ESLOT(16),      ESLOT(17),      ESLOT(18),
        KC_BASE,    EMRU(0),        EMRU(1),        EMRU(2),                        EMRU(3),        EMRU(4),        EMRU(5),

                    KC_EMJ_CAT(7),  KC_EMJ_CAT(8),  KC_EMJ_CAT(9),  KC_EMJ_CAT(10), KC_EMJ_CAT(3),  KC_EMJ_CAT(11), KC_EMJ_PAGE_NEXT,
                    ESLOT(19),      ESLOT(20),      ESLOT(21),      ESLOT(22),      ESLOT(23),      ESLOT(24),      KC_NO,
        KC_NO,      ESLOT(25),      ESLOT(26),      ESLOT(27),      ESLOT(28),      ESLOT(29),      ESLOT(30),      KC_NO,
        ESLOT(31),  ESLOT(32),      ESLOT(33),      ESLOT(34),      ESLOT(35),      ESLOT(36),      ESLOT(37),      KC_EMJ_S_BKSP,
        EMRU(6),    EMRU(7),        EMRU(8),                        EMRU(9),        EMRU(10),       EMRU(11),       KC_EMJ_CLEAR
        )
};


#define LX(x,y) ((x)/2),y
// Placed in .rodata so the 296-byte table sits in flash rather than RAM.
// QMK only reads g_led_config (verified in quantum/{led,rgb}_matrix/*.c); the
// type stays non-const to match the upstream extern declaration in
// quantum/rgb_matrix/rgb_matrix.h, so this is a placement override only.
//
// ⚠️ EXPECTED BUILD WARNING, and it is OURS despite where it points. This line is
// what makes every build print
//     /tmp/ccXXXXXX.s: Assembler messages:
//     /tmp/ccXXXXXX.s:NNN: Warning: setting incorrect section attributes for .rodata
// attributed to `quantum/keymap_introspection.c` — which is STOCK UPSTREAM and
// contains no section attribute at all. It compiles this file (`#include KEYMAP_C`),
// so the warning is reported against it. Mechanism: g_led_config cannot be const (it
// must match the upstream `extern led_config_t g_led_config`), so GCC emits
// `.section .rodata,"aw"` — allocatable AND writable — while .rodata already exists
// as "a", read-only. The first definition's attributes win, so the table really does
// end up read-only in flash: `arm-none-eabi-objdump -t <elf> | grep g_led_config`
// shows it in .rodata at a 0x10xxxxxx (flash) address, not 0x20xxxxxx (RAM).
// Benign — do NOT "fix" it by dropping the attribute (that costs the RAM this saves)
// or by adding const (it would clash with the upstream extern).
__attribute__((section(".rodata"))) led_config_t g_led_config = { {// Key Matrix to LED Index
                              {6, 5, 4, 3, 2, 1, 0, NO_LED},
                              {13, 12, 11, 10, 9, 8, 7, NO_LED},
                              {20, 19, 18, 17, 16, 15, 14, NO_LED},
                              {27, 26, 25, 24, 23, 22, 21, NO_LED},
                              {35, 34, 33, 32, 31, 30, 29, 28},

                              {NO_LED, 42, 41, 40, 39, 38, 37, 36},
                              {NO_LED, 49, 48, 47, 46, 45, 44, 43},
                              {NO_LED, 56, 55, 54, 53, 52, 51, 50},
                              {NO_LED, 63, 62, 61, 60, 59, 58, 57},
                              {71, 70, 69, 68, 67, 66, 65, 64}
                             },
                             {
                                // LED Index to Physical Position
                                                {LX(144, 9)},   {LX(129, 9)},   {LX(104, 5)},   {LX(79, 1)},    {LX(55, 5)},    {LX(30, 9)},    {LX(0, 9)},
                                                {LX(144, 33)},  {LX(129, 33)},  {LX(104, 19)},  {LX(79, 25)},   {LX(55, 29)},   {LX(30, 33)},   {LX(0, 33)},
                                                {LX(144, 58)},  {LX(129, 58)},  {LX(104, 54)},  {LX(79, 50)},   {LX(55, 54)},   {LX(30, 58)},   {LX(0, 58)},
                                                {LX(144, 83)},  {LX(129, 83)},  {LX(104, 79)},  {LX(79, 75)},   {LX(55, 79)},   {LX(30, 83)},   {LX(0, 83)},
                {LX(170, 99)},  {LX(170, 127)}, {LX(144, 118)}, {LX(129, 113)},                 {LX(79, 99)},   {LX(55, 103)},  {LX(30, 107)},  {LX(6, 107)},

                                                {LX(446, 9)},   {LX(415, 9)},   {LX(390, 5)},   {LX(365, 1)},   {LX(341, 5)},   {LX(316, 9)},   {LX(286, 9)},
                                                {LX(446, 33)},  {LX(415, 33)},  {LX(390, 19)},  {LX(365, 25)},  {LX(341, 29)},  {LX(316, 33)},  {LX(286, 33)},
                                                {LX(446, 58)},  {LX(415, 58)},  {LX(390, 54)},  {LX(365, 50)},  {LX(341, 54)},  {LX(316, 58)},  {LX(286, 58)},
                                                {LX(446, 83)},  {LX(415, 83)},  {LX(390, 79)},  {LX(365, 75)},  {LX(341, 79)},  {LX(316, 83)},  {LX(286, 83)},
                                                {LX(440, 107)}, {LX(415, 107)}, {LX(390, 103)}, {LX(365, 99)},                  {LX(324, 113)}, {LX(290, 118)}, {LX(264, 127)},  {LX(264, 99)}
                             },
                             {
                                 // LED Index to Flag
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4, 4,

                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4,
                                 4, 4, 4, 4, 4, 4, 4, 4
                             } };


const uint16_t encoder_map[][NUM_ENCODERS][NUM_DIRECTIONS] = {
    [_L0]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_L1]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_L2]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_L3]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_L4]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_FL]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_NL]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_UL]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_ML]       = { ENCODER_CCW_CW(MI_VELD, MI_VELU)},   // the knob sets the velocity
    [_SL]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_LL]       = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_ADDLANG1] = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
    [_EMJ]      = { ENCODER_CCW_CW(MS_WHLD, MS_WHLU)},
};

