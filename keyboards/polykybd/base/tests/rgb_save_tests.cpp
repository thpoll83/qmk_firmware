// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/rgb_save.h: which on/off state a save of the key lighting stores (v57).

#include "gtest/gtest.h"

extern "C" {
#include "rgb_save.h"
}

namespace {

TEST(RgbSave, TheWireValuesAreFixed) {
    EXPECT_EQ(RGB_SAVE_OFF, 0);
    EXPECT_EQ(RGB_SAVE_ON, 1);
    EXPECT_EQ(RGB_SAVE_KEEP, 2);
    EXPECT_EQ(RGB_SAVE_COUNT, 3);
}

TEST(RgbSave, AnExplicitSwitchIsStoredWhateverTheMatrixShows) {
    for (int bits = 0; bits < 8; ++bits) {
        EXPECT_FALSE(rgb_save_enabled(RGB_SAVE_OFF, bits & 1, bits & 2, bits & 4)) << bits;
        EXPECT_TRUE(rgb_save_enabled(RGB_SAVE_ON, bits & 1, bits & 2, bits & 4)) << bits;
    }
}

TEST(RgbSave, KeepStoresWhatTheMatrixShowsWhileTheDisplaysAreOn) {
    EXPECT_TRUE(rgb_save_enabled(RGB_SAVE_KEEP, true, true, false));
    EXPECT_FALSE(rgb_save_enabled(RGB_SAVE_KEEP, false, true, true));
}

TEST(RgbSave, KeepStoresTheUsersChoiceWhileTheDisplaysAreDark) {
    EXPECT_TRUE(rgb_save_enabled(RGB_SAVE_KEEP, false, false, true));
    EXPECT_FALSE(rgb_save_enabled(RGB_SAVE_KEEP, false, false, false));
    EXPECT_TRUE(rgb_save_enabled(RGB_SAVE_KEEP, true, false, false));
}

}  // namespace
