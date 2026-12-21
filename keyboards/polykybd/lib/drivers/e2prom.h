#pragma once

#include "quantum.h"

#include <stdint.h>

// Default layer stored in EEPROM.
layer_state_t persistent_default_layer_get(void);

// Stores the default layer in EEPROM and activates it.
void persistent_default_layer_set(uint16_t default_layer);
