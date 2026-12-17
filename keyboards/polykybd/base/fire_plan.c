// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "fire_plan.h"

#include <string.h>

// Cooling per row and step: FIRE_COOL_BASE plus 0..FIRE_COOL_RAND-1. About 76 on
// average, so a low fire: heat from the bottom row (140..239) dies out after 2 to 3
// rows. The thumb row burns, the bottom letter row glows now and then, the rows above
// stay dark but for a rising spark.
#define FIRE_COOL_BASE 56
#define FIRE_COOL_RAND 40
// New heat in the bottom row: FIRE_SRC_MIN plus 0..FIRE_SRC_RAND-1, averaged with the
// old value so a column flickers without jumping from dark to full.
#define FIRE_SRC_MIN  140
#define FIRE_SRC_RAND 100
// A spark: while none flies, one step in FIRE_SPARK_ODDS throws one from the top of the
// flames (grid row FIRE_SPARK_ROW) with FIRE_SPARK_HEAT. It rises one row every
// FIRE_SPARK_STEPS steps, drifts one column sideways on a quarter of those moves each way,
// and loses FIRE_SPARK_COOL per row, so it fades from orange to red as it climbs and is
// gone after the top row. It is not written into the grid; fire_heat_at() shows it.
#define FIRE_SPARK_ODDS  64
#define FIRE_SPARK_ROW   (FIRE_ROWS - 3)
#define FIRE_SPARK_HEAT  210
#define FIRE_SPARK_STEPS 3
#define FIRE_SPARK_COOL  22

static uint32_t fire_rand(fire_state_t *s) {
    uint32_t x = s->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

void fire_init(fire_state_t *s, uint32_t seed) {
    memset(s->heat, 0, sizeof(s->heat));
    s->spark_col = s->spark_row = s->spark_heat = s->spark_tick = 0;
    s->rng = seed ? seed : 0x2545F491u;
}

void fire_step(fire_state_t *s) {
    // top to bottom, so each row reads the row below as it was before this step
    for (uint8_t r = 0; r + 1 < FIRE_ROWS; r++) {
        const uint8_t *below = s->heat[r + 1];
        for (uint8_t c = 0; c < FIRE_COLS; c++) {
            uint8_t  l   = below[c > 0 ? c - 1 : c];
            uint8_t  rr  = below[c + 1 < FIRE_COLS ? c + 1 : c];
            uint16_t sum = 2u * below[c] + l + rr;   // at most 1020
            uint16_t v   = sum / 4u;
            uint16_t cool = FIRE_COOL_BASE + (uint16_t)(fire_rand(s) % FIRE_COOL_RAND);
            s->heat[r][c] = v > cool ? (uint8_t)(v - cool) : 0;
        }
    }
    uint8_t *src = s->heat[FIRE_ROWS - 1];
    for (uint8_t c = 0; c < FIRE_COLS; c++) {
        uint16_t fresh = FIRE_SRC_MIN + (uint16_t)(fire_rand(s) % FIRE_SRC_RAND);
        src[c] = (uint8_t)((src[c] + fresh) / 2u);
    }
    if (s->spark_heat) {
        if (++s->spark_tick >= FIRE_SPARK_STEPS) {
            s->spark_tick = 0;
            if (s->spark_row == 0 || s->spark_heat <= FIRE_SPARK_COOL) {
                s->spark_heat = 0;   // out of the top, or burnt out
            } else {
                uint32_t d = fire_rand(s) % 4u;
                if (d == 0 && s->spark_col > 0) s->spark_col--;
                if (d == 1 && s->spark_col + 1 < FIRE_COLS) s->spark_col++;
                s->spark_row--;
                s->spark_heat -= FIRE_SPARK_COOL;
            }
        }
    } else if (fire_rand(s) % FIRE_SPARK_ODDS == 0) {
        s->spark_col  = (uint8_t)((fire_rand(s) >> 8) % FIRE_COLS);
        s->spark_row  = FIRE_SPARK_ROW;
        s->spark_heat = FIRE_SPARK_HEAT;
        s->spark_tick = 0;
    }
}

uint8_t fire_heat_at(const fire_state_t *s, uint8_t x, uint8_t y, uint8_t y_max) {
    uint8_t c = (uint8_t)(((uint16_t)x * FIRE_COLS) / 224u);
    if (c >= FIRE_COLS) c = FIRE_COLS - 1;
    if (y_max == 0) y_max = 1;
    uint8_t r = (uint8_t)(((uint16_t)y * FIRE_ROWS) / ((uint16_t)y_max + 1u));
    if (r >= FIRE_ROWS) r = FIRE_ROWS - 1;
    uint8_t h = s->heat[r][c];
    if (s->spark_heat && s->spark_row == r && s->spark_col == c && s->spark_heat > h) h = s->spark_heat;
    return h;
}

void fire_color(uint8_t heat, uint8_t val, uint8_t *r, uint8_t *g, uint8_t *b) {
    // red rises first (0..84), then green up to a warm yellow (85..255); blue stays 0
    uint16_t rr = heat < 85 ? (uint16_t)heat * 3u : 255u;
    uint16_t gg = heat < 85 ? 0u : (uint16_t)(heat - 85) * 180u / 170u;   // at most 180
    *r = (uint8_t)(rr * val / 255u);
    *g = (uint8_t)(gg * val / 255u);
    *b = 0;
}

uint16_t fire_step_ms(uint8_t speed) {
    return (uint16_t)(140u - (uint16_t)speed * 100u / 255u);
}
