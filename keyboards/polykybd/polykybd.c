// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include QMK_KEYBOARD_H

#include "base/hand_stamp.h"

// ⚠️ QMK's weak is_keyboard_left() returns split_config.left, which QMK fills from the
// EEPROM handedness byte, and a wiped store reads as "right". Every reader (matrix row
// ownership, RGB range, set_side()) goes through here to the flash stamp instead
// (hand_stamp.h).
bool is_keyboard_left(void) {
    return poly_hand_is_left();
}

// The impl QMK caches into split_config.left at split_pre_init(), overridden too so
// the cached copy agrees. It also skips the stock EE_HANDS branch, which erases the
// whole store when eeconfig is not enabled.
bool is_keyboard_left_impl(void) {
    return poly_hand_is_left();
}

#ifdef POLYKYBD_HIL
#    include "usb_util.h"

// HIL rig only (`-e POLYKYBD_HIL=left|right|stamp`). On the rig both halves see VBUS
// on GP24, so stock detection makes both of them master. For left|right the role is
// fixed at compile time (left = master); the rig provisions no handedness there.
// Normal builds keep stock VBUS detection.
bool is_keyboard_master_impl(void) {
#    if defined(POLYKYBD_HIL_STAMP)
    // Stamp mode: the handedness stamp (kept across reflashes) picks the role, so one
    // image runs on both halves. poly_hand_is_left() is valid this early.
    const bool master = poly_hand_is_left();
    if (!master) usb_disconnect();
    return master;
#    elif defined(POLYKYBD_HIL_SLAVE)
    // Right half: drop USB so the test host sees only one keyboard.
    usb_disconnect();
    return false;
#    else
    // Left half: always master.
    return true;
#    endif
}
#else
#    include "usb_util.h"

// Normal builds. Rev3+: the half that sees VBUS (GP24) is master. A Rev.2 board passes
// VBUS over the split cable; its stamp has POLY_HAND_FLAG_SPLIT_VBUS (hand_stamp.h) and
// the half that enumerates is master (QMK's SPLIT_USB_DETECT, so the slave waits 2 s
// at boot).
#    define POLY_SPLIT_USB_TIMEOUT_MS 2000
#    define POLY_SPLIT_USB_POLL_MS 10

static bool usb_enumerated_within_timeout(void) {
    for (uint16_t i = 0; i < (POLY_SPLIT_USB_TIMEOUT_MS / POLY_SPLIT_USB_POLL_MS); i++) {
        if (usb_connected_state()) return true;
        wait_ms(POLY_SPLIT_USB_POLL_MS);
    }
    return false;
}

bool is_keyboard_master_impl(void) {
    bool split_vbus = (poly_hand_board_flags() & POLY_HAND_FLAG_SPLIT_VBUS) != 0;
    bool is_master  = split_vbus ? poly_master_decide(true, false, usb_enumerated_within_timeout())
                                 : poly_master_decide(false, usb_vbus_state(), false);
    // Same as the stock body: the detection can leave USB enabled on the slave.
    if (!is_master) {
        usb_disconnect();
    }
    return is_master;
}
#endif // POLYKYBD_HIL
