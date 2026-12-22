// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// QMK platform shim for the rp2040-doom engine. Replaces upstream's
// src/pico/{i_system,i_timer,i_picosound}.c backends with implementations
// over the PolyKybd firmware.
#include "doomtype.h"
#include "i_system.h"
#include "i_timer.h"
#include "i_sound.h"
#include "i_video.h"
#include "v_video.h"
#include "d_event.h"
#include "v_patch.h"          // vpatch_* accessors, vpatchlist_t
#include "whddata.h"          // VPATCH_* handle enum (VPATCH_M_THERMM)
#include "doom/r_data.h"      // resolve_vpatch_handle
#include "w_wad.h"
#include "m_misc.h"
#include "deh_str.h"
#include "f_wipe.h"
#include "piconet.h"
#include "picoflash.h"

#include "doomdef.h"          // SCREENWIDTH
#include "doom/doomstat.h"    // players/gamestate/consoleplayer (HUD stats)
#include "doom/d_items.h"     // weaponinfo (ready-weapon ammo type)
#include "picodoom.h"         // pd_init()
#include "z_zone.h"           // zone allocator (core1 malloc redirection)

#include "doom_mode.h"
#include "doom_arena.h"

#include "hardware/timer.h"   // time_us_64 (QMK's vendored pico-sdk, IRQ-free read)
#include "pico/platform.h"    // panic()
#include "pico/sem.h"

#include <stdarg.h>
#include <stdio.h>

#ifdef POLYKYBD_DOOM

// ---------------------------------------------------------------------------
// core1-safe console relay. core1 must NEVER enter QMK's console path:
// sendchar blocks in obqWriteTimeout(), which suspends a ChibiOS thread, and
// core1 has no ChibiOS context, so the first blocking write hangs the core.
// All printf output goes through `-Wl,--wrap=putchar_`: core0 passes
// through, core1 pushes into a lock-free SPSC ring that doom_tick drains.
// ---------------------------------------------------------------------------

extern void __real_putchar_(char c);

#define C1LOG_LEN 1024u
static volatile uint8_t  c1log[C1LOG_LEN];
static volatile uint16_t c1log_w, c1log_r;

void __wrap_putchar_(char c) {
    if (get_core_num() == 0) {
        __real_putchar_(c);
        return;
    }
    uint16_t w = c1log_w;
    if ((uint16_t)(w - c1log_r) >= C1LOG_LEN) {
        return; // ring full — drop rather than ever block core1
    }
    c1log[w % C1LOG_LEN] = (uint8_t)c;
    __asm volatile("dmb" ::: "memory");
    c1log_w = (uint16_t)(w + 1);
}

void doom_shim_drain_core1_log(void) {
    uint16_t r = c1log_r;
    // bounded per pass so a chatty engine can't stall housekeeping
    for (int n = 0; n < 256 && r != c1log_w; ++n) {
        __real_putchar_((char)c1log[r % C1LOG_LEN]);
        ++r;
    }
    c1log_r = r;
}

// Boot progress, read by doom_tick's heartbeat: 1 = zone handed over,
// 2 = I_InitGraphics entered, 3 = pd_init done, 4 = first tic input pump ran.
volatile uint8_t doom_shim_progress;

// I_Error ends here (i_system.h NO_IERROR macro, POLYKYBD_QMK branch) instead
// of upstream's __breakpoint(): a bkpt without a debugger halts the core with
// no trace. From core1 the message goes through the relay ring to the console;
// then the core parks (the ESC-hold exit resets core1).
void doom_shim_error(const char *fmt, ...) {
    printf("doom: I_Error: ");
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    for (;;) {
        __asm volatile("wfe");
    }
}

// ---------------------------------------------------------------------------
// core1 allocator redirection (--wrap=malloc/calloc/free/realloc/strdup).
// Upstream's device build also routes malloc into the zone; newlib's
// lock/sbrk path is unsafe on core1. No call site is live in the current
// image, but a config flag could bring one back. Core-aware: the engine runs
// only on core1, so core0 keeps the real newlib heap. Z_MallocNoUser never
// returns NULL.
// ---------------------------------------------------------------------------

extern void *__real_malloc(size_t size);
extern void *__real_calloc(size_t count, size_t size);
extern void  __real_free(void *mem);
extern void *__real_realloc(void *mem, size_t size);
extern char *__real_strdup(const char *s);

void *__wrap_malloc(size_t size) {
    if (get_core_num() == 0) {
        return __real_malloc(size);
    }
    return Z_MallocNoUser((int)size, PU_STATIC);
}

void *__wrap_calloc(size_t count, size_t size) {
    if (get_core_num() == 0) {
        return __real_calloc(count, size);
    }
    void *p = Z_MallocNoUser((int)(count * size), PU_STATIC);
    memset(p, 0, count * size);
    return p;
}

void __wrap_free(void *mem) {
    if (get_core_num() == 0) {
        __real_free(mem);
        return;
    }
    if (mem != NULL) {
        Z_Free(mem);
    }
}

void *__wrap_realloc(void *mem, size_t size) {
    if (get_core_num() == 0) {
        return __real_realloc(mem, size);
    }
    if (mem == NULL) {
        return Z_MallocNoUser((int)size, PU_STATIC);
    }
    // No Z_Realloc; no engine device path should get here. Fail loudly.
    panic("doom: realloc on core1");
}

char *__wrap_strdup(const char *s) {
    if (get_core_num() == 0) {
        return __real_strdup(s);
    }
    size_t n = strlen(s) + 1;
    char  *p = Z_MallocNoUser((int)n, PU_STATIC);
    memcpy(p, s, n);
    return p;
}

// Frame handoff between the renderer and the core0 blit loop (upstream: its
// scanvideo i_video.c). 0 permits until I_InitGraphics, so the core0 probe is
// safe from boot.
semaphore_t render_frame_ready, display_frame_freed;

// The display side owns the screen-melt pacing: under DOOM_TINY, D_RunFrame
// loops D_Display() while wipestate, and the wipe ends only when `wipe_min`
// reaches 200, which upstream's scanout advances once per displayed frame.
// Without this the renderer loops wipe frames forever and gametic freezes.
// Port of upstream's per-frame column advance (i_video.c new_frame init,
// including the every-other-frame `regular` toggle). core0 only; the renderer
// writes wipe_yoffsets_raw before releasing the first WIPE frame.
static void advance_wipe_columns(void) {
    if (!wipe_yoffsets_raw || !wipe_yoffsets) {
        return;
    }
    static bool regular;
    regular = !regular;
    int new_wipe_min = 200;
    for (int i = 0; i < SCREENWIDTH; i++) {
        int v;
        if (wipe_yoffsets_raw[i] < 0) {
            if (regular) {
                wipe_yoffsets_raw[i]++;
            }
            v = 0;
        } else {
            int dy = (wipe_yoffsets_raw[i] < 16) ? (1 + wipe_yoffsets_raw[i] + regular) / 2 : 4;
            if (wipe_yoffsets_raw[i] + dy > 200) {
                v = 200;
            } else {
                wipe_yoffsets_raw[i] += dy;
                v = wipe_yoffsets_raw[i];
            }
        }
        wipe_yoffsets[i] = v;
        if (v < new_wipe_min) {
            new_wipe_min = v;
        }
    }
    wipe_min = (uint8_t)new_wipe_min;
}

// Latched per consumed frame (the renderer flips next_* while we display).
static uint8_t shim_disp_video_type;
static uint8_t shim_disp_overlay_index;

bool doom_shim_take_frame(void) {
    if (!sem_available(&render_frame_ready)) {
        return false;
    }
    sem_acquire_blocking(&render_frame_ready);
    shim_disp_video_type    = next_video_type;
    shim_disp_overlay_index = next_overlay_index;
    if (shim_disp_video_type == VIDEO_TYPE_WIPE && wipe_min <= 200) {
        advance_wipe_columns();
    }
    return true;
}

void doom_shim_release_frame(void) {
    sem_release(&display_frame_freed);
}

// ---------------------------------------------------------------------------
// vpatch overlay compose (menus, HUD text, status bar). Upstream draws these
// per scanline at scanout after palette conversion (pico/i_video.c
// draw_vpatch). Here it runs at 8bpp: pixels stay PLAYPAL indices and the
// blit's dither converts. The blit calls doom_shim_compose_begin() once per
// frame, then doom_shim_compose_line() for each scanline in ASCENDING order:
// the data offsets (vpatch_doff) are sequential.
// ---------------------------------------------------------------------------

static bool    compose_overlays_active;
static uint8_t shared_pal8[NUM_SHARED_PALETTES][16];

// True while this half is a drone showing the automap; the compose then
// blacks out the status-bar band.
static bool doom_mirror_drone_map_active(void);

extern uint8_t *frame_buffer_0;   // defined below (video-backend globals)

// 8bpp port of upstream draw_vpatch: `palette[pal[v]]` (RGB565) becomes
// `pal[v]` (PLAYPAL index). The stbar XIP-DMA cache case is dropped.
// Returns the data offset after this row.
static unsigned draw_vpatch8(uint8_t *dest, const patch_t *patch, const vpatchlist_t *vp, unsigned off) {
    int repeat = vp->entry.repeat;
    dest += vp->entry.x;
    int w = vpatch_width(patch);
    const uint8_t *data0 = vpatch_data(patch);
    const uint8_t *data = data0 + off;
    if (!vpatch_has_shared_palette(patch)) {
        const uint8_t *pal = vpatch_palette(patch);
        switch (vpatch_type(patch)) {
            case vp4_runs: {
                uint8_t *p = dest;
                uint8_t *pend = dest + w;
                uint8_t gap;
                while (0xff != (gap = *data++)) {
                    p += gap;
                    int len = *data++;
                    for (int i = 1; i < len; i += 2) {
                        unsigned v = *data++;
                        *p++ = pal[v & 0xf];
                        *p++ = pal[v >> 4];
                    }
                    if (len & 1) {
                        *p++ = pal[(*data++) & 0xf];
                    }
                    if (p == pend) break;
                }
                break;
            }
            case vp4_alpha: {
                uint8_t *p = dest;
                for (int i = 0; i < w / 2; i++) {
                    unsigned v = *data++;
                    if (v & 0xf) p[0] = pal[v & 0xf];
                    if (v >> 4) p[1] = pal[v >> 4];
                    p += 2;
                }
                if (w & 1) {
                    unsigned v = *data++;
                    if (v & 0xf) p[0] = pal[v & 0xf];
                }
                break;
            }
            case vp4_solid: {
                uint8_t *p = dest;
                for (int i = 0; i < w / 2; i++) {
                    unsigned v = *data++;
                    p[0] = pal[v & 0xf];
                    p[1] = pal[v >> 4];
                    p += 2;
                }
                if (w & 1) {
                    unsigned v = *data++;
                    p[0] = pal[v & 0xf];
                }
                break;
            }
            case vp6_runs: {
                uint8_t *p = dest;
                uint8_t *pend = dest + w;
                uint8_t gap;
                while (0xff != (gap = *data++)) {
                    p += gap;
                    int len = *data++;
                    for (int i = 3; i < len; i += 4) {
                        unsigned v = *data++;
                        v |= (*data++) << 8;
                        v |= (*data++) << 16;
                        *p++ = pal[v & 0x3f];
                        *p++ = pal[(v >> 6) & 0x3f];
                        *p++ = pal[(v >> 12) & 0x3f];
                        *p++ = pal[(v >> 18) & 0x3f];
                    }
                    len &= 3;
                    if (len--) {
                        unsigned v = *data++;
                        *p++ = pal[v & 0x3f];
                        if (len--) {
                            v >>= 6;
                            v |= (*data++) << 2;
                            *p++ = pal[v & 0x3f];
                            if (len--) {
                                v >>= 6;
                                v |= (*data++) << 4;
                                *p++ = pal[v & 0x3f];
                            }
                        }
                    }
                    if (p == pend) break;
                }
                break;
            }
            case vp8_runs: {
                uint8_t *p = dest;
                uint8_t *pend = dest + w;
                uint8_t gap;
                while (0xff != (gap = *data++)) {
                    p += gap;
                    int len = *data++;
                    for (int i = 0; i < len; i++) {
                        *p++ = pal[*data++];
                    }
                    if (p == pend) break;
                }
                break;
            }
            case vp_border: {
                dest[0] = *data++;
                uint8_t col = *data++;
                for (int i = 1; i < w - 1; i++) dest[i] = col;
                dest[w - 1] = *data++;
                break;
            }
            default:
                break;
        }
    } else {
        unsigned sp = vpatch_shared_palette(patch);
        const uint8_t *pal = shared_pal8[sp];
        switch (vpatch_type(patch)) {
            case vp4_solid: {
                uint8_t *p = dest;
                for (int i = 0; i < w / 2; i++) {
                    unsigned v = *data++;
                    p[0] = pal[v & 0xf];
                    p[1] = pal[v >> 4];
                    p += 2;
                }
                if (w & 1) {
                    unsigned v = *data++;
                    dest[w - 1] = pal[v & 0xf];
                }
                break;
            }
            case vp4_alpha: {
                uint8_t *p = dest;
                for (int i = 0; i < w / 2; i++) {
                    unsigned v = *data++;
                    if (v & 0xf) p[0] = pal[v & 0xf];
                    if (v >> 4) p[1] = pal[v >> 4];
                    p += 2;
                }
                if (w & 1) {
                    unsigned v = *data++;
                    if (v & 0xf) p[0] = pal[v & 0xf];
                }
                break;
            }
            default:
                break;
        }
    }
    if (repeat) {
        int rw = w;
        if (vp->entry.patch_handle == VPATCH_HANDLE(VPATCH_M_THERMM)) rw--; // upstream "hackity hack"
        for (int i = 0; i < repeat * rw; i++) {
            dest[rw + i] = dest[i];
        }
    }
    return (unsigned)(data - data0);
}

// Shared palettes as PLAYPAL indices. Also called by the standalone vpatch
// decoders, which can run before the first compose; a zeroed table renders
// shared-palette glyphs blank.
static void shim_fill_shared_pal8(void) {
    for (int i = 0; i < NUM_SHARED_PALETTES; i++) {
        const patch_t *patch = resolve_vpatch_handle(vpatch_for_shared_palette[i]);
        const uint8_t *pal   = vpatch_palette(patch);
        for (int j = 0; j < 16; j++) {
            shared_pal8[i][j] = pal[j];
        }
    }
}

void doom_shim_compose_begin(void) {
    compose_overlays_active =
        vpatchlists && shim_disp_video_type >= FIRST_VIDEO_TYPE_WITH_OVERLAYS;
    if (!compose_overlays_active) {
        return;
    }
    // Per-frame init (new_frame_init_overlays_palette_and_wipe): bucket entries
    // by start row, clear the active list (index 0 = head) and the offsets.
    memset(vpatchlists->vpatch_next, 0, sizeof(vpatchlists->vpatch_next));
    memset(vpatchlists->vpatch_starters, 0, sizeof(vpatchlists->vpatch_starters));
    memset(vpatchlists->vpatch_doff, 0, sizeof(vpatchlists->vpatch_doff));
    vpatchlist_t *overlays = vpatchlists->overlays[shim_disp_overlay_index];
    for (int i = overlays->header.size - 1; i > 0; i--) {
        vpatchlists->vpatch_next[i] = vpatchlists->vpatch_starters[overlays[i].entry.y];
        vpatchlists->vpatch_starters[overlays[i].entry.y] = (uint8_t)i;
    }
    // Shared palettes as PLAYPAL indices (upstream builds RGB565 here).
    shim_fill_shared_pal8();
}

void doom_shim_compose_line(uint8_t *line, unsigned y) {
    // Source select as in scanline_func_*: rows below MAIN_VIEWHEIGHT come from
    // the other frame buffer at (y - 32). With one shared buffer that holds the
    // full-screen page's bottom rows for SINGLE; for DOUBLE the status bar
    // overdraws them, so feed black.
    if (y >= MAIN_VIEWHEIGHT && shim_disp_video_type == VIDEO_TYPE_DOUBLE) {
        memset(line, 0, SCREENWIDTH);
        // Drone automap: leave the band BLACK. The automap covers only the 168
        // view rows; the tiny status bar under it looked like an uncleared key row.
        if (doom_mirror_drone_map_active()) {
            return;
        }
    } else {
        unsigned sy = y < MAIN_VIEWHEIGHT ? y : y - 32;
        memcpy(line, frame_buffer_0 + sy * SCREENWIDTH, SCREENWIDTH);
    }
    if (!compose_overlays_active || y >= 200) {
        return;
    }
    // Activate entries starting on this row (sorted insert), draw every active
    // patch, retire finished ones. Port of pico/i_video.c's scanout loop.
    int prev = 0;
    for (int vp = vpatchlists->vpatch_starters[y]; vp;) {
        int next = vpatchlists->vpatch_next[vp];
        while (vpatchlists->vpatch_next[prev] && vpatchlists->vpatch_next[prev] < vp) {
            prev = vpatchlists->vpatch_next[prev];
        }
        vpatchlists->vpatch_next[vp] = vpatchlists->vpatch_next[prev];
        vpatchlists->vpatch_next[prev] = (uint8_t)vp;
        prev = vp;
        vp = next;
    }
    vpatchlist_t *overlays = vpatchlists->overlays[shim_disp_overlay_index];
    prev = 0;
    for (int vp = vpatchlists->vpatch_next[prev]; vp; vp = vpatchlists->vpatch_next[prev]) {
        const patch_t *patch = resolve_vpatch_handle(overlays[vp].entry.patch_handle);
        int yoff = (int)y - overlays[vp].entry.y;
        if (yoff < vpatch_height(patch)) {
            vpatchlists->vpatch_doff[vp] =
                (uint16_t)draw_vpatch8(line, patch, &overlays[vp], vpatchlists->vpatch_doff[vp]);
            prev = vp;
        } else {
            vpatchlists->vpatch_next[prev] = vpatchlists->vpatch_next[vp];
        }
    }
}

// ---------------------------------------------------------------------------
// Status-bar artwork decode from the WHX vpatches: the doomguy face for the
// status OLED and the tall red numbers for the vitals keys. A zeroed
// vpatchlist_t entry turns draw_vpatch8 into a plain row-major decoder.
// ---------------------------------------------------------------------------

extern int ST_FaceIndex(void);   // st_stuff.c POLYKYBD_QMK getter

// Same 4x4 Bayer thresholds as doom_blit.c BAYER4.
static const uint8_t shim_bayer4[4][4] = {
    {  8, 136,  40, 168},
    {200,  72, 232, 104},
    { 56, 184,  24, 152},
    {248, 120, 216,  88},
};

#define SHIM_FACE_MAX_W 48u

// Live face index while a level runs on this half's engine, else -1. The
// caller redraws only on a change.
int doom_shim_face_index(void) {
    if (gamestate != GS_LEVEL || !doom_shim_progress) {
        return -1;
    }
    return ST_FaceIndex();
}

// Render the doomguy face, 2x and centered, into a 128x64 SSD1306 page buffer
// (1024 B, byte=(y/8)*128+x). False when no face is available.
bool doom_shim_face_oled(uint8_t *oled_buf, const uint8_t *luma256) {
    int idx = doom_shim_face_index();
    if (idx < 0) {
        return false;
    }
    const patch_t *p = resolve_vpatch_handle((vpatch_handle_large_t)(VPATCH_NAME(STFST00) + idx));
    if (!p) {
        return false;
    }
    const unsigned w = vpatch_width(p);
    const unsigned h = vpatch_height(p);
    if (!w || !h || w > SHIM_FACE_MAX_W || 2 * w > 128 || 2 * h > 64) {
        return false;
    }
    memset(oled_buf, 0, 128u * 64u / 8u);
    uint8_t       row[SHIM_FACE_MAX_W];
    vpatchlist_t  vp;
    memset(&vp, 0, sizeof(vp));

    // Pass 1: per-face auto-levels. Sprite luma is mostly 40..150, so an
    // ungained dither looks dim. The ~90th-percentile luma is the white point
    // (a plain max lets one highlight cap the gain).
    unsigned off = 0;
    uint16_t hist[16] = {0};
    uint32_t counted  = 0;
    for (unsigned sy = 0; sy < h; sy++) {
        memset(row, 0, w);
        off = draw_vpatch8(row, p, &vp, off);
        for (unsigned sx = 0; sx < w; sx++) {
            const uint8_t v = luma256[row[sx]];
            if (v > 8) {   // skip background/outline
                hist[v >> 4]++;
                counted++;
            }
        }
    }
    unsigned ref = 255;
    if (counted) {
        uint32_t cum = 0;
        for (int b = 15; b >= 0; b--) {
            cum += hist[b];
            if (cum * 10 >= counted) {   // top 10 % reached
                ref = (unsigned)(b * 16 + 15);
                break;
            }
        }
    }
    const unsigned gain = (ref > 32) ? (255u * 256u) / ref : 256u;   // 8.8 fixed

    // Pass 2 — decode again (cheap) and dither the gained luma at 2x.
    memset(&vp, 0, sizeof(vp));
    off = 0;
    const unsigned x0 = (128u - 2 * w) / 2;
    const unsigned y0 = (64u - 2 * h) / 2;
    for (unsigned sy = 0; sy < h; sy++) {
        memset(row, 0, w);
        off = draw_vpatch8(row, p, &vp, off);
        for (unsigned sx = 0; sx < w; sx++) {
            unsigned v = ((unsigned)luma256[row[sx]] * gain) >> 8;
            if (v > 255) {
                v = 255;
            }
            for (unsigned dy = 0; dy < 2; dy++) {
                const unsigned Y = y0 + 2 * sy + dy;
                for (unsigned dx = 0; dx < 2; dx++) {
                    const unsigned X = x0 + 2 * sx + dx;
                    if (v > shim_bayer4[Y & 3][X & 3]) {
                        oled_buf[(Y >> 3) * 128u + X] |= (uint8_t)(1u << (Y & 7));
                    }
                }
            }
        }
    }
    return true;
}

// Decode one tall status-bar glyph (0-9, DOOM_TALLNUM_MINUS) into out8bpp
// (row-major w*h PLAYPAL indices; NULL = size only). False when unavailable;
// the caller falls back to font digits.
bool doom_shim_tallnum_glyph(uint8_t glyph, uint8_t *out8bpp, uint8_t *w, uint8_t *h) {
    if (!doom_shim_progress) {
        return false;
    }
    vpatch_handle_large_t handle;
    if (glyph <= 9) {
        handle = (vpatch_handle_large_t)(VPATCH_NAME(STTNUM0) + glyph);
    } else if (glyph == DOOM_TALLNUM_MINUS) {
        handle = VPATCH_NAME(STTMINUS);
    } else {
        return false;
    }
    const patch_t *p = resolve_vpatch_handle(handle);
    if (!p) {
        return false;
    }
    const unsigned pw = vpatch_width(p);
    const unsigned ph = vpatch_height(p);
    if (!pw || !ph || pw > DOOM_TALLNUM_MAX_W || ph > DOOM_TALLNUM_MAX_H) {
        return false;
    }
    *w = (uint8_t)pw;
    *h = (uint8_t)ph;
    if (out8bpp) {
        shim_fill_shared_pal8(); // decodable before the first compose
        memset(out8bpp, 0, (size_t)pw * ph);
        vpatchlist_t vp;
        memset(&vp, 0, sizeof(vp));
        unsigned off = 0;
        for (unsigned y = 0; y < ph; y++) {
            off = draw_vpatch8(out8bpp + (size_t)y * pw, p, &vp, off);
        }
    }
    return true;
}

// Decode one STCFN glyph (the game's menu/message font) into out8bpp, same
// contract as above. Covers HU_FONTSTART 33 ('!') .. 95 ('_'), uppercase only;
// the caller folds case. The STCFN handles are contiguous in ASCII order (whddata.h).
bool doom_shim_hufont_glyph(uint8_t ch, uint8_t *out8bpp, uint8_t *w, uint8_t *h) {
    if (!doom_shim_progress || ch < 33 || ch > 95) {
        return false;
    }
    const patch_t *p = resolve_vpatch_handle((vpatch_handle_large_t)(VPATCH_NAME(STCFN033) + (ch - 33)));
    if (!p) {
        return false;
    }
    const unsigned pw = vpatch_width(p);
    const unsigned ph = vpatch_height(p);
    if (!pw || !ph || pw > DOOM_HUFONT_MAX_W || ph > DOOM_HUFONT_MAX_H) {
        return false;
    }
    *w = (uint8_t)pw;
    *h = (uint8_t)ph;
    if (out8bpp) {
        shim_fill_shared_pal8(); // STCFN uses a shared palette; see the helper
        memset(out8bpp, 0, (size_t)pw * ph);
        vpatchlist_t vp;
        memset(&vp, 0, sizeof(vp));
        unsigned off = 0;
        for (unsigned y = 0; y < ph; y++) {
            off = draw_vpatch8(out8bpp + (size_t)y * pw, p, &vp, off);
        }
    }
    return true;
}

// (bitcount8_table comes from p_maputl.c)

// ---------------------------------------------------------------------------
// system: zone memory + process control
// ---------------------------------------------------------------------------

byte *I_ZoneBase(int *size) {
    byte *zone = (byte *)doom_arena_zone(size);
    printf("doom: zone memory %p, %x bytes (borrowed overlay pool)\n", zone, *size);
    doom_shim_progress = 1;
    return zone;
}

// Menu "Quit Game" sets this flag (M_QuitDOOM); core0's doom_tick tears the
// session down like the ESC hold. The game core keeps RUNNING until core0
// resets it: parking it in a WFE loop first made the reset + RLE relaunch
// hang the keyboard. Reset in doom_shim_set_role.
static volatile uint8_t s_quit_req;

void doom_shim_request_quit(void) {
    s_quit_req = 1;
}

bool doom_shim_quit_requested(void) {
    return s_quit_req != 0;
}

void I_Quit(void) {
    // Unreachable (M_QuitDOOM signals core0 directly). Flag the quit and busy-spin
    // (NOT WFE, see above) until core0 resets this core.
    s_quit_req = 1;
    for (;;) {
        __asm volatile("nop");
    }
}

void I_Tactile(int on, int off, int total) {
    (void)on; (void)off; (void)total;
}

boolean I_GetMemoryValue(unsigned int offset, void *value, int size) {
    (void)offset; (void)value; (void)size;
    return false;   // no default.cfg memory hack values
}

void I_PrintBanner(const char *msg) {
    printf("%s\n", msg);
}

void I_PrintStartupBanner(const char *gamedescription) {
    printf("doom: %s\n", gamedescription);
}

void I_BindVariables(void) {}
void I_BindInputVariables(void) {}
void I_BindSoundVariables(void) {}
void I_BindVideoVariables(void) {}

void panic_unsupported(void) {
    panic("doom: unsupported");
}

// ---------------------------------------------------------------------------
// timer: 35 Hz tics over the free-running 1 MHz hardware timer
// ---------------------------------------------------------------------------

void I_InitTimer(void) {}

int I_GetTimeMS(void) {
    return (int)(time_us_64() / 1000);
}

int I_GetTime(void) {
    return (int)((time_us_64() * TICRATE) / 1000000);
}

void I_Sleep(int ms) {
    // Only reached from error/wait paths; the engine's own pacing is tic-based.
    uint64_t until = time_us_64() + (uint64_t)ms * 1000;
    while (time_us_64() < until) {}
}

// ---------------------------------------------------------------------------
// video backend globals + stubs
// ---------------------------------------------------------------------------

// (wipestate / pre_wipe_state are defined by pd_render.cpp)
boolean          screenvisible  = true;
isb_int8_t       usegamma       = 0;
pixel_t         *I_VideoBuffer  = NULL;

// The engine's view buffer: ONE arena-backed 320x168 frame (upstream double-
// buffers; see pd_render's FRAME_BUFFER macro).
uint8_t *frame_buffer_0;

// Video-backend state shared with pd_render (upstream: pico/i_video.c).
volatile uint8_t interp_in_use;
uint8_t         *wipe_yoffsets;      // position of start of y in each column
int16_t         *wipe_yoffsets_raw;
uint32_t        *wipe_linelookup;    // offset of each line from start of screenbuffer
uint8_t          next_video_type;
uint8_t          next_frame_index;
uint8_t          next_overlay_index;
volatile uint8_t wipe_min;
// Music restart handshake (upstream i_oplmusic.c; poked by pd_render).
uint8_t restart_song_state;

// Palette index (0 = normal; >0 = damage/pickup/rad flash); the blitter folds it into luma.
int doom_shim_palette = 0;

// Core0 peeks for doom_tick's stats line. Only movement matters: a frozen
// gametic and a frozen frame count point at different subsystems.
int doom_shim_gametic(void) {
    extern int gametic;   // d_loop.c
    return gametic;
}

// Player vitals for the keycap HUD (core0): plain reads of core1 ints; a torn
// read is stale for one frame. False outside a level.
bool doom_shim_hud_stats(int *health, int *armor, int *ammo) {
    if (gamestate != GS_LEVEL || !doom_shim_progress) {
        return false;
    }
    const player_t *p = &players[consoleplayer];
    *health = p->health;
    *armor  = p->armorpoints;
    ammotype_t at = weaponinfo[p->readyweapon].ammo;
    *ammo = (at == am_noammo) ? -1 : p->ammo[at];
    return true;
}

// Weapon slots for the slave weapon pad: owned_mask bit N-1 = slot N owned,
// ready_slot = slot in hand. Slot 1 = fist+chainsaw, slot 3 = shotgun(+super).
bool doom_shim_weapon_state(uint8_t *owned_mask, uint8_t *ready_slot) {
    if (gamestate != GS_LEVEL || !doom_shim_progress) {
        return false;
    }
    // Indexed by weapontype_t; NUMWEAPONS includes wp_supershotgun even in DOOM_ONLY.
    static const uint8_t weapon_slot[] = {
        1, // wp_fist
        2, // wp_pistol
        3, // wp_shotgun
        4, // wp_chaingun
        5, // wp_missile
        6, // wp_plasma
        7, // wp_bfg
        1, // wp_chainsaw
        3, // wp_supershotgun
    };
    _Static_assert(sizeof(weapon_slot) == NUMWEAPONS, "weapon_slot covers weapontype_t");
    const player_t *p = &players[consoleplayer];
    uint8_t mask = 0;
    for (int w = 0; w < NUMWEAPONS; w++) {
        if (p->weaponowned[w]) {
            mask |= (uint8_t)(1u << (weapon_slot[w] - 1));
        }
    }
    *owned_mask = mask;
    *ready_slot = (p->readyweapon < NUMWEAPONS) ? weapon_slot[p->readyweapon] : 0;
    return true;
}

unsigned doom_shim_video_type(void) {
    return next_video_type;
}

void I_InitGraphics(void) {
    // Upstream I_InitGraphics essentials: frame semaphores + pd_init(). Not
    // done here: the pd_core1_loop launch (the renderer deadlocks on its core1
    // semaphores if the game starts before it) and the scanout to doom_blit.
    doom_shim_progress = 2;
    frame_buffer_0 = doom_arena_at(DOOM_ARENA_FB_OFF);
    I_VideoBuffer  = frame_buffer_0;
    sem_init(&render_frame_ready, 0, 2);
    sem_init(&display_frame_freed, 1, 2);
    pd_init();
    doom_shim_progress = 3;
    screenvisible = true;
}

void I_GraphicsCheckCommandLine(void) {}
void I_CheckIsScreensaver(void) {}
void I_SetWindowTitle(const char *title) { (void)title; }
void I_StartFrame(void) {}

static void doom_mirror_poll_start(void); // slave START apply (mirror block below)

void I_StartTic(void) {
    // Drain the key events from doom_process_record (SPSC ring, doom_mode.c).
    doom_shim_progress = 4;
    doom_mirror_poll_start();
    uint8_t key;
    bool    pressed;
    while (doom_pop_key_event(&key, &pressed)) {
        event_t ev = {0};
        ev.type  = pressed ? ev_keydown : ev_keyup;
        ev.data1 = key;
        D_PostEvent(&ev);
    }
}

void I_UpdateNoBlit(void) {}

void I_SetPaletteNum(int num) {
    doom_shim_palette = num;
}

void I_Endoom(should_be_const byte *data) {
    (void)data;   // no exit text screen on a keyboard
}

void I_StartTextInput(void) {}
void I_StopTextInput(void) {}

// ---------------------------------------------------------------------------
// sound + music: silent backend (no speaker)
// ---------------------------------------------------------------------------

isb_int8_t snd_pitchshift = 0;

void I_InitSound(boolean use_sfx_prefix) { (void)use_sfx_prefix; }
void I_ShutdownSound(void) {}

int I_GetSfxLumpNum(should_be_const sfxinfo_t *sfxinfo) {
    // Real lookup: S_* caches lump numbers even if nothing plays them.
    char namebuf[9];
    if (sfxinfo->link != NULL) {
        sfxinfo = sfxinfo->link;
    }
    M_snprintf(namebuf, sizeof(namebuf), "ds%s", DEH_String(sfxinfo->name));
    return W_GetNumForName(namebuf);
}

// RGB-matrix sound substitute: S_StartSound calls this for every audible
// sound (only the master's counters are used). doom_rgb_task edge-detects the
// counters into poly_sync_t.doom_rgb: the player's weapon -> yellow, anything
// not player-originated -> blue. Player non-weapon sounds (pickups, pain) are
// neither, so a health-bonus run does not strobe the matrix.
#include "sounds.h"           // sfx_* ids
volatile uint32_t doom_shim_snd_fire;
volatile uint32_t doom_shim_snd_world;

void doom_shim_sound_event(int sfx_id, boolean player_origin) {
    if (player_origin) {
        switch (sfx_id) {
            case sfx_pistol:  // also the chaingun's per-bullet sound
            case sfx_shotgn:
            case sfx_dshtgn:
            case sfx_plasma:
            case sfx_rlaunc:
            case sfx_bfg:
            case sfx_sawful:  // chainsaw swing/hit — not the idle drone
            case sfx_sawhit:
            case sfx_punch:
                doom_shim_snd_fire++;
                break;
            default:
                break;
        }
    } else {
        doom_shim_snd_world++;
    }
}

void I_UpdateSound(void) {}
void I_UpdateSoundParams(int channel, int vol, int sep) { (void)channel; (void)vol; (void)sep; }

int I_StartSound(should_be_const sfxinfo_t *sfxinfo, int channel, int vol, int sep, int pitch) {
    (void)sfxinfo; (void)vol; (void)sep; (void)pitch;
    return channel;
}

void I_StopSound(int channel) { (void)channel; }
boolean I_SoundIsPlaying(int channel) { (void)channel; return false; }
void I_PrecacheSounds(should_be_const sfxinfo_t *sounds, int num_sounds) { (void)sounds; (void)num_sounds; }

// pd_render's music fade-out on level end (upstream i_picosound.c); silent here.
void I_PicoSoundFade(bool in) { (void)in; }
bool I_PicoSoundFading(void) { return false; }

void I_InitMusic(void) {}
void I_ShutdownMusic(void) {}
void I_SetMusicVolume(int volume) { (void)volume; }
void I_PauseSong(void) {}
void I_ResumeSong(void) {}
void *I_RegisterSong(should_be_const void *data, int len) { (void)data; (void)len; return NULL; }
void I_UnRegisterSong(void *handle) { (void)handle; }
void I_PlaySong(void *handle, boolean looping) { (void)handle; (void)looping; }
void I_StopSong(void) {}
boolean I_MusicIsPlaying(void) { return false; }
void I_SetOPLDriverVer(opl_driver_ver_t ver) { (void)ver; }

// ---------------------------------------------------------------------------
// piconet: the slave lockstep mirror (doom_mirror.h). Instead of upstream's
// 2-player lobby, a ONE-WAY mirror: the master is a plain single-player game
// (net_client_connected false, so netgame gating never touches its timing)
// whose ticcmds stream to the slave; the slave becomes a drone at the
// master's G_DoNewGame (D_StartDoomMirror). Lobby entry points stay stubs.
// ---------------------------------------------------------------------------

#include "d_loop.h"           // ticdata/BACKUPTICS/gametic, D_StartDoomMirror
#include "net_client.h"       // drone (the mirror's spectator mode)
#include "doom/g_game.h"      // G_DeferedInitNew
#include "doom/d_main.h"      // D_StartTitle (BREAK -> back to the attract)
#include "doom/am_map.h"      // AM_Stop
#include "doom_mirror.h"

extern void G_DoNewGame(boolean net);    // g_game.c (not in g_game.h)
extern void AM_SetCheating(int level);   // am_map.c POLYKYBD_QMK reveal hook
extern void AM_SetFatLines(int fat);     // am_map.c POLYKYBD_QMK 2x2 dots + big arrow
extern void AM_ResetSessionMemo(void);   // am_map.c POLYKYBD_QMK same-level .data memo

_Static_assert(sizeof(ticcmd_t) == DOOM_MIRROR_CMD_BYTES, "mirror carries raw ticcmds");

boolean net_client_connected = false;
char    player_name[MAXPLAYERNAME];

// Which side of the mirror this instance is. Set by doom_mode.c before core1
// launches, so there is no cross-core ordering.
static bool     s_mirror_master;
static bool     s_mirror_started;    // slave: a START has been applied
static bool     s_mirror_game_sent;  // master: a START went out (gates BREAK)
static uint32_t s_start_applied;     // slave: seq of the last applied START

extern boolean menuactive; // m_menu.c (no header decl in DOOM_TINY)

void doom_shim_set_role(bool master) {
    s_mirror_master    = master;
    s_mirror_started   = false;
    s_mirror_game_sent = false;
    s_start_applied    = 0;
    // Re-entry reset: engine .data is NOT re-initialised on a core1 relaunch.
    // A session that engaged the drone leaves `drone`/`net_client_connected`
    // true, and the next slave boot waits for net tics forever. Normal boot
    // never resets them, so do it here on core0 before core1 launches. Same
    // for menuactive (ESC-hold exit with the menu open) and automapactive
    // (else the next START never re-runs AM_Start and draws stale state).
    drone                = false;
    net_client_connected = false;
    menuactive           = false;
    automapactive        = false;
    // The automap's same-level memo and stopped latch are .data (survive the
    // relaunch) but its window state is zero-init: a 2nd session on the same
    // map skipped AM_LevelInit over a zero window and drew nothing.
    AM_ResetSessionMemo();
    s_quit_req           = 0;
    // Restart the sound->RGB counters so doom_rgb_task ignores the last session's totals.
    doom_shim_snd_fire  = 0;
    doom_shim_snd_world = 0;
    // Tic counters restart at 0: the mirror rings index by absolute tic, and a
    // stale maketic overflowed the zeroed TX ring on re-entry.
    D_ResetTics();
}

static doom_mirror_t *doom_mirror_box(void) {
    _Static_assert(sizeof(doom_mirror_t) <= DOOM_ARENA_MIRROR_BYTES, "mirror fits its arena carve");
    return (doom_mirror_t *)doom_arena_at(DOOM_ARENA_MIRROR_OFF);
}

void piconet_init(void) {}
void piconet_start_host(int8_t deathmatch, int8_t epi, int8_t skill) { (void)deathmatch; (void)epi; (void)skill; }
void piconet_start_client(void) {}
void piconet_stop(void) {}
bool piconet_client_check_for_dropped_connection(void) { return false; }
void piconet_start_game(void) {}

int piconet_get_lobby_state(lobby_state_t *state) {
    if (state) {
        state->status = lobby_no_connection;
        state->nplayers = 0;
    }
    return 0;
}

// Master, game core, once per built tic (d_loop.c BuildNewTic): publish the
// cmd to the TX ring. maketic starts at 0 and advances by one, so the ring is
// indexed by absolute tic; a mismatch means the ring overflowed (bridge stalled
// ~2 s) and the mirror is dead for the session. Only a dead split link causes
// that, so there is no resync.
void piconet_new_local_tic(int tic) {
    if (!s_mirror_master) {
        return;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m || m->tx_overflow) {
        return;
    }
    if ((uint32_t)tic != m->tx_w || m->tx_w - m->tx_r >= DOOM_MIRROR_TX_LEN) {
        m->tx_overflow = 1;
        return;
    }
    memcpy(m->tx_cmds[m->tx_w % DOOM_MIRROR_TX_LEN],
           &ticdata[tic % BACKUPTICS].cmds[consoleplayer], DOOM_MIRROR_CMD_BYTES);
    __asm volatile("dmb" ::: "memory");
    m->tx_w = (uint32_t)tic + 1;
}

// Slave, game core, from GetLowTic while connected: move cmds from the window
// into ticdata and advance recvtic. Only slots for tics < gametic + BACKUPTICS
// (5) are free; the rest stays queued. If the producer has rolled past a tic
// still needed, the slave freezes until the next START.
int piconet_maybe_recv_tic(int fromtic) {
    if (s_mirror_master) {
        return fromtic;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m) {
        return fromtic;
    }
    if (m->break_in || m->rx_broken) {
        net_client_connected = false;
        return fromtic;
    }
    uint32_t t = (uint32_t)fromtic;
    while (t < m->rx_w && t < (uint32_t)gametic + BACKUPTICS) {
        if (t < m->rx_r) {
            m->rx_broken = 1;
            net_client_connected = false;
            break;
        }
        ticcmd_set_t *set = &ticdata[t % BACKUPTICS];
        memset(set, 0, sizeof(*set));   // players 1-3 not ingame
        memcpy(&set->cmds[0], m->rx_cmds[t % DOOM_MIRROR_RX_LEN], DOOM_MIRROR_CMD_BYTES);
        __asm volatile("dmb" ::: "memory");
        if (t < m->rx_r) {              // producer rolled over the slot mid-copy
            m->rx_broken = 1;
            net_client_connected = false;
            break;
        }
        t++;
    }
    return (int)t;
}

// Master, game core, from the G_DoNewGame hook: publish START(settings, tic) on
// the latest-wins control channel. gametic is the first tic the new level
// consumes; its cmd is already in the slave's window.
void doom_shim_mirror_new_game(int skill, int episode, int map) {
    if (!s_mirror_master) {
        return;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m || m->tx_overflow) {
        printf("doom: new-game but mirror ctl unavailable (m=%d ovf=%d)\n",
               m != NULL, m ? (int)m->tx_overflow : -1);
        return;
    }
    // Master core1: reaches the console through the relay (the slave's prints do not).
    printf("doom: mirror new-game -> START tic=%d e%dm%d skill %d\n",
           gametic, episode, map, skill);
    m->ctl_out_kind  = DOOM_MIRROR_MSG_START;
    m->ctl_out_tic   = (uint32_t)gametic;
    m->ctl_out_skill = (uint8_t)skill;
    m->ctl_out_epi   = (uint8_t)episode;
    m->ctl_out_map   = (uint8_t)map;
    __asm volatile("dmb" ::: "memory");
    m->ctl_out_seq++;
    s_mirror_game_sent = true;
}

// Master, game core, from the G_DoPlayDemo / G_DoLoadGame hooks: the sim
// leaves the mirrorable path (demo tics, loaded state). Only while a mirrored
// game is engaged: the attract loop restarts its demo every cycle and must not
// break the slave's attract. No-op on the slave.
void doom_shim_mirror_break(void) {
    if (!s_mirror_master || !s_mirror_game_sent) {
        return;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m || m->tx_overflow) {
        return;
    }
    s_mirror_game_sent = false;
    m->ctl_out_kind = DOOM_MIRROR_MSG_BREAK;
    __asm volatile("dmb" ::: "memory");
    m->ctl_out_seq++;
}

// Slave, game core, polled from I_StartTic (every built tic): apply a new
// START (replay G_DoNewGame with the mirrored settings, engage the drone at
// the same gametic), and unwind a BREAK / dead mirror to this half's attract.
static void doom_mirror_poll_start(void) {
    if (s_mirror_master) {
        return;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m) {
        return;
    }
    if ((m->break_in || m->rx_broken) && s_mirror_started) {
        printf("doom: mirror BREAK — back to the attract\n");
        s_mirror_started = false;
        drone = false;
        net_client_connected = false;
        if (automapactive) {
            AM_Stop();
        }
        m->break_in  = 0;
        m->rx_broken = 0;
        D_StartTitle();
        return;
    }
    if (m->break_in) {
        m->break_in = 0; // not engaged — nothing to unwind
    }
    uint32_t seq = m->start_in_seq;
    if (seq == s_start_applied) {
        return;
    }
    __asm volatile("dmb" ::: "memory");
    uint32_t tic = m->start_in_tic;
    s_start_applied = seq;
    if (m->rx_r > tic) {
        // The window no longer holds the start tic's cmd; wait for the next START.
        m->rx_broken = 1;
        return;
    }
    printf("doom: mirror START tic=%u e%um%u skill %u\n",
           (unsigned)tic, m->start_in_epi, m->start_in_map, m->start_in_skill);
    AM_SetCheating(2);   // drone never runs the 3D renderer -> IDDT reveal
    AM_SetFatLines(1);   // 2x2 dots + doubled arrow for the keycap dither
    G_DeferedInitNew((skill_t)m->start_in_skill, m->start_in_epi, m->start_in_map, false);
    G_DoNewGame(false);
    D_StartDoomMirror((int)tic);
    m->rx_broken = 0;
    m->break_in  = 0;
    s_mirror_started = true;
}

// Core0 read of drone engagement for the slave's mirror ACK (split_sync.c);
// the master re-offers a missed START and logs transitions from it.
bool doom_shim_mirror_engaged(void) {
    return !s_mirror_master && s_mirror_started;
}

// Core0 gates for the slave's blit/pad split (racy reads, at most one frame late).
bool doom_shim_slave_view_live(void) {
    if (s_mirror_master) {
        return false;
    }
    doom_mirror_t *m = doom_mirror_box();
    if (!m || m->break_in || m->rx_broken) {
        return false;
    }
    if (!s_mirror_started) {
        // Attract: the slave's own title/demo fills the viewport until a game starts.
        return true;
    }
    if (!net_client_connected) {
        return false;
    }
    if (gamestate == GS_LEVEL) {
        // Only the automap, never the drone's first-person view.
        return automapactive;
    }
    return gamestate == GS_INTERMISSION || gamestate == GS_FINALE;
}

// True while the live mirror is in a level without the automap; core0 then
// injects the map toggle (AM_Stop() runs on every level exit). Not view_live
// gated: the view is not blitted while the map is down, which is when the
// toggle is needed.
bool doom_shim_slave_wants_map_key(void) {
    if (s_mirror_master || !s_mirror_started || !net_client_connected) {
        return false;
    }
    return gamestate == GS_LEVEL && !automapactive;
}

static bool doom_mirror_drone_map_active(void) {
    return !s_mirror_master && s_mirror_started && automapactive;
}

// True while this half's engine is in attract: the master on the title/demo
// loop (menus included, GS_DEMOSCREEN), the slave when no mirror is engaged.
// Drives the status-OLED scroll and the slave's attract blit.
bool doom_shim_attract_active(void) {
    if (!s_mirror_master) {
        return !s_mirror_started;
    }
    return gamestate == GS_DEMOSCREEN;
}

// Core0 wrapper of the drone-map gate for the blit's map frame.
bool doom_shim_drone_map_live(void) {
    return doom_mirror_drone_map_active();
}

// ---------------------------------------------------------------------------
// Readable menu mirror: the 1:1 on-canvas menu is unreadable. The master
// samples its menu (M_MenuSnapshot), doom_mode.c sends it as a MENU mirror
// message, and the slave draws the items in the big menu font at 2x, one item
// per key row, skull in the first column. M_Drawer suppresses the master's
// tiny draw while this is engaged (doom_shim_menu_mirrored).
// ---------------------------------------------------------------------------

extern int M_MenuSnapshot(uint16_t *items, int max_items, int *item_on);

// Game core (M_Drawer): suppress the on-canvas item draw while the mirror exists.
int doom_shim_menu_mirrored(void) {
    return s_mirror_master && doom_mirror_box() != NULL;
}

// Master core0: sample the menu for the mirror pump (a torn read corrects next sample).
int doom_shim_menu_snapshot(uint16_t *items, int max_items, int *item_on) {
    if (!s_mirror_master || !doom_shim_progress) {
        return 0;
    }
    return M_MenuSnapshot(items, max_items, item_on);
}

// Episode/skill sentences overflowed 160 and 240. 320 = full canvas width;
// wider items cannot be shown even at the 3:4 minimum scale.
#define SHIM_MENU_PATCH_MAX_W 320u

// Window of 4 visible menu rows: keep the selection visible, pinned to the last row.
static uint8_t shim_menu_win_start(uint8_t count, uint8_t item_on) {
    if (count <= 4 || item_on <= 3) {
        return 0;
    }
    uint8_t start = (uint8_t)(item_on - 3);
    if (start > (uint8_t)(count - 4)) {
        start = (uint8_t)(count - 4);
    }
    return start;
}

// Emit ONE source row (index k) of a menu patch into the tile, scaled num/den.
// up/dn = neighbouring rows' luma (NULL past the edges). Text (dither=false):
// plain threshold. Skull (dither=true): quadratic-contrast Bayer in canvas
// coordinates, so dark shading stays dark.
static void shim_menu_emit_row(uint8_t *tile360, const uint8_t *up, const uint8_t *cur,
                               const uint8_t *dn, unsigned w, unsigned k,
                               int x0, int y0, unsigned num, unsigned den,
                               int win0, bool dither, unsigned canvas_row0) {
    const unsigned oy0 = k * num / den;
    const unsigned oy1 = (k + 1) * num / den;
    for (unsigned oy = oy0; oy < oy1; oy++) {
        const int Y = y0 + (int)oy;
        if (Y < 0 || Y >= 40) {
            continue;
        }
        for (unsigned sx = 0; sx < w; sx++) {
            const uint8_t v = cur[sx];
            if (!dither) {
                // Plain threshold, no neighbour logic (checked with
                // tools/menu_preview.py on the real WHX art): stroke bodies are
                // >= 56, and luma EXACTLY 40 is the dark-red outline around every
                // glyph. ⚠️ Do not add a 40..55 clause: that tier is the outline.
                if (v < 56) {
                    continue;
                }
            } else if (!v) {
                continue;
            }
            // Skull: quadratic contrast; dark shades stay dark, bone saturates to white.
            unsigned g = ((unsigned)v * (unsigned)v) / 72u;
            if (g > 255) g = 255;
            const unsigned ox0 = sx * num / den;
            const unsigned ox1 = (sx + 1) * num / den;
            for (unsigned ox = ox0; ox < ox1; ox++) {
                const int cx = x0 + (int)ox;
                const int tx = cx - win0;
                if (tx < 0 || tx >= 72) {
                    continue;
                }
                if (dither &&
                    g <= shim_bayer4[(canvas_row0 + (unsigned)Y) & 3][cx & 3]) {
                    continue;
                }
                tile360[(size_t)(Y >> 3) * 72 + tx] |= (uint8_t)(1u << (Y & 7));
            }
        }
    }
}

// Decode `p` row by row into the 72x40 tile of viewport column `vc` (page-major
// 5x72 B), nearest-neighbour scaled num/den at canvas x0 / tile y0. Rows pass
// through a 3-row luma window in the compose scratch, which is idle while a
// menu is shown (the frame blit is paused).
static void shim_menu_stamp(uint8_t *tile360, const patch_t *p, int x0, int y0,
                            unsigned num, unsigned den, uint8_t vc,
                            const uint8_t *luma256, bool dither,
                            unsigned canvas_row0) {
    const unsigned w = vpatch_width(p);
    const unsigned h = vpatch_height(p);
    const int      win0 = (int)vc * 72 - 20; // canvas x of this tile's x=0
    uint8_t       *ring = doom_arena_at(DOOM_ARENA_COMPOSE_OFF);
    if (!ring || !h) {
        return;
    }
    vpatchlist_t vp;
    memset(&vp, 0, sizeof(vp));
    unsigned off = 0;
    for (unsigned sy = 0; sy < h; sy++) {
        uint8_t *r = ring + (size_t)(sy % 3) * SHIM_MENU_PATCH_MAX_W;
        memset(r, 0, w);
        off = draw_vpatch8(r, p, &vp, off);
        for (unsigned i = 0; i < w; i++) {
            r[i] = luma256[r[i]]; // store luma, not palette indices
        }
        if (sy >= 1) {
            const unsigned k = sy - 1;
            shim_menu_emit_row(tile360,
                               k > 0 ? ring + (size_t)((k - 1) % 3) * SHIM_MENU_PATCH_MAX_W : NULL,
                               ring + (size_t)(k % 3) * SHIM_MENU_PATCH_MAX_W,
                               ring + (size_t)((k + 1) % 3) * SHIM_MENU_PATCH_MAX_W,
                               w, k, x0, y0, num, den, win0, dither, canvas_row0);
        }
    }
    const unsigned k = h - 1;
    shim_menu_emit_row(tile360,
                       k > 0 ? ring + (size_t)((k - 1) % 3) * SHIM_MENU_PATCH_MAX_W : NULL,
                       ring + (size_t)(k % 3) * SHIM_MENU_PATCH_MAX_W, NULL,
                       w, k, x0, y0, num, den, win0, dither, canvas_row0);
}

// Render the menu view for keycap (row 0-3, col 0-4) into tile360 (zeroed
// here). Column 0 has the skull on the selected row; columns 1+ the item at
// 2x from canvas x=52. False when no menu is up; the caller uses the normal view.
bool doom_shim_menu_key_tile(uint8_t vr, uint8_t vc, uint8_t *tile360,
                             const uint8_t *luma256, bool skull_alt) {
    doom_mirror_t *m = doom_mirror_box();
    if (s_mirror_master || !m || !doom_shim_progress || vr > 3 || vc > 4) {
        return false;
    }
    const uint8_t count = m->menu_in_count;
    if (!count) {
        return false;
    }
    const uint8_t item_on = m->menu_in_item_on;
    const uint8_t idx     = (uint8_t)(shim_menu_win_start(count, item_on) + vr);
    shim_fill_shared_pal8(); // menu patches can decode before any compose
    memset(tile360, 0, 5u * 72u);
    if (vc == 0) {
        if (idx == item_on) {
            // Skull at 5:4 (~38 px), 2x-gained dither; fits column 0's canvas
            // window (0..51) ahead of the items at x=52.
            const patch_t *p = resolve_vpatch_handle(
                skull_alt ? VPATCH_NAME(M_SKULL2) : VPATCH_NAME(M_SKULL1));
            if (p && vpatch_width(p) * 5u / 4u <= 49 && vpatch_height(p) * 5u / 4u <= 40) {
                shim_menu_stamp(tile360, p, 2,
                                (int)(40 - vpatch_height(p) * 5u / 4u) / 2,
                                5, 4, 0, luma256, true, (unsigned)vr * 40u);
            }
        }
        return true;
    }
    if (idx >= count) {
        return true; // past the menu: stays dark
    }
    const uint16_t handle = m->menu_in_items[idx];
    if (!handle) {
        return true; // unnamed slot: stays dark
    }
    const patch_t *p = resolve_vpatch_handle((vpatch_handle_large_t)handle);
    if (!p) {
        return true;
    }
    const unsigned w = vpatch_width(p);
    const unsigned h = vpatch_height(p);
    if (!w || !h || w > SHIM_MENU_PATCH_MAX_W) {
        return true;
    }
    // Per-item scale: 3:2 preferred, then 5:4, 1:1, 3:4, so the widest
    // episode/skill sentences still fit the canvas.
    static const uint8_t scales[][2] = {{3, 2}, {5, 4}, {1, 1}, {3, 4}};
    unsigned num = 0, den = 0;
    for (unsigned i = 0; i < 4; i++) {
        num = scales[i][0];
        den = scales[i][1];
        if (52 + w * num / den <= 320 && h * num / den <= 40) {
            break;
        }
        num = 0;
    }
    if (!num) {
        return true; // wider than the canvas even at 3:4
    }
    shim_menu_stamp(tile360, p, 52, (int)(40 - h * num / den) / 2, num, den,
                    vc, luma256, false, (unsigned)vr * 40u);
    return true;
}

// ---------------------------------------------------------------------------
// picoflash: savegame writes disabled. A real implementation must use the
// firmware's flash helpers with fw_staging's IRQ/XIP discipline.
// ---------------------------------------------------------------------------

void picoflash_sector_program(uint32_t flash_offs, const uint8_t *data) {
    (void)flash_offs; (void)data;
    panic("doom: savegame flash writes not supported");
}

#endif // POLYKYBD_DOOM
