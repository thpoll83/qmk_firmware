// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The "Fireplace" RGB effect's model: a fire that burns on the bottom rows of the
// board and fades out towards the top rows.
//
// Pure (no quantum.h, no rgb_matrix), so a unit test reaches all of it
// (`make test:polykybd_fire_plan`). The firmware binding is the FIREPLACE effect in
// rgb_matrix_kb.inc: it steps the model and paints each LED of its half from the cell
// under the LED.
//
// The grid covers the LED coordinate space of g_led_config (x 0..223, y 0..y_max).
// Row FIRE_ROWS - 1 is the bottom of the board. Each step puts new random heat into
// the bottom row; every other row takes the heat of the row below it (one row per
// step, so the flames rise), spread a little sideways, minus a random cooling. With
// the cooling in fire_plan.c it is a low fire: the thumb row burns, the bottom letter
// row glows now and then, and the rows above stay dark except for a spark that rises
// from the flames now and then.
#pragma once
#include <stdint.h>

#define FIRE_COLS 16
#define FIRE_ROWS 8

typedef struct {
    uint8_t  heat[FIRE_ROWS][FIRE_COLS];
    uint8_t  spark_col, spark_row;   // the one rising spark's cell
    uint8_t  spark_heat;             // 0: no spark flies
    uint8_t  spark_tick;             // steps since it last rose
    uint32_t rng;                    // xorshift32 state, never 0
} fire_state_t;

// Clears the grid and seeds the random numbers (a seed of 0 is replaced).
void fire_init(fire_state_t *s, uint32_t seed);

// One step: new heat at the bottom, every other row rises and cools.
void fire_step(fire_state_t *s);

// The heat under an LED at (x, y) in g_led_config coordinates, the spark's included. y_max is the largest y
// of the variant's LEDs (split72 127, split42 60), so both boards burn on the same rows.
uint8_t fire_heat_at(const fire_state_t *s, uint8_t x, uint8_t y, uint8_t y_max);

// The colour of a heat value: black, deep red, orange, yellow (never white), scaled by
// val (0..255).
void fire_color(uint8_t heat, uint8_t val, uint8_t *r, uint8_t *g, uint8_t *b);

// Milliseconds between two steps for an RGB speed of 0..255: 140 ms at 0, 40 ms at 255.
uint16_t fire_step_ms(uint8_t speed);
