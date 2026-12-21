/* Copyright 2019
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "quantum.h"

void sr_hw_setup(void);

// Resets the shift register with a low pulse on SR_NMR_PIN.
void sr_init(void);

// Shifts in one 1 bit, then latches.
void sr_shift_once_latch(void);

void sr_shift_out_0_latch(uint8_t times);

// Shifts out one byte, then latches it to the outputs.
void sr_shift_out_latch(uint8_t val);

void sr_shift_out_buffer_latch(const uint8_t* val, uint8_t len);
