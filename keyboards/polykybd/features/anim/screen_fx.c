// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Screen effects over the keycaps — see features/anim/screen_fx.h.

#include "screen_fx.h"
#include <string.h>
#include "quantum.h"
#include "raw_hid.h"
#include "lib/system/state.h"       // access_local_state(), get_local_state()

#if defined(KEYBOARD_polykybd_split72)

#include "lib/drivers/disp_array.h"
#include "base/tutorial_plan.h"     // TUT_SLOT()
#include "lib/split_link/side.h"    // is_left_side()
#include "startup_anim.h"           // startup_anim_key_geom(), startup_anim_board_h()
#include "tutorial.h"               // tutorial_active()
#include "focus_ring.h"             // poly_key_select / poly_key_repaint_begin, poly_focus_active
#include "menu_cascade.h"           // poly_render_live(), poly_slot_visible()
#include "features/modes/mines_mode.h"   // mines_active()

#define FX_FLAKES        18u    // per half
#define FX_TICK_MS       200u   // a new frame at most this often (5 fps)
#define FX_KEYS_PER_PASS 6u     // keys repainted per main-loop pass, so a frame never blocks typing
#define FX_KEYS          DISP_SLOTS_PER_HALF

_Static_assert(FX_KEYS <= 64, "the dirty-key masks are 64 bits");

typedef struct {
    int16_t x, y;      // board pixels (startup_anim geometry)
    uint8_t vy;        // pixels per frame
    uint8_t size;      // 1 dot, 2 small cross, 3 star
    uint8_t phase;     // sideways drift
} flake_t;

static flake_t  s_fl[FX_FLAKES];
static uint8_t  s_seen_seq;
// Slave only: the request number in the first state received after boot. That
// request was handled before the reboot (or has expired), so it does not start.
static volatile uint8_t s_base_seq;
static volatile bool    s_base_ready;
static bool             s_base_used;
static bool     s_on;
static uint32_t s_end;
static uint32_t s_next;
static uint32_t s_rng = 0x6D2B79F5u;
static int16_t  s_x0, s_x1, s_h;   // this half's extent in board pixels
static uint64_t s_shown;           // keys that show a flake now
static uint64_t s_todo;            // keys still to repaint for the current frame

static uint32_t rnd(void) {   // xorshift32
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

static void extent(void) {
    const bool right = !is_left_side();
    s_x0 = INT16_MAX;
    s_x1 = INT16_MIN;
    for (uint8_t i = 0; i < FX_KEYS; ++i) {
        const sa_geom_t g = startup_anim_key_geom(right, i);
        if (!g.valid) continue;
        if (g.cx - 40 < s_x0) s_x0 = (int16_t)(g.cx - 40);
        if (g.cx + 40 > s_x1) s_x1 = (int16_t)(g.cx + 40);
    }
    s_h = (int16_t)startup_anim_board_h();
}

static void respawn(flake_t *f, bool anywhere) {
    f->x     = (int16_t)(s_x0 + (int16_t)(rnd() % (uint32_t)(s_x1 - s_x0)));
    f->y     = anywhere ? (int16_t)(rnd() % (uint32_t)s_h) : (int16_t)(-(int16_t)(rnd() % 60u));
    f->size  = (uint8_t)(1u + rnd() % 3u);
    f->vy    = (uint8_t)(f->size + 1u + rnd() % 2u);   // big flakes fall faster
    f->phase = (uint8_t)rnd();
}

// The flake's position in key `g`'s own pixels (0..71, 0..39 on the panel).
static void to_key(const flake_t *f, const sa_geom_t *g, int16_t *kx, int16_t *ky) {
    const int16_t dx = (int16_t)(f->x - g->cx), dy = (int16_t)(f->y - g->cy);
    if (g->rot) {   // the inverse of startup_anim's key-to-board rotation
        *kx = (int16_t)(((dx * g->cosv + dy * g->sinv) >> 7) + 36);
        *ky = (int16_t)(((dy * g->cosv - dx * g->sinv) >> 7) + 20);
    } else {
        *kx = (int16_t)(dx + 36);
        *ky = (int16_t)(dy + 20);
    }
}

static bool on_key(int16_t kx, int16_t ky) {
    return kx >= -2 && kx < SCREEN_WIDTH + 2 && ky >= -2 && ky < SCREEN_HEIGHT + 2;
}

// Keycap coordinates; the buffer's window starts at BUFFER_X. Clipped by kdisp_*.
static void halo(int16_t x, int16_t y) { kdisp_clear_rect((int8_t)(BUFFER_X + x - 1), (int8_t)(y - 1), 3, 3); }
static void ink(int16_t x, int16_t y)  { kdisp_fill_rect((int8_t)(BUFFER_X + x), (int8_t)y, 1, 1); }

static void draw_flake(int16_t x, int16_t y, uint8_t size) {
    if (size == 1u) {
        halo(x, y);
        ink(x, y);
        return;
    }
    const int8_t arm = size == 2u ? 1 : 2;
    // Black first, then the ink: a halo drawn after the ink would cut the flake.
    for (int8_t d = (int8_t)-arm; d <= arm; ++d) {
        halo((int16_t)(x + d), y);
        halo(x, (int16_t)(y + d));
    }
    for (int8_t d = (int8_t)-arm; d <= arm; ++d) {
        ink((int16_t)(x + d), y);
        ink(x, (int16_t)(y + d));
    }
    if (size == 3u) {   // the tips of the diagonals
        ink((int16_t)(x - 1), (int16_t)(y - 1));
        ink((int16_t)(x + 1), (int16_t)(y - 1));
        ink((int16_t)(x - 1), (int16_t)(y + 1));
        ink((int16_t)(x + 1), (int16_t)(y + 1));
    }
}

// Which keys show a flake, with the flakes where they are now.
static uint64_t keys_with_flakes(void) {
    const bool right = !is_left_side();
    uint64_t mask = 0;
    for (uint8_t i = 0; i < FX_KEYS; ++i) {
        const sa_geom_t g = startup_anim_key_geom(right, i);
        if (!g.valid || !poly_slot_visible(TUT_SLOT(right ? 1 : 0, i))) continue;
        for (uint8_t f = 0; f < FX_FLAKES; ++f) {
            int16_t kx, ky;
            to_key(&s_fl[f], &g, &kx, &ky);
            if (on_key(kx, ky)) {
                mask |= (uint64_t)1u << i;
                break;
            }
        }
    }
    return mask;
}

// Repaint key `i`: its own legend, then every flake on it (none once the effect ended).
static void repaint(uint8_t i) {
    const bool      right = !is_left_side();
    const sa_geom_t g     = startup_anim_key_geom(right, i);
    poly_key_select(i);
    (void)poly_key_repaint_begin(i, TUT_SLOT(right ? 1 : 0, i));
    if (s_on) {
        for (uint8_t f = 0; f < FX_FLAKES; ++f) {
            int16_t kx, ky;
            to_key(&s_fl[f], &g, &kx, &ky);
            if (on_key(kx, ky)) draw_flake(kx, ky, s_fl[f].size);
        }
    }
    kdisp_send_window();
}

static void step(void) {
    for (uint8_t f = 0; f < FX_FLAKES; ++f) {
        flake_t *k = &s_fl[f];
        k->y = (int16_t)(k->y + k->vy);
        k->phase++;
        if ((k->phase & 3u) == 0u) k->x = (int16_t)(k->x + ((k->phase & 16u) ? 1 : -1));
        if (k->y > s_h + 4) respawn(k, false);
    }
}

static void start(uint16_t secs) {
    const uint32_t now = timer_read32();
    s_rng ^= now ^ (is_left_side() ? 0x9E3779B9u : 0x85EBCA6Bu);
    extent();
    for (uint8_t f = 0; f < FX_FLAKES; ++f) respawn(&s_fl[f], true);
    s_on   = true;
    s_end  = now + (uint32_t)secs * 1000u;
    s_next = now;
    s_todo = 0;
}

static void expire(void) {
    if (!s_on || (int32_t)(timer_read32() - s_end) < 0) return;
    s_on    = false;
    s_todo |= s_shown;   // repainted when the effect may draw again
}

void screen_fx_tick(void) {
    const poly_sync_t *s = get_local_state();
    if (!is_keyboard_master() && !s_base_used) {
        if (!s_base_ready) return;   // no state from the master yet
        __sync_synchronize();
        s_seen_seq  = s_base_seq;
        s_base_used = true;
    }
    if (s->fx_seq != s_seen_seq) {
        s_seen_seq = s->fx_seq;
        if (s->fx_effect == SCREEN_FX_SNOW && s->fx_secs > 0u) {
            start(s->fx_secs);
        } else if (s_on) {
            s_on   = false;
            s_todo |= s_shown;   // wipe the flakes still shown, and keep what is pending
        }
    }
    expire();   // also while another owner draws, see below
    if (!s_on && s_todo == 0u) return;
    // Someone else owns the keycaps (idle style, tutorial, firmware prompt, a ripple,
    // Mines, Doom): pause. Keep the record of the keys with a flake: a ripple repaints
    // only the keys within its radius, so the others are repainted when the effect may
    // draw again.
    if (!poly_render_live() || tutorial_active() || s->fw_confirm || poly_focus_active() ||
        mines_active() || s->doom_ctl) {
        s_todo |= s_shown;
        return;
    }
    const uint32_t now = timer_read32();
    if (s_on && s_todo == 0u) {
        if ((int32_t)(now - s_next) < 0) return;
        s_next = now + FX_TICK_MS;
        step();
        const uint64_t now_shown = keys_with_flakes();
        s_todo  = s_shown | now_shown;   // where a flake was, and where one is now
        s_shown = now_shown;
    }
    uint8_t done = 0;
    for (uint8_t i = 0; i < FX_KEYS && s_todo != 0u && done < FX_KEYS_PER_PASS; ++i) {
        const uint64_t bit = (uint64_t)1u << i;
        if (!(s_todo & bit)) continue;
        s_todo &= ~bit;
        repaint(i);
        ++done;
    }
    if (!s_on && s_todo == 0u) s_shown = 0;
}

static bool can_start(void) { return true; }

void screen_fx_slave_state(uint8_t incoming_seq) {
    if (s_base_ready) return;
    s_base_seq = incoming_seq;
    __sync_synchronize();   // the copied state and s_base_seq before the flag
    s_base_ready = true;
}

#else

static uint8_t s_seen_seq;
void screen_fx_tick(void) { s_seen_seq = get_local_state()->fx_seq; }
void screen_fx_slave_state(uint8_t incoming_seq) { (void)incoming_seq; }
static bool can_start(void) { return false; }   // no board geometry on this variant

#endif

static void reply(uint8_t *data, uint8_t length, bool ok) {
    memset(data, 0, length);
    data[0] = 'P';
    data[1] = SCREEN_FX_CMD;
    data[2] = ok ? '.' : '!';
    raw_hid_send(data, length);
}

void screen_fx_hid(uint8_t *data, uint8_t length) {
    // Parse and validate the whole report before anything changes.
    const uint8_t  effect = length > 2 ? data[2] : 0xFFu;
    const uint16_t secs   = length > 4 ? (uint16_t)(data[3] | (data[4] << 8)) : 0u;
    const bool ok = effect == SCREEN_FX_OFF ||
                    (effect == SCREEN_FX_SNOW && can_start() && secs >= 1u && secs <= SCREEN_FX_MAX_SECS);
    if (!ok) {
        uprintf("fx: refused effect %u for %u s\n", (unsigned)effect, (unsigned)secs);
        reply(data, length, false);
        return;
    }
    poly_sync_t *ls = access_local_state();
    ls->fx_effect = effect;
    ls->fx_secs   = effect == SCREEN_FX_OFF ? 0u : secs;
    ls->fx_seq    = (uint8_t)(ls->fx_seq + 1u) ? (uint8_t)(ls->fx_seq + 1u) : 1u;
    reply(data, length, true);
}
