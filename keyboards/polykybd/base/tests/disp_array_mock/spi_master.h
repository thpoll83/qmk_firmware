// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "quantum.h"
typedef int16_t spi_status_t;
static inline spi_status_t spi_write(uint8_t data) { (void)data; return 0; }
static inline spi_status_t spi_transmit(const uint8_t *data, uint16_t length) { (void)data; (void)length; return 0; }
static inline void spi_init(void) {}
static inline bool spi_start(pin_t pin, bool lsb_first, uint8_t mode, uint16_t divisor) { (void)pin; (void)lsb_first; (void)mode; (void)divisor; return true; }
#define SPI_SS_PIN 0
#define SPI_DIVISOR 1
