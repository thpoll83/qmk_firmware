// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The part of the real one that user_lang_type.c reads. The rest needs the EEPROM layout.
#pragma once
#include "quantum.h"
#include "base/lang_num.h"

typedef struct {
    poly_lang_t lang;
} poly_sync_t;

const poly_sync_t* get_local_state(void);
