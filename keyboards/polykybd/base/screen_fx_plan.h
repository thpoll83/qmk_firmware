// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The pure part of cmd 52 (SCREEN EFFECTS, protocol v42): the request layout, its limits,
// the parse and check of a HID report, and the sideways wobble. No QMK dependency, so the
// unit tests (base/tests/screen_fx_plan_tests.cpp) build it on the host. The engine that
// draws is features/anim/screen_fx.c.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define SCREEN_FX_CMD         52u
#define SCREEN_FX_OP_STOP     0u
#define SCREEN_FX_OP_START    1u

// Limits (maintainer, 2026-12-11).
#define SCREEN_FX_MAX_SECS     300u   // one start runs at most 5 minutes
#define SCREEN_FX_MAX_SPRITES  4u     // 8x8 px, 1 bit per pixel
#define SCREEN_FX_MAX_COUNT    48u    // particles per half (8 B of RAM each)
#define SCREEN_FX_MIN_FRAME_MS 100u
#define SCREEN_FX_MAX_FRAME_MS 1000u
#define SCREEN_FX_MAX_SPEED    32     // quarter pixels per frame (8 px)
#define SCREEN_FX_MAX_JITTER   16u    // quarter pixels per frame
#define SCREEN_FX_MAX_DRIFT    4u     // px of sideways wobble
#define SCREEN_FX_MIN_PERIOD   4u     // frames per wobble
#define SCREEN_FX_MAX_PERIOD   64u
#define SCREEN_FX_MAX_GRAVITY  4u     // quarter pixels per frame added to vy every frame (1 px)
// A bottom spawn with gravity starts 8 px below the board and must rise at least this far
// (8 px to the board plus one key height), or gravity turns it back before it shows.
#define SCREEN_FX_MIN_RISE_PX  48

enum screen_fx_spawn {
    SCREEN_FX_SPAWN_TOP = 0,      // needs vy > 0
    SCREEN_FX_SPAWN_BOTTOM,       // needs vy < 0
    SCREEN_FX_SPAWN_LEFT,         // needs vx > 0
    SCREEN_FX_SPAWN_RIGHT,        // needs vx < 0
    SCREEN_FX_SPAWN_ANYWHERE,     // a new random place; with life > 0 for twinkling
    SCREEN_FX_SPAWN_BURST,        // all from one random point, each in a random direction at
                                  // speed vx (> 0) plus jitter; needs life > 0. When every
                                  // particle's life is over, a new burst starts elsewhere.
    SCREEN_FX_SPAWN_COUNT
};

#define SCREEN_FX_FLAG_HALO    0x01u   // a black ring around each sprite pixel, over a legend
// Every particle shows on every key, each key at its own fixed offset, and wraps around
// inside the key: `count` particles give `count` flakes per key (a snowstorm). Positions
// are key pixels, so the speeds point the same way on a rotated thumb key. Needs spawn
// ANYWHERE: there is no board edge to enter from.
#define SCREEN_FX_FLAG_PER_KEY 0x02u
// Bit 2: the scaled sprites (bits 4..7) are 4x (32x32 px) instead of 2x.
// Bit 3: the scaled sprites use EPX instead of plain pixel doubling: diagonal edges get
// steps of half the size. At 4x the EPX 2x picture is doubled. Bits 2 and 3 need at
// least one scaled sprite.
#define SCREEN_FX_FLAG_QUAD    0x04u
#define SCREEN_FX_FLAG_EPX     0x08u
// Bits 4..7: sprite 0..3 is scaled (2x, 16x16 px; 4x with bit 2). Only for a sprite the
// request has (n_sprites).
#define SCREEN_FX_FLAG_DOUBLE(n) ((uint8_t)(0x10u << (n)))
#define SCREEN_FX_FLAGS_DOUBLE   0xF0u
#define SCREEN_FX_FLAGS_KNOWN    0xFFu

// The request, as cmd 52 carries it from byte [2] on (after the 4 CRC bytes here) and
// as USER_SYNC_FX_DATA sends it to the other half. Little-endian, padding-free.
typedef struct {
    uint32_t crc32;          // send_to_bridge() fills it; the HID report has no CRC
    uint8_t  op;             // [2]  SCREEN_FX_OP_*
    uint8_t  count;          // [3]  particles, 1..SCREEN_FX_MAX_COUNT
    uint8_t  n_sprites;      // [4]  1..SCREEN_FX_MAX_SPRITES; a particle picks one at random
    int8_t   vx;             // [5]  quarter px per frame, -MAX_SPEED..MAX_SPEED (burst: the speed, > 0)
    int8_t   vy;             // [6]  (positive is down)
    uint8_t  jitter;         // [7]  0..MAX_JITTER added to each particle's speed, per axis
    uint8_t  drift;          // [8]  0..MAX_DRIFT px of sideways wobble
    uint8_t  period;         // [9]  frames per wobble, MIN_PERIOD..MAX_PERIOD (when drift > 0)
    uint8_t  spawn;          // [10] screen_fx_spawn
    uint8_t  life;           // [11] frames until a particle respawns; 0 = until it leaves
    uint8_t  flags;          // [12] SCREEN_FX_FLAG_*
    uint8_t  gravity;        // [13] 0..MAX_GRAVITY quarter px per frame added to vy each frame
    uint16_t secs;           // [14..15] 1..SCREEN_FX_MAX_SECS
    uint16_t frame_ms;       // [16..17] MIN_FRAME_MS..MAX_FRAME_MS
    uint8_t  sprites[SCREEN_FX_MAX_SPRITES][8];   // [18..49] row by row, bit 7 = left pixel
} screen_fx_req_t;

// (screen_fx_plan.c asserts the size: 52 bytes, padding-free.)

// Parse cmd 52 from a HID report (data[1] is the command, the request starts at [2]) into
// `out` and check every field. A stop is accepted as [2] = 0 alone. Returns false, with
// `out` untouched, for a short report or any field out of range: nothing may change then.
bool screen_fx_parse(const uint8_t *data, uint8_t length, screen_fx_req_t *out);

// The same checks on a request that came another way (the split transaction).
bool screen_fx_valid(const screen_fx_req_t *r);

// EPX (Scale2x): an 8x8 sprite (bit 7 = left pixel) to 16x16, bit 15 = left pixel. A
// neighbour outside the sprite repeats the edge pixel.
void screen_fx_epx2(const uint8_t in[8], uint16_t out[16]);

// Sideways wobble in px for a particle of `age` frames: a triangle wave from -drift to
// +drift over `period` frames. 0 when drift is 0.
int8_t screen_fx_drift(uint8_t drift, uint8_t period, uint8_t age);
