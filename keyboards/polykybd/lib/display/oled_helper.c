// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "oled_helper.h"
#include "features/anim/tutorial.h"
#include "lib/system/boot_diag.h"      // boot_paint_mark()
#include "features/anim/startup_anim.h"
#include "keys_com/layer_names.h"

#include "lib/system/state.h"
#include "lib/split_link/side.h"
#include "lib/split_link/bridge_helper.h"   // is_usb_host_side() + the split-link health counters
#include "base/com.h"
#include "lib/drivers/disp_array.h"
#include "lib/drivers/fw_staging.h"
#include "base/fontpack.h"      // g_all_fonts: a framed keycap legend draws as the key does
#include "base/status_brightness.h"   // poly_status_brightness() — the live panel level
#include "keys_com/poly_keymap.h"         // poly_fw_screen() / poly_fw_hold_active()
#include "keys_com/poly_macro.h"          // POLY_MACRO_COUNT
#include "keys_com/poly_macro_record.h"   // enum poly_rec_state + the recording read-outs
#include "features/anim/demo_mode.h"      // demo_sync_active(): the "how do I stop this" hint
#include "features/anim/host_tutorial.h"  // cmd 49: the host tutorial's two lines
#ifdef POLYKYBD_DOOM
#include "doom/doom_mode.h"
#include "doom/doom_logo_oled.h"
#endif
#include "status_idle.h"

#include QMK_KEYBOARD_H
#include "quantum.h"
#include "dev/diag/power_diag.h"   // no-op unless -e POLYKYBD_POWER_DIAG=yes

#include <stdio.h>

// ⚠️ Fonts are reached through extern: the font headers define their tables, so a
// second include duplicates them or fails to link. The resident Arrows font has the
// U+2B6F refresh arrow.
extern const GFXfont NotoSans_Regular_Mid_19px7b;
extern const GFXfont NotoSansSymbols2_Regular_Arrows_20pt16b;
// Defined in <variant>/status_oled.c.
extern const GFXfont NotoSans_Regular_Small_15px7b;
extern const GFXfont IconsFont;   // the tutorial line's trailing glyph (ICON_SHIFT)

// Writes the scratch buffer and flushes it in one synchronous pass; oled_write_raw()
// diffs, so a static screen costs nothing. Not for oled_boot_progress() (breadcrumb
// per render call) or the idle screen.
static void oled_present_now(void) {
    oled_write_raw((char*)get_scratch_buffer(), get_scratch_buffer_size());
    oled_render_dirty(true);
}

// Line i is centred in band [i*H/count, (i+1)*H/count) from its own bbox, and
// horizontally on its ink, clamped at the left edge.
static void oled_draw_band_line(const GFXfont *const *font, uint8_t i, uint8_t count,
                                const uint32_t *txt) {
    const int8_t band = (int8_t)(OLED_DISPLAY_HEIGHT / count);
    int8_t x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    kdisp_gfx_text_bbox(font, 1, txt, &x0, &x1, &y0, &y1);
    int16_t x = (int16_t)((OLED_DISPLAY_WIDTH - (x1 - x0 + 1)) / 2 - x0);
    if (x < 0) x = 0;
    kdisp_write_gfx_text(font, 1, (int8_t)x, (int8_t)(band * i + band / 2 - (y0 + y1) / 2), txt);
}

// `buffer_len` is the byte size.
static inline void digits_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint8_t value, uint8_t base) {
    uint32_t* out = buffer;
    uint8_t   cap = buffer_len / (uint8_t)sizeof(uint32_t);
    uint8_t   i   = 0;
    if (value >= base * base && i < cap) out[i++] = U'0' + (value / (base * base)) % base;
    if (value >= base       && i < cap) out[i++] = U'0' + (value / base) % base;
    if (i < cap) out[i++] = U'0' + (value % base);
    if (i < cap) out[i] = 0;
}

void num_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint8_t value) {
    digits_to_u32_string(buffer, buffer_len, value, 10);
}

// 16-bit decimal, no leading zeros.
void num16_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint16_t value) {
    uint32_t* out = buffer;
    uint8_t   cap = buffer_len / (uint8_t)sizeof(uint32_t);
    uint8_t   i   = 0;
    uint16_t  div = 10000;
    while (div > 1 && value < div) div /= 10;
    for (; div > 0; div /= 10) {
        if (i < cap) out[i++] = U'0' + (uint32_t)((value / div) % 10);
    }
    if (i < cap) out[i] = 0;
}

// NUL-terminated; never overruns `buffer_len`.
void ascii_to_u32_string(uint32_t* buffer, uint8_t buffer_len, const char* s) {
    uint32_t* out = buffer;
    uint8_t   cap = buffer_len / (uint8_t)sizeof(uint32_t);
    uint8_t   i   = 0;
    if (s) {
        for (; s[i] && (i + 1u) < cap; ++i) out[i] = (uint32_t)(uint8_t)s[i];
    }
    if (i < cap) out[i] = 0;
}

void hex_to_u32_string(uint32_t* buffer, uint8_t buffer_len, uint8_t value) {
    uint32_t* out = buffer;
    uint8_t   cap = buffer_len / (uint8_t)sizeof(uint32_t);
    uint8_t   i   = 0;
    if (value >= 16 && i < cap) { uint8_t hi = value / 16; out[i++] = (hi < 10 ? U'0' + hi : U'A' + hi - 10); }
    if (i < cap) { uint8_t lo = value % 16; out[i++] = (lo < 10 ? U'0' + lo : U'A' + lo - 10); }
    if (i < cap) out[i] = 0;
}

void oled_draw_layout_name(const GFXfont* const* font, int8_t x, int8_t y, uint8_t def_layer) {
    // Table in layer_names.c (also split42's short forms and HID cmd 35).
    kdisp_write_gfx_text(font, 1, x, y, poly_layout_name(def_layer));
}

void oled_status_screen(void) {
    const poly_sync_t* local_state = get_local_state();
    if ((local_state->flags & STATUS_DISP_ON) == 0) {
        oled_off();
        return;
    } else if ((local_state->flags & STATUS_DISP_ON) != 0) {
        oled_on();
    }
    oled_update_buffer();
    // ⚠️ No oled_clear(): the scratch holds a full frame, and a clear dirties all 16
    // blocks every tick (flicker). One pass, so a change during a busy window does
    // not tear.
    oled_present_now();
}

// Into the scratch buffer, before the blit.
void oled_fw_update_progress_bar(int8_t top_y, int8_t bottom_y, uint8_t pct) {
    if (bottom_y <= top_y) return;   // guard: inverted bounds would wrap the unsigned height
    if (pct > 100) pct = 100;
    uint8_t fill = (uint8_t)((uint16_t)pct * 127u / 100u);   // 0..127 across the display
    uint8_t height = (uint8_t)(bottom_y - top_y);
    if (fill) kdisp_fill_rect(0, top_y, fill, height);
}

// The rightmost lit pixel lands on `right_x`, so a number grows leftward.
void oled_draw_text_right(const GFXfont *const *font, int8_t right_x, int8_t y, const uint32_t *text) {
    int8_t lo = 0, hi = 0;
    kdisp_gfx_text_bounds(font, 1, text, &lo, &hi);   // pixel extents at draw-origin 0
    int8_t x = (int8_t)(right_x - hi);
    if (x < 0) x = 0;
    kdisp_write_gfx_text(font, 1, x, y, text);
}

// Draw `value` right-aligned so it ends on `right_x`.
void oled_draw_num_right(const GFXfont *const *font, int8_t right_x, int8_t y, uint8_t value) {
    uint32_t buf[6];
    num_to_u32_string(buf, sizeof(buf), value);
    oled_draw_text_right(font, right_x, y, buf);
}

void oled_draw_num16_right(const GFXfont *const *font, int8_t right_x, int8_t y, uint16_t value) {
    uint32_t buf[8];
    num16_to_u32_string(buf, sizeof(buf), value);
    oled_draw_text_right(font, right_x, y, buf);
}

// Digits ending a couple px before `pct_sign_x`, where the caller draws "%".
void oled_fw_update_percent(const GFXfont *const *font, int8_t pct_sign_x, int8_t y, uint8_t pct) {
    oled_draw_num_right(font, (int8_t)(pct_sign_x - 2), y, pct);
}

// Shared 0..100 progress of the in-flight flash (current bundle's bytes).
uint8_t fw_update_percent(void) {
    uint32_t total = fw_staging_image_size();
    uint32_t done  = fw_staging_next_offset();
    return total ? (uint8_t)(((uint64_t)done * 100) / total) : 0;
}

// Until the first chunk lands (erase running, or no stream yet); "0%" there looks
// stalled. The host shows "Erasing" for the same stretch.
bool fw_update_erasing(void) {
    return fw_staging_erase_pending() || fw_staging_next_offset() == 0;
}

// Both halves, during a flash, regardless of the display-off state. Resident fonts,
// so it renders while the font pack is being written.
void oled_fw_update_screen(void) {
    oled_on();
    oled_update_buffer_fw_update();
    // No oled_clear(); one pass, because the busy main loop would show the frame
    // partly drawn.
    oled_present_now();
}

// FW-2: why the A/R keycaps are shown, on both halves (poly_sync_t.fw_confirm), each
// naming its own key. Landscape on split42 too, like the flash/apply screens.
void oled_fw_confirm_screen(void) {
    const GFXfont*  small = &NotoSans_Regular_Small_15px7b;
    const GFXfont*  fonts[] = { small };
    // Three lines on 64 px; two on 32 px, with the object folded into the first.
    const bool      tall  = OLED_DISPLAY_HEIGHT >= 64;
    // ⚠️ What is unsigned (firmware or DOOM pack) must show on the 32 px panel too.
    // Both folded forms fit 128 px (99 and 112 px of advance).
    const bool      pack  = get_local_state()->fw_confirm == POLY_CONFIRM_DOOM_PACK;
    const uint32_t* l0    = tall ? U"Unsigned"
                                 : (pack ? U"Unsigned pack!" : U"Unsigned FW!");
    const uint32_t* l1    = !tall ? NULL : (pack ? U"DOOM pack!" : U"firmware!");
    const uint32_t* l2    = is_left_side() ? U"A = ACCEPT" : U"R = REJECT";

    oled_on();
    kdisp_set_buffer(0);   // clear the scratch to black

    const uint32_t* lines[3] = { l0, l1, l2 };
    const uint8_t   count    = l1 ? 3 : 2;
    for (uint8_t i = 0; i < count; ++i) {
        oled_draw_band_line(fonts, i, count, lines[i]);
    }
    // One synchronous pass, like the flash screen.

    oled_present_now();
}

// The two-word notice across both status OLEDs (each half draws its own word), with
// the U+2B6F arrow outside when `icon` ("in progress").
// ⚠️ Flushed synchronously: every caller then blocks, resets or has blanked the keycaps.
static void oled_fw_notice(const uint32_t* word, bool icon) {
    const GFXfont*  mid[]     = { &NotoSans_Regular_Mid_19px7b };
    const GFXfont*  arrow[]   = { &NotoSansSymbols2_Regular_Arrows_20pt16b };
    const uint32_t* icon_txt  = U"\U00002B6F";   // resident circular "refresh" arrow ⭯
    const bool      icon_left = is_left_side();
    const int8_t    gap       = icon ? 3 : 0;    // px between icon and word

    oled_on();
    kdisp_set_buffer(0);   // clear the scratch to black

    // Single-font arrays: no baseline-align shift, as in the draws below.
    int8_t ix0 = 0, ix1 = 0, iy0 = 0, iy1 = 0;
    int8_t tx0 = 0, tx1 = 0, ty0 = 0, ty1 = 0;
    if (icon) kdisp_gfx_text_bbox(arrow, 1, icon_txt, &ix0, &ix1, &iy0, &iy1);
    kdisp_gfx_text_bbox(mid,   1, word, &tx0, &tx1, &ty0, &ty1);
    const int8_t iw = icon ? (int8_t)(ix1 - ix0 + 1) : 0;
    const int8_t tw = (int8_t)(tx1 - tx0 + 1);
    int16_t gx = (int16_t)((OLED_DISPLAY_WIDTH - (iw + gap + tw)) / 2);
    if (gx < 0) gx = 0;

    // Baseline B = H/2 - (min+max)/2; x offset by -bbox_min (ignore side bearings).
    const int8_t iBase = (int8_t)(OLED_DISPLAY_HEIGHT / 2 - (iy0 + iy1) / 2);
    const int8_t tBase = (int8_t)(OLED_DISPLAY_HEIGHT / 2 - (ty0 + ty1) / 2);

    if (!icon) {
        kdisp_write_gfx_text(mid, 1, (int8_t)(gx - tx0), tBase, word);
    } else if (icon_left) {
        kdisp_write_gfx_text(arrow, 1, (int8_t)(gx - ix0),            iBase, icon_txt);
        kdisp_write_gfx_text(mid,   1, (int8_t)(gx + iw + gap - tx0), tBase, word);
    } else {
        kdisp_write_gfx_text(mid,   1, (int8_t)(gx - tx0),            tBase, word);
        kdisp_write_gfx_text(arrow, 1, (int8_t)(gx + tw + gap - ix0), iBase, icon_txt);
    }

    oled_present_now();   // one synchronous full flush before the reboot
}

// See oled_helper.h. Costs a few hundred ms of I2C over the whole boot.
void oled_boot_progress(uint8_t step, uint8_t total, uint8_t sub, uint8_t sub_total,
                        const uint32_t* note) {
    // ⚠️ The 19 px face does not fit two bands on 32 px (ascenders clipped): 15 px there.
    const GFXfont* face[]  = { (OLED_DISPLAY_HEIGHT >= 64) ? &NotoSans_Regular_Mid_19px7b
                                                           : &NotoSans_Regular_Small_15px7b };
    // For a sub-step screen's context lines.
    const GFXfont* sub_face[] = { &NotoSans_Regular_Small_15px7b };
    uint32_t       buf[16];      // "Booting 100%" is 12 chars + NUL — 12 slots TRUNCATES
    uint32_t       sub_buf[12];  // the sub-step fraction, when there is one
    char           txt[20];

    // Two lines: "Booting.... 100%" is 143 px in this font.
    const uint32_t* label = U"Booting....";
    // Rounded: 25 / 38 / 50 / 63 / 75 / 88 / 100. "38%" and phase=1:0x0003 name the
    // same step.
    const uint8_t pct = (uint8_t)(((uint16_t)step * 100u + total / 2u) / total);

    // ⚠️ A sub-step never renumbers the percent ("63%" stays step 5; breadcrumb
    // 0x0502). On the 64 px panel it shows three bands, percent last and largest:
    //
    //     Booting....          Booting....   (15 px)
    //     63%           ->     2 / 4         (15 px)
    //                          63%           (19 px)
    //
    // ⚠️ 32 px cannot hold three bands: the percent joins the label line ("Booting
    // 63%", 15 px face) and the fraction takes the second band.
    const uint32_t*       lines[3];
    const GFXfont* const* line_face[3] = { face, face, face };
    uint8_t               n_lines      = 2;
    if (sub) {
        if (sub_total) {
            snprintf(txt, sizeof(txt), "%u / %u", (unsigned)sub, (unsigned)sub_total);
        } else {
            // No total to divide by — the count alone still localises the stall.
            snprintf(txt, sizeof(txt), "%u", (unsigned)sub);
        }
        ascii_to_u32_string(sub_buf, sizeof(sub_buf), txt);
        if (OLED_DISPLAY_HEIGHT >= 64) {
            snprintf(txt, sizeof(txt), "%u%%", (unsigned)pct);
            ascii_to_u32_string(buf, sizeof(buf), txt);
            n_lines      = 3;
            // `note` replaces the label, never the numbers.
            lines[0]     = note ? note : label;
            line_face[0] = sub_face;
            lines[1]     = sub_buf;  line_face[1] = sub_face;
            lines[2]     = buf;      /* line_face[2] stays the panel's 19 px face */
        } else {
            snprintf(txt, sizeof(txt), "Booting %u%%", (unsigned)pct);
            ascii_to_u32_string(buf, sizeof(buf), txt);
            lines[0]     = note ? note : buf;
            line_face[0] = sub_face;
            lines[1]     = sub_buf;  line_face[1] = sub_face;
        }
    } else {
        snprintf(txt, sizeof(txt), "%u%%", (unsigned)pct);
        ascii_to_u32_string(buf, sizeof(buf), txt);
        lines[0] = label;
        lines[1] = buf;
    }

    oled_on();
    kdisp_set_buffer(0);

    // Even bands, like oled_fw_confirm_screen().
    for (uint8_t i = 0; i < n_lines; ++i) {
        oled_draw_band_line(line_face[i], i, n_lines, lines[i]);
    }

    oled_write_raw((char*)get_scratch_buffer(), get_scratch_buffer_size());
    // Synchronous: the next step may never return. Up to OLED_UPDATE_PROCESS_LIMIT
    // blocks per call, with a breadcrumb before each call (boot_paint_mark()).
    for (uint8_t n = 0; n < OLED_BLOCK_COUNT; ++n) {
        boot_paint_mark(n);
        oled_render_dirty(false);
    }
}

// One screen, frozen for the whole multi-second copy. ⚠️ It names the long operation:
// a word promising something instant reads as a hang. Nothing can change it part-way
// (IRQs off, and the 128x64 GDDRAM has no hidden area to scroll from).
void oled_fw_apply_screen(void) {
    oled_fw_notice(is_left_side() ? U"Applying" : U"Firmware", true);
}

// "⭯Restart  Now⭯": the QK_REBOOT / staged-reset path. "Restarting" would fit with
// only 1 px of margin.
void oled_fw_restart_screen(void) {
    oled_fw_notice(is_left_side() ? U"Restart" : U"Now", true);
}

// "Update  FAILED": the apply was refused; the old firmware runs. This path returns,
// so fw_apply.c holds it for POLY_FW_NOTICE_MS.
void oled_fw_failed_screen(void) {
    // Band layout like oled_fw_confirm_screen(). Left half: what happened and why
    // (NO_IMAGE: upload again; BAD_CRC: a re-send usually helps). Right half: numbers.
    const GFXfont*     fonts[] = { &NotoSans_Regular_Small_15px7b };
    const bool         tall    = OLED_DISPLAY_HEIGHT >= 64;
    uint32_t           size = 0, want = 0, got = 0;
    const fw_apply_verdict_t why = poly_fw_failure_detail(&size, &want, &got);
    const bool         no_image  = (why == FW_APPLY_NO_IMAGE);

    uint32_t b1[16], b2[16], b3[16];
    char     t1[24], t2[24], t3[24];
    const uint32_t* lines[3] = { NULL, NULL, NULL };

    if (is_left_side()) {
        lines[0] = U"Update";
        lines[1] = U"FAILED";
        // "no image staged" would leave 2 px of margin.
        lines[2] = no_image ? U"not staged" : U"bad checksum";
    } else if (no_image) {
        // No numbers to show: say what to do.
        // ⚠️ No em dash: NotoSans_Regular_Small_15px7b lacks U+2014, and a missing glyph
        // draws nothing.
        lines[0] = U"Nothing was";
        lines[1] = U"staged";
        lines[2] = U"upload again";
    } else {
        snprintf(t1, sizeof(t1), "%lu KB", (unsigned long)((size + 1023u) / 1024u));
        snprintf(t2, sizeof(t2), "want %08lx", (unsigned long)want);
        ascii_to_u32_string(b1, sizeof(b1), t1);
        ascii_to_u32_string(b2, sizeof(b2), t2);
        lines[0] = b1;
        lines[1] = b2;
        // The CRC read back: tells a wrong upload from a failed flash write.
        snprintf(t3, sizeof(t3), "got  %08lx", (unsigned long)got);
        ascii_to_u32_string(b3, sizeof(b3), t3);
        lines[2] = b3;
    }

    // 32 px: drop the middle line.
    const uint32_t* show[3];
    uint8_t count = 0;
    if (tall) {
        for (uint8_t i = 0; i < 3; ++i) show[count++] = lines[i];
    } else {
        show[count++] = lines[0];
        show[count++] = lines[2];
    }

    oled_on();
    kdisp_set_buffer(0);
    for (uint8_t i = 0; i < count; ++i) {
        oled_draw_band_line(fonts, i, count, show[i]);
    }
    oled_present_now();
}

// --- Settings -> "More" telemetry screen (KC_SETTINGS_MORE) ---
// Versions and split-link health. Landscape on split42 too. Driven by the synced
// poly_sync_t.settings_more; cleared on leaving the layer (layer_state_set_user).

// h:mm:ss, or Nd Nh from 100 h. This half's timer_read32(): wraps at 49.7 days.
static void telemetry_uptime(char* out, size_t cap) {
    const uint32_t secs = timer_read32() / 1000U;
    const uint32_t h    = secs / 3600U;
    if (h < 100U) {
        snprintf(out, cap, "%lu:%02lu:%02lu", (unsigned long)h,
                 (unsigned long)((secs / 60U) % 60U), (unsigned long)(secs % 60U));
    } else {
        snprintf(out, cap, "%lud %luh", (unsigned long)(h / 24U), (unsigned long)(h % 24U));
    }
}

void oled_telemetry_screen(void) {
    const GFXfont* small    = &NotoSans_Regular_Small_15px7b;
    const GFXfont* fonts[]  = { small };
    const bool     tall     = OLED_DISPLAY_HEIGHT >= 64;

    char up[16];
    telemetry_uptime(up, sizeof(up));

    // The same identity fields as GET_ID (hid_com.c).
    char l_fw[24], l_ver[24], l_up[24], l_link[24];
    snprintf(l_fw,  sizeof(l_fw),  "FW %s", FW_VERSION);
    snprintf(l_ver, sizeof(l_ver), "P%d  HW %s", (int)PROTOCOL_VERSION, STR(DEVICE_VER));
    snprintf(l_up,  sizeof(l_up),  "%s  up %s", is_usb_host_side() ? "USB" : "LNK", up);

    poly_link_stats_t ls;
    poly_get_link_stats(&ls);
    if (!is_usb_host_side()) {
        // ⚠️ Not "0.0%": the slave never sends, so its counters are zero.
        snprintf(l_link, sizeof(l_link), "Lnk n/a");
    } else if (ls.attempts == 0U) {
        snprintf(l_link, sizeof(l_link), "Lnk idle");
    } else {
        // ⚠️ Compacted for the worst case: the frame count reaches millions, and in
        // full the line needs 135 px. One decimal below 10 %, whole percent above
        // (widest 122 px).
        char tx[8];
        if (ls.attempts < 1000U) {
            snprintf(tx, sizeof(tx), "%lu", (unsigned long)ls.attempts);
        } else if (ls.attempts < 1000000U) {
            snprintf(tx, sizeof(tx), "%luk", (unsigned long)(ls.attempts / 1000U));
        } else {
            snprintf(tx, sizeof(tx), "%luM", (unsigned long)(ls.attempts / 1000000U));
        }
        const uint32_t pm = poly_link_err_permille();
        if (pm < 100U) {
            snprintf(l_link, sizeof(l_link), "Lnk %lu.%lu%% %s",
                     (unsigned long)(pm / 10U), (unsigned long)(pm % 10U), tx);
        } else {
            snprintf(l_link, sizeof(l_link), "Lnk %lu%% %s", (unsigned long)((pm + 5U) / 10U), tx);
        }
    }

    // 32 px: two lines; uptime and link health are split72-only.
    const char* lines[4] = { l_fw, l_ver, l_up, l_link };
    const uint8_t count  = tall ? 4u : 2u;

    oled_on();
    kdisp_set_buffer(0);   // clear the scratch to black

    // Even vertical distribution, the same layout the FW-2 confirm screen uses.
    for (uint8_t i = 0; i < count; ++i) {
        uint32_t txt[24];
        ascii_to_u32_string(txt, sizeof(txt), lines[i]);
        oled_draw_band_line(fonts, i, count, txt);
    }
    // One synchronous pass; a no-op when nothing changed.

    oled_present_now();
}

// Macro recording (docs/design/macro-record.md section 4): the only indicator the
// gesture has. Even bands; landscape on split42 too.
void oled_macro_rec_screen(void) {
    const GFXfont* small   = &NotoSans_Regular_Small_15px7b;
    const GFXfont* fonts[] = { small };
    const bool     tall    = OLED_DISPLAY_HEIGHT >= 64;

    // Byte count and elapsed time are not synced (a bridge frame per keypress), so
    // the master shows them and the slave shows the stop hint instead.
    const poly_sync_t* st    = get_local_state();
    const uint8_t      state = st->rec_state;
    const uint8_t      slot  = st->rec_slot;
    const bool         mine  = is_usb_host_side();

    char l0[24], l1[24], l2[24], l3[24];
    l0[0] = l1[0] = l2[0] = l3[0] = '\0';

    switch (state) {
        case POLY_REC_PICKING:
            snprintf(l0, sizeof(l0), "Pick a macro");
            snprintf(l1, sizeof(l1), "press M0-M%u", (unsigned)(POLY_MACRO_COUNT - 1u));
            snprintf(l2, sizeof(l2), "REC = cancel");
            break;
        case POLY_REC_RECORDING:
            // The whole line blinks: a blinking marker would shift the centred text.
            if ((timer_read32() / 500U) & 1U) snprintf(l0, sizeof(l0), "REC M%u", (unsigned)slot);
            if (mine) {
                snprintf(l1, sizeof(l1), "%u/%u B", (unsigned)poly_macro_rec_bytes(),
                         (unsigned)POLY_MACRO_REC_BYTES);
                const uint32_t s = poly_macro_rec_elapsed_ms() / 1000U;
                snprintf(l2, sizeof(l2), "%lu:%02lu", (unsigned long)(s / 60U),
                         (unsigned long)(s % 60U));
                snprintf(l3, sizeof(l3), "REC = stop");
            } else {
                snprintf(l1, sizeof(l1), "REC = stop");
            }
            break;
        case POLY_REC_SAVING:
            snprintf(l0, sizeof(l0), "Saving M%u", (unsigned)slot);
            break;
        case POLY_REC_SAVED:
            snprintf(l0, sizeof(l0), "Saved M%u", (unsigned)slot);
            if (mine) snprintf(l1, sizeof(l1), "%u B", (unsigned)poly_macro_rec_bytes());
            break;
        default:
            return;   // IDLE: oled_task_user() never gets here, but never draw a blank frame
    }

    oled_on();
    kdisp_set_buffer(0);   // clear the scratch to black

    // 32 px: two lines; elapsed time and stop hint are split72-only.
    const char*   lines[4] = { l0, l1, l2, l3 };
    const uint8_t count    = tall ? 4u : 2u;
    for (uint8_t i = 0; i < count; ++i) {
        if (lines[i][0] == '\0') continue;   // the blink's dark phase, or an unused line
        uint32_t txt[24];
        ascii_to_u32_string(txt, sizeof(txt), lines[i]);
        oled_draw_band_line(fonts, i, count, txt);
    }
    // ⚠️ No oled_clear(): the diff keeps the blink to one block per second.

    oled_present_now();
}

// Shared by both variants' status_oled.c.
const uint8_t usb_status_bitmap[] PROGMEM = {
    0x00, 0x80, 0x01, 0xc0, 0x01, 0xc0, 0x03, 0xe0, 0x03, 0xe0, 0x00, 0x80, 0x00, 0xb8, 0x04, 0xb8,
    0x0e, 0xb8, 0x0e, 0x90, 0x04, 0xe0, 0x03, 0x80, 0x00, 0x80, 0x01, 0xc0, 0x03, 0x60, 0x01, 0xc0,
};
const uint8_t link_status_bitmap[] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x00, 0x1c, 0x7f, 0xfe, 0x7f, 0xfe, 0x00, 0x00,
    0x00, 0x00, 0x7f, 0xfe, 0x7f, 0xfe, 0x38, 0x00, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

// Typing-speed dial (11x6), shared by both variants.
const uint8_t wpm_gauge_bitmap[] PROGMEM = {
    0x1f, 0x00,
    0x71, 0xc0,
    0x43, 0x40,
    0xc2, 0x60,
    0x86, 0x20,
    0x8e, 0x20,
};

// First-run tutorial text: two lines, resident-font ASCII (the font pack may not be
// flashed yet); the emoji tour's trailing emoji is skipped without the pack.
// ⚠️ Brightness is raised here for the tutorial and restored after:
// sync_and_refresh_displays() is skipped while the tutorial owns the displays.
static bool s_tut_oled_raised = false;

// Pixels between a tutorial line and its trailing icon.
#define TUT_ICON_GAP 3
// A framed keycap legend (tutorial_line_key): a rounded square around one baked glyph
// (ICON_INTL_PICKER_SMALL, 36x23), 44x44 at most, capped at the band minus one row
// each way. Gap after the word, inset in the 1 px frame, corner radius.
#define TUT_KEY_GAP 5
#define TUT_KEY_PAD 3
#define TUT_KEY_R   5

// Pixels between the press-and-hold icon and the words after it.
#define TUT_HOLD_GAP 4

void oled_tutorial_screen(void) {
    const GFXfont*  small   = &NotoSans_Regular_Small_15px7b;
    const GFXfont*  fonts[] = {small};
    const uint32_t* l0      = tutorial_line(0);
    const uint32_t* l1      = tutorial_line(1);

    oled_on();   // Eden left the panel off; the tutorial is the first thing to speak
    kdisp_set_buffer(0);

    // A confirmation letter owns the panel (tutorial_draw_big_letter: the largest
    // flashed latin face).
    if (tutorial_draw_big_letter(0, OLED_DISPLAY_WIDTH, OLED_DISPLAY_HEIGHT)) {
        oled_present_now();
        return;
    }

    // ⚠️ A trailing icon gets its own font array (g_all_fonts, so pack emoji work):
    // in one array with the status face it would be baseline-shifted 20 px.
    const GFXfont* const* icon_fonts  = g_all_fonts;
    const uint8_t         icon_nfonts = g_all_font_count;

    const uint32_t* lines[2] = {l0, l1};
    const uint8_t   count    = (uint8_t)((l0 ? 1 : 0) + (l1 ? 1 : 0));
    if (count > 0) {
        // Even bands, like the FW-2 prompt.
        const int8_t band = (int8_t)(OLED_DISPLAY_HEIGHT / count);
        uint8_t      slot = 0;
        for (uint8_t i = 0; i < 2; ++i) {
            if (lines[i] == NULL) continue;
            int8_t x0 = 0, x1 = 0, y0 = 0, y1 = 0;
            kdisp_gfx_text_bbox(fonts, 1, lines[i], &x0, &x1, &y0, &y1);
            int8_t w = (int8_t)(x1 - x0 + 1);

            // An icon or framed legend is centred as one unit with the words.
            const uint32_t* key = tutorial_line_key(i);
            int8_t          kx0 = 0, kx1 = 0, ky0 = 0, ky1 = 0;
            int8_t          key_side = 0;
            if (key) {
                kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, key, &kx0, &kx1, &ky0, &ky1);
                const int8_t need_w = (int8_t)(kx1 - kx0 + 1 + 2 * TUT_KEY_PAD + 2);
                const int8_t need_h = (int8_t)(ky1 - ky0 + 1 + 2 * TUT_KEY_PAD + 2);
                key_side = need_w > need_h ? need_w : need_h;
                if (key_side > band - 2) key_side = (int8_t)(band - 2);
                w = (int8_t)(w + TUT_KEY_GAP + key_side);
            }

            // The press-and-hold icon LEADS the line, one unit with the words.
            const uint32_t hold    = tutorial_line_lead_icon(i);
            const uint32_t hold_s[2] = {hold, 0};
            int8_t         hx0 = 0, hx1 = 0, hy0 = 0, hy1 = 0;
            int8_t         hold_w = 0;
            if (hold) {
                kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, hold_s, &hx0, &hx1, &hy0, &hy1);
                hold_w = (int8_t)(hx1 - hx0 + 1 + TUT_HOLD_GAP);
                w      = (int8_t)(w + hold_w);
            }

            uint32_t        cp        = tutorial_line_icon(i);
            // A pack emoji not flashed yet: draw nothing, reserve no space.
            if (cp && kdisp_gfx_glyph_font(icon_fonts, icon_nfonts, cp, NULL) == NULL) cp = 0;
            const uint32_t  icon[2]   = {cp, 0};
            int8_t          ix0 = 0, ix1 = 0, iy0 = 0, iy1 = 0;
            int8_t          icon_w    = 0;
            // A pack emoji at half size (a resident icon full size). The half mode is
            // per glyph: decimating keeps ⚽'s panels apart; 2x2-OR for the rest.
            const bool      icon_half = cp != 0u && cp < 0x100000u;
            if (cp) {
                kdisp_gfx_text_bbox(icon_fonts, icon_nfonts, icon, &ix0, &ix1, &iy0, &iy1);
                const int8_t iw = (int8_t)(ix1 - ix0 + 1);
                icon_w = (int8_t)((icon_half ? (iw + 1) / 2 : iw) + TUT_ICON_GAP);
                w      = (int8_t)(w + icon_w);
            }

            int16_t start = (int16_t)((OLED_DISPLAY_WIDTH - w) / 2);
            if (start < 0) start = 0;
            if (hold) {
                // Centred on the text's band from its own box, like the trailing icon.
                const int8_t hbase = (int8_t)(band * slot + band / 2 - (hy0 + hy1) / 2);
                kdisp_write_gfx_text(g_all_fonts, g_all_font_count, (int8_t)(start - hx0), hbase, hold_s);
            }
            // x is the TEXT's origin; everything after the words is placed from it.
            const int16_t x    = (int16_t)(start + hold_w - x0);
            const int8_t  base = (int8_t)(band * slot + band / 2 - (y0 + y1) / 2);
            kdisp_write_gfx_text(fonts, 1, (int8_t)x, base, lines[i]);
            if (cp && icon_half) {
                // The helper takes the literal top-left: centre that box on the band.
                const int8_t ih = (int8_t)((iy1 - iy0 + 2) / 2);
                const int8_t hx = (int8_t)(x + x0 + (x1 - x0 + 1) + TUT_ICON_GAP);
                const int8_t hy = (int8_t)(band * slot + (band - ih) / 2);
                if (cp == 0x26BDu) {
                    kdisp_draw_glyph_thin_at(icon_fonts, icon_nfonts, hx, hy, cp);
                } else {
                    kdisp_draw_glyph_half_at(icon_fonts, icon_nfonts, hx, hy, cp);
                }
            } else if (cp) {
                // Centred on the band from the icon's bbox, not the text baseline.
                const int8_t ibase = (int8_t)(band * slot + band / 2 - (iy0 + iy1) / 2);
                kdisp_write_gfx_text(icon_fonts, icon_nfonts,
                                     (int8_t)(x + x0 + (x1 - x0 + 1) + TUT_ICON_GAP - ix0),
                                     ibase, icon);
            }
            if (key) {
                // A 1 px rounded frame centred on the band, the glyph centred in it.
                const int8_t fx = (int8_t)(x + x0 + (x1 - x0 + 1) + TUT_KEY_GAP);
                const int8_t fy = (int8_t)(band * slot + (band - key_side) / 2);
                kdisp_draw_round_rect(fx, fy, key_side, key_side, TUT_KEY_R);
                kdisp_write_gfx_text(g_all_fonts, g_all_font_count,
                                     (int8_t)(fx + (key_side - (kx1 - kx0 + 1)) / 2 - kx0),
                                     (int8_t)(fy + (key_side - (ky1 - ky0 + 1)) / 2 - ky0), key);
            }
            slot++;
        }
    }
    oled_present_now();   // one synchronous pass — a line must not dribble in
}

// Draw `text` horizontally centred on the panel, baseline at `y`.
static void oled_draw_text_centred(const GFXfont *const *font, int8_t y, const uint32_t *text) {
    int8_t lo = 0, hi = 0;
    kdisp_gfx_text_bounds(font, 1, text, &lo, &hi);
    int16_t x = (int16_t)((OLED_DISPLAY_WIDTH - (hi - lo + 1)) / 2 - lo);
    if (x < 0) x = 0;
    kdisp_write_gfx_text(font, 1, (int8_t)x, y, text);
}

// The demo screen, both halves: what the board does and how to exit.
static void oled_demo_screen(void) {
    const bool     tall    = OLED_DISPLAY_HEIGHT >= 64;
    const GFXfont *title[] = { tall ? &NotoSans_Regular_Mid_19px7b : &NotoSans_Regular_Small_15px7b };
    const GFXfont *small[] = { &NotoSans_Regular_Small_15px7b };
    kdisp_set_buffer(0);
    oled_draw_text_centred(title, tall ? 26 : 14, demo_sync_sends_keys() ? U"Key demo" : U"Demo mode");
    oled_draw_text_centred(small, tall ? 52 : 30, U"Hold Esc to exit");
    oled_present_now();
}

// The host tutorial's two lines (cmd 49, features/anim/host_tutorial.h), both halves.
// ASCII 0x20..0x7E; the host measures the width, a wider line is cut at the right.
static void oled_host_tutorial_screen(void) {
    const bool     tall    = OLED_DISPLAY_HEIGHT >= 64;
    const GFXfont *small[] = { &NotoSans_Regular_Small_15px7b };
    uint32_t        text[HOST_TUT_TEXT_BYTES + 1];
    host_tut_text_t t;   // a copy: the slave's split thread may rewrite the live one
    // After a resume the panel is off, and unchanged text dirties nothing.
    oled_on();
    kdisp_set_buffer(0);
    if (!host_tutorial_copy_text(&t)) memset(&t, 0, sizeof t);
    const bool two = t.len[0] > 0u && t.len[1] > 0u;
    for (uint8_t i = 0; i < 2u; ++i) {
        const char   *src = host_tut_text_line(&t, i);
        const uint8_t n   = t.len[i];
        if (n == 0u) continue;
        for (uint8_t k = 0; k < n; ++k) text[k] = (uint8_t)src[k];
        text[n] = 0u;
        // Two lines sit like the demo screen's two; one line sits in the middle.
        const int8_t y = two ? (int8_t)(i == 0u ? (tall ? 26 : 14) : (tall ? 52 : 30))
                             : (int8_t)(tall ? 38 : 22);
        oled_draw_text_centred(small, y, text);
    }
    oled_present_now();
}

// The demo hint for the first 4 s of every 12 s (per-half clock).
static bool oled_demo_hint_phase(void) {
    return (timer_read32() % 12000u) < 4000u;
}

bool oled_task_user(void) {
#if defined(KEYBOARD_polykybd_split72)
    // The idle branch re-claims the panel; any other screen leaves it released.
    status_idle_release();
#endif
    // Tutorial brightness, on edges only. Eden's welcome tail counts as the lesson.
    const bool tut_owns_panel = tutorial_active() || startup_anim_welcome();
    if (tut_owns_panel != s_tut_oled_raised) {
        s_tut_oled_raised = tut_owns_panel;
        // ⚠️ Restore the live level (as status_oled_level() in poly_keymap.c), not
        // OLED_BRIGHTNESS. During the tutorial: POLY_INTRO_STATUS_BRIGHT (startup_anim.h).
        oled_set_brightness(s_tut_oled_raised
                                ? POLY_INTRO_STATUS_BRIGHT
                                : poly_status_brightness(get_local_state()->contrast));
    }

    // A firmware episode owns the panel; one selector (poly_fw_screen()) picks the
    // screen, so nothing falls through between phases. Redrawing each tick is free.
    const poly_fw_screen_t fw = poly_fw_screen();
    if (fw != POLY_FW_SCREEN_NONE) {
        oled_scroll_off();
        switch (fw) {
            // The unsigned-image question outranks everything.
            case POLY_FW_SCREEN_CONFIRM: oled_fw_confirm_screen(); break;
            case POLY_FW_SCREEN_UPDATE:  oled_fw_update_screen();  break;
            case POLY_FW_SCREEN_APPLY:   oled_fw_apply_screen();   break;
            case POLY_FW_SCREEN_RESTART: oled_fw_restart_screen(); break;
            case POLY_FW_SCREEN_FAILED:  oled_fw_failed_screen();  break;
            default: break;
        }
    } else if (poly_fw_hold_active()) {
        // Between two phases: draw nothing, the last screen stays in GDDRAM (a
        // redraw would read idle state and show 0%).
        return false;
    } else if (startup_anim_active() && !startup_anim_is_loop()) {
        // The one-shot Eden intro: status panels dark. Below the firmware screens,
        // above everything else. Except the welcome tail (startup_anim_welcome()),
        // drawn by the lesson's screen.
        oled_scroll_off();
        if (startup_anim_welcome() && (get_local_state()->flags & STATUS_DISP_ON) != 0) {
            oled_tutorial_screen();
            return false;
        }
        oled_off();
        return false;
    } else if (tutorial_active()) {
        // Below the firmware screens, above the rest. ⚠️ `active`, not `exclusive`: the
        // panels carry the tutorial text in both modes.
        oled_scroll_off();
        // ⚠️ Obey STATUS_DISP_ON: a redraw switches the panel back on, and the slave's
        // main loop runs during a host suspend.
        if ((get_local_state()->flags & STATUS_DISP_ON) == 0) {
            oled_off();
            return false;
        }
        oled_tutorial_screen();
    } else if (host_tutorial_text_active()) {
        // Host tutorial (cmd 49): below firmware, Eden and the lesson; above the game,
        // the recorder and the status screen. Obeys STATUS_DISP_ON too.
        oled_scroll_off();
        if ((get_local_state()->flags & STATUS_DISP_ON) == 0) {
            oled_off();
            return false;
        }
        oled_host_tutorial_screen();
#ifdef POLYKYBD_DOOM
    } else if (doom_mode_active() || get_local_state()->doom_ctl) {
        // Game mode: in a level the master shows the doomguy face (redrawn on change),
        // otherwise the DOOM logo with hardware scroll during the attract.
        int face = doom_status_face_render((uint8_t *)get_scratch_buffer());
        if (face == 2) {
            oled_scroll_off();
            oled_write_raw((char *)get_scratch_buffer(), get_scratch_buffer_size());
        } else if (face == 0) {
            oled_write_raw((const char *)DOOM_LOGO_OLED, sizeof(DOOM_LOGO_OLED));
            if (doom_status_scroll()) {
                oled_scroll_left();
            } else {
                oled_scroll_off();
            }
        }
        // face == 1: the panel already shows the current face — leave it be.
#endif
    } else if (get_local_state()->rec_state != POLY_REC_IDLE) {
        // Above the idle branch, so idle never replaces the only recording indicator
        // (also for the SAVING / SAVED tail).
        oled_scroll_off();
        oled_macro_rec_screen();
    } else if (power_diag_oled()) {
        // Power diagnostic build: its counters replace the idle, demo and status
        // screens, below the firmware screens and the macro recorder
        // (dev/diag/power_diag.h).
        oled_scroll_off();
    } else if ((get_local_state()->flags & DISP_IDLE) != 0) {
#if defined(KEYBOARD_polykybd_split72)
        // Obey STATUS_DISP_ON, like the tutorial branch.
        if ((get_local_state()->flags & STATUS_DISP_ON) == 0) {
            oled_off();
            return false;
        }
        oled_scroll_off();
        status_idle_screen();
#else
        // split42 has no idle artwork: a blank panel.
        oled_scroll_off();
        kdisp_set_buffer(0);
        oled_write_raw((char *)get_scratch_buffer(), OLED_MATRIX_SIZE);
#endif
    } else if (demo_sync_active() && oled_demo_hint_phase()) {
        // Below the idle branch: during the demo's idle segment the idle screen is the show.
        oled_scroll_off();
        oled_demo_screen();
    } else if (get_local_state()->settings_more != 0) {
        // Settings -> "More". Below the idle branch.
        oled_scroll_off();
        oled_telemetry_screen();
    } else {
        oled_scroll_off();
        oled_status_screen();
    }
    return false;
}
