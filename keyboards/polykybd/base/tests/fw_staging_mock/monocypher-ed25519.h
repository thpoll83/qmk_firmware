// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replaces polymod_monocypher's header for the host build of fw_staging.c. The mock
// returns fw_host.sig_result and records the message it was asked to check. The real
// check has its own suite (polymod_monocypher) and the key policy has
// polykybd_fw_sig_policy.
#pragma once

#include <stddef.h>
#include <stdint.h>

int crypto_ed25519_check(const uint8_t signature[64], const uint8_t public_key[32], const uint8_t *message, size_t message_size);
