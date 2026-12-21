// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Boot diagnostics: HID-console identification banner and boot-splash progress.
#include QMK_KEYBOARD_H

#include <string.h>       // strcmp() — the picker verdict compares state strings
#include "print.h"
#include "version.h"
#include "split_util.h"   // is_transport_connected()
#include "lib/split_link/side.h"         // is_left_side()
#include "poly_util.h"    // clear_all_displays(), display_message()
#include "state.h"        // get_idle_style(), idle_style_name()
#include "keys_com/layers.h"       // _ADDLANG1 (Intl picker banner line)
#include "quantum/keymap_introspection.h"   // keycode_at_keymap_location_raw()
#include "lib/drivers/fw_staging.h"   // fw_staging_apply_breadcrumb()
#include "lib/drivers/crash_record.h" // crash_record_emit_lines()
#include "lib/display/oled_helper.h"       // oled_boot_progress()
#include "base/update.h"       // enum refresh_mode / ALL_AT_ONCE
#include "lib/drivers/disp_array.h"   // GFXfont type
// ⚠️ The splash font comes from poly_heavy_font() (poly_util.h), not its header (a
// ~10 KB static copy per TU). Not gfx_used_fonts.h either: only poly_keymap.c may
// include it.
#include "hardware/clocks.h"                          // clock_get_hz()
#include "hardware/structs/vreg_and_chip_reset.h"     // core-voltage select
#include "hardware/structs/timer.h"                    // timer_hw (boot_timing_mark)

#include "boot_diag.h"
#include "lib/display/multicore_exec.h"    // g_core1_entered (boot_paint_mark)
#include "base/hand_stamp.h"
#include "keys_com/poly_keymap.h"

// update_displays() is in poly_keymap.c.

// --- Boot identification banner ---
// Board, firmware, role and split-link state on the HID console. Housekeeping
// re-emits it BOOT_BANNER_REPEATS times, BOOT_BANNER_INTERVAL_MS apart, for a
// console attached after boot.
#ifndef BOOT_BANNER_REPEATS
#    define BOOT_BANNER_REPEATS 3
#endif
#ifndef BOOT_BANNER_INTERVAL_MS
#    define BOOT_BANNER_INTERVAL_MS 3000
#endif

// What the Intl layer resolves each modifier to, read from the compiled keymap. A
// modifier masked with KC_NO on _ADDLANG1 makes the variation picker unreachable.
// Ctrl (picker) and Shift (case) must reach the base layer, Alt must not, and the
// base layer must have an Intl key.
// ⚠️ Scans every position of both hands per role.
static const char* addlang_state(uint8_t base, uint16_t lk, uint16_t rk) {
    bool found = false, masked = false;
    for (uint8_t r = 0; r < MATRIX_ROWS; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            uint16_t kc = keycode_at_keymap_location_raw(base, r, c);
            if (kc != lk && (rk == KC_NO || kc != rk)) continue;
            found = true;
            uint16_t on_layer = keycode_at_keymap_location_raw(_ADDLANG1, r, c);
            if (on_layer != KC_TRANSPARENT && on_layer != kc) masked = true;
        }
    }
    if (!found)  return "absent";
    return masked ? "masked" : "pass";
}

static void emit_intl_picker_line(void) {
    // ⚠️ Not get_highest_layer(default_layer_state): the base layer is set with
    // layer_clear()+layer_on(), never default_layer_set(), so that stays _L0.
    const uint8_t base = get_local_layer()->def_layer;

    // _L3 has no MO(_ADDLANG1).
    bool intl = false;
    for (uint8_t r = 0; r < MATRIX_ROWS && !intl; r++) {
        for (uint8_t c = 0; c < MATRIX_COLS; c++) {
            if (keycode_at_keymap_location_raw(base, r, c) == MO(_ADDLANG1)) { intl = true; break; }
        }
    }

    // Both hands: one masked instance is a dead key, one unmasked Alt sends Alt.
    const char* ctrl  = addlang_state(base, KC_LEFT_CTRL,  KC_RIGHT_CTRL);   // must pass
    const char* shift = addlang_state(base, KC_LEFT_SHIFT, KC_RIGHT_SHIFT);  // must pass
    const char* alt   = addlang_state(base, KC_LEFT_ALT,   KC_RIGHT_ALT);    // must NOT pass

    const bool ok = intl && !strcmp(ctrl, "pass") && !strcmp(shift, "pass")
                         && strcmp(alt, "pass");
    uprintf("   intl: base=L%d intl=%s ctrl=%s shift=%s alt=%s -> picker %s\n",
            (int)base, intl ? "yes" : "NOT-ON-THIS-BASE", ctrl, shift, alt,
            ok ? "OK" : "BROKEN");
}

void emit_boot_banner(void) {
    // PRODUCT names the variant (keyboard.json).
    // ⚠️ FW_VERSION does not identify a build; branch, commit and build time do
    // (POLY_GIT_BRANCH from rules.mk, the rest from version.h; "*" = dirty tree).
#ifndef POLY_GIT_BRANCH
#    define POLY_GIT_BRANCH "unknown"
#endif
    uprintf("== " PRODUCT " " FW_VERSION " P%d HW0x%04X | %s %s | build " POLY_GIT_BRANCH "@" QMK_GIT_HASH " " QMK_BUILDDATE " ==\n",
            (int)PROTOCOL_VERSION, (unsigned int)DEVICE_VER,
            is_keyboard_left() ? "left" : "right",
            is_keyboard_master() ? "master" : "slave");
    // Role inputs, to spot both halves picking the same role: USB_VBUS_PIN decides
    // the master; transport_connected says whether the other half answers.
#ifdef USB_VBUS_PIN
    uprintf("   link: vbus_pin=%d transport_connected=%d\n",
            (int)gpio_read_pin(USB_VBUS_PIN), (int)is_transport_connected());
#else
    uprintf("   link: transport_connected=%d\n", (int)is_transport_connected());
#endif
    // Where the handedness came from (base/hand_stamp.c, not EE_HANDS).
    {
        static const char *const src[] = {"flash stamp", "stamped from EEPROM", "EEPROM, UNSTAMPED"};
        // slot/count/writer prove a stamp write happened. A UF2 gives slot 0, count 1,
        // writer=0x55; stamp_write() appends at the first free page with writer 0.
        uprintf("   hand: %s (%s) slot=%u/%u writer=0x%02X%s\n", is_keyboard_left() ? "LEFT" : "RIGHT",
                src[poly_hand_source()], (unsigned)poly_hand_stamp_slot(),
                (unsigned)poly_hand_stamp_count(), (unsigned)poly_hand_stamp_writer(),
                poly_hand_ee_repaired() ? " [EEPROM byte repaired from the stamp]" : "");
        // A line of its own: the rig parses the hand line with an anchored regex.
        uint8_t flags = poly_hand_board_flags();
        uprintf("   board: flags=0x%02X%s\n", (unsigned)flags,
                (flags & POLY_HAND_FLAG_SPLIT_VBUS) ? " split_vbus (Rev.2: master by USB enumeration)" : "");
    }
    // The PLL's actual clock, not SYS_CLK_KHZ. VSEL: 0xB = 1.10 V, 0xC = 1.15 V
    // (rules.mk, system clock).
    uprintf("   clk: sys=%luHz vreg_vsel=0x%X\n",
            (unsigned long)clock_get_hz(clk_sys),
            (unsigned int)((vreg_and_chip_reset_hw->vreg & VREG_AND_CHIP_RESET_VREG_VSEL_BITS) >> VREG_AND_CHIP_RESET_VREG_VSEL_LSB));
    emit_intl_picker_line();
    // Every boot: resets without a record must be told apart too.
    crash_record_emit_reset_line();
}

// Separate from the banner: known only after the EEPROM config load.
void emit_idle_config(void) {
    const uint8_t style = get_idle_style();
    // The active values; turn_off is the deadline in use, which can be later than
    // the preset.
    uprintf("   idle: style=%s (%u) fade_out=%ums (preset %u) fade=%ums turn_off=%ums (preset %u)\n",
            idle_style_name(style), (unsigned int)style,
            (unsigned int)get_idle_timeout_ms(), (unsigned int)get_idle_timeout(),
            (unsigned int)FADE_TRANSITION_TIME, (unsigned int)get_turn_off_deadline_ms(),
            (unsigned int)get_turn_off());
}

// The stored keymap format and whether this boot discarded the keymap (which blocks
// post_init for a while). Known only after the EEPROM load.
static uint8_t  s_keymap_fmt_seen  = 0xFF;   // 0xFF = post_init has not run yet
static bool     s_keymap_reset_ran = false;
static uint32_t s_keymap_reset_ms  = 0;
// Up to two migrations per boot (a skipped release), one line each.
#define KEYMAP_MIG_NOTES 2
static uint8_t  s_keymap_mig[KEYMAP_MIG_NOTES];       // 0 = no migration ran this boot
static uint8_t  s_keymap_mig_keys[KEYMAP_MIG_NOTES];

void note_keymap_migration(uint8_t marker, uint8_t keys_changed) {
    for (uint8_t i = 0; i < KEYMAP_MIG_NOTES; i++) {
        if (!s_keymap_mig[i] || i == KEYMAP_MIG_NOTES - 1) {
            s_keymap_mig[i]      = marker;
            s_keymap_mig_keys[i] = keys_changed;
            return;
        }
    }
}

void note_keymap_storage(uint8_t stored_fmt, bool reset_ran, uint32_t elapsed_ms) {
    s_keymap_fmt_seen  = stored_fmt;
    s_keymap_reset_ran = reset_ran;
    s_keymap_reset_ms  = elapsed_ms;
}

// What the previous self-apply achieved (its watchdog-scratch breadcrumb).
void emit_apply_breadcrumb_line(void) {
    uint32_t last_sector = 0, spins = 0;
    bool     completed   = false;
    uint32_t p_low = 0, p_high = 0, p_count = 0;
    if (fw_staging_apply_progress(&p_low, &p_high, &p_count)) {
        uprintf("   apply: copy log - %lu sectors done, sectors %lu..%lu\n",
                (unsigned long)p_count, (unsigned long)p_low, (unsigned long)p_high);
    } else if (fw_staging_apply_started()) {
        uprintf("   apply: copy log - STARTED but not one sector completed\n");
    }
    uint32_t m_stage = 0, m_addr = 0, m_erased = 0, m_progd = 0, m_srcw = 0;
    if (fw_staging_apply_marks(&m_stage, &m_addr, &m_erased, &m_progd, &m_srcw)) {
        static const char *const where[] = {"", "died IN the erase",
                                            "died reading the staging source",
                                            "died IN the program of the image",
                                            "first page written OK"};
        uprintf("   apply: first image sector 0x%lx - reached stage %lu (%s)\n",
                (unsigned long)m_addr, (unsigned long)m_stage,
                where[m_stage < 5 ? m_stage : 0]);
        if (m_stage >= 2) uprintf("   apply: word after erase   = %08lx (ffffffff = erase took)\n",
                                  (unsigned long)m_erased);
        if (m_stage >= 3) uprintf("   apply: staging source word = %08lx (read OK)\n",
                                  (unsigned long)m_srcw);
        if (m_stage >= 4) uprintf("   apply: word after program  = %08lx\n", (unsigned long)m_progd);
    }
    uint32_t d_sectors = 0, d_size = 0, d_spins = 0;
    if (fw_staging_last_apply_completed(&d_sectors, &d_size, &d_spins)) {
        // From flash: the last apply that ran, not necessarily before this boot.
        uprintf("   apply: last self-apply COMPLETED its copy (%lu sectors, %lu B, psm_spins=%lu)\n",
                (unsigned long)d_sectors, (unsigned long)d_size, (unsigned long)d_spins);
        uint32_t off = 0, got = 0, want = 0;
        if (fw_staging_last_apply_diff(&off, &got, &want)) {
            if (off == 0xFFFFFFFFu) {
                uprintf("   apply: written image MATCHED the staged source exactly\n");
            } else {
                uprintf("   apply: written image DIFFERS at offset %lu (0x%lx): got %08lx want %08lx\n",
                        (unsigned long)off, (unsigned long)off,
                        (unsigned long)got, (unsigned long)want);
            }
        }
    }
    if (!fw_staging_apply_breadcrumb(&last_sector, &completed, &spins)) return;
    uprintf("   apply: previous self-apply reached sector %lu, copy %s (psm_spins=%lu)\n",
            (unsigned long)last_sector, completed ? "COMPLETE" : "INCOMPLETE",
            (unsigned long)spins);
}

// On every GET_ID (cmd 6; a host probes about once a second). After a silence of
// BANNER_HOST_GAP_MS a new host session started, so the banner is printed again.
// Accepted cost: with nobody reading the console the first uprintf waits out the
// 100 ms IN timeout (then QMK latches `timed_out`). PolyKybdHost reads the console
// before its first report.
#define BANNER_HOST_GAP_MS 5000u
void boot_banner_on_host_probe(void) {
    static bool     seen = false;
    static uint32_t last = 0;
    const bool new_session = !seen || timer_elapsed32(last) >= BANNER_HOST_GAP_MS;
    seen = true;
    last = timer_read32();
    if (new_session) {
        emit_boot_banner();
    }
}

void emit_keymap_storage_line(void) {
    uprintf("   keymap: stored_fmt=0x%02X current=0x%02X reset=%s%s\n",
            (unsigned int)s_keymap_fmt_seen, (unsigned int)KEYMAP_STORAGE_CURRENT,
            s_keymap_reset_ran ? "YES" : "no",
            s_keymap_reset_ran ? "" : " (no discard needed)");
    if (s_keymap_reset_ran) {
        uprintf("   keymap: discard took %lums\n", (unsigned long)s_keymap_reset_ms);
    }
    for (uint8_t i = 0; i < KEYMAP_MIG_NOTES && s_keymap_mig[i]; i++) {
        uprintf("   keymap: migration 0x%02X changed %u stored key(s)\n",
                (unsigned int)s_keymap_mig[i], (unsigned int)s_keymap_mig_keys[i]);
    }
}

void boot_banner_housekeeping_tick(void) {
    static uint8_t  banner_repeats = 0;
    static uint32_t banner_timer   = 0;
    if (banner_repeats < BOOT_BANNER_REPEATS) {
        if (banner_timer == 0) {
            banner_timer = timer_read32();   // arm on the first housekeeping pass
        } else if (timer_elapsed32(banner_timer) >= BOOT_BANNER_INTERVAL_MS) {
            emit_boot_banner();
            emit_idle_config();
            emit_keymap_storage_line();
            emit_apply_breadcrumb_line();
            // Repeated too: the console is lossy.
            emit_boot_timing_line();
            crash_record_emit_lines();   // the previous run's crash, if there was one
            banner_timer = timer_read32();
            banner_repeats++;
        }
    }
}

// --- Boot-splash progress ---
// Call sites, in boot order:
//   step 1       keyboard_pre_init_user()          before QMK split/USB init
//   step 2       post_init, after set_side()        split/USB init PASSED
//   step 3       post_init, after emj/lang/mru init
//   step 4       post_init, before core1 launch
//   step 5       post_init, after core1 launch
//   step 6       post_init, after RPC registration
//   step 7       post_init, after EEPROM config load
//   SPLASH_DONE  post_init end                      boot complete -> legends
//
// The whole word is drawn dim from step 1; each further step makes one more letter
// solid, so the solid count shows how far boot got:
//
//   step  left "POLY KYBD" (8)   right "SPLIT 72" (7)   solid
//   ----  -------------------   -------------------   -----
//    1    (all dim)             (all dim)               0
//    2    P                     S                       1
//    3    PO                    SP                      2
//    4    POL                   SPL                     3
//    5    POLY                  SPLI                     4
//    6    POLY K                SPLIT                    5
//    7    POLY KY               SPLIT 7                  6
//   DONE  POLY KYBD             SPLIT 72              all (8 / 7)
//
// The left half has 8 letters for 7 frames, so DONE solidifies B and D together.
// Spaces take a keycap but no step. is_left_side() must be resolved before any call.

// Count of visible (non-space, non-NUL) glyphs in a splash word.
static uint8_t utext_visible_len(const uint32_t* s) {
    uint8_t n = 0;
    for (uint8_t i = 0; i < 15 && s[i] != 0; ++i) {
        if (s[i] != U' ') {
            n++;
        }
    }
    return n;
}

// ── Sub-milestones and the boot timing table ──
// The current milestone, for boot_substep().
static uint8_t  s_boot_step = 0;
static void boot_guard_milestone(uint8_t step);   // the late-boot guard, below
// (tag, ms) per milestone; tag as in the crash breadcrumb (step, or step<<8 | sub).
#define BOOT_TIMING_MAX 24
static uint16_t s_boot_tag[BOOT_TIMING_MAX];
static uint16_t s_boot_ms[BOOT_TIMING_MAX];
static uint8_t  s_boot_n    = 0;
static uint32_t s_boot_last = 0;

// The gap since the previous milestone; saturates instead of wrapping.
// ⚠️ The hardware timer (timerawl), not timer_read32(): timer_init() in
// keyboard_init() moves timer_read32()'s zero after step 1.
static void boot_timing_mark(uint16_t tag) {
    const uint32_t now = timer_hw->timerawl / 1000u;
    if (s_boot_n < BOOT_TIMING_MAX) {
        const uint32_t d = s_boot_n ? (now - s_boot_last) : 0u;
        s_boot_tag[s_boot_n] = tag;
        s_boot_ms[s_boot_n]  = (d > 0xFFFFu) ? 0xFFFFu : (uint16_t)d;
        s_boot_n++;
    }
    s_boot_last = now;
}

void emit_boot_timing_line(void) {
    if (s_boot_n == 0) return;
    // One line (the console is lossy). Entries "tag=ms"; a sub-step shows as 0x0502.
    uprint("   boot: spans ms");
    for (uint8_t i = 0; i < s_boot_n; i++) {
        if (s_boot_tag[i] & 0xFF00u) {
            uprintf(" %u.%u=%u", (unsigned)(s_boot_tag[i] >> 8),
                    (unsigned)(s_boot_tag[i] & 0xFFu), (unsigned)s_boot_ms[i]);
        } else {
            uprintf(" %u=%u", (unsigned)s_boot_tag[i], (unsigned)s_boot_ms[i]);
        }
    }
    uprint("\n");
}

static uint8_t s_boot_sub = 0;   // the sub-step whose panel paint is in flight
static bool    s_boot_milestone_paint = false;   // a milestone's panel paint is in flight

// High byte of an in-milestone breadcrumb: the step, plus bit 4 (arg bit 12) once
// core1 reached core1_entry(). boot_step_of() masks it off.
static uint8_t boot_mark_hi(uint8_t step) {
    return (uint8_t)(step | (g_core1_entered ? 0x10u : 0u));
}

// A 0xE1..0xE3 in-milestone breadcrumb, with the core1 flag as it is right now.
static uint16_t boot_in_step_mark(uint8_t step, uint8_t mark) {
    return (uint16_t)(((uint16_t)boot_mark_hi(step) << 8) | mark);
}

// Per-call breadcrumbs for a status-panel paint, to show how far it got:
//   sub-step:  arg = (step | core1_entered << 4) << 8 | 0x80 | ((sub - 1) & 3) << 4 | call
//   milestone: arg = (step | core1_entered << 4) << 8 | 0xC0 | call
// ⚠️ The core1 flag is in the high byte (bit 12) so the low byte stays clear of 0xE1 /
// 0xE2 (milestone paint / logo draw). `call` is the render-call ordinal: each call
// sends up to OLED_UPDATE_PROCESS_LIMIT dirty blocks, so a stall at call n means n
// calls returned. Example:
// 0x1583 = step 5, core1 entered, sub-step 1, fourth call. 0xE1 still means "first
// render call not reached".
void boot_paint_mark(uint8_t call) {
    if (s_boot_step == 0) return;
    uint8_t lo;
    if (s_boot_sub != 0) {
        lo = (uint8_t)(0x80u | (((s_boot_sub - 1u) & 3u) << 4) | (call & 0x0Fu));
    } else if (s_boot_milestone_paint) {
        lo = (uint8_t)(0xC0u | (call & 0x0Fu));
    } else {
        return;
    }
    const uint8_t hi = boot_mark_hi(s_boot_step);
    (void)crash_phase_enter(CRASH_PHASE_BOOT, (uint16_t)(((uint16_t)hi << 8) | lo));
}

void boot_substep(uint8_t sub, uint8_t sub_total) {
    if (s_boot_step == 0 || sub == 0) return;   // no milestone open / nothing to say
    const uint16_t tag = (uint16_t)(((uint16_t)s_boot_step << 8) | sub);
    // So a later reset archives the sub-step.
    (void)crash_phase_enter(CRASH_PHASE_BOOT, tag);
    boot_guard_milestone(s_boot_step);
    boot_timing_mark(tag);
    // Panel only: repainting 72 keycaps would distort the timing.
    s_boot_sub = sub;
    oled_boot_progress(s_boot_step, POLY_SPLASH_STEPS, sub, sub_total, NULL);
    s_boot_sub = 0;
    // The plain sub-step tag again once the paint returned.
    (void)crash_phase_enter(CRASH_PHASE_BOOT, tag);
}

// ── Late-boot watchdog guard: step 5 to the end of post_init ──
// See boot_diag.h (boot_render_mark). Armed at step 5, where boot hangs occur
// (docs/debugging/crash-diagnostics.md), fed at every milestone, sub-step and render
// key. A hang becomes one reset with a `kind=watchdog phase=1:0xSSNN` record.
static bool s_render_guard = false;   // the watchdog is armed (late boot, render included)
// ⚠️ The breadcrumbs run for every final render, also when the guard is skipped.
static bool s_render_marks = false;

// Every key update_displays() walks on this half, KC_NO included: 40 on split72,
// 24 on split42.
#define BOOT_RENDER_KEYS ((uint8_t)(MATRIX_ROWS_PER_SIDE * MATRIX_COLS))

// The first milestone the guard covers.
#define BOOT_GUARD_FROM_STEP 5u

// The boot step a BOOT breadcrumb names: a bare step, or step<<8 | sub / key / 0xEx.
static uint8_t boot_step_of(uint16_t arg) {
    // Bit 12 is the paint breadcrumb's core1 flag, not part of the step.
    return (arg & 0xFF00u) ? (uint8_t)((arg >> 8) & 0x0Fu) : (uint8_t)arg;
}

// Skip the guard when the previous boot died under it: the record is archived, and
// a hang on every boot would otherwise reboot-loop (a watchdog reset bypasses the
// crash-loop halt).
static bool boot_guard_already_fired(void) {
    poly_crash_record_t rec;
    if (!crash_record_fresh() || !crash_record_archived(&rec)) {
        return false;
    }
    return rec.kind == CRASH_KIND_WATCHDOG && rec.phase == CRASH_PHASE_BOOT &&
           boot_step_of(rec.phase_arg) >= BOOT_GUARD_FROM_STEP;
}

// Arm at step 5, or feed an armed guard at any later milestone.
static void boot_guard_milestone(uint8_t step) {
    if (s_render_guard) {
        crash_watchdog_feed();
        return;
    }
    if (step != BOOT_GUARD_FROM_STEP || boot_guard_already_fired()) {
        return;
    }
    s_render_guard = true;
    // ⚠️ Not crash_watchdog_start(): the BOOT breadcrumb and count must survive.
    crash_watchdog_arm();
}

static void boot_render_guard_begin(void) {
    s_render_marks = true;
    // Armed at step 5 (or skipped); the render feeds it per key.
    if (s_render_guard) {
        crash_watchdog_feed();
    }
}

static void boot_render_guard_end(void) {
    s_render_marks = false;
    // Stays armed: crash_watchdog_start() follows in keyboard_post_init_user().
}

// ── USB bus watch ──
// MacBook cold boots hung the final render at different keys, so the cause is
// external: host USB events arrive while nothing drains the USB event queue (the
// main loop has not started). One read of the ChibiOS driver state per key:
// USB_ACTIVE(4) steady, USB_READY(2) after a bus reset, USB_SUSPENDED(5).
// A hung board prints nothing, so a transition replaces the panel's label line:
//
//     USB 4>2 @18          <- the bus dropped to READY while key 18 was drawing
//     18 / 40
//     100%
//
// A trailing '*': more transitions; the last is shown. No count: it would not fit.
static uint8_t  s_usb_prev  = 0xFF;   // 0xFF = not sampled yet
static uint8_t  s_usb_count = 0;
static uint32_t s_usb_note[16];
static bool     s_usb_seen  = false;

static void usb_watch(uint8_t key) {
    const uint8_t st = (uint8_t)USBD1.state;
    if (s_usb_prev == 0xFF) {          // first sample: the baseline, not an event
        s_usb_prev = st;
        return;
    }
    if (st == s_usb_prev) {
        return;
    }
    char txt[24];
    s_usb_count = (uint8_t)(s_usb_count < 0xFF ? s_usb_count + 1 : 0xFF);
    snprintf(txt, sizeof(txt), "USB %u>%u @%u%s", (unsigned)s_usb_prev, (unsigned)st,
             (unsigned)key, s_usb_count > 1 ? "*" : "");
    ascii_to_u32_string(s_usb_note, sizeof(s_usb_note), txt);
    s_usb_seen = true;
    s_usb_prev = st;
    // Now, not at the next row, which may never come.
    oled_boot_progress(POLY_SPLASH_STEPS, POLY_SPLASH_STEPS, key, BOOT_RENDER_KEYS,
                       s_usb_note);
}

void boot_render_mark(uint8_t row, uint8_t col) {
    if (!s_render_marks) {
        return;
    }
    const uint8_t key = (uint8_t)(row * MATRIX_COLS + col + 1);   // 1-based, of BOOT_RENDER_KEYS
    // Each key gets the full CRASH_WATCHDOG_MS.
    if (s_render_guard) {
        crash_watchdog_feed();
    }
    (void)crash_phase_enter(CRASH_PHASE_BOOT,
                            (uint16_t)(((uint16_t)POLY_SPLASH_STEPS << 8) | key));
    usb_watch(key);
    if (col == 0) {
        // Once per row, to limit I2C traffic in the measured window. Safe mid-render:
        // the panel is I2C, and each key re-initialises the scratch buffer.
        oled_boot_progress(POLY_SPLASH_STEPS, POLY_SPLASH_STEPS, key, BOOT_RENDER_KEYS,
                           s_usb_seen ? s_usb_note : NULL);
    }
}

void splash_progress(uint8_t step) {
    const bool      final   = (step == SPLASH_DONE);
    const bool      left    = is_left_side();
    const uint32_t* r1_word = left ? U"POLY" : POLY_SPLASH_R1;
    const uint32_t* r2_word = left ? U"KYBD" : POLY_SPLASH_R2;
    const uint8_t   r2_row  = left ? 2 : POLY_SPLASH_R2_ROW;
    const uint8_t   r1_vis  = utext_visible_len(r1_word);
    const uint8_t   total_vis = r1_vis + utext_visible_len(r2_word);

    // Step 1: 0 solid, each step +1, DONE: all.
    uint8_t solid_count = final ? total_vis : (step >= 1 ? (uint8_t)(step - 1) : 0);
    if (solid_count > total_vis) {
        solid_count = total_vis;
    }

    // Stamp the milestone, so any later reset's record names how far boot got. No
    // crash_phase_leave(): each milestone replaces the last, and
    // crash_watchdog_start() sets CRASH_PHASE_LOOP.
    (void)crash_phase_enter(CRASH_PHASE_BOOT, step);
    // SPLASH_DONE counts as step 8 in the table.
    s_boot_step = final ? POLY_SPLASH_STEPS : step;
    boot_guard_milestone(s_boot_step);
    boot_timing_mark(s_boot_step);

    // ⚠️ In-milestone breadcrumbs from 0xE1, clear of sub-steps and render keys:
    // 0x06E1 = panel paint (I2C) never returned, 0x06E2 = logo draw (SPI). Bit 12 is
    // the core1 flag (boot_mark_hi()), sampled at each stamp.
    (void)crash_phase_enter(CRASH_PHASE_BOOT, boot_in_step_mark(s_boot_step, 0xE1u));

    // Not for step 1: oled_init() has not run yet.
    if (step != 1) {
        s_boot_milestone_paint = true;   // per-call 0xC0|call stamps, boot_paint_mark()
        oled_boot_progress(final ? POLY_SPLASH_STEPS : step, POLY_SPLASH_STEPS, 0, 0, NULL);
        s_boot_milestone_paint = false;
    }

    (void)crash_phase_enter(CRASH_PHASE_BOOT, boot_in_step_mark(s_boot_step, 0xE2u));
    clear_all_displays();
    display_message_progressive(1, 1, r1_word, poly_heavy_font(), 0, solid_count);
    display_message_progressive(r2_row, 1, r2_word, poly_heavy_font(), r1_vis, solid_count);

    if (step == 1) {
        // Hold the all-dim frame long enough to see it.
        wait_ms(400);
    }
    if (final) {
        // Boot complete: dwell, then the real legends.
        (void)crash_phase_enter(CRASH_PHASE_BOOT, boot_in_step_mark(s_boot_step, 0xE3u));
        wait_ms(400);
        boot_render_guard_begin();
        update_displays(ALL_AT_ONCE);
        boot_render_guard_end();
    }
}
