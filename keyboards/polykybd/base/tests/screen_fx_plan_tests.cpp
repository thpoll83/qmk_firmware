// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/screen_fx_plan.c: parsing and checking cmd 52 (SCREEN EFFECTS), and the
// sideways wobble.

#include <vector>

#include "gtest/gtest.h"

extern "C" {
#include "screen_fx_plan.h"
}

namespace {

// Snow: 18 particles, one sprite, falling 3 px per frame, spawning at the top.
std::vector<uint8_t> snow() {
    std::vector<uint8_t> d(64, 0);
    d[1]  = 52;
    d[2]  = SCREEN_FX_OP_START;
    d[3]  = 18;          // count
    d[4]  = 1;           // sprites
    d[5]  = 0;           // vx
    d[6]  = 12;          // vy, quarter px
    d[7]  = 4;           // jitter
    d[8]  = 1;           // drift
    d[9]  = 16;          // period
    d[10] = SCREEN_FX_SPAWN_TOP;
    d[11] = 0;           // life
    d[12] = SCREEN_FX_FLAG_HALO;
    d[14] = 60;          // secs, LE
    d[16] = 200;         // frame_ms, LE
    const uint8_t cross[8] = {0x00, 0x10, 0x38, 0x10, 0x00, 0, 0, 0};
    for (int i = 0; i < 8; ++i) d[18 + i] = cross[i];
    return d;
}

bool parse(const std::vector<uint8_t> &d, screen_fx_req_t *out = nullptr) {
    screen_fx_req_t r;
    const bool ok = screen_fx_parse(d.data(), (uint8_t)d.size(), &r);
    if (ok && out) *out = r;
    return ok;
}

TEST(ScreenFxPlan, ParsesAStart) {
    screen_fx_req_t r;
    ASSERT_TRUE(parse(snow(), &r));
    EXPECT_EQ(r.op, SCREEN_FX_OP_START);
    EXPECT_EQ(r.count, 18);
    EXPECT_EQ(r.vy, 12);
    EXPECT_EQ(r.secs, 60);
    EXPECT_EQ(r.frame_ms, 200);
    EXPECT_EQ(r.sprites[0][2], 0x38);
}

TEST(ScreenFxPlan, ReadsLittleEndianAndSignedSpeeds) {
    auto d = snow();
    d[14] = 0x2C; d[15] = 0x01;   // 300 s
    d[16] = 0xE8; d[17] = 0x03;   // 1000 ms
    d[5]  = (uint8_t)-32;         // vx -8 px
    screen_fx_req_t r;
    ASSERT_TRUE(parse(d, &r));
    EXPECT_EQ(r.secs, 300);
    EXPECT_EQ(r.frame_ms, 1000);
    EXPECT_EQ(r.vx, -32);
}

TEST(ScreenFxPlan, AStopNeedsOnlyTheOpByte) {
    const std::vector<uint8_t> d = {0, 52, SCREEN_FX_OP_STOP};
    screen_fx_req_t r;
    ASSERT_TRUE(parse(d, &r));
    EXPECT_EQ(r.op, SCREEN_FX_OP_STOP);
}

TEST(ScreenFxPlan, RefusesAShortStartAndUnknownOps) {
    auto d = snow();
    d.resize(49);
    EXPECT_FALSE(parse(d));
    auto e = snow();
    e[2] = 2;
    EXPECT_FALSE(parse(e));
}

TEST(ScreenFxPlan, LimitsAtTheirBoundaries) {
    struct Case { int idx; uint8_t ok, bad; };
    const Case cases[] = {
        {3, 48, 49}, {3, 1, 0},                 // count
        {4, 4, 5}, {4, 1, 0},                   // sprites
        {6, 32, 33},                            // vy
        {7, 16, 17},                            // jitter
        {8, 4, 5},                              // drift
        {9, 4, 3}, {9, 64, 65},                 // period, with drift on
        {12, 1, 4}, {12, 0x11, 0x21},           // flags (2 per key, 0x10.. double: own tests)
        {13, 4, 5},                             // gravity
        {14, 1, 0},                             // secs low byte (high byte 0)
        {16, 100, 99},                          // frame_ms low byte (high byte 0)
    };
    for (const auto &c : cases) {
        auto good = snow();
        good[c.idx] = c.ok;
        EXPECT_TRUE(parse(good)) << "index " << c.idx << " value " << int(c.ok);
        auto bad = snow();
        bad[c.idx] = c.bad;
        EXPECT_FALSE(parse(bad)) << "index " << c.idx << " value " << int(c.bad);
    }
    auto secs = snow();
    secs[14] = 0x2D; secs[15] = 0x01;   // 301 s
    EXPECT_FALSE(parse(secs));
    auto frame = snow();
    frame[16] = 0xE9; frame[17] = 0x03;   // 1001 ms
    EXPECT_FALSE(parse(frame));
    auto fast = snow();
    fast[5] = (uint8_t)-33;
    EXPECT_FALSE(parse(fast));
}

TEST(ScreenFxPlan, PerKeyNeedsSpawnAnywhere) {
    auto d = snow();
    d[12] = SCREEN_FX_FLAG_PER_KEY;
    EXPECT_FALSE(parse(d));   // top: there is no board edge to enter from
    d[10] = SCREEN_FX_SPAWN_ANYWHERE;
    screen_fx_req_t r;
    ASSERT_TRUE(parse(d, &r));
    EXPECT_EQ(r.flags, SCREEN_FX_FLAG_PER_KEY);
    d[12] = SCREEN_FX_FLAG_PER_KEY | SCREEN_FX_FLAG_HALO;
    EXPECT_TRUE(parse(d));
    // Each of these is valid without the flag, and refused with it.
    struct Spawn { uint8_t spawn; int8_t vx, vy; uint8_t life; };
    const Spawn spawns[] = {
        {SCREEN_FX_SPAWN_TOP, 0, 8, 0},    {SCREEN_FX_SPAWN_BOTTOM, 0, -8, 0},
        {SCREEN_FX_SPAWN_LEFT, 8, 0, 0},   {SCREEN_FX_SPAWN_RIGHT, -8, 0, 0},
        {SCREEN_FX_SPAWN_BURST, 8, 0, 20},
    };
    for (const auto &c : spawns) {
        auto e = snow();
        e[10] = c.spawn;
        e[5]  = (uint8_t)c.vx;
        e[6]  = (uint8_t)c.vy;
        e[11] = c.life;
        e[12] = 0;
        EXPECT_TRUE(parse(e)) << "spawn " << int(c.spawn);
        e[12] = SCREEN_FX_FLAG_PER_KEY;
        EXPECT_FALSE(parse(e)) << "spawn " << int(c.spawn);
    }
}

TEST(ScreenFxPlan, DoubleSizeOnlyForSpritesTheRequestHas) {
    auto d = snow();   // one sprite
    d[12] = SCREEN_FX_FLAG_HALO | SCREEN_FX_FLAG_DOUBLE(0);
    screen_fx_req_t r;
    ASSERT_TRUE(parse(d, &r));
    EXPECT_EQ(r.flags, 0x11);
    d[12] = SCREEN_FX_FLAG_DOUBLE(1);   // sprite 1 does not exist
    EXPECT_FALSE(parse(d));
    d[4]  = 4;                          // four sprites: every double bit is allowed
    d[12] = SCREEN_FX_FLAGS_DOUBLE | SCREEN_FX_FLAG_HALO;
    EXPECT_TRUE(parse(d));
    d[4]  = 3;
    EXPECT_FALSE(parse(d));             // bit 7 is sprite 3
    d[12] = (uint8_t)(SCREEN_FX_FLAG_DOUBLE(0) | SCREEN_FX_FLAG_DOUBLE(2));
    EXPECT_TRUE(parse(d));
}

TEST(ScreenFxPlan, FourTimesAndEpxNeedAScaledSprite) {
    auto d = snow();
    const uint8_t flags[] = {SCREEN_FX_FLAG_QUAD, SCREEN_FX_FLAG_EPX,
                             SCREEN_FX_FLAG_QUAD | SCREEN_FX_FLAG_EPX};
    for (uint8_t f : flags) {
        d[12] = f;
        EXPECT_FALSE(parse(d)) << int(f);
        d[12] = (uint8_t)(f | SCREEN_FX_FLAG_DOUBLE(0));
        EXPECT_TRUE(parse(d)) << int(f);
    }
}

TEST(ScreenFxPlan, EpxDoublesALonePixel) {
    const uint8_t in[8] = {0, 0, 0, 0x10, 0, 0, 0, 0};   // (3, 3)
    uint16_t out[16];
    screen_fx_epx2(in, out);
    for (int y = 0; y < 16; ++y) {
        EXPECT_EQ(out[y], (y == 6 || y == 7) ? 0x0300 : 0) << "row " << y;
    }
}

TEST(ScreenFxPlan, EpxRoundsAnInnerCorner) {
    // X .      XX ..       XX ..
    // X X  ->  XX ..  EPX: XX X.   (the dark corner pixel takes its two lit neighbours'
    //          XX XX       XX XX    colour on the shared side)
    //          XX XX       XX XX
    const uint8_t in[8] = {0x80, 0xC0, 0, 0, 0, 0, 0, 0};
    uint16_t out[16];
    screen_fx_epx2(in, out);
    EXPECT_EQ(out[0], 0xC000);
    EXPECT_EQ(out[1], 0xE000);
    EXPECT_EQ(out[2], 0xF000);
    EXPECT_EQ(out[3], 0xF000);
    for (int y = 4; y < 16; ++y) EXPECT_EQ(out[y], 0) << "row " << y;
}

TEST(ScreenFxPlan, EpxKeepsAFullBlock) {
    uint8_t in[8];
    for (auto &r : in) r = 0xFF;
    uint16_t out[16];
    screen_fx_epx2(in, out);
    for (int y = 0; y < 16; ++y) EXPECT_EQ(out[y], 0xFFFF) << "row " << y;
}

TEST(ScreenFxPlan, PeriodIsFreeWithoutDrift) {
    auto d = snow();
    d[8] = 0;
    d[9] = 0;
    EXPECT_TRUE(parse(d));
}

TEST(ScreenFxPlan, AnEdgeSpawnMustMoveOntoTheBoard) {
    struct Case { uint8_t spawn; int8_t vx, vy; bool ok; };
    const Case cases[] = {
        {SCREEN_FX_SPAWN_TOP, 0, 4, true},     {SCREEN_FX_SPAWN_TOP, 0, -4, false},
        {SCREEN_FX_SPAWN_BOTTOM, 0, -4, true}, {SCREEN_FX_SPAWN_BOTTOM, 0, 0, false},
        {SCREEN_FX_SPAWN_LEFT, 4, 0, true},    {SCREEN_FX_SPAWN_LEFT, -4, 0, false},
        {SCREEN_FX_SPAWN_RIGHT, -4, 0, true},  {SCREEN_FX_SPAWN_RIGHT, 4, 0, false},
        {SCREEN_FX_SPAWN_ANYWHERE, 0, 0, true}, {SCREEN_FX_SPAWN_COUNT, 0, 4, false},
        {SCREEN_FX_SPAWN_BURST, 4, 0, false},   // life is 0 in the base request
    };
    for (const auto &c : cases) {
        auto d = snow();
        d[10] = c.spawn;
        d[5]  = (uint8_t)c.vx;
        d[6]  = (uint8_t)c.vy;
        EXPECT_EQ(parse(d), c.ok) << "spawn " << int(c.spawn) << " v " << int(c.vx) << "," << int(c.vy);
    }
}

TEST(ScreenFxPlan, ABurstNeedsASpeedAndALife) {
    auto d = snow();
    d[10] = SCREEN_FX_SPAWN_BURST;
    d[5]  = 10;   // speed
    d[6]  = 0;
    d[11] = 12;   // life
    d[13] = 1;    // gravity
    screen_fx_req_t r;
    ASSERT_TRUE(parse(d, &r));
    EXPECT_EQ(r.spawn, SCREEN_FX_SPAWN_BURST);
    EXPECT_EQ(r.gravity, 1);
    auto no_life = d;
    no_life[11] = 0;
    EXPECT_FALSE(parse(no_life));
    for (int8_t vx : {0, -4}) {
        auto e = d;
        e[5] = (uint8_t)vx;
        EXPECT_FALSE(parse(e)) << int(vx);
    }
}

TEST(ScreenFxPlan, GravityPullsATopSpawnOntoTheBoard) {
    auto d = snow();
    d[6]  = 0;    // vy
    EXPECT_FALSE(parse(d));
    d[13] = 1;    // gravity
    EXPECT_TRUE(parse(d));
    d[6] = (uint8_t)-4;   // moving up: still refused
    EXPECT_FALSE(parse(d));
}

TEST(ScreenFxPlan, ABottomSpawnWithGravityMustRiseOntoTheBoard) {
    auto d = snow();
    d[10] = SCREEN_FX_SPAWN_BOTTOM;
    d[13] = 1;                       // gravity: needs vy^2 >= 384
    d[6]  = (uint8_t)-19;            // 361
    EXPECT_FALSE(parse(d));
    d[6]  = (uint8_t)-20;            // 400
    EXPECT_TRUE(parse(d));
    d[13] = 4;                       // needs 1536: more than 32^2
    d[6]  = (uint8_t)-32;
    EXPECT_FALSE(parse(d));
    d[13] = 0;                       // no gravity: any upward speed
    d[6]  = (uint8_t)-1;
    EXPECT_TRUE(parse(d));
}

TEST(ScreenFxPlan, ARefusalLeavesTheOutputAlone) {
    screen_fx_req_t r;
    memset(&r, 0xAB, sizeof r);
    auto d = snow();
    d[3] = 0;
    EXPECT_FALSE(screen_fx_parse(d.data(), (uint8_t)d.size(), &r));
    EXPECT_EQ(r.count, 0xAB);
}

TEST(ScreenFxPlan, DriftIsATriangleBetweenMinusAndPlusDrift) {
    EXPECT_EQ(screen_fx_drift(0, 16, 5), 0);
    EXPECT_EQ(screen_fx_drift(2, 16, 0), -2);
    EXPECT_EQ(screen_fx_drift(2, 16, 8), 2);
    EXPECT_EQ(screen_fx_drift(2, 16, 16), -2);
    EXPECT_EQ(screen_fx_drift(2, 16, 4), 0);
    for (int age = 0; age < 256; ++age) {
        const int v = screen_fx_drift(4, 7, (uint8_t)age);
        EXPECT_GE(v, -4);
        EXPECT_LE(v, 4);
    }
}

}  // namespace
