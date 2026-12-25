// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// USB ISR counters for the power diagnostic build (`-e POLYKYBD_POWER_DIAG=yes`,
// dev/diag/power_diag.h). Written only by the USB ISR in hal_usb_lld.c, read by
// power_diag.c. Plain 32-bit stores, so a reader never sees a torn value.
#pragma once

#include <stdint.h>

#if defined(POLYKYBD_POWER_DIAG)

typedef struct {
    uint32_t passes;            // ISR entries
    uint32_t bus_resets;        // USB_INTS_BUS_RESET
    uint32_t suspends;          // USB_INTS_DEV_SUSPEND
    uint32_t resumes;           // USB_INTS_DEV_RESUME_FROM_HOST
    uint32_t setups;            // USB_INTS_SETUP_REQ
    uint32_t first_suspend_ms;  // 0 = none yet
    uint32_t last_suspend_ms;
    uint32_t first_reset_ms;
    uint32_t last_reset_ms;
} poly_power_diag_usb_t;

extern volatile poly_power_diag_usb_t poly_power_diag_usb;

#endif
