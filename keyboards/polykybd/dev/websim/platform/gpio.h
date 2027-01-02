// The GPIO macros of platforms/gpio.h, on a pin array (websim.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "pin_defs.h"
void websim_pin_mode(pin_t pin, bool output, bool pullup);
void websim_pin_write(pin_t pin, bool level);
bool websim_pin_read(pin_t pin);
#define gpio_set_pin_input(pin) websim_pin_mode((pin), false, false)
#define gpio_set_pin_input_high(pin) websim_pin_mode((pin), false, true)
#define gpio_set_pin_input_low(pin) websim_pin_mode((pin), false, false)
#define gpio_set_pin_output_push_pull(pin) websim_pin_mode((pin), true, false)
#define gpio_set_pin_output_open_drain(pin) websim_pin_mode((pin), true, false)
#define gpio_set_pin_output(pin) gpio_set_pin_output_push_pull(pin)
#define gpio_write_pin_high(pin) websim_pin_write((pin), true)
#define gpio_write_pin_low(pin) websim_pin_write((pin), false)
#define gpio_write_pin(pin, level) websim_pin_write((pin), (level))
#define gpio_read_pin(pin) websim_pin_read(pin)
#define gpio_toggle_pin(pin) websim_pin_write((pin), !websim_pin_read(pin))
