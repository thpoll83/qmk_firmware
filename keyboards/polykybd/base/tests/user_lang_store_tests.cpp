// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/user_lang_store.h: the legend cells, the language code, the header
// fields and the order of the copy to the other half (HID cmd 51).

#include "gtest/gtest.h"

#include <cstring>
#include <set>
#include <vector>

extern "C" {
#include "user_lang_store.h"
}

namespace {

TEST(UserLangCell, EmptyAndUpToThreeCodepoints) {
    const uint32_t empty[4] = {0, 0, 0, 0};
    const uint32_t one[4]   = {0x00E4, 0, 0, 0};
    const uint32_t three[4] = {0x0061, 0x0301, 0x0323, 0};
    EXPECT_TRUE(ulang_cell_ok(empty));
    EXPECT_TRUE(ulang_cell_ok(one));
    EXPECT_TRUE(ulang_cell_ok(three));
}

TEST(UserLangCell, NoTerminatorOrGapIsRefused) {
    const uint32_t four[4] = {0x61, 0x62, 0x63, 0x64};   // the last word must be 0
    const uint32_t gap[4]  = {0x61, 0, 0x62, 0};         // packed from the front
    const uint32_t lead[4] = {0, 0x61, 0, 0};
    EXPECT_FALSE(ulang_cell_ok(four));
    EXPECT_FALSE(ulang_cell_ok(gap));
    EXPECT_FALSE(ulang_cell_ok(lead));
}

TEST(UserLangCell, ControlCodesSurrogatesAndOutOfRangeAreRefused) {
    // Below U+0020 are the built-in tables' placement codes (\b, \x06, ...).
    for (uint32_t cp : {0x01u, 0x08u, 0x1Fu, 0x7Fu, 0xD800u, 0xDFFFu, 0x110000u, 0xFFFFFFFFu}) {
        const uint32_t c[4] = {cp, 0, 0, 0};
        EXPECT_FALSE(ulang_cell_ok(c)) << std::hex << cp;
    }
    for (uint32_t cp : {0x20u, 0x7Eu, 0xA0u, 0xD7FFu, 0xE000u, 0x1F600u, 0x10FFFFu}) {
        const uint32_t c[4] = {cp, 0, 0, 0};
        EXPECT_TRUE(ulang_cell_ok(c)) << std::hex << cp;
    }
}

TEST(UserLangCell, ErasedFlashIsNotAValidImage) {
    std::vector<uint32_t> cells(ULANG_KEYS * ULANG_VARIANTS * ULANG_CELL_WORDS, 0xFFFFFFFFu);
    EXPECT_FALSE(ulang_cells_ok(cells.data()));
    std::fill(cells.begin(), cells.end(), 0u);
    EXPECT_TRUE(ulang_cells_ok(cells.data()));
    cells.back() = 0x41;   // the last cell's terminator
    EXPECT_FALSE(ulang_cells_ok(cells.data()));
}

TEST(UserLangCode, TextIsTheCodeWithADash) {
    uint32_t t[6];
    ulang_code_text(t, "kwGB");
    const uint32_t want[6] = {'k', 'w', '-', 'G', 'B', 0};
    for (int i = 0; i < 6; i++) EXPECT_EQ(t[i], want[i]);
}

TEST(UserLangCode, LowerLowerUpperUpper) {
    EXPECT_TRUE(ulang_code_ok("deDE"));
    EXPECT_TRUE(ulang_code_ok("euES"));
    EXPECT_FALSE(ulang_code_ok("DEde"));
    EXPECT_FALSE(ulang_code_ok("de-D"));
    EXPECT_FALSE(ulang_code_ok("de\0E"));
    EXPECT_EQ(ulang_code_u32("enUS"), 0x656E5553u);   // the form decode_lang() returns
}

ulang_header_t valid_header(uint8_t slot) {
    ulang_header_t h;
    std::memset(&h, 0, sizeof(h));
    h.magic     = ULANG_MAGIC;
    h.version   = ULANG_VERSION;
    h.slot      = slot;
    std::memcpy(h.code, "kwGB", 4);
    h.base_lang = ULANG_NO_BASE;
    h.flag_lang = ULANG_NO_BASE;
    ulang_code_text(h.code_text, h.code);
    return h;
}

TEST(UserLangHeader, FieldsMustMatchTheSlotAndTheOverrideFlag) {
    ulang_header_t h = valid_header(2);
    EXPECT_TRUE(ulang_header_fields_ok(&h, 2));
    EXPECT_FALSE(ulang_header_fields_ok(&h, 1));          // another slot's sector
    h.flags = ULANG_FLAG_OVERRIDE;                         // override needs a base
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));
    h.base_lang = 1;
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));          // an override shows its base's flag
    h.flag_lang = 1;
    EXPECT_TRUE(ulang_header_fields_ok(&h, 2));
    h.flags = 0;                                           // a base without override
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));
    h = valid_header(0);
    h.flags = 0x80;                                        // unknown flag
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.version = ULANG_VERSION + 1;
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.code_text[3] = 'X';                                  // text that is not the code
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.magic = 0xFFFFFFFFu;                                 // begun, never committed
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    std::memset(&h, 0xFF, sizeof(h));                      // erased sector
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
}

TEST(UserLangCase, CapitalOfSmallLetter) {
    EXPECT_TRUE(ulang_case_pair(U'a', U'A'));
    EXPECT_TRUE(ulang_case_pair(U'\u00e9', U'\u00c9'));      // é É
    EXPECT_TRUE(ulang_case_pair(U'\u0101', U'\u0100'));      // ā Ā
    EXPECT_TRUE(ulang_case_pair(U'\u013e', U'\u013d'));      // ľ Ľ: capital is odd
    EXPECT_TRUE(ulang_case_pair(U'\u017e', U'\u017d'));      // ž Ž
    EXPECT_TRUE(ulang_case_pair(U'\u03c9', U'\u03a9'));      // ω Ω
    EXPECT_TRUE(ulang_case_pair(U'\u0436', U'\u0416'));      // ж Ж
    EXPECT_TRUE(ulang_case_pair(U'\u0451', U'\u0401'));      // ё Ё
    EXPECT_TRUE(ulang_case_pair(U'\u1ecd', U'\u1ecc'));      // ọ Ọ
    EXPECT_TRUE(ulang_case_pair(U'\u1e45', U'\u1e44'));      // ṅ Ṅ
    EXPECT_TRUE(ulang_case_pair(U'\u1eff', U'\u1efe'));      // ỿ Ỿ: last pair of the block
    EXPECT_FALSE(ulang_case_pair(U'\u1e9b', U'\u1e9a'));     // ẛ ẚ: not a pair
    EXPECT_FALSE(ulang_case_pair(U'\u1ecc', U'\u1ecb'));     // a capital is not a small letter
    EXPECT_FALSE(ulang_case_pair(U'a', U'\u03a9'));           // a Ω: a preview to draw
    EXPECT_FALSE(ulang_case_pair(U'1', U'!'));
    EXPECT_FALSE(ulang_case_pair(U'\u00f7', U'\u00d7'));     // ÷ ×: not letters
    EXPECT_FALSE(ulang_case_pair(U'\u0100', U'\u00ff'));     // a capital is not a small letter
    EXPECT_FALSE(ulang_case_pair(U'\u0131', U'\u0130'));     // dotless ı: not a plain pair
}

TEST(UserLangLayout, OneSectorPerSlot) {
    EXPECT_EQ(ULANG_CELLS_BYTES, 3456u);
    EXPECT_EQ(ULANG_IMAGE_BYTES, 3712u);
    EXPECT_EQ(ULANG_IMAGE_PAGES, 15u);
    EXPECT_LE(ULANG_IMAGE_PAGES * ULANG_PAGE_BYTES, ULANG_SECTOR_BYTES);
}

TEST(UserLangCopy, EveryByteOnceHeaderPageLast) {
    const uint32_t chunk = 32;
    std::set<uint32_t> seen;
    uint32_t i = 0, off = 0, len = 0, last_off = 0;
    while (ulang_copy_step(i, chunk, &off, &len)) {
        EXPECT_EQ(len, chunk);
        for (uint32_t b = off; b < off + len; b++) EXPECT_TRUE(seen.insert(b).second) << b;
        last_off = off;
        i++;
    }
    EXPECT_EQ(i, ULANG_IMAGE_PAGES * (ULANG_PAGE_BYTES / chunk));
    EXPECT_EQ(seen.size(), ULANG_IMAGE_PAGES * ULANG_PAGE_BYTES);
    // The first message is the first legend page; the last ones are page 0.
    ASSERT_TRUE(ulang_copy_step(0, chunk, &off, &len));
    EXPECT_EQ(off, ULANG_PAGE_BYTES);
    EXPECT_LT(last_off, ULANG_PAGE_BYTES);
    // Within a page the offsets rise in order: the receiver accepts no other order.
    uint32_t prev = 0;
    for (uint32_t k = 0; k < ULANG_PAGE_BYTES / chunk; k++) {
        ASSERT_TRUE(ulang_copy_step(k, chunk, &off, &len));
        if (k) EXPECT_EQ(off, prev + chunk);
        prev = off;
    }
}

TEST(UserLangRebase, ASlotMovesWithTheBuiltInCount) {
    // 203 built-ins before set 2, 223 after: slot 0..2 was 203..205, is 223..225.
    EXPECT_EQ(ulang_rebase(203, 203, 223), 223);
    EXPECT_EQ(ulang_rebase(205, 203, 223), 225);
    EXPECT_EQ(ulang_rebase(223, 223, 223), 223);   // same build: unchanged
}

TEST(UserLangRebase, RunningItTwiceChangesNothing) {
    // A power cut after the moved numbers are written but before the new base is:
    // the next boot moves the already-moved numbers again.
    for (unsigned v = 0; v < 0xFF; v++) {
        const uint8_t once = ulang_rebase((uint8_t)v, 203, 223);
        if (once == 0xFF) continue;
        EXPECT_EQ(ulang_rebase(once, 203, 223), once) << "stored " << v;
    }
}

TEST(UserLangRebase, ABuiltInKeepsItsNumber) {
    EXPECT_EQ(ulang_rebase(0, 203, 223), 0);
    EXPECT_EQ(ulang_rebase(202, 203, 223), 202);
}

TEST(UserLangRebase, ANumberWithNoLanguageIsRefused) {
    EXPECT_EQ(ulang_rebase(206, 203, 223), 0xFF);   // past the old slots
    EXPECT_EQ(ulang_rebase(0xFF, 203, 223), 0xFF);
    // An older build reading a newer build's numbers: its slots move down, and a
    // built-in it does not have names nothing.
    EXPECT_EQ(ulang_rebase(224, 223, 203), 204);
    EXPECT_EQ(ulang_rebase(210, 223, 203), 0xFF);
    // ...and 203..205, the new slot range there, are built-ins of the newer build
    // (Akan, Ewe, Fula), not slots.
    EXPECT_EQ(ulang_rebase(203, 223, 203), 0xFF);
    EXPECT_EQ(ulang_rebase(205, 223, 203), 0xFF);
}

TEST(UserLangCheck, ChangesWithTheLanguageAndEachRecent) {
    uint8_t mru[12] = {0};
    const uint16_t base = ulang_lang_check(203, mru, 12);
    EXPECT_NE(ulang_lang_check(204, mru, 12), base);   // an older firmware saved another language
    mru[11] = 1;
    EXPECT_NE(ulang_lang_check(203, mru, 12), base);   // ...or changed a recent
    mru[11] = 0;
    EXPECT_EQ(ulang_lang_check(203, mru, 12), base);
}

TEST(UserLangCheck, AnOldFirmwareSelectionPrependedToTheRecentsIsSeen) {
    // An older firmware selects slot 203 and puts it first in the recents.
    uint8_t before[12] = {2, 1, 76};
    uint8_t after[12]  = {204, 2, 1, 76};
    EXPECT_NE(ulang_lang_check(1, before, 12), ulang_lang_check(203, after, 12));
}

// Boot after a save (save_user_settings, then save_user_mru_if_dirty) of a 223-language
// build: the documented results at each write boundary (state.h, lang_check).
TEST(UserLangBoot, ACompleteSaveKeepsTheBuiltInLanguage) {
    uint8_t mru[12] = {204};                                  // recent: Akan (203 + 1)
    const uint16_t check = ulang_lang_check(203, mru, 12);
    const uint8_t was = ulang_stored_base(true, 223, check, 203, mru, 12, 203);
    EXPECT_EQ(was, 223);
    EXPECT_EQ(ulang_rebase(203, was, 223), 203);              // still Akan
}

TEST(UserLangBoot, ASaveCutAfterTheLanguageReadsAkanAsASlot) {
    // The new language (203, Akan) and its check are written; the recents are not.
    uint8_t ram_mru[12]    = {204};
    uint8_t stored_mru[12] = {1};                              // the old recents (en-US)
    const uint16_t check = ulang_lang_check(203, ram_mru, 12);
    const uint8_t was = ulang_stored_base(true, 223, check, 203, stored_mru, 12, 203);
    EXPECT_EQ(was, 203);                                       // the check does not match
    EXPECT_EQ(ulang_rebase(203, was, 223), 223);               // documented limit: slot 0
    EXPECT_EQ(ulang_rebase(0, was, 223), 0);                   // en-US is unchanged
}

TEST(UserLangBoot, AnOlderFirmwareSaveIsReadAsUnmarked) {
    uint8_t mru[12] = {0};
    const uint16_t stale = ulang_lang_check(0, mru, 12);       // stamped with en-US
    const uint8_t was = ulang_stored_base(true, 223, stale, 203, mru, 12, 203);
    EXPECT_EQ(was, 203);                                       // old firmware chose slot 0
    EXPECT_EQ(ulang_rebase(203, was, 223), 223);               // ...which is slot 0 here
}

}  // namespace
