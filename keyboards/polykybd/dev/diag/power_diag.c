// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Power diagnostic build (power_diag.h). Test builds only.

#include QMK_KEYBOARD_H

#include <stdio.h>
#include <string.h>

#include "print.h"
#include "hal.h"                             // USBD1, the USB driver
#include "usb_util.h"                        // usb_vbus_state()
#include "split_util.h"                      // is_transport_connected()
#include "hardware/structs/usb.h"            // usb_hw: SIE_STATUS, SOF_RD

#include "power_diag.h"
#include "lib/chibios_overrides/USBDv1/poly_power_diag_usb.h"
#include "lib/split_link/bridge_helper.h"    // poly_get_link_stats()
#include "lib/system/state.h"                // get_local_state(), get_global_state()
#include "base/update.h"                     // get_time_since_last_update(), is_idle_tracking()
#include "keys_com/poly_keymap.h"            // poly_fw_screen()
#include "keys_com/poly_macro_record.h"      // POLY_REC_IDLE

#define PD_LOG_MS        5000u   // console line cadence
#define PD_SUSPEND_OLED_MS 500u  // OLED redraw cadence inside QMK's suspend loop
#define PD_OLED_MS        250u   // OLED redraw cadence from oled_task_user()
#define PD_PAGE_MS       4000u   // live / before-host page switch, once a host is there

typedef struct {
    uint32_t up_ms;
    uint8_t  master;
    uint8_t  vbus;
    uint8_t  usb_state;   // ChibiOS usbstate_t: 0 uninit 1 stop 2 ready 3 selected 4 active 5 suspended
    uint8_t  line;        // SIE_STATUS LINE_STATE: 0 SE0, 1 J, 2 K, 3 SE1
    uint8_t  sie_susp;    // SIE_STATUS SUSPENDED
    uint8_t  connected;   // is_transport_connected()
    uint8_t  contrast_l, contrast_g, flags_l, flags_g;
    uint8_t  tracking;
    uint16_t frame;       // SOF frame number: moves only while a host sends SOF
    uint32_t irq_passes, irq_reset, irq_susp, irq_resume, irq_setup;
    uint32_t first_susp_ms, first_reset_ms;
    uint32_t hk, sp;
    uint32_t hk_age_ms, sp_age_ms, hk_gap_max_ms;
    uint32_t tx, tx_fail, tx_giveup, tx_ack, ack_age_ms;
    uint32_t rx, rx_age_ms;
    uint32_t idle_ms;
} pd_snap_t;

static uint32_t s_hk, s_sp;
static uint32_t s_last_hk_ms, s_last_sp_ms, s_hk_gap_max_ms;
static uint32_t s_last_ack_ms, s_acks_seen;
static volatile uint32_t s_rx, s_last_rx_ms;
static uint32_t s_last_log, s_last_sp_oled, s_last_oled;
static bool      s_pre_valid;     // s_pre was filled at least once with no SETUP seen
static bool      s_have_pre;      // the first SETUP came: s_pre is final (if valid)
static pd_snap_t s_pre;

static uint32_t pd_age(uint32_t now, uint32_t then) {
    return then ? (now - then) : UINT32_MAX;
}

// Notes a link acknowledgement the counters show since the last call.
static void pd_track_acks(uint32_t now) {
    poly_link_stats_t ls;
    poly_get_link_stats(&ls);
    const uint32_t acks = ls.attempts - ls.crc_err - ls.nack - ls.transport_fail;
    if (acks != s_acks_seen) {
        s_acks_seen   = acks;
        s_last_ack_ms = now ? now : 1u;
    }
}

static void pd_fill(pd_snap_t *s) {
    const uint32_t now = timer_read32();
    memset(s, 0, sizeof(*s));
    s->up_ms     = now;
    s->master    = is_usb_host_side() ? 1u : 0u;
    s->vbus      = usb_vbus_state() ? 1u : 0u;
    s->usb_state = (uint8_t)USBD1.state;
    const uint32_t sie = usb_hw->sie_status;
    s->line      = (uint8_t)((sie & USB_SIE_STATUS_LINE_STATE_BITS) >> USB_SIE_STATUS_LINE_STATE_LSB);
    s->sie_susp  = (sie & USB_SIE_STATUS_SUSPENDED_BITS) ? 1u : 0u;
    // ⚠️ Reading SOF_RD clears a pending SOF interrupt, so not while the driver has it
    // enabled (the same guard as suspend_watch_tick() in power.c). 0xFFFF = not read.
    s->frame     = (usb_hw->inte & USB_INTE_DEV_SOF_BITS)
                       ? 0xFFFFu
                       : (uint16_t)(usb_hw->sof_rd & USB_SOF_RD_BITS);
    s->connected = is_transport_connected() ? 1u : 0u;

    s->irq_passes     = poly_power_diag_usb.passes;
    s->irq_reset      = poly_power_diag_usb.bus_resets;
    s->irq_susp       = poly_power_diag_usb.suspends;
    s->irq_resume     = poly_power_diag_usb.resumes;
    s->irq_setup      = poly_power_diag_usb.setups;
    s->first_susp_ms  = poly_power_diag_usb.first_suspend_ms;
    s->first_reset_ms = poly_power_diag_usb.first_reset_ms;

    s->hk            = s_hk;
    s->sp            = s_sp;
    s->hk_age_ms     = pd_age(now, s_last_hk_ms);
    s->sp_age_ms     = pd_age(now, s_last_sp_ms);
    s->hk_gap_max_ms = s_hk_gap_max_ms;

    poly_link_stats_t ls;
    poly_get_link_stats(&ls);
    s->tx         = ls.attempts;
    s->tx_fail    = ls.transport_fail + ls.crc_err;
    s->tx_giveup  = ls.giveup;
    s->tx_ack     = ls.attempts - ls.crc_err - ls.nack - ls.transport_fail;
    s->ack_age_ms = pd_age(now, s_last_ack_ms);
    s->rx         = s_rx;
    s->rx_age_ms  = pd_age(now, s_last_rx_ms);

    const poly_sync_t *l = get_local_state();
    const poly_sync_t *g = get_global_state();
    s->contrast_l = l->contrast;
    s->contrast_g = g->contrast;
    s->flags_l    = l->flags;
    s->flags_g    = g->flags;
    s->tracking   = is_idle_tracking() ? 1u : 0u;
    s->idle_ms    = get_time_since_last_update();
}

// Seconds for display; 9999 for "never".
static unsigned long pd_s(uint32_t ms) {
    return ms == UINT32_MAX ? 9999ul : (unsigned long)(ms / 1000u);
}

static void pd_log(const char *tag, const pd_snap_t *s) {
    uprintf("%s: up=%lus %s vbus=%u usb=%u line=%u siesusp=%u frame=%u "
            "irq=%lu reset=%lu(first %lums) susp=%lu(first %lums) resume=%lu setup=%lu\n",
            tag, (unsigned long)(s->up_ms / 1000u), s->master ? "master" : "slave", s->vbus,
            s->usb_state, s->line, s->sie_susp, s->frame, (unsigned long)s->irq_passes,
            (unsigned long)s->irq_reset, (unsigned long)s->first_reset_ms,
            (unsigned long)s->irq_susp, (unsigned long)s->first_susp_ms,
            (unsigned long)s->irq_resume, (unsigned long)s->irq_setup);
    uprintf("%s: hk=%lu age=%lums gapmax=%lums sp=%lu age=%lums link=%u tx=%lu fail=%lu "
            "giveup=%lu ack=%lu ackage=%lums rx=%lu rxage=%lums "
            "contrast=%u/%u flags=0x%02x/0x%02x idle=%lums track=%u\n",
            tag, (unsigned long)s->hk, (unsigned long)s->hk_age_ms,
            (unsigned long)s->hk_gap_max_ms, (unsigned long)s->sp, (unsigned long)s->sp_age_ms,
            s->connected, (unsigned long)s->tx, (unsigned long)s->tx_fail,
            (unsigned long)s->tx_giveup, (unsigned long)s->tx_ack, (unsigned long)s->ack_age_ms,
            (unsigned long)s->rx, (unsigned long)s->rx_age_ms, s->contrast_l, s->contrast_g,
            s->flags_l, s->flags_g, (unsigned long)s->idle_ms, s->tracking);
}

// Common to both loops: the before-host copy and the console lines.
static void pd_common_tick(uint32_t now) {
    pd_track_acks(now);
    // The host's first SETUP ends the "no host" period: keep what the board looked
    // like just before. The first SETUP is a few ms old here, so the copy shows the
    // counters at the end of the period, not at an arbitrary later time.
    // With a host present at boot the first SETUP comes before the first tick: then
    // there is no pre-host sample, and none is shown or logged.
    if (!s_have_pre && is_keyboard_master() && poly_power_diag_usb.setups == 0u) {
        pd_fill(&s_pre);
        s_pre_valid = true;
    } else if (!s_have_pre && is_keyboard_master()) {
        s_have_pre = true;
        uprintf("pdiag: host seen at %lu ms%s\n", (unsigned long)now,
                s_pre_valid ? "" : " (no pre-host sample: the host was there at boot)");
    }
    if (timer_elapsed32(s_last_log) >= PD_LOG_MS) {
        s_last_log = now;
        pd_snap_t live;
        pd_fill(&live);
        pd_log("pdiag", &live);
        if (s_have_pre && s_pre_valid) pd_log("pdiag-pre", &s_pre);
    }
}

void power_diag_hk_tick(void) {
    const uint32_t now = timer_read32();
    if (s_last_hk_ms) {
        const uint32_t gap = now - s_last_hk_ms;
        if (gap > s_hk_gap_max_ms) s_hk_gap_max_ms = gap;
    }
    s_last_hk_ms = now ? now : 1u;
    ++s_hk;
    pd_common_tick(now);
}

void power_diag_note_rx(void) {
    s_rx = s_rx + 1u;
    const uint32_t now = timer_read32();
    s_last_rx_ms = now ? now : 1u;
}

#define PD_LINES      8u
#define PD_ROW_PAGE_MS 2000u   // page cadence on a panel with fewer text rows

// One line, padded to the panel width so a shorter value clears the old one.
static void pd_line(uint8_t row, const char *text) {
    char    buf[32];
    uint8_t w = oled_max_chars();
    if (w >= sizeof(buf)) w = sizeof(buf) - 1u;
    snprintf(buf, (size_t)w + 1u, "%-*s", (int)w, text);
    oled_set_cursor(0, row);
    oled_write(buf, false);
}

static void pd_draw(const pd_snap_t *s, bool pre) {
    char l[PD_LINES][32];
    snprintf(l[0], sizeof(l[0]), "%s %s %lus", pre ? "PRE-HOST" : "PDIAG", s->master ? "M" : "S",
             (unsigned long)(s->up_ms / 1000u));
    if (s->frame == 0xFFFFu) {
        snprintf(l[1], sizeof(l[1]), "vb%u u%u ln%u ss%u f-", s->vbus, s->usb_state, s->line,
                 s->sie_susp);
    } else {
        snprintf(l[1], sizeof(l[1]), "vb%u u%u ln%u ss%u f%u", s->vbus, s->usb_state, s->line,
                 s->sie_susp, s->frame);
    }
    snprintf(l[2], sizeof(l[2]), "R%lu S%lu W%lu Q%lu", (unsigned long)s->irq_reset,
             (unsigned long)s->irq_susp, (unsigned long)s->irq_resume, (unsigned long)s->irq_setup);
    snprintf(l[3], sizeof(l[3]), "hk%lu sp%lu", (unsigned long)s->hk, (unsigned long)s->sp);
    snprintf(l[4], sizeof(l[4]), "age h%lu s%lu g%lu", pd_s(s->hk_age_ms), pd_s(s->sp_age_ms),
             (unsigned long)s->hk_gap_max_ms);
    if (s->master) {
        snprintf(l[5], sizeof(l[5]), "L%u t%lu f%lu a%lu %lu", s->connected, (unsigned long)s->tx,
                 (unsigned long)s->tx_fail, (unsigned long)s->tx_ack, pd_s(s->ack_age_ms));
    } else {
        snprintf(l[5], sizeof(l[5]), "rx%lu age%lu", (unsigned long)s->rx, pd_s(s->rx_age_ms));
    }
    snprintf(l[6], sizeof(l[6]), "c%u/%u f%02x/%02x", s->contrast_l, s->contrast_g, s->flags_l,
             s->flags_g);
    snprintf(l[7], sizeof(l[7]), "idle %lus trk%u", (unsigned long)(s->idle_ms / 1000u), s->tracking);

    const uint8_t rows = oled_max_lines();
    if (rows >= PD_LINES) {
        for (uint8_t i = 0; i < PD_LINES; ++i) pd_line(i, l[i]);
        return;
    }
    // A shorter panel (split42: 4 rows): row 0 keeps the header, the other rows page
    // through lines 1..7 every PD_ROW_PAGE_MS.
    if (rows < 2u) return;
    const uint8_t per   = (uint8_t)(rows - 1u);
    const uint8_t pages = (uint8_t)((PD_LINES - 1u + per - 1u) / per);
    const uint8_t page  = (uint8_t)((timer_read32() / PD_ROW_PAGE_MS) % pages);
    pd_line(0, l[0]);
    for (uint8_t r = 0; r < per; ++r) {
        const uint8_t idx = (uint8_t)(1u + page * per + r);
        pd_line((uint8_t)(r + 1u), idx < PD_LINES ? l[idx] : "");
    }
}

// A firmware question (FW-2 / FW-9) or the macro recorder owns the status panel:
// the diagnostic screen must not hide either.
static bool pd_panel_taken(void) {
    return poly_fw_screen() != POLY_FW_SCREEN_NONE ||
           get_local_state()->rec_state != (uint8_t)POLY_REC_IDLE;
}

static void pd_draw_now(void) {
    oled_on();
    if (oled_get_brightness() != OLED_BRIGHTNESS) oled_set_brightness(OLED_BRIGHTNESS);
    const bool show_pre = s_have_pre && s_pre_valid && ((timer_read32() / PD_PAGE_MS) & 1u);
    if (show_pre) {
        pd_draw(&s_pre, true);
    } else {
        pd_snap_t live;
        pd_fill(&live);
        pd_draw(&live, false);
    }
}

void power_diag_suspend_tick(void) {
    const uint32_t now = timer_read32();
    s_last_sp_ms = now ? now : 1u;
    ++s_sp;
    pd_common_tick(now);
    // oled_task() does not run in QMK's suspend loop: draw and send it here.
    if (timer_elapsed32(s_last_sp_oled) >= PD_SUSPEND_OLED_MS && !pd_panel_taken()) {
        s_last_sp_oled = now;
        pd_draw_now();
        oled_render_dirty(true);
    }
}

bool power_diag_oled(void) {
    if (timer_elapsed32(s_last_oled) >= PD_OLED_MS) {
        s_last_oled = timer_read32();
        pd_draw_now();
    }
    return true;
}
