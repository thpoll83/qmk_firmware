// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What lib/drivers/disp_array.c needs of QMK to draw into its buffer in a host test
// (disp_draw_tests.cpp). Nothing is sent to a display.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "progmem.h"
#include "wait.h"

typedef uint32_t pin_t;
