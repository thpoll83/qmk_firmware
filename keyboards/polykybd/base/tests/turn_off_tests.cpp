// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/turn_off.h: the display turn-off presets (HID cmd 40, v44), their
// EEPROM encoding, the cmd 40 wire range and the deadline rule.

#include "gtest/gtest.h"

extern "C" {
#include "turn_off.h"
#include "idle_timeout.h"
}

namespace {

TEST(TurnOffPresets, DurationsAreTheAgreedOnes) {
    // Agreed with the maintainer on 2026-12-17: 5, 10, 20 (default), 30, 60 min.
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_5MIN), 5u * 60000u);
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_10MIN), 10u * 60000u);
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_20MIN), 20u * 60000u);
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_30MIN), 30u * 60000u);
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_60MIN), 60u * 60000u);
    EXPECT_EQ(TURN_OFF_COUNT, 5);
}

TEST(TurnOffPresets, TheDefaultIsTheOldConstant) {
    EXPECT_EQ(turn_off_ms_of(POLY_DEFAULT_TURN_OFF), 1200000u);
    EXPECT_EQ(POLY_DEFAULT_TURN_OFF_MS, 1200000u);
}

TEST(TurnOffPresets, OutOfRangeAnswersTheDefaultNeverZero) {
    EXPECT_EQ(turn_off_ms_of(TURN_OFF_COUNT), POLY_DEFAULT_TURN_OFF_MS);
    EXPECT_EQ(turn_off_ms_of(0xFF), POLY_DEFAULT_TURN_OFF_MS);
}

TEST(TurnOffEncoding, AnUnwrittenByteMeansTheDefault) {
    EXPECT_EQ(turn_off_unpack(TURN_OFF_UNSET), POLY_DEFAULT_TURN_OFF);
    EXPECT_EQ(turn_off_unpack(0xFF), POLY_DEFAULT_TURN_OFF);
}

TEST(TurnOffEncoding, EveryPresetRoundTripsAndNeverStoresAsZero) {
    for (uint8_t v = 0; v < TURN_OFF_COUNT; ++v) {
        const uint8_t stored = turn_off_pack(v);
        EXPECT_NE(stored, TURN_OFF_UNSET) << "preset " << int(v);
        EXPECT_EQ(turn_off_unpack(stored), v);
    }
}

TEST(TurnOffEncoding, TheLastStoredValueIsValidAndOneAboveIsNot) {
    EXPECT_EQ(turn_off_unpack(TURN_OFF_COUNT), TURN_OFF_COUNT - 1);
    EXPECT_EQ(turn_off_unpack(TURN_OFF_COUNT + 1), POLY_DEFAULT_TURN_OFF);
}

TEST(TurnOffWire, TheSetRangeIsExactly0x80To0x84) {
    uint8_t v = 0xAA;
    EXPECT_FALSE(turn_off_wire_is_set(0x7F, &v));
    for (uint8_t p = 0; p < TURN_OFF_COUNT; ++p) {
        ASSERT_TRUE(turn_off_wire_is_set(turn_off_wire_set(p), &v));
        EXPECT_EQ(v, p);
    }
    EXPECT_EQ(turn_off_wire_set(0), 0x80);
    EXPECT_EQ(turn_off_wire_set(TURN_OFF_COUNT - 1), 0x84);
    EXPECT_FALSE(turn_off_wire_is_set(0x85, &v));
    EXPECT_FALSE(turn_off_wire_is_set(TURN_OFF_WIRE_QUERY, &v));
    EXPECT_FALSE(turn_off_wire_is_set(IDLE_TIMEOUT_WIRE_QUERY, &v));
}

TEST(TurnOffWire, NoTurnOffValueCollidesWithAnIdleTimeoutValue) {
    // Cmd 40 carries both settings in one byte: every idle timeout preset and its
    // query must stay outside the turn-off range.
    uint8_t v = 0;
    for (uint8_t p = 0; p < IDLE_TIMEOUT_COUNT; ++p) {
        EXPECT_FALSE(turn_off_wire_is_set(p, &v)) << "idle preset " << int(p);
    }
    EXPECT_NE(TURN_OFF_WIRE_QUERY, IDLE_TIMEOUT_WIRE_QUERY);
}

TEST(TurnOffDeadline, ALongTurnOffIsUsedAsIs) {
    EXPECT_EQ(turn_off_deadline_ms(1200000u, 120000u, 10000u), 1200000u);
}

TEST(TurnOffDeadline, ATurnOffBeforeTheFadeEndsWaitsForIt) {
    // Idle 5 min + fade 10 s + 1 s against a 5 min turn-off.
    EXPECT_EQ(turn_off_deadline_ms(300000u, 300000u, 10000u), 311000u);
    // Exactly at the earliest deadline: used as is.
    EXPECT_EQ(turn_off_deadline_ms(311000u, 300000u, 10000u), 311000u);
    EXPECT_EQ(turn_off_deadline_ms(311001u, 300000u, 10000u), 311001u);
}

TEST(TurnOffDeadline, EveryPairLeavesTheFadeAndTheIdleStyleTime) {
    for (uint8_t t = 0; t < TURN_OFF_COUNT; ++t) {
        for (uint8_t i = 0; i < IDLE_TIMEOUT_COUNT; ++i) {
            const uint32_t idle_ms = idle_timeout_ms_of(i);
            const uint32_t d = turn_off_deadline_ms(turn_off_ms_of(t), idle_ms, 10000u);
            EXPECT_GT(d, idle_ms + 10000u) << "turn-off " << int(t) << " idle " << int(i);
            EXPECT_GE(d, turn_off_ms_of(t));
        }
    }
}

}  // namespace
