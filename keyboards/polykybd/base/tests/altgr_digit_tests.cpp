// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/altgr_digit.h: AltGr and a number key on a layout without 1 to 0.

#include "gtest/gtest.h"

#include <string>

extern "C" {
#include "altgr_digit.h"
}

namespace {

constexpr uint8_t K1 = 0x1E, K4 = 0x21, K9 = 0x26, K0 = 0x27, Z = 0x1D, ENTER = 0x28, KP1 = 0x59, KP9 = 0x61, KP0 = 0x62;
constexpr altgr_digits_t ALL = {0x3FF, 0}, BENGALI = {0x3FF, 1u << 3}, CHEROKEE = {0x3F8, 0}, NONE = {0, 0};

// "key" or "<keycode> <modifiers>". Modifiers held: S(hift), G (AltGr), C(ommand), L (Caps Lock).
std::string press(altgr_digits_t t, uint8_t kc, const std::string& held) {
    const auto          has = [&](char c) { return held.find(c) != std::string::npos; };
    const uout_action_t a   = altgr_digit_resolve(t, kc, {has('S'), has('G'), has('C'), has('L')});
    if (a.what == UOUT_DO_KEY) return "key";
    EXPECT_EQ(a.what, UOUT_DO_REMAP);
    char b[16];
    snprintf(b, sizeof b, "%02X %02X", a.keycode, a.mods);
    return b;
}

TEST(AltgrDigit, AltgrTypesTheKeypadDigitWithoutModifiers) {
    for (uint8_t i = 0; i < 10; i++) {
        char want[16];
        snprintf(want, sizeof want, "%02X 00", KP1 + i);
        EXPECT_EQ(press(ALL, (uint8_t)(K1 + i), "G"), want);
        EXPECT_EQ(press(ALL, (uint8_t)(K1 + i), "GL"), want) << "Caps Lock changes nothing";
    }
    EXPECT_EQ(press(ALL, K9, "G"), "61 00");
    EXPECT_EQ(press(ALL, K0, "G"), "62 00");
}

TEST(AltgrDigit, TheKeyStaysWithoutAltgrAndInShortcuts) {
    for (const char* held : {"", "S", "L", "C", "GC", "SGC"}) EXPECT_EQ(press(BENGALI, K4, held), "key") << held;
}

TEST(AltgrDigit, ShiftAltgrTypesTheMovedCharacterOnly) {
    EXPECT_EQ(press(BENGALI, K4, "SG"), "21 40");       // AltGr + 4: the rupee sign
    EXPECT_EQ(press(BENGALI, K1, "SG"), "key");
    EXPECT_EQ(press(ALL, K4, "SG"), "key");
}

TEST(AltgrDigit, OnlyTheMissingDigitsAndTheNumberKeys) {
    EXPECT_EQ(press(CHEROKEE, K1, "G"), "key");         // types 1 itself
    EXPECT_EQ(press(CHEROKEE, K4, "G"), "5C 00");
    EXPECT_EQ(press(NONE, K4, "G"), "key");
    for (uint8_t kc : {Z, ENTER, KP1, (uint8_t)0x64, (uint8_t)0}) EXPECT_EQ(press({0xFFFF, 0xFFFF}, kc, "G"), "key") << int(kc);
}

TEST(AltgrDigit, KeypadDigitKeycodes) {
    EXPECT_TRUE(altgr_digit_is_keypad(KP1) && altgr_digit_is_keypad(KP9) && altgr_digit_is_keypad(KP0));
    EXPECT_FALSE(altgr_digit_is_keypad(KP1 - 1) || altgr_digit_is_keypad(KP0 + 1) || altgr_digit_is_keypad(K1));
}

} // namespace
