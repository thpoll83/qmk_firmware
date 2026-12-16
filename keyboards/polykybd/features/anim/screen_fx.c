// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// Screen effects over the keycaps: a particle engine — see features/anim/screen_fx.h.

#include "screen_fx.h"
#include <string.h>
#include "quantum.h"
#include "raw_hid.h"
#include "transactions.h"
#include "split_util.h"                   // is_transport_connected()
#include "base/sync_ack.h"                // poly_sync_reply_t, SYNC_ACK, sync_succeeded()
#include "polymod_crc32.h"                // crc32_1byte()
#include "lib/split_link/bridge_helper.h" // send_to_bridge()
#include "lib/system/state.h"             // get_local_state()

// The request waiting for the tick: written by the HID handler (master) or the
// split-protocol thread (slave), read by the main loop. A sequence lock: odd while a
// writer copies, so the tick never starts a half-written request.
static screen_fx_req_t   s_pending;
static volatile uint8_t  s_pend_seq;
static uint8_t           s_done_seq;

static void record(const screen_fx_req_t *r) {
    s_pend_seq = (uint8_t)(s_pend_seq + 1u);   // odd: writing
    __sync_synchronize();
    memcpy(&s_pending, r, sizeof s_pending);
    __sync_synchronize();
    s_pend_seq = (uint8_t)(s_pend_seq + 1u);   // even: complete
}

// Copies a new complete request into `out`. False while there is none, or a writer is busy.
static bool take(screen_fx_req_t *out) {
    const uint8_t seq = s_pend_seq;
    if (seq == s_done_seq || (seq & 1u)) return false;
    __sync_synchronize();
    memcpy(out, &s_pending, sizeof *out);
    __sync_synchronize();
    if (s_pend_seq != seq) return false;   // overwritten while copying: next pass
    s_done_seq = seq;
    return true;
}

#if defined(KEYBOARD_polykybd_split72)

#include "lib/drivers/disp_array.h"
#include "base/tutorial_plan.h"     // TUT_SLOT()
#include "lib/split_link/side.h"    // is_left_side()
#include "startup_anim.h"           // startup_anim_key_geom(), startup_anim_board_h()
#include "tutorial.h"               // tutorial_active()
#include "focus_ring.h"             // poly_key_select / poly_key_repaint_begin, poly_focus_active
#include "menu_cascade.h"           // poly_render_live(), poly_slot_visible()
#include "features/modes/mines_mode.h"   // mines_active()

#define FX_KEYS_PER_PASS 6u     // keys repainted per main-loop pass, so a frame never blocks typing
#define FX_KEYS          DISP_SLOTS_PER_HALF
#define FX_MARGIN        12     // px outside the keys where a particle still counts as on the board
#define Q(px)            ((int16_t)((px) * 4))   // px to quarter pixels
// Per-key mode: one key cell, the panel plus half the largest sprite on each side (4 px,
// 8 px at 2x, 16 px at 4x), so a sprite has left the panel before it wraps around.
#define FX_CELL_W        ((int16_t)(SCREEN_WIDTH + 2 * s_half))
#define FX_CELL_H        ((int16_t)(SCREEN_HEIGHT + 2 * s_half))

_Static_assert(FX_KEYS <= 64, "the dirty-key masks are 64 bits");

typedef struct {
    int16_t x, y;      // board position in quarter pixels (startup_anim geometry)
    int8_t  vx, vy;    // quarter pixels per frame
    uint8_t look;      // bits 0..1 sprite, bits 2..7 wobble phase, 0..period-1 (period <= 64)
    uint8_t age;       // frames since (re)spawn, up to 255 (for `life`)
} particle_t;

static screen_fx_req_t s_req;        // the running request
static particle_t      s_p[SCREEN_FX_MAX_COUNT];
static bool            s_on;
static uint32_t        s_end;
static uint32_t        s_next;
static uint32_t        s_rng = 0x6D2B79F5u;
static int16_t         s_x0, s_x1, s_h;   // this half's extent in board pixels
static uint64_t        s_shown;           // keys that show a particle now
static uint64_t        s_todo;            // keys still to repaint
static int16_t         s_half = 4;        // half the largest sprite, px (8 at 2x, 16 at 4x)
static uint16_t        s_epx[SCREEN_FX_MAX_SPRITES][16];   // EPX 2x of the scaled sprites

static uint32_t rnd(void) {   // xorshift32
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 17;
    s_rng ^= s_rng << 5;
    return s_rng;
}

static int16_t rnd_in(int16_t lo, int16_t hi) {   // lo..hi-1, px
    return (int16_t)(lo + (int16_t)(rnd() % (uint32_t)(hi > lo ? hi - lo : 1)));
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

static int8_t with_jitter(int8_t v) {
    if (v == 0 || s_req.jitter == 0u) return v;
    const int16_t r = (int16_t)(rnd() % (uint32_t)(s_req.jitter + 1u));
    const int16_t w = (int16_t)(v > 0 ? v + r : v - r);
    return (int8_t)(w > 127 ? 127 : (w < -127 ? -127 : w));
}

static bool per_key(void) { return (s_req.flags & SCREEN_FX_FLAG_PER_KEY) != 0u; }
static bool is_burst(void) { return s_req.spawn == SCREEN_FX_SPAWN_BURST; }

// (Re)place particle `p`. `fill` puts it anywhere on the board (the first frame, so the
// effect does not start empty); otherwise it enters at the spawn edge.
static void respawn(particle_t *p, bool fill) {
    int16_t x = rnd_in(s_x0, s_x1), y = rnd_in(0, s_h);
    if (per_key()) {   // spawn ANYWHERE in one key cell
        x = rnd_in(0, FX_CELL_W);
        y = rnd_in(0, FX_CELL_H);
    } else if (!fill) {
        switch (s_req.spawn) {
            case SCREEN_FX_SPAWN_TOP:    y = (int16_t)(-8 - rnd_in(0, 60)); break;
            case SCREEN_FX_SPAWN_BOTTOM:   // with gravity, just below the board: it must rise in
                y = (int16_t)(s_h + 8 + (s_req.gravity ? 0 : rnd_in(0, 60)));
                break;
            case SCREEN_FX_SPAWN_LEFT:   x = (int16_t)(s_x0 - 8 - rnd_in(0, 60)); break;
            case SCREEN_FX_SPAWN_RIGHT:  x = (int16_t)(s_x1 + 8 + rnd_in(0, 60)); break;
            default: break;   // anywhere
        }
    }
    p->x    = Q(x);
    p->y    = Q(y);
    p->vx   = with_jitter(s_req.vx);
    p->vy   = with_jitter(s_req.vy);
    const uint8_t phase = s_req.period ? (uint8_t)(rnd() % s_req.period) : 0u;
    p->look = (uint8_t)((rnd() % s_req.n_sprites) | (uint8_t)(phase << 2));
    p->age  = 0;
}

// cos(2*pi*k/16) * 64; sin is the same table 4 entries back.
static const int8_t k_cos16[16] = {64, 59, 45, 24, 0, -24, -45, -59, -64, -59, -45, -24, 0, 24, 45, 59};


// A burst particle whose life is over waits, unseen, for the next burst.
static bool hidden(const particle_t *p) { return is_burst() && p->age >= s_req.life; }

// Every particle from one random point in the upper two thirds of this half, each in a
// random direction at speed vx plus jitter (plus vy, a constant drift).
static void new_burst(void) {
    const int16_t cx = rnd_in((int16_t)(s_x0 + 30), (int16_t)(s_x1 - 30));
    const int16_t cy = rnd_in((int16_t)(s_h / 6), (int16_t)(s_h * 2 / 3));
    for (uint8_t n = 0; n < s_req.count; ++n) {
        particle_t   *p   = &s_p[n];
        const uint8_t k   = (uint8_t)(rnd() & 15u);
        const int16_t spd = with_jitter(s_req.vx);
        p->x    = Q(cx);
        p->y    = Q(cy);
        p->vx   = (int8_t)((spd * k_cos16[k]) / 64);
        p->vy   = (int8_t)((spd * k_cos16[(k + 12u) & 15u]) / 64 + s_req.vy);
        p->look = (uint8_t)(rnd() % s_req.n_sprites);
        p->age  = 0;
    }
}

static bool gone(const particle_t *p) {
    if (s_req.life && p->age >= s_req.life) return true;
    const int16_t x = (int16_t)(p->x / 4), y = (int16_t)(p->y / 4);
    // With gravity a particle going up comes back, so leaving at the top does not count.
    return (p->vy > 0 && y > s_h + FX_MARGIN) ||
           (p->vy < 0 && y < -FX_MARGIN && s_req.gravity == 0u) ||
           (p->vx > 0 && x > s_x1 + FX_MARGIN) || (p->vx < 0 && x < s_x0 - FX_MARGIN);
}

// Where particle `p` is drawn, in board pixels (with the wobble).
static void board_pos(const particle_t *p, int16_t *bx, int16_t *by) {
    *bx = (int16_t)(p->x / 4 + screen_fx_drift(s_req.drift, s_req.period, (uint8_t)(p->look >> 2)));
    *by = (int16_t)(p->y / 4);
}

// A board point in key `g`'s own pixels (0..71, 0..39 on the panel).
static void to_key(int16_t bx, int16_t by, const sa_geom_t *g, int16_t *kx, int16_t *ky) {
    const int16_t dx = (int16_t)(bx - g->cx), dy = (int16_t)(by - g->cy);
    if (g->rot) {   // the inverse of startup_anim's key-to-board rotation
        *kx = (int16_t)(((dx * g->cosv + dy * g->sinv) >> 7) + 36);
        *ky = (int16_t)(((dy * g->cosv - dx * g->sinv) >> 7) + 20);
    } else {
        *kx = (int16_t)(dx + 36);
        *ky = (int16_t)(dy + 20);
    }
}

static int16_t wrap(int16_t v, int16_t m) {
    const int16_t r = (int16_t)(v % m);
    return (int16_t)(r < 0 ? r + m : r);
}

// Per-key mode: where particle `n` is drawn on key `i`, in the key's own pixels. Each key
// shifts every particle by its own fixed offset, so the keys do not show the same picture.
static void key_pos(const particle_t *p, uint8_t i, uint8_t n, int16_t *kx, int16_t *ky) {
    const uint16_t h = (uint16_t)((uint16_t)(i * 131u + n * 37u + 11u) * 40503u);
    int16_t bx, by;
    board_pos(p, &bx, &by);
    *kx = (int16_t)(wrap((int16_t)(bx + (int16_t)(h % FX_CELL_W)), FX_CELL_W) - s_half);
    *ky = (int16_t)(wrap((int16_t)(by + (int16_t)((h >> 7) % FX_CELL_H)), FX_CELL_H) - s_half);
}

// A sprite centred on (kx, ky), as large as the largest one, touches the panel.
static bool on_key(int16_t kx, int16_t ky) {
    const int16_t m = (int16_t)(s_half + 1);
    return kx >= -m && kx < SCREEN_WIDTH + m && ky >= -m && ky < SCREEN_HEIGHT + m;
}

// Keycap coordinates; the buffer's window starts at BUFFER_X. Clipped by kdisp_*.
// One sprite pixel at key pixel (x, y), `sc` px square. A block off the panel is skipped
// before it reaches kdisp: BUFFER_X + x is an int8_t, and a 4x sprite at the right edge
// would wrap it.
static bool off_panel(int16_t x, int16_t y, int8_t sc) {
    return x + sc < -1 || x > SCREEN_WIDTH || y + sc < -1 || y > SCREEN_HEIGHT;
}
static void halo(int16_t x, int16_t y, int8_t sc) {
    if (off_panel(x, y, sc)) return;
    kdisp_clear_rect((int8_t)(BUFFER_X + x - 1), (int8_t)(y - 1), (int8_t)(sc + 2), (int8_t)(sc + 2));
}
static void ink(int16_t x, int16_t y, int8_t sc) {
    if (off_panel(x, y, sc)) return;
    kdisp_fill_rect((int8_t)(BUFFER_X + x), (int8_t)y, sc, sc);
}

// Pixel (c, r) of sprite `s` in its source bitmap: 8x8, or 16x16 for an EPX sprite.
static bool lit(uint8_t s, bool epx, uint8_t c, uint8_t r) {
    return epx ? (s_epx[s][r] & (0x8000u >> c)) != 0 : (s_req.sprites[s][r] & (0x80u >> c)) != 0;
}

// Sprite `s` centred on (cx, cy): 8x8 px, or 16x16 / 32x32 px when it is scaled.
static void draw_sprite(int16_t cx, int16_t cy, uint8_t s) {
    const bool    big  = (s_req.flags & SCREEN_FX_FLAG_DOUBLE(s)) != 0;
    const bool    epx  = big && (s_req.flags & SCREEN_FX_FLAG_EPX);
    const int8_t  size = (int8_t)(big ? ((s_req.flags & SCREEN_FX_FLAG_QUAD) ? 32 : 16) : 8);
    const uint8_t n    = epx ? 16u : 8u;           // source pixels per row
    const int8_t  sc   = (int8_t)(size / n);       // screen pixels per source pixel
    const int16_t x0 = (int16_t)(cx - size / 2), y0 = (int16_t)(cy - size / 2);
    // Black first, then the ink: a halo drawn after the ink would cut the sprite.
    if (s_req.flags & SCREEN_FX_FLAG_HALO) {
        for (uint8_t r = 0; r < n; ++r)
            for (uint8_t c = 0; c < n; ++c)
                if (lit(s, epx, c, r)) halo((int16_t)(x0 + c * sc), (int16_t)(y0 + r * sc), sc);
    }
    for (uint8_t r = 0; r < n; ++r)
        for (uint8_t c = 0; c < n; ++c)
            if (lit(s, epx, c, r)) ink((int16_t)(x0 + c * sc), (int16_t)(y0 + r * sc), sc);
}

// Which keys show a particle, with the particles where they are now.
static uint64_t keys_with_particles(void) {
    const bool right = !is_left_side();
    uint64_t mask = 0;
    for (uint8_t i = 0; i < FX_KEYS; ++i) {
        const sa_geom_t g = startup_anim_key_geom(right, i);
        if (!g.valid || !poly_slot_visible(TUT_SLOT(right ? 1 : 0, i))) continue;
        if (per_key()) {   // every particle is on every key
            mask |= (uint64_t)1u << i;
            continue;
        }
        for (uint8_t n = 0; n < s_req.count; ++n) {
            int16_t bx, by, kx, ky;
            if (hidden(&s_p[n])) continue;
            board_pos(&s_p[n], &bx, &by);
            to_key(bx, by, &g, &kx, &ky);
            if (on_key(kx, ky)) {
                mask |= (uint64_t)1u << i;
                break;
            }
        }
    }
    return mask;
}

// Someone else owns the keycaps (idle style, tutorial, firmware prompt, a ripple,
// Mines, Doom): the effect pauses.
static bool paused(void) {
    const poly_sync_t *s = get_local_state();
    return !poly_render_live() || tutorial_active() || s->fw_confirm || poly_focus_active() ||
           mines_active() || s->doom_ctl;
}

// Every particle on key `i`, into the selected key's buffer. True when one was drawn.
static bool draw_particles(uint8_t i) {
    bool drawn = false;
    const sa_geom_t g = startup_anim_key_geom(!is_left_side(), i);
    for (uint8_t n = 0; n < s_req.count; ++n) {
        int16_t bx, by, kx, ky;
        if (hidden(&s_p[n])) continue;
        if (per_key()) {
            key_pos(&s_p[n], i, n, &kx, &ky);
        } else {
            board_pos(&s_p[n], &bx, &by);
            to_key(bx, by, &g, &kx, &ky);
        }
        if (on_key(kx, ky)) {
            draw_sprite(kx, ky, (uint8_t)(s_p[n].look & 3u));
            drawn = true;
        }
    }
    return drawn;
}

// Repaint key `i`: its own legend, then every particle on it (none once the effect ended).
static void repaint(uint8_t i) {
    poly_key_select(i);
    // False for a key that is not rendered (a tutorial or spotlight hides it): its
    // buffer is blank, and a sprite must not appear on it.
    const bool shown = poly_key_repaint_begin(i, TUT_SLOT(!is_left_side() ? 1 : 0, i));
    if (s_on && shown) (void)draw_particles(i);
    kdisp_send_window();
}

static void step(void) {
    for (uint8_t n = 0; n < s_req.count; ++n) {
        particle_t *p = &s_p[n];
        if (hidden(p)) continue;
        p->x = (int16_t)(p->x + p->vx);
        p->y = (int16_t)(p->y + p->vy);
        if (s_req.gravity) {   // falling speed grows by `gravity` every frame
            const int16_t vy = (int16_t)(p->vy + s_req.gravity);
            p->vy = (int8_t)(vy > 127 ? 127 : vy);
        }
        if (p->age < 255u) p->age++;
        if (s_req.period) {   // the wobble keeps going for a particle that never respawns
            const uint8_t phase = (uint8_t)(((p->look >> 2) + 1u) % s_req.period);
            p->look = (uint8_t)((p->look & 3u) | (uint8_t)(phase << 2));
        }
        if (per_key()) {   // wrap inside the cell; `life` places it anew
            p->x = (int16_t)wrap(p->x, Q(FX_CELL_W));
            p->y = (int16_t)wrap(p->y, Q(FX_CELL_H));
            if (s_req.life && p->age >= s_req.life) respawn(p, false);
        } else if (is_burst()) {
            // Off the board ends a spark early; it waits for the next burst.
            if (gone(p)) p->age = s_req.life;
        } else if (gone(p)) {
            respawn(p, false);
        }
    }
    if (is_burst()) {   // the next burst once every spark of this one is over
        uint8_t n = 0;
        while (n < s_req.count && hidden(&s_p[n])) ++n;
        if (n == s_req.count) new_burst();
    }
}

static void stop(void) {
    if (!s_on) return;
    s_on    = false;
    s_todo |= s_shown;   // wipe the particles still shown, and keep what is pending
}

static void start(const screen_fx_req_t *r) {
    const uint32_t now = timer_read32();
    s_req = *r;
    s_half = !(s_req.flags & SCREEN_FX_FLAGS_DOUBLE) ? 4 : (s_req.flags & SCREEN_FX_FLAG_QUAD) ? 16 : 8;
    if (s_req.flags & SCREEN_FX_FLAG_EPX) {   // once per start, not per draw
        for (uint8_t n = 0; n < s_req.n_sprites; ++n)
            if (s_req.flags & SCREEN_FX_FLAG_DOUBLE(n)) screen_fx_epx2(s_req.sprites[n], s_epx[n]);
    }
    s_rng ^= now ^ (is_left_side() ? 0x9E3779B9u : 0x85EBCA6Bu);
    extent();
    if (is_burst()) {
        new_burst();
    } else {
        for (uint8_t n = 0; n < s_req.count; ++n) respawn(&s_p[n], true);
    }
    // A restart repaints what the last run left, and records where the new particles
    // are, so a key a pending repaint draws with a new sprite is also cleared later.
    const uint64_t now_shown = keys_with_particles();
    s_todo |= s_shown | now_shown;
    s_shown = now_shown;
    s_on   = true;
    s_end  = now + (uint32_t)s_req.secs * 1000u;
    s_next = now;
}

// A new request (a start, or a stop) takes effect.
static void apply_pending(void) {
    screen_fx_req_t r;
    if (take(&r)) {
        if (r.op == SCREEN_FX_OP_START && screen_fx_valid(&r)) start(&r);
        else stop();
    }
}

void screen_fx_overlay(uint8_t disp_idx) {
    // A stop that arrived since the last tick counts already: a flash sends one just
    // before the full redraw that has to show the plain legends.
    apply_pending();
    if (!s_on || disp_idx >= FX_KEYS || paused()) return;
    // Recorded, so a stop before the next frame also wipes this key (a key a spotlight
    // revealed between two frames is not in s_shown yet).
    if (draw_particles(disp_idx)) s_shown |= (uint64_t)1u << disp_idx;
}

void screen_fx_tick(void) {
    apply_pending();
    if (s_on && (int32_t)(timer_read32() - s_end) >= 0) stop();
    if (!s_on && s_todo == 0u) return;
    // Paused: keep the record of the keys with a particle. A ripple repaints only the
    // keys within its radius, so the others are repainted when the effect may draw again.
    if (paused()) {
        s_todo |= s_shown;
        return;
    }
    const uint32_t now = timer_read32();
    if (s_on && s_todo == 0u) {
        if ((int32_t)(now - s_next) < 0) return;
        s_next = now + s_req.frame_ms;
        step();
        const uint64_t now_shown = keys_with_particles();
        s_todo  = s_shown | now_shown;   // where a particle was, and where one is now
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

// Repaint every key still showing a particle, now (the effect is stopped).
static void wipe_all(void) {
    for (uint8_t i = 0; i < FX_KEYS && s_todo != 0u; ++i) {
        const uint64_t bit = (uint64_t)1u << i;
        if (!(s_todo & bit)) continue;
        s_todo &= ~bit;
        repaint(i);
    }
    s_shown = 0;
}

void screen_fx_flash_tick(void) {
    // A start or stop recorded meanwhile, then this half's own stop: the flash halts the
    // normal tick, so a running effect would freeze. This also covers a half that missed
    // the master's stop, or took it after its last redraw.
    apply_pending();
    stop();
    // One key per pass: the flash needs the split link, and display work delays it.
    for (uint8_t i = 0; i < FX_KEYS && s_todo != 0u; ++i) {
        const uint64_t bit = (uint64_t)1u << i;
        if (!(s_todo & bit)) continue;
        s_todo &= ~bit;
        repaint(i);
        break;
    }
    if (s_todo == 0u) s_shown = 0;
}

#else

void screen_fx_overlay(uint8_t disp_idx) { (void)disp_idx; }

void screen_fx_tick(void) {
    screen_fx_req_t r;
    (void)take(&r);   // nothing to draw on this variant
}
static bool can_start(void) { return false; }   // no board geometry on this variant
static void stop(void) {}       // nothing runs on this variant
static void wipe_all(void) {}
void screen_fx_flash_tick(void) {
    screen_fx_req_t r;
    (void)take(&r);
}

#endif

static void reply(uint8_t *data, uint8_t length, bool ok) {
    memset(data, 0, length);
    data[0] = 'P';
    data[1] = SCREEN_FX_CMD;
    data[2] = ok ? '.' : '!';
    raw_hid_send(data, length);
}

void screen_fx_hid(uint8_t *data, uint8_t length) {
    // Parse and check the whole report before anything changes.
    screen_fx_req_t r;
    bool ok = screen_fx_parse(data, length, &r) && (r.op == SCREEN_FX_OP_STOP || can_start());
    if (ok && is_transport_connected()) {
        // The other half gets the same request, or this half does not start it. A lost
        // reply does not prove the other half refused: it may have recorded the start.
        // So after a failed start, send it a stop as well (best effort). Not after a
        // refusal: that half recorded nothing, and a stop would end the effect it is
        // still running (an older v42 half refuses count > 24 and per key).
        const uint8_t ack = send_to_bridge(USER_SYNC_FX_DATA, &r, sizeof r, 10);
        ok = sync_succeeded(ack);
        if (!ok) {
            uprintf("fx: the other half did not confirm the request\n");
            if (r.op == SCREEN_FX_OP_START && ack != SYNC_NACK_REFUSED) {
                screen_fx_req_t off;
                memset(&off, 0, sizeof off);
                off.op = SCREEN_FX_OP_STOP;
                (void)send_to_bridge(USER_SYNC_FX_DATA, &off, sizeof off, 3);
            }
        }
    } else if (!ok) {
        uprintf("fx: refused op %u\n", (unsigned)(length > 2 ? data[2] : 0xFFu));
    }
    if (ok) record(&r);
    reply(data, length, ok);
}

void screen_fx_stop_for_flash(void) {
    screen_fx_req_t off;
    memset(&off, 0, sizeof off);
    off.op = SCREEN_FX_OP_STOP;
    // Also when nothing runs here: a start can still be pending on either half. The
    // other half first; it also stops itself once its staging runs
    // (screen_fx_flash_tick()), so a lost stop costs nothing.
    if (is_transport_connected()) (void)send_to_bridge(USER_SYNC_FX_DATA, &off, sizeof off, 3);
    // This half: take the stop (it replaces a pending start) and clear the keys now,
    // not through the legend redraw, which can be deferred or split over two passes.
    record(&off);
    screen_fx_req_t r;
    (void)take(&r);   // consumes a pending start; stop() below holds either way
    stop();
    wipe_all();
}

void user_sync_fx_data_handler(uint8_t in_len, const void *in_data, uint8_t out_len, void *out_data) {
    if (!(in_len == sizeof(screen_fx_req_t) && in_data != NULL &&
          out_len == sizeof(poly_sync_reply_t) && out_data != NULL)) {
        return;
    }
    const screen_fx_req_t *r = (const screen_fx_req_t *)in_data;
    if (crc32_1byte(&((const uint8_t *)in_data)[4], in_len - 4, 0) != r->crc32) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_CRC32_ERR;
        return;
    }
    // Record only. This runs on the split-protocol thread; the main loop's tick starts it.
    if (!screen_fx_valid(r)) {
        ((poly_sync_reply_t *)out_data)->ack = SYNC_NACK_REFUSED;
        return;
    }
    record(r);
    ((poly_sync_reply_t *)out_data)->ack = SYNC_ACK;
}
