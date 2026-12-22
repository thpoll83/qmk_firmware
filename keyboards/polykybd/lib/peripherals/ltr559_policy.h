// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// LTR-559 auto-brightness and idle-inhibit policy. The driver is the
// polykybd/polymod_ltr559 community module; this maps the 5 s average lux onto
// the volatile/host-auto brightness path and a near proximity reading to a wake.
// Gated on POLYKYBD_LTR559_DRIVE: a board can have the driver without the policy.

#include <stdbool.h>
#include <stdint.h>

#ifdef POLYKYBD_LTR559_DRIVE
// Slave reply for SLAVE_DATA_SENSOR (slave_data.c): {avg lux, proximity}.
void poly_ltr559_slave_sensor_reply(void* out_data, uint8_t out_len);

// Master side; call every housekeeping pass (one decision per LTR559_DRIVE_MS).
void poly_ltr559_drive(void);

// True once the sensor gave a real reading and engaged auto-brightness. From then
// cmd 13 drops the host's VOLATILE daylight level, but still honours AUTO_ON,
// AUTO_OFF and a manual set.
bool poly_ltr559_drives_brightness(void);
#else
static inline bool poly_ltr559_drives_brightness(void) {
    return false;
}
#endif
