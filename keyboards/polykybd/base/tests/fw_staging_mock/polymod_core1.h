// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replaces modules/polykybd/polymod_core1/polymod_core1.h (ARM instructions) for the
// host build of fw_staging.c, which uses only polymod_core1_owner.h. The mock
// (fw_staging_host.c) implements core1_hold() and core1_release() as a count.
#pragma once
