#include "spi_helper.h"
#include QMK_KEYBOARD_H

void spi_hw_setup(void) {
}

void spi_prepare_commands(void) {
    gpio_set_pin_output(SPI_DC_PIN);
    gpio_write_pin_low(SPI_DC_PIN);
}

void spi_prepare_data(void) {
    gpio_set_pin_output(SPI_DC_PIN);
    gpio_write_pin_high(SPI_DC_PIN);
}

