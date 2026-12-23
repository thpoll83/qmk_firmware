// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/user_lang_output.h: the stored outputs of a user language (HID cmd 51
// op 6) and what a key press does with them.

#include "gtest/gtest.h"

#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "user_lang_output.h"
}

namespace {

// Written by PolyKybdHost user_lang_outputs.encode(): A types its legends; Y normal
// remaps to Z, Y Shift to Shift+Z; E normal types "ks", E AltGr U+1F600; Quote normal is
// a dead key without and Quote Shift one with an override; the key left of Z on AltGr
// remaps to AltGr+7. The host test pins the same bytes.
const std::vector<uint8_t> kHost = {
    0x50, 0x4B, 0x4C, 0x4F, 0x01, 0x00, 0x5D, 0x00, 0x05, 0x00, 0x00, 0x00, 0x41, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x80, 0x60, 0x1D,
    0x00, 0x61, 0x1D, 0x02, 0xD7, 0x24, 0x40, 0x10, 0x02, 0x6B, 0x00, 0x00, 0x73, 0x00, 0x00, 0x13,
    0x01, 0x00, 0xF6, 0x01, 0xC1, 0x01, 0x09, 0x03, 0x00, 0xF7, 0x0E, 0x9C, 0x0E};

// A section of version 2, written by the same host test: A types its legends, Shift + AltGr
// too; Shift + AltGr on E types "ks", on Y it remaps to Shift+Z, on Quote it is a dead key,
// and the key left of Z only shows a legend.
struct Both {
    alignas(4) uint8_t b[955] = {};
    Both() {
        const uint8_t head[] = {0x50, 0x4B, 0x4C, 0x4F, 2, 0, 0xBB, 0x03, 0x45};
        const uint8_t tail[] = {240, 0x1D, 0x02, 220, 2, 0x6B, 0, 0, 0x73, 0, 0, 0xA3, 0x66, 0x0F, 0xB9};
        memcpy(b, head, sizeof(head));
        b[62] = 0x01; b[63] = 0x01; b[68] = 0x02; b[74] = 0x03;       // the kinds of cells 216..269
        legend(0, 0x104); legend(4, 'x'); legend(48, 0x10004E); legend(53, 0xA6);
        memcpy(b + 940, tail, sizeof(tail));
    }
    void legend(int key, uint32_t cp) { memcpy(b + 76 + key * 16, &cp, 4); }
    bool ok() const { return uout_section_ok(b, sizeof(b)); }
};

enum { KEY_A = 0, KEY_E = 4, KEY_Y = 24, KEY_QUOTE = 48, KEY_ISO = 53 };
constexpr uint8_t KC_Z_ = 0x1D, KC_1_ = 0x1E, KC_7_ = 0x24;

struct Slot {
    std::vector<uint32_t> cells = std::vector<uint32_t>(UOUT_CELLS * ULANG_CELL_WORDS, 0u);
    Slot& legend(int key, int variant, const std::u32string& text) {
        for (size_t i = 0; i < text.size(); i++) cells[(key * 4 + variant) * 4 + i] = text[i];
        return *this;
    }
};

struct Builder {
    std::vector<uint8_t> kinds = std::vector<uint8_t>(UOUT_KINDS_BYTES, 0), lists;
    Builder& kind(int cell, int k) { kinds[cell / 4] |= k << (cell % 4 * 2); return *this; }
    Builder& raw(std::vector<uint8_t> b) { lists.insert(lists.end(), b.begin(), b.end()); return *this; }
    std::vector<uint8_t> bytes() const {
        const uint16_t n = 8 + kinds.size() + lists.size() + 4;
        std::vector<uint8_t> out = {0x50, 0x4B, 0x4C, 0x4F, 1, 0, uint8_t(n), uint8_t(n >> 8)};
        out.insert(out.end(), kinds.begin(), kinds.end());
        out.insert(out.end(), lists.begin(), lists.end());
        out.insert(out.end(), 4, 0);
        return out;
    }
    bool ok() const { auto b = bytes(); return uout_section_ok(b.data(), b.size()); }
};

uout_mods_t mods(const std::string& s) {
    return {s.find('S') != s.npos, s.find('G') != s.npos, s.find('C') != s.npos, s.find('L') != s.npos};
}

// "key", "remap <keycode> <mods>" or the text as code points.
std::string does(const uint8_t* section, const Slot& slot, int key, const std::string& m,
                 uint8_t typing = UOUT_TYPE_ALL) {
    const uout_action_t a = uout_resolve(section, slot.cells.data(), key, mods(m), typing);
    if (a.what == UOUT_DO_KEY) return "key";
    if (a.what == UOUT_DO_DEAD) return "dead " + std::to_string(a.text[0]);
    if (a.what == UOUT_DO_REMAP) return "remap " + std::to_string(a.keycode) + " " + std::to_string(a.mods);
    std::string out;
    for (int i = 0; i < a.n; i++) out += (i ? " " : "") + std::to_string(a.text[i]);
    return out;
}

std::string does(const std::vector<uint8_t>& section, const Slot& slot, int key, const std::string& m,
                 uint8_t typing = UOUT_TYPE_ALL) {
    return does(section.data(), slot, key, m, typing);
}

const Slot kSlot = Slot().legend(KEY_A, 0, U"\u0167").legend(KEY_A, 1, U"\u0166")
                         .legend(KEY_Y, 0, U"z").legend(KEY_Y, 1, U"Z").legend(KEY_E, 0, U"x");

TEST(UserLangOutput, TheHostsBytesAreAccepted) {
    EXPECT_TRUE(uout_section_ok(kHost.data(), kHost.size()));
}

TEST(UserLangOutput, AWrongLengthIsRefused) {
    for (size_t n = 0; n < kHost.size(); n++) {
        std::vector<uint8_t> cut(kHost.begin(), kHost.begin() + n);
        cut.resize(n + 8, 0xFF);
        EXPECT_FALSE(uout_section_ok(cut.data(), n)) << n;
        if (n >= 8) {
            // The length field agrees with the cut: the structure is right only where an
            // override ends (71 lists none, 79 one, 84 two). The CRC refuses those.
            cut[6] = n; cut[7] = n >> 8;
            EXPECT_EQ(uout_section_ok(cut.data(), n), n == 71 + 4 || n == 79 + 4 || n == 84 + 4) << n;
        }
    }
    const std::vector<uint8_t> erased(4096, 0xFF);
    EXPECT_FALSE(uout_section_ok(erased.data(), UOUT_MAX_BYTES));
    EXPECT_FALSE(uout_section_ok(erased.data(), 0xFFFF));
}

TEST(UserLangOutput, TheListsMustMatchTheKinds) {
    EXPECT_TRUE(Builder().ok());
    EXPECT_TRUE(Builder().kind(5, UOUT_REMAP).raw({5, KC_Z_, 0}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_REMAP).ok());                                // no entry
    EXPECT_FALSE(Builder().kind(5, UOUT_REMAP).raw({6, KC_Z_, 0}).ok());             // another cell
    EXPECT_FALSE(Builder().kind(5, UOUT_REMAP).raw({5, 0x03, 0}).ok());              // no key
    EXPECT_FALSE(Builder().kind(5, UOUT_REMAP).raw({5, 0xA5, 0}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_REMAP).raw({5, KC_Z_, 0x01}).ok());          // Ctrl
    EXPECT_TRUE(Builder().kind(5, UOUT_UNICODE).raw({5, 1, 0x41, 0, 0}).ok());
    EXPECT_FALSE(Builder().raw({5, 1, 0x41, 0, 0}).ok());                            // inherit
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).raw({5, 0}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).raw({5, 4, 65, 0, 0, 65, 0, 0, 65, 0, 0, 65, 0, 0}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).raw({5, 2, 0x41, 0, 0}).ok());      // cut off
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).raw({5}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).raw({5, 1, 65, 0, 0, 5, 1, 65, 0, 0}).ok());   // twice
    EXPECT_FALSE(Builder().kind(5, UOUT_UNICODE).kind(4, UOUT_UNICODE)
                     .raw({5, 1, 65, 0, 0, 4, 1, 65, 0, 0}).ok());                   // not sorted
    EXPECT_FALSE(Builder().raw({216, 1, 0x41, 0, 0}).ok());
    EXPECT_TRUE(Builder().kind(5, UOUT_DEAD).raw({5, 1, 0x09, 3, 0}).ok());
    EXPECT_FALSE(Builder().kind(5, UOUT_DEAD).raw({5, 2, 0x09, 3, 0, 0x09, 3, 0}).ok());
}

TEST(UserLangOutput, OnlyTypableCodePoints) {
    for (uint32_t cp : {0x20u, 0x7Eu, 0xA0u, 0xD7FFu, 0xF900u, 0x1F600u, 0xE0100u, 0xEFFFFu}) EXPECT_TRUE(uout_cp_typable(cp)) << cp;
    for (uint32_t cp : {0x0u, 0x1Fu, 0x7Fu, 0x80u, 0x9Fu, 0xD800u, 0xDFFFu, 0xE000u, 0xF8FFu, 0xF0000u, 0x10004Eu, 0x110000u}) {
        EXPECT_FALSE(uout_cp_typable(cp)) << cp;
    }
}

TEST(UserLangOutput, TheLargestSectionIsAccepted) {
    Builder b;
    for (int c = 0; c < 216; c++) b.kind(c, UOUT_UNICODE).raw({uint8_t(c), 3, 65, 0, 0, 66, 0, 0, 67, 0, 0});
    EXPECT_TRUE(b.ok());
    EXPECT_EQ(b.bytes().size(), 2442u);
    EXPECT_EQ(does(b.bytes(), Slot(), KEY_ISO, "G"), "65 66 67");
}

TEST(UserLangOutput, UnicodeTypesTheLegendOrTheOverride) {
    EXPECT_EQ(does(kHost, kSlot, KEY_A, ""), "359");
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "S"), "358");
    EXPECT_EQ(does(kHost, kSlot, KEY_E, ""), "107 115");
    EXPECT_EQ(does(kHost, kSlot, KEY_E, "G"), "128512");
    EXPECT_EQ(does(kHost, kSlot, KEY_E, "S"), "key");          // no output there
}

TEST(UserLangOutput, RemapGivesTheKeyAndItsModifiers) {
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, ""), "remap 29 0");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "S"), "remap 29 2");
    EXPECT_EQ(does(kHost, kSlot, KEY_ISO, "G"), "remap 36 64");
}

TEST(UserLangOutput, ShiftAltGrOfVersion1AndOtherKeysAreThePhysicalKey) {
    EXPECT_EQ(does(kHost, kSlot, KEY_E, "GS"), "key");
    EXPECT_EQ(does(kHost, kSlot, KEY_ISO, "GS"), "key");
    EXPECT_EQ(does(kHost, kSlot, 1, ""), "key");
    EXPECT_EQ(does(kHost, kSlot, 54, ""), "key");
}

TEST(UserLangOutput, ShiftAltGrOfVersion2) {
    const Both both;
    ASSERT_TRUE(both.ok());
    EXPECT_FALSE(uout_has_both(kHost.data()));
    ASSERT_TRUE(uout_has_both(both.b));
    EXPECT_EQ(uout_both_legend(both.b, KEY_A)[0], 0x104u);
    EXPECT_EQ(uout_both_legend(both.b, KEY_ISO)[0], 0xA6u);
    const Slot slot = Slot().legend(KEY_A, 0, U"a").legend(KEY_A, 3, U"\u0105");
    EXPECT_EQ(does(both.b, slot, KEY_A, ""), "97");
    EXPECT_EQ(does(both.b, slot, KEY_A, "G"), "261");
    EXPECT_EQ(does(both.b, slot, KEY_A, "GS"), "260");
    EXPECT_EQ(does(both.b, slot, KEY_E, "GS"), "107 115");          // the override, not its legend
    EXPECT_EQ(does(both.b, slot, KEY_E, "G"), "key");
    EXPECT_EQ(does(both.b, slot, KEY_Y, "GS"), "remap 29 2");
    EXPECT_EQ(does(both.b, slot, KEY_QUOTE, "GS"), "dead 769");
    EXPECT_EQ(does(both.b, slot, KEY_ISO, "GS"), "key");            // a legend without an output
    EXPECT_EQ(does(both.b, slot, KEY_A, "GS", UOUT_TYPE_REMAP), "key");
    EXPECT_EQ(does(both.b, slot, KEY_Y, "GS", UOUT_TYPE_REMAP), "remap 29 2");
}

TEST(UserLangOutput, CellsAbove255) {
    // Left of Z is cell 269, whose number needs the ninth bit of a list entry.
    alignas(4) uint8_t b[952] = {0x50, 0x4B, 0x4C, 0x4F, 2, 0, 0xB8, 0x03};
    b[75] = UOUT_UNICODE << 2;
    const uint8_t text[] = {269 - 256, 0x80 | 2, 'a', 0, 0, 'b', 0, 0};
    memcpy(b + 940, text, sizeof(text));
    ASSERT_TRUE(uout_section_ok(b, 952));
    EXPECT_EQ(does(b, Slot(), KEY_ISO, "GS"), "97 98");
    b[941] = 2;                                                       // cell 13
    EXPECT_FALSE(uout_section_ok(b, 952));
    b[941] = 0x80 | 2;
    b[940] = 270 - 256;                                               // no such cell
    EXPECT_FALSE(uout_section_ok(b, 952));

    memset(b + 940, 0, 12);
    b[6]  = 0xB3;                                                     // 947 bytes: one remap
    b[75] = UOUT_REMAP << 2;
    b[940] = 269 - 256; b[941] = KC_Z_; b[942] = 0x80 | UOUT_MOD_ALTGR;
    ASSERT_TRUE(uout_section_ok(b, 947));
    EXPECT_EQ(does(b, Slot(), KEY_ISO, "GS"), "remap 29 64");
    b[942] = UOUT_MOD_ALTGR;
    EXPECT_FALSE(uout_section_ok(b, 947));
}

TEST(UserLangOutput, DamagedVersion2IsRefused) {
    for (uint32_t n = 0; n < sizeof(Both::b); n++) {
        Both cut;
        cut.b[6] = n; cut.b[7] = n >> 8;
        // Without its override (947 bytes) the structure is right: the CRC refuses that one.
        EXPECT_EQ(uout_section_ok(cut.b, n), n == 943 + 4) << n;
    }
    for (uint32_t cp : {0x07u, 0xD800u, 0x110000u}) {
        Both bad;
        bad.legend(7, cp);
        EXPECT_FALSE(bad.ok()) << cp;
    }
    Both unended;
    unended.b[76 + 15] = 1;                                           // no 0 after the legend
    EXPECT_FALSE(unended.ok());
    Both version;
    version.b[4] = 3;
    EXPECT_FALSE(version.ok());
}

TEST(UserLangOutput, LegendsAloneAreNoOutputs) {
    EXPECT_TRUE(uout_types(kHost.data()));
    EXPECT_TRUE(uout_types(Both().b));
    alignas(4) uint8_t b[944] = {0x50, 0x4B, 0x4C, 0x4F, 2, 0, 0xB0, 0x03};
    b[76] = 'x';
    ASSERT_TRUE(uout_section_ok(b, 944));
    EXPECT_FALSE(uout_types(b));
    b[74] = UOUT_UNICODE;                                             // only a Shift + AltGr cell
    EXPECT_TRUE(uout_types(b));
}

TEST(UserLangOutput, ADeadKeyArmsItsMark) {
    Slot slot = kSlot;
    slot.legend(KEY_QUOTE, 0, U"\U0010004E");
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, ""), "dead 769");
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, "S"), "dead 777");       // the override
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, "", UOUT_TYPE_LEGENDS_US), "dead 769");
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, "", UOUT_TYPE_REMAP), "key");
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, "C"), "key");
    slot.legend(KEY_QUOTE, 0, U"^");
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, ""), "dead 770");
    slot.legend(KEY_QUOTE, 0, U"q");                                // no accent, no mark
    EXPECT_EQ(does(kHost, slot, KEY_QUOTE, ""), "key");
}

TEST(UserLangOutput, ShortcutsFollowARemapAndNotUnicode) {
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "C"), "key");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "C"), "remap 29 0");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "CS"), "remap 29 2");
}

TEST(UserLangOutput, TheTypingModeLimitsTheOutputs) {
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "", UOUT_TYPE_REMAP), "key");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "", UOUT_TYPE_REMAP), "remap 29 0");
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "", UOUT_TYPE_KEYS), "key");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "", UOUT_TYPE_KEYS), "key");
}

TEST(UserLangOutput, CapsLockWithoutALegendActsAsShift) {
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "L"), "358");
    EXPECT_EQ(does(kHost, kSlot, KEY_A, "LS"), "359");
    // The computer's own Caps Lock turns z into Z, so Shift is left out.
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "L"), "remap 29 0");
    EXPECT_EQ(does(kHost, kSlot, KEY_Y, "LS"), "remap 29 2");
    // It does not change a digit.
    const auto digit = Builder().kind(0, UOUT_REMAP).kind(1, UOUT_REMAP).raw({0, KC_1_, 0, 1, KC_7_, 2}).bytes();
    EXPECT_EQ(does(digit, Slot(), 0, "L"), "remap 36 2");
}

TEST(UserLangOutput, ACapsLegendDecides) {
    Slot like_base = kSlot, like_shift = kSlot, own = kSlot;
    like_base.legend(KEY_A, 2, U"\u0167");
    like_shift.legend(KEY_A, 2, U"\u0166");
    own.legend(KEY_A, 2, U"q");
    EXPECT_EQ(does(kHost, like_base, KEY_A, "L"), "359");
    EXPECT_EQ(does(kHost, like_shift, KEY_A, "L"), "358");
    EXPECT_EQ(does(kHost, own, KEY_A, "L"), "key");
    for (const Slot& s : {like_base, like_shift, own}) EXPECT_EQ(does(kHost, s, KEY_A, "LS"), "358");
    const auto caps = Builder().kind(0, UOUT_UNICODE).kind(1, UOUT_UNICODE).kind(2, UOUT_UNICODE).bytes();
    EXPECT_EQ(does(caps, own, KEY_A, "L"), "113");
    EXPECT_EQ(does(caps, own, KEY_A, "LS"), "358");
}

TEST(UserLangOutput, AGlyphOfTheKeyboardOrAnEmptyLegendTypesNothing) {
    const auto s = Builder().kind(0, UOUT_UNICODE).bytes();
    EXPECT_EQ(does(s, Slot().legend(0, 0, U"a\U0010004E"), 0, ""), "key");
    EXPECT_EQ(does(s, Slot().legend(0, 0, U"\uE113"), 0, ""), "key");
    EXPECT_EQ(does(s, Slot(), 0, ""), "key");
    EXPECT_EQ(does(s, Slot().legend(0, 0, U"a\u0301\u0323"), 0, ""), "97 769 803");
}

TEST(UserLangOutput, ImagePages) {
    EXPECT_EQ(uout_image_pages(66), 2u);
    EXPECT_EQ(uout_image_pages(256), 2u);
    EXPECT_EQ(uout_image_pages(257), 3u);
    EXPECT_EQ(uout_image_pages(UOUT_MAX_BYTES), 16u);
}

}  // namespace
