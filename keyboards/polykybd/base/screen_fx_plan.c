// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
// The pure part of cmd 52 (SCREEN EFFECTS) — see screen_fx_plan.h.

#include "screen_fx_plan.h"
#include <string.h>

// Byte offsets in the HID report.
enum {
    IDX_OP = 2, IDX_COUNT, IDX_NSPRITES, IDX_VX, IDX_VY, IDX_JITTER, IDX_DRIFT, IDX_PERIOD,
    IDX_SPAWN, IDX_LIFE, IDX_FLAGS, IDX_GRAVITY, IDX_SECS, IDX_FRAME = IDX_SECS + 2,
    IDX_SPRITES = IDX_FRAME + 2,
    REPORT_END  = IDX_SPRITES + SCREEN_FX_MAX_SPRITES * 8,
};
_Static_assert(REPORT_END == 50, "a start fits one 64-byte report");
_Static_assert(sizeof(screen_fx_req_t) == 52, "screen_fx_req_t is padding-free");

static bool speed_ok(int8_t v) { return v >= -SCREEN_FX_MAX_SPEED && v <= SCREEN_FX_MAX_SPEED; }

bool screen_fx_valid(const screen_fx_req_t *r) {
    if (r->op == SCREEN_FX_OP_STOP) return true;
    if (r->op != SCREEN_FX_OP_START) return false;
    if (r->count < 1u || r->count > SCREEN_FX_MAX_COUNT) return false;
    if (r->n_sprites < 1u || r->n_sprites > SCREEN_FX_MAX_SPRITES) return false;
    if (!speed_ok(r->vx) || !speed_ok(r->vy)) return false;
    if (r->jitter > SCREEN_FX_MAX_JITTER || r->drift > SCREEN_FX_MAX_DRIFT) return false;
    if (r->drift > 0u && (r->period < SCREEN_FX_MIN_PERIOD || r->period > SCREEN_FX_MAX_PERIOD)) return false;
    if ((r->flags & (SCREEN_FX_FLAG_QUAD | SCREEN_FX_FLAG_EPX)) &&
        !(r->flags & SCREEN_FX_FLAGS_DOUBLE)) {
        return false;   // 4x or EPX with no scaled sprite
    }
    if (r->n_sprites < SCREEN_FX_MAX_SPRITES &&
        (r->flags & SCREEN_FX_FLAGS_DOUBLE) >= SCREEN_FX_FLAG_DOUBLE(r->n_sprites)) {
        return false;   // a double-size bit for a sprite the request does not have
    }
    if ((r->flags & SCREEN_FX_FLAG_PER_KEY) && r->spawn != SCREEN_FX_SPAWN_ANYWHERE) return false;
    if (r->gravity > SCREEN_FX_MAX_GRAVITY) return false;
    if (r->secs < 1u || r->secs > SCREEN_FX_MAX_SECS) return false;
    if (r->frame_ms < SCREEN_FX_MIN_FRAME_MS || r->frame_ms > SCREEN_FX_MAX_FRAME_MS) return false;
    // An edge spawn must move onto the board, or every particle leaves at once and
    // respawns in the same pass, unseen. Gravity pulls a top spawn onto the board too.
    switch (r->spawn) {
        case SCREEN_FX_SPAWN_TOP:      return r->vy > 0 || (r->vy == 0 && r->gravity > 0u);
        case SCREEN_FX_SPAWN_BOTTOM:   // rise = vy^2 / (2 * gravity), in quarter pixels
            return r->vy < 0 && (r->gravity == 0u ||
                                 (int32_t)r->vy * r->vy >=
                                     2 * (int32_t)r->gravity * 4 * SCREEN_FX_MIN_RISE_PX);
        case SCREEN_FX_SPAWN_LEFT:     return r->vx > 0;
        case SCREEN_FX_SPAWN_RIGHT:    return r->vx < 0;
        case SCREEN_FX_SPAWN_ANYWHERE: return true;
        case SCREEN_FX_SPAWN_BURST:    return r->vx > 0 && r->life > 0u;
        default:                       return false;
    }
}

bool screen_fx_parse(const uint8_t *data, uint8_t length, screen_fx_req_t *out) {
    if (data == NULL || out == NULL || length <= IDX_OP) return false;
    screen_fx_req_t r;
    memset(&r, 0, sizeof r);
    r.op = data[IDX_OP];
    if (r.op == SCREEN_FX_OP_STOP) {
        *out = r;
        return true;
    }
    if (length < REPORT_END) return false;
    r.count     = data[IDX_COUNT];
    r.n_sprites = data[IDX_NSPRITES];
    r.vx        = (int8_t)data[IDX_VX];
    r.vy        = (int8_t)data[IDX_VY];
    r.jitter    = data[IDX_JITTER];
    r.drift     = data[IDX_DRIFT];
    r.period    = data[IDX_PERIOD];
    r.spawn     = data[IDX_SPAWN];
    r.life      = data[IDX_LIFE];
    r.flags     = data[IDX_FLAGS];
    r.gravity   = data[IDX_GRAVITY];
    r.secs      = (uint16_t)(data[IDX_SECS] | (data[IDX_SECS + 1] << 8));
    r.frame_ms  = (uint16_t)(data[IDX_FRAME] | (data[IDX_FRAME + 1] << 8));
    memcpy(r.sprites, &data[IDX_SPRITES], sizeof r.sprites);
    if (!screen_fx_valid(&r)) return false;
    *out = r;
    return true;
}

// A neighbour outside the sprite repeats the edge pixel (as Scale2x does), so a shape
// that touches the edge keeps its corners there.
static bool px(const uint8_t in[8], int8_t x, int8_t y) {
    x = x < 0 ? 0 : (x > 7 ? 7 : x);
    y = y < 0 ? 0 : (y > 7 ? 7 : y);
    return (in[y] & (0x80u >> x)) != 0;
}

void screen_fx_epx2(const uint8_t in[8], uint16_t out[16]) {
    memset(out, 0, 16 * sizeof out[0]);
    for (int8_t y = 0; y < 8; ++y) {
        for (int8_t x = 0; x < 8; ++x) {
            const bool p = px(in, x, y);
            const bool a = px(in, x, (int8_t)(y - 1)), b = px(in, (int8_t)(x + 1), y);
            const bool c = px(in, (int8_t)(x - 1), y), d = px(in, x, (int8_t)(y + 1));
            // 1 2   A
            // 3 4  CPB
            //       D
            const bool p1 = (c == a && c != d && a != b) ? a : p;
            const bool p2 = (a == b && a != c && b != d) ? b : p;
            const bool p3 = (d == c && d != b && c != a) ? c : p;
            const bool p4 = (b == d && b != a && d != c) ? d : p;
            const uint16_t l = (uint16_t)(0x8000u >> (2 * x)), r = (uint16_t)(l >> 1);
            if (p1) out[2 * y] |= l;
            if (p2) out[2 * y] |= r;
            if (p3) out[2 * y + 1] |= l;
            if (p4) out[2 * y + 1] |= r;
        }
    }
}

int8_t screen_fx_drift(uint8_t drift, uint8_t period, uint8_t age) {
    if (drift == 0u || period == 0u) return 0;
    const uint8_t t    = (uint8_t)(age % period);
    const uint8_t half = (uint8_t)(period / 2u);
    const uint8_t tri  = t <= half ? t : (uint8_t)(period - t);  // 0..half..0, also for an odd period
    // Scale 0..half to -drift..+drift.
    return (int8_t)(((int16_t)tri * 2 * drift) / (half ? half : 1) - drift);
}
