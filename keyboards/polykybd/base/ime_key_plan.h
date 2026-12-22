// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// KC_IME: switches the input method of the active language, is a second Right Alt on
// the ANSI English layouts, and a plain Non-US Backslash elsewhere. This file is the
// decision only (HID usage, modifiers, held or tapped), unit-tested
// (make test:polykybd_ime_key_plan). Binding: keys_com/record.c (ime_key_record) and
// the display normalisation in key_render_helpers.c.
// The host selects ko-KR / ja-JP on the board only when the OS is switched to Korean /
// Japanese, so the language decides. Korean has no absolute "Hangul on" key, so it is
// a toggle. Japanese has absolute keys (Mac 英数/かな, MS-IME), so the firmware tracks
// its own state and sends "go to X"; a wrong guess costs one press.

#include <stdbool.h>
#include <stdint.h>

// HID keyboard usages. QMK's basic keycodes ARE these values; poly_keymap.c
// static-asserts each against its KC_* name so a typo cannot hide here.
#define IME_HID_K      0x0Eu   // KC_K
#define IME_HID_CAPS   0x39u   // KC_CAPS_LOCK        (英数 on a Japanese layout)
#define IME_HID_SPACE  0x2Cu   // KC_SPACE
#define IME_HID_NUBS   0x64u   // KC_NONUS_BACKSLASH
#define IME_HID_INT2   0x88u   // KC_INTERNATIONAL_2  カタカナ/ひらがな
#define IME_HID_INT5   0x8Bu   // KC_INTERNATIONAL_5  無変換
#define IME_HID_LANG1  0x90u   // KC_LANGUAGE_1       한/영 (Windows, Linux), かな (macOS)
#define IME_HID_LANG2  0x91u   // KC_LANGUAGE_2       英数 (macOS)
#define IME_HID_RALT   0xE6u   // KC_RIGHT_ALT
#define IME_HID_RGUI   0xE7u   // KC_RIGHT_GUI        the macOS stand-in: the swap sends it as Right Alt (Option)

// Modifier bits in QMK's 8-bit mod layout (MOD_BIT(KC_LCTL) etc.).
#define IME_MOD_LCTL   0x01u
#define IME_MOD_LSFT   0x02u
#define IME_MOD_LALT   0x04u

// Which input-method family the active language has. Values are internal.
enum ime_family {
    IME_FAMILY_NONE = 0,     // no IME: the key is NUBS
    IME_FAMILY_KOREAN,
    IME_FAMILY_JAPANESE,
    // An ANSI layout whose NUBS only repeats the Backslash key (en-US and friends):
    // the key is a second, right-hand Alt on every OS (the split72 base layouts carry
    // Alt on the left only): the WinCompose compose key on Windows, a Compose/AltGr
    // candidate on Linux, and Right OPTION on macOS (not the swapped Cmd the board's
    // Alt key gives there), because Option is the macOS key that types characters.
    IME_FAMILY_RALT,
    // Japanese on a JIS (106/109-key) OS layout, ja-JP. There the Caps key IS the
    // IME key -- 英数 on its own, Caps Lock with Shift -- and `/~ is 半角/全角, so on
    // Windows and Linux KC_IME is simply Caps Lock (the split72 base layouts carry
    // none). macOS treats Caps as Caps Lock even on a JIS keyboard type, so there
    // the key keeps the IME_FAMILY_JAPANESE 英数/かな cycle. ja-US, Japanese on the
    // 101-key layout, is IME_FAMILY_JAPANESE everywhere: its Caps is plain Caps Lock.
    IME_FAMILY_JAPANESE_JIS,
};

// The Japanese mode the firmware last SENT (its belief, not the host's truth).
enum ime_ja_mode {
    IME_JA_OFF = 0,          // alphanumeric / IME off. Boot default.
    IME_JA_HIRAGANA,
    IME_JA_KATAKANA,
};

// OS values the planner understands. They equal enum poly_os (poly_os.h); the
// binding passes the masked active_os straight through and poly_keymap.c pins
// the equality. GNOME/KDE fold to Linux inside the planner.
enum ime_os {
    IME_OS_UNKNOWN = 0,
    IME_OS_WINDOWS = 1,
    IME_OS_MACOS   = 2,
    IME_OS_LINUX   = 3,
    IME_OS_ANDROID = 4,
    IME_OS_LINUX_GNOME = 6,
    IME_OS_LINUX_KDE   = 7,
    IME_OS_LINUX_XFCE     = 8,   // protocol 45 desktops: behave as Linux here too
    IME_OS_LINUX_CINNAMON = 9,
    IME_OS_LINUX_COSMIC   = 10,
    IME_OS_LINUX_MATE     = 11,
};

typedef struct {
    uint8_t usage;   // HID usage; 0 = send nothing
    uint8_t mods;    // IME_MOD_* added for the stroke (a TAP only)
    bool    hold;    // true: register on press, unregister on release (keeps
                     // auto-repeat and the user's own press length, which macOS
                     // needs for Caps-style keys); false: tap once on the press
    bool    drop_shift; // a TAP only: lift the user's own Shift for the stroke, so
                        // the host sees exactly `mods` (Shift is how the user ASKED
                        // for katakana, not part of the shortcut that selects it)
} ime_stroke_t;

// The basic keycode KC_IME stands in for, or 0 when it is an input-method key of
// its own (Korean, Japanese). The display draws that keycode's legend, and
// ime_key_stroke() sends exactly it -- through the macOS GUI/Alt swap on macOS, where
// the Right Alt family stands in for KC_RGUI (drawn ⌥, sent as Right Alt = Option) --
// so the two cannot disagree.
uint8_t ime_key_stand_in(uint8_t family, uint8_t os);

// The stroke for one press of KC_IME. `shift` is whether a Shift is held at the
// press. For Japanese, `*ja_mode` is read (the current belief) and updated to the
// mode the stroke selects; it is left untouched for the other families.
ime_stroke_t ime_key_stroke(uint8_t family, uint8_t os, bool shift, uint8_t* ja_mode);

// The Japanese mode a press moves to: Shift+tap -> katakana; a plain tap toggles
// off <-> hiragana (katakana counts as on, so it goes to off).
uint8_t ime_ja_next(uint8_t current, bool shift);
