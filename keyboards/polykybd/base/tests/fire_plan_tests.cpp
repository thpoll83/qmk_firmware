// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "gtest/gtest.h"

extern "C" {
#include "fire_plan.h"
}

#include <cstring>

namespace {

fire_state_t Burning(uint32_t seed, int steps) {
    fire_state_t s;
    fire_init(&s, seed);
    for (int i = 0; i < steps; i++) fire_step(&s);
    return s;
}

double RowMean(const fire_state_t &s, int r) {
    double sum = 0;
    for (int c = 0; c < FIRE_COLS; c++) sum += s.heat[r][c];
    return sum / FIRE_COLS;
}

// The mean heat under the LEDs at one y of split72's g_led_config (LX halves x), over
// many steps: x 0..223 in steps of 15 like a key row.
double LedRowMean(uint8_t y, uint8_t y_max) {
    fire_state_t s = Burning(7, 30);
    double       sum = 0;
    int          n   = 0;
    for (int i = 0; i < 400; i++) {
        fire_step(&s);
        for (int x = 0; x < 224; x += 15) {
            sum += fire_heat_at(&s, (uint8_t)x, y, y_max);
            n++;
        }
    }
    return sum / n;
}

}  // namespace

TEST(FirePlan, InitClearsTheGridAndNeverSeedsZero) {
    fire_state_t s;
    memset(&s, 0xAB, sizeof(s));
    fire_init(&s, 0);
    EXPECT_NE(s.rng, 0u);
    for (int r = 0; r < FIRE_ROWS; r++)
        for (int c = 0; c < FIRE_COLS; c++) EXPECT_EQ(s.heat[r][c], 0) << r << "," << c;
}

TEST(FirePlan, TheSameSeedBurnsTheSameFire) {
    fire_state_t a = Burning(1234, 100), b = Burning(1234, 100), c = Burning(1235, 100);
    EXPECT_EQ(0, memcmp(a.heat, b.heat, sizeof(a.heat)));
    EXPECT_NE(0, memcmp(a.heat, c.heat, sizeof(a.heat)));
}

TEST(FirePlan, TheBottomRowKeepsBurning) {
    fire_state_t s = Burning(99, 20);
    for (int i = 0; i < 500; i++) {
        fire_step(&s);
        for (int c = 0; c < FIRE_COLS; c++) ASSERT_GE(s.heat[FIRE_ROWS - 1][c], 150) << "step " << i << " col " << c;
    }
}

TEST(FirePlan, HeatFallsOffTowardsTheTop) {
    double mean[FIRE_ROWS] = {};
    fire_state_t s = Burning(5, 30);
    for (int i = 0; i < 1000; i++) {
        fire_step(&s);
        for (int r = 0; r < FIRE_ROWS; r++) mean[r] += RowMean(s, r) / 1000;
    }
    for (int r = 0; r + 1 < FIRE_ROWS; r++) EXPECT_LT(mean[r], mean[r + 1]) << "row " << r;
    EXPECT_GT(mean[FIRE_ROWS - 3], 60.0);   // the flames reach the lower rows of keys
    EXPECT_LT(mean[1], 15.0);               // the top rows stay dark but for sparks
    EXPECT_LT(mean[0], 8.0);
}

TEST(FirePlan, Split72KeyRowsBurnFromTheThumbsUp) {
    // split72 LED y values: top row 9, then 33, 58, 83, thumbs 99..127; y_max 127
    double top = LedRowMean(9, 127), r2 = LedRowMean(33, 127), home = LedRowMean(58, 127),
           bottom = LedRowMean(83, 127), thumbs = LedRowMean(118, 127);
    EXPECT_LT(top, r2 + 1.0);
    EXPECT_LT(r2, home);
    EXPECT_LT(home, bottom);
    EXPECT_LT(bottom, thumbs);
    EXPECT_GT(bottom, 60.0);
    EXPECT_LT(top, 10.0);
}

TEST(FirePlan, HeatAtMapsBothVariantsOntoTheSameRows) {
    fire_state_t s;
    fire_init(&s, 1);
    for (int r = 0; r < FIRE_ROWS; r++)
        for (int c = 0; c < FIRE_COLS; c++) s.heat[r][c] = (uint8_t)(r * 16 + c);
    EXPECT_EQ(fire_heat_at(&s, 0, 0, 127), 0);
    EXPECT_EQ(fire_heat_at(&s, 223, 127, 127), (FIRE_ROWS - 1) * 16 + FIRE_COLS - 1);
    EXPECT_EQ(fire_heat_at(&s, 223, 60, 60), (FIRE_ROWS - 1) * 16 + FIRE_COLS - 1);   // split42
    EXPECT_EQ(fire_heat_at(&s, 0, 30, 60) / 16, fire_heat_at(&s, 0, 63, 127) / 16);   // half-way
    EXPECT_EQ(fire_heat_at(&s, 255, 255, 127), (FIRE_ROWS - 1) * 16 + FIRE_COLS - 1);  // clamped
    EXPECT_EQ(fire_heat_at(&s, 0, 0, 0), 0);                                           // no divide by 0
}

TEST(FirePlan, ColoursRunFromBlackThroughRedToYellowNeverWhite) {
    uint8_t r, g, b;
    fire_color(0, 255, &r, &g, &b);
    EXPECT_EQ(r + g + b, 0);
    uint8_t last_r = 0, last_g = 0;
    for (int h = 0; h < 256; h++) {
        fire_color((uint8_t)h, 255, &r, &g, &b);
        EXPECT_EQ(b, 0) << h;
        EXPECT_LE(g, 180) << h;
        EXPECT_LE(g, r) << h;
        EXPECT_GE(r, last_r) << h;
        EXPECT_GE(g, last_g) << h;
        last_r = r;
        last_g = g;
    }
    fire_color(40, 255, &r, &g, &b);
    EXPECT_EQ(g, 0);   // embers are pure red
    fire_color(255, 0, &r, &g, &b);
    EXPECT_EQ(r + g + b, 0);   // value 0 is off
    fire_color(255, 100, &r, &g, &b);
    EXPECT_EQ(r, 100);   // the board's brightness cap scales it
}

TEST(FirePlan, SpeedSetsTheStepTime) {
    EXPECT_EQ(fire_step_ms(0), 140);
    EXPECT_EQ(fire_step_ms(255), 40);
    EXPECT_LT(fire_step_ms(200), fire_step_ms(100));
}
