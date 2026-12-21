// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ltr559_policy.h"

#ifdef POLYKYBD_LTR559_DRIVE

#    include "quantum.h"
#    include <transactions.h>
#    include <string.h>

#    include "print.h"
#    include "lib/system/state.h"
#    include "lib/split_link/bridge_helper.h"    // is_usb_host_side()
#    include "keys_com/poly_keymap.h"      // reset_idle_jitter()
#    include "base/com.h"         // STATUS_DISP_ON / DISP_IDLE flags
#    include "base/update.h"      // update_performed() / request_disp_refresh()
#    include "doom/doom_mode.h"   // screensaver teardown
#    include "lib/split_link/slave_data.h"       // SLAVE_DATA_SENSOR

#    ifdef COMMUNITY_MODULE_POLYMOD_LTR559_ENABLE
#        include "polymod_ltr559.h"
#    endif

// The 5 s-average lux is mapped to a contrast and pushed through
// set_auto_brightness_value(), the host's volatile/host-auto path, so it reaches
// the slave over poly_sync_t. The decision runs on the master; the sensor is on the
// right half, so a left master pulls {avg lux, proximity} over USER_SYNC_SLAVE_DATA.
// Proximity (0..2047) that counts as "close": wake / inhibit idle. Measured: hand at
// ~5 cm 400, ~1 cm 1000, covered ~2000. Resting baseline ~129 open, ~325 in the
// enclosure (IR reflection). ⚠️ Only ~25 counts of margin in the enclosure: raise
// toward 400 if the mounted sensor self-triggers.
#    define LTR559_NEAR_THRESHOLD 350
#    define LTR559_DRIVE_MS 500         // sample + apply period (master)
#    define LTR559_LUX_FULL_REF 100     // avg lux mapped to FULL_BRIGHT. Tuned on
                                        // hardware: ~4 in a dark room, 26 @ 28 lux,
                                        // 35 @ 50 lux, full @ 100+.
#    define LTR559_MIN_CONTRAST 4       // floor: dim but visible, clear of the
                                        // near-off B=1/DISP_OFF.

typedef struct {
    uint16_t lux;   // 5 s-average lux
    uint16_t prox;  // latest raw proximity (0..2047)
} ltr559_sync_t;

void poly_ltr559_slave_sensor_reply(void* out_data, uint8_t out_len) {
    ltr559_sync_t s = { ltr559_avg_lux(), ltr559_prox() };
    if (out_len >= sizeof(s)) {
        memcpy(out_data, &s, sizeof(s));
    }
}

// Master: like the HID cmd-15 stop-idle path. Logged: the only wake with no visible
// trigger.
static void poly_force_wake(void) {
    poly_sync_t* local_state = access_local_state();
    // The DOOM screensaver (IDLE_STYLE_IDDQD) runs with STATUS_DISP_ON set and
    // DISP_IDLE clear, so neither branch below matches it. Tear it down like a
    // keypress does; only the screensaver, never an active game.
    if (doom_mode_screensaver()) {
        uprint("Wake by proximity (from doom screensaver)\n");
        doom_screensaver_stop();
        update_performed();
        return;
    }
    if ((local_state->flags & (STATUS_DISP_ON | DISP_IDLE)) == 0) {
        uprint("Wake by proximity (from suspend)\n");
        suspend_wakeup_init_kb();   // fully suspended -> full wake
    } else if (local_state->flags & DISP_IDLE) {
        uprint("Wake by proximity (from idle)\n");
        poly_set_awake_state(local_state);
        request_disp_refresh();
        update_performed();
    }
}

// Set at the first real reading. Never cleared: a manual set turns auto mode off,
// and the per-tick push then does nothing.
static bool s_engaged = false;

bool poly_ltr559_drives_brightness(void) {
    return s_engaged;
}

static uint32_t isqrt32(uint32_t x) {
    uint32_t r = 0, b = 1UL << 30;
    while (b > x) b >>= 2;
    while (b) {
        if (x >= r + b) { x -= r + b; r = (r >> 1) + b; }
        else            { r >>= 1; }
        b >>= 2;
    }
    return r;
}

static uint8_t lux_to_contrast(uint16_t lux) {
    // sqrt curve: a linear map gave near-off B=2 in indoor light. ×100 for resolution.
    uint32_t sref = isqrt32((uint32_t)LTR559_LUX_FULL_REF * 100u);
    uint32_t slux = isqrt32((uint32_t)lux * 100u);
    if (slux >= sref) {
        return FULL_BRIGHT;
    }
    uint32_t c = MIN_BRIGHT + ((uint32_t)(FULL_BRIGHT - MIN_BRIGHT) * slux) / sref;
    if (c < LTR559_MIN_CONTRAST) c = LTR559_MIN_CONTRAST;  // never near-off
    if (c > FULL_BRIGHT) c = FULL_BRIGHT;
    return (uint8_t)c;
}

void poly_ltr559_drive(void) {
    static uint32_t last        = 0;
    static uint8_t  last_logged = 0xFF;
    if (!is_usb_host_side()) {
        return;
    }
    if (timer_elapsed32(last) < LTR559_DRIVE_MS) {
        return;
    }
    last = timer_read32();

    uint16_t lux, prox;
    if (ltr559_available()) {
        lux  = ltr559_avg_lux();
        prox = ltr559_prox();
    } else {
        uint8_t       kind = SLAVE_DATA_SENSOR;
        ltr559_sync_t s;
        if (!transaction_rpc_exec(USER_SYNC_SLAVE_DATA, sizeof(kind), &kind, sizeof(s), &s)) {
            return;   // retry next tick
        }
        lux  = s.lux;
        prox = s.prox;
    }

    // Engage only at the first non-zero average: for ~1 s after boot it is 0 and
    // would drop the displays to the floor. Once engaged, a dark-room 0 is floored
    // by lux_to_contrast.
    if (!s_engaged) {
        if (lux == 0) {
            return;
        }
        set_brightness_auto_mode(true);
        s_engaged = true;
        uprintf("LTR-559: auto-brightness engaged (avg lux %u)\n", lux);
    }

    // Log on change only (this runs every 500 ms).
    const uint8_t target = lux_to_contrast(lux);
    if (target != last_logged) {
        last_logged = target;
        uprintf("LTR-559: auto brightness -> %u (avg lux %u)%s\n", target, lux,
                get_brightness_auto_mode() ? "" : " [auto off, not applied]");
    }
    set_auto_brightness_value(target);

    // Proximity: something is close -> defer idle (and wake if already idle).
    if (prox > LTR559_NEAR_THRESHOLD) {
        poly_force_wake();
        update_performed();
    }
}
#endif  // POLYKYBD_LTR559_DRIVE
