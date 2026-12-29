// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/legend_typing.h: what a key types when the computer has no layout for
// the language on the keycaps (HID cmd 51 op 10, typing modes 3 and 4).

#include "gtest/gtest.h"

#include <string>

extern "C" {
#include "legend_typing.h"
}

namespace {

constexpr uint8_t A = 0x04, E = 0x08, Q = 0x14, Y = 0x1C, Z = 0x1D, K1 = 0x1E, K2 = 0x1F, K7 = 0x24, ENTER = 0x28, SPACE = 0x2C,
                  MINUS = 0x2D, EQUAL = 0x2E, LBRC = 0x2F, RBRC = 0x30, BSLS = 0x31, SCLN = 0x33, GRAVE = 0x35, SLASH = 0x38,
                  ISO = 0x64;

uint8_t mark(uint32_t g, uint32_t out[UOUT_PRESS_TEXT]) {
    const std::u32string text = g == 0xE104 ? U"\u093E" : g == 0xE401 ? U"\u0915\u094D\u0937" : g == 0xE440 ? U"\u0985\u09CD\u09AF\u09BE" : g == 0xFEFB ? U"\u0644\u0627" : U"";
    for (size_t i = 0; i < text.size(); i++) out[i] = text[i];
    return (uint8_t)text.size();
}

uout_mods_t mods(const std::string& s) {
    return {s.find('S') != s.npos, s.find('G') != s.npos, s.find('C') != s.npos, s.find('L') != s.npos};
}

// "key", "remap <keycode> <mods>" or "text <code points>".
std::string press(const std::u32string& legend, uint8_t kc, const std::string& m = "", uint8_t typing = UOUT_TYPE_LEGENDS_US,
                  const std::u32string& plain = U"", bool dead = false) {
    const auto cells = [](const std::u32string& s) { return reinterpret_cast<const uint32_t*>(s.c_str()); };
    const uout_action_t a = ltype_resolve(cells(legend), cells(plain.empty() ? legend : plain), kc, mods(m), typing, dead, mark);
    char b[80];
    if (a.what == UOUT_DO_KEY) return "key";
    if (a.what == UOUT_DO_DEAD) { snprintf(b, sizeof b, "dead %04X", (unsigned)a.text[0]); return b; }
    if (a.what == UOUT_DO_REMAP) { snprintf(b, sizeof b, "remap %02X %u", a.keycode, a.mods); return b; }
    std::string out = "text";
    for (int i = 0; i < a.n; i++) { snprintf(b, sizeof b, " %04X", (unsigned)a.text[i]); out += b; }
    return out;
}

TEST(LegendTyping, UsKeysOfEveryAsciiCharacter) {
    const std::string rows[] = {"abcdefghijklmnopqrstuvwxyz", "ABCDEFGHIJKLMNOPQRSTUVWXYZ", "1234567890", "!@#$%^&*()"};
    uint8_t kc; bool shift;
    for (int r = 0; r < 4; r++) {
        for (size_t i = 0; i < rows[r].size(); i++) {
            ASSERT_TRUE(ltype_us_key(rows[r][i], &kc, &shift)) << rows[r][i];
            EXPECT_EQ(kc, (r < 2 ? A : K1) + i) << rows[r][i];
            EXPECT_EQ(shift, r % 2 == 1) << rows[r][i];
        }
    }
    const struct { char plain, shifted; uint8_t kc; } keys[] = {
        {'-', '_', MINUS}, {'=', '+', EQUAL}, {'[', '{', LBRC}, {']', '}', RBRC}, {'\\', '|', BSLS}, {';', ':', SCLN},
        {'\'', '"', 0x34}, {'`', '~', GRAVE}, {',', '<', 0x36}, {'.', '>', 0x37}, {'/', '?', SLASH}};
    for (const auto& k : keys) {
        ASSERT_TRUE(ltype_us_key(k.plain, &kc, &shift));
        EXPECT_TRUE(kc == k.kc && !shift) << k.plain;
        ASSERT_TRUE(ltype_us_key(k.shifted, &kc, &shift));
        EXPECT_TRUE(kc == k.kc && shift) << k.shifted;
    }
    for (uint32_t cp : {0u, 1u, 0x20u, 0x7Fu, 0xE4u, 0x10041u}) EXPECT_FALSE(ltype_us_key(cp, &kc, &shift)) << cp;
}

TEST(LegendTyping, GermanOverAUsLayout) {
    EXPECT_EQ(press(U"a", A), "key");
    EXPECT_EQ(press(U"A", A, "S"), "key");
    EXPECT_EQ(press(U"z", Y), "remap 1D 0");
    EXPECT_EQ(press(U"Z", Y, "S"), "remap 1D 2");
    EXPECT_EQ(press(U"\u00F6", SCLN), "text 00F6");
    EXPECT_EQ(press(U"/", K7, "S"), "remap 38 0");
    EXPECT_EQ(press(U"\b\b@", Q, "G"), "remap 1F 2");
    EXPECT_EQ(press(U"\u20AC", E, "G"), "text 20AC");
    EXPECT_EQ(press(U"<", ISO), "remap 36 2");
    EXPECT_EQ(press(U"", A, "G"), "key");
}

TEST(LegendTyping, CapsLockOfTheComputerInvertsLetters) {
    EXPECT_EQ(press(U"A", A, "L"), "key");
    EXPECT_EQ(press(U"a", A, "LS"), "key");
    EXPECT_EQ(press(U"Z", Y, "L"), "remap 1D 0");
    EXPECT_EQ(press(U"1", K1, "L"), "key");
    EXPECT_EQ(press(U"\u00D6", SCLN, "L"), "text 00D6");
}

TEST(LegendTyping, AnotherLayoutTakesEverythingAsUnicode) {
    EXPECT_EQ(press(U"a", A, "", UOUT_TYPE_LEGENDS), "text 0061");
    EXPECT_EQ(press(U"a", A, "C", UOUT_TYPE_LEGENDS), "key");
    EXPECT_EQ(press(U"a", ENTER, "", UOUT_TYPE_LEGENDS), "key");
    for (uint8_t t : {UOUT_TYPE_KEYS, UOUT_TYPE_REMAP, UOUT_TYPE_ALL}) EXPECT_EQ(press(U"z", Y, "", t), "key");
}

TEST(LegendTyping, ShortcutsFollowTheKeycap) {
    EXPECT_EQ(press(U"z", Y, "C"), "remap 1D 0");
    EXPECT_EQ(press(U"Z", Y, "CS", UOUT_TYPE_LEGENDS_US, U"z"), "remap 1D 2");
    EXPECT_EQ(press(U"a", A, "C"), "key");
    EXPECT_EQ(press(U"+", RBRC, "C"), "remap 2E 0");
    EXPECT_EQ(press(U"&", K1, "C"), "key");          // French 1: Ctrl+1 stays
    EXPECT_EQ(press(U"\u0444", A, "C"), "key");      // Russian: the physical key
    EXPECT_EQ(press(U"z", Y, "CG"), "key");
}

TEST(LegendTyping, DeadKeys) {
    const auto dead = [](const std::u32string& legend, const std::string& m, bool is_dead = true) {
        return press(legend, EQUAL, m, UOUT_TYPE_LEGENDS_US, U"\U0010004E", is_dead);
    };
    EXPECT_EQ(press(U"\U0010004E", EQUAL), "dead 0301");
    EXPECT_EQ(press(U"\U0010004E", EQUAL, "", UOUT_TYPE_LEGENDS), "dead 0301");
    EXPECT_EQ(press(U"\U0010004E", EQUAL, "C"), "key");
    EXPECT_EQ(dead(U"`", "S"), "dead 0300");                // the Shift level of de-DE
    EXPECT_EQ(dead(U"`", "S", false), "remap 35 0");        // a key that types `
    EXPECT_EQ(dead(U"\f~", "G"), "dead 0303");
    EXPECT_EQ(dead(U"~", "GS"), "dead 0303");
    EXPECT_EQ(dead(U"~", "GS", false), "remap 35 2");
    EXPECT_EQ(dead(U"\u00D8", "GS"), "text 00D8");          // the keycap of another OS: no accent
    EXPECT_EQ(dead(U"", "S"), "key");
    EXPECT_EQ(press(U"\U0010005B", EQUAL), "dead 0342");    // Greek perispomeni
    EXPECT_EQ(press(U"\U00100066", EQUAL), "dead 1FED");    // dialytika and varia
    EXPECT_EQ(press(U"\U0010006C", EQUAL), "dead E005");    // ogonek and macron, the last
    EXPECT_EQ(press(U"\U0010006D", EQUAL), "key");          // not a dead-key glyph
    EXPECT_EQ(press(U"\x19\U0010005D", EQUAL, "S"), "dead 0313");   // shown only while Shift is held
    EXPECT_EQ(press(U"\u12A3", EQUAL, "", UOUT_TYPE_LEGENDS_US, U"", true), "dead 12A3");    // an Ethiopic vowel of Linux
    EXPECT_EQ(press(U"\u12A3", EQUAL), "text 12A3");        // the same letter elsewhere
}

TEST(LegendTyping, GlyphsThatStandForCharacters) {
    EXPECT_EQ(press(U"\uE104", E), "text 093E");
    EXPECT_EQ(press(U"\uE200", E), "key");
    EXPECT_EQ(press(U"\x19\uE401", K7, "S"), "text 0915 094D 0937");      // letters joined into one glyph
    EXPECT_EQ(press(U"\uE440", K1, "S"), "text 0985 09CD 09AF 09BE");
    EXPECT_EQ(press(U"\uE440\uE104", K1, "S"), "key");                   // more than one press can type
    EXPECT_EQ(press(U"\x10ZWNJ", E), "text 200C");
    EXPECT_EQ(press(U"\x19ZWJ", E), "text 200D");
    EXPECT_EQ(press(U"ZWSP", E), "text 200B");
    EXPECT_EQ(press(U",,", E), "text 201E");
    EXPECT_EQ(press(U"\u00B4\u00B4", E), "text 201C");
    EXPECT_EQ(press(U"\u2024\u00B4", LBRC, "S"), "key");                  // a dead key with two accents
    EXPECT_EQ(press(U"--", E), "text 2014");
    EXPECT_EQ(press(U". . .", E), "text 2026");
}

TEST(LegendTyping, ArabicLigaturesAreTypedAsTheirLetters) {
    EXPECT_EQ(press(U"\uFEFB", E), "text 0644 0627");
    EXPECT_EQ(press(U"\uFDFC", E), "text FDFC");                          // the rial sign is one character
    EXPECT_EQ(press(U"\x10LRM", E), "text 200E");
    EXPECT_EQ(press(U"\x19RLM", E, "S"), "text 200F");
}

// The tables have the bracket that the key types; only the drawing mirrors it
// (base/bidi_mirror.h).
TEST(LegendTyping, BracketsAreTypedAsStored) {
    EXPECT_EQ(press(U"(", 0x26, "S", UOUT_TYPE_LEGENDS), "text 0028");
    EXPECT_EQ(press(U")", 0x26, "S", UOUT_TYPE_LEGENDS_US), "remap 27 2");
    EXPECT_EQ(press(U"\u00AB", LBRC, "", UOUT_TYPE_LEGENDS), "text 00AB");
}

TEST(LegendTyping, TheSpaceBarTypesItsSign) {
    EXPECT_EQ(press(U"\u0F0B", SPACE, "", UOUT_TYPE_LEGENDS), "text 0F0B");
    EXPECT_EQ(press(U"ZWNJ", SPACE, "S", UOUT_TYPE_LEGENDS), "text 200C");
    EXPECT_EQ(press(U"\x237D", SPACE, "S", UOUT_TYPE_LEGENDS), "text 00A0");     // the sign of NBSP
    EXPECT_EQ(press(U"\x10ZWSP", SPACE), "text 200B");
    EXPECT_EQ(press(U"NBSP", SPACE, "S"), "text 00A0");
    EXPECT_EQ(press(U"\U0010000A", SPACE), "key");                        // the space icon
    EXPECT_EQ(press(U"\U0010000A", SPACE, "", UOUT_TYPE_LEGENDS), "key");
}

TEST(LegendTyping, ABlankKeyTypesNothing) {
    EXPECT_EQ(press(U" ", RBRC), "text");
    EXPECT_EQ(press(U"\x10  ", RBRC, "S", UOUT_TYPE_LEGENDS), "text");
    EXPECT_EQ(press(U" ", RBRC, "C"), "key");
    EXPECT_EQ(press(U"", RBRC), "key");
}

TEST(LegendTyping, LegendsOfMoreThanOneCharacter) {
    EXPECT_EQ(press(U" \u20AC", K2, "G"), "text 20AC");
    EXPECT_EQ(press(U"[ {", LBRC, "G"), "remap 2F 0");
    EXPECT_EQ(press(U"[ {", LBRC, "GS"), "remap 2F 2");
    EXPECT_EQ(press(U"\u00A8\u2013", MINUS, "GS"), "text 2013");
    EXPECT_EQ(press(U"\u0F71\u0F72", E, "G"), "text 0F71 0F72");
    EXPECT_EQ(press(U"\u0F71\u0F72", E, "GS"), "text 0F71 0F72");
    EXPECT_EQ(press(U"\x1B\u0916\u093C", E, "GS"), "text 0916 093C");   // a letter with a nukta
    EXPECT_EQ(press(U"\u0B22\u0B3C", E, "G"), "text 0B22 0B3C");
    EXPECT_EQ(press(U"\u0F90\u0FB5", E, "S"), "text 0F90 0FB5");
    EXPECT_EQ(press(U"\x17\u064E\f\u0651", E, "G"), "text 064E 0651");   // a vowel mark with a shadda
    EXPECT_EQ(press(U"\u05D5\u05BC", E, "G"), "text 05D5 05BC");         // a Hebrew letter with a point
    EXPECT_EQ(press(U"\u05D5\u05B9", E, "S"), "text 05D5 05B9");
    EXPECT_EQ(press(U"\u064E\u0628", E, "GS"), "text 0628");             // AltGr and Shift + AltGr
    EXPECT_EQ(press(U"\u13E9\u13D9", K7), "text 13E9 13D9");              // a word on one key
    EXPECT_EQ(press(U"\x19\u0648\u0648", E, "S"), "text 0648 0648");
    EXPECT_EQ(press(U"\u13E9\u13D9\u13E9\u13D9\u13E9", K7), "key");
    EXPECT_EQ(press(U"ab", E), "key");
    EXPECT_EQ(press(U"abcdefgh", E), "key");
}

// The legend is the one the keycap shows with Shift and AltGr held.
TEST(LegendTyping, ShiftAndAltGrTypeTheKeycap) {
    EXPECT_EQ(press(U"\u0118", E, "GS"), "text 0118");
    EXPECT_EQ(press(U"\u0118", E, "GS", UOUT_TYPE_LEGENDS), "text 0118");
    EXPECT_EQ(press(U"|", BSLS, "GS"), "remap 31 2");
    EXPECT_EQ(press(U"\x10ZWNJ", E, "GS"), "text 200C");
    EXPECT_EQ(press(U"", E, "GS"), "key");
    EXPECT_EQ(press(U"\u0118", E, "GSC"), "key");
    EXPECT_EQ(press(U"\u0118", E, "GS", UOUT_TYPE_ALL), "key");
}

}  // namespace
