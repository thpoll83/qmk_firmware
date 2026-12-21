// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// The host-OS identity, split out of state.h so code that only needs to KNOW the
// OS (the shortcut-hint table, the OS action chords) does not have to pull in the
// whole synced-state world — state.h includes quantum.h and mru.h, which makes any
// consumer un-testable in the standalone googletest harness. state.h includes this.

#include <stdbool.h>
#include <stdint.h>

// Sources are reconciled by resolve/get_active_os(): a manual pin wins; otherwise
// host push (cmd 29) beats firmware USB detection (QMK os_detection). Android can
// only ever come from a manual pin — QMK detection reports Android (and ChromeOS)
// as Linux.
enum poly_os {
    POLY_OS_UNKNOWN = 0,
    POLY_OS_WINDOWS = 1,
    POLY_OS_MACOS   = 2,
    POLY_OS_LINUX   = 3,
    POLY_OS_ANDROID = 4,
    // 5 = reserved, not used (was POLY_OS_IOS, folded into macOS). Never reuse it: the
    // values are append-only (cmd 29, persisted os_state) and match the host.
    POLY_OS_IOS = 5, // reserved / not used — folded into POLY_OS_MACOS
    // Host-detected Linux desktops (XDG_CURRENT_DESKTOP, pushed over cmd 29). They change
    // only the Super-key shortcut hints and otherwise behave as Linux. Not pinnable.
    POLY_OS_LINUX_GNOME = 6,
    POLY_OS_LINUX_KDE   = 7,
    // Protocol 45: four more host-detected desktops, each with its own Super/Ctrl+Alt
    // defaults (features/hints/os_hints.c). Like GNOME/KDE they are auto-only and
    // otherwise behave as Linux.
    POLY_OS_LINUX_XFCE     = 8,
    POLY_OS_LINUX_CINNAMON = 9,
    POLY_OS_LINUX_COSMIC   = 10,
    POLY_OS_LINUX_MATE     = 11,
    POLY_OS_COUNT
};

// True for plain Linux and every host-detected Linux desktop.
static inline bool poly_os_is_linux(uint8_t os) {
    return os == POLY_OS_LINUX || os == POLY_OS_LINUX_GNOME || os == POLY_OS_LINUX_KDE ||
           (os >= POLY_OS_LINUX_XFCE && os <= POLY_OS_LINUX_MATE);
}

// poly_sync_t.active_os packs the resolved OS in the low bits plus the auto-mode
// flag in bit7, so the slave can render the OS *and* the auto/pin badge from the
// one synced byte. Readers that want the bare OS (e.g. emit_os_action) mask with
// POLY_OS_VALUE_MASK; the icon decodes POLY_OS_AUTO_FLAG for the badge.
#define POLY_OS_VALUE_MASK 0x7Fu
#define POLY_OS_AUTO_FLAG 0x80u

// Map a poly_os value (masked with POLY_OS_VALUE_MASK) to a polymod_os_actions chord
// column: the Linux desktops use the LINUX chords, the rest pass through (unknown values
// use the module's Unknown column). The _Static_asserts in poly_keymap.c pin
// POLY_OS_* == OSA_OS_* for the six shared values.
static inline uint8_t poly_os_action_column(uint8_t os) {
    return poly_os_is_linux(os) ? (uint8_t)POLY_OS_LINUX : os;
}
