// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

// Pimoroni trackball as a fallback for the Cirque pad (split72).
//
// QMK builds one POINTING_DEVICE_DRIVER. The split72 driver stays
// cirque_pinnacle_i2c, so a board with a Cirque pad runs exactly the same code as
// before. Only when the Cirque init failed on the half that owns the pointing
// device is the Pimoroni trackball (I2C address 0x0A, the same I2C0 bus) probed once.
// If it answers, its driver replaces the active one. A board with a pad never
// probes 0x0A, and nothing here runs per scan.
//
// Order at boot (quantum/pointing_device/pointing_device.c):
//   driver->init()                     cirque_pinnacle_init(): sets the status
//   pointing_device_init_modules()     polymod_cirque_gestures installs its driver
//   pointing_device_init_kb()          this file: may install the trackball driver

#include "quantum.h"

#if defined(POINTING_DEVICE_ENABLE) && defined(POLYKYBD_TRACKBALL_FALLBACK)

#    include "pointing_device.h"
#    include "drivers/sensors/pimoroni_trackball.h"

extern const pointing_device_driver_t *pointing_device_driver;

// The keyboard sets a cpi of 650 for the Cirque pad (keys_com/board_init.c), and the
// master forwards it to this half. The Pimoroni driver turns a cpi into its speed
// factor (cpi / 125), so 650 would give 5 of the default 128: the ball would barely
// move. The trackball keeps the Pimoroni default speed; the requested value is only
// stored, so the split link sees it applied and does not resend it every cycle.
static uint16_t s_requested_cpi;

static void poly_trackball_set_cpi(uint16_t cpi) {
    s_requested_cpi = cpi;
}

static uint16_t poly_trackball_get_cpi(void) {
    return s_requested_cpi;
}

static const pointing_device_driver_t poly_trackball_driver = {
    .init       = pimoroni_trackball_device_init,
    .get_report = pimoroni_trackball_get_report,
    .set_cpi    = poly_trackball_set_cpi,
    .get_cpi    = poly_trackball_get_cpi,
};

void pointing_device_init_kb(void) {
#    if defined(POINTING_DEVICE_RIGHT)
    if (is_keyboard_left()) return;
#    elif defined(POINTING_DEVICE_LEFT)
    if (!is_keyboard_left()) return;
#    endif
    if (pointing_device_get_status() == POINTING_DEVICE_STATUS_SUCCESS) return;  // Cirque pad found

    // One 5-byte register write (LEDs off). Without a device the address byte is
    // not acknowledged and the write ends after about 25 us at 400 kHz.
    if (pimoroni_trackball_device_init()) {
        pointing_device_driver = &poly_trackball_driver;
        pointing_device_set_status(POINTING_DEVICE_STATUS_SUCCESS);
    }
}

#endif
