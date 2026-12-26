// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/user_lang_store.h: the legend cells, the language tag, the header
// fields and the order of the copy to the other half (HID cmd 51).

#include "gtest/gtest.h"

#include <array>
#include <cstring>
#include <set>
#include <string>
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

// A 9-byte tag from its parts, NUL-padded like the host's tag_record().
std::array<uint8_t, ULANG_TAG_BYTES> tag(const char *lang, const char *script, const char *country) {
    std::array<uint8_t, ULANG_TAG_BYTES> t{};
    std::memcpy(&t[0], lang, std::strlen(lang));
    std::memcpy(&t[3], script, std::strlen(script));
    std::memcpy(&t[7], country, 2);
    return t;
}

TEST(UserLangTag, LanguageScriptCountry) {
    EXPECT_TRUE(ulang_tag_ok(tag("de", "", "DE").data()));
    EXPECT_TRUE(ulang_tag_ok(tag("haw", "", "US").data()));
    EXPECT_TRUE(ulang_tag_ok(tag("sr", "Latn", "RS").data()));
    EXPECT_FALSE(ulang_tag_ok(tag("d", "", "DE").data()));       // one letter
    EXPECT_FALSE(ulang_tag_ok(tag("DE", "", "DE").data()));      // capitals
    EXPECT_FALSE(ulang_tag_ok(tag("de", "latn", "RS").data()));  // script starts with a capital
    EXPECT_FALSE(ulang_tag_ok(tag("de", "LATN", "RS").data()));
    EXPECT_FALSE(ulang_tag_ok(tag("de", "", "de").data()));      // country in capitals
    auto t = tag("de", "", "DE");
    t[4] = 'a';                                                  // script bytes without a script
    EXPECT_FALSE(ulang_tag_ok(t.data()));
    t = tag("de", "", "DE");
    t[2] = 0;
    t[1] = 0;                                                    // language too short
    EXPECT_FALSE(ulang_tag_ok(t.data()));
    std::array<uint8_t, ULANG_TAG_BYTES> erased;
    erased.fill(0xFF);
    EXPECT_FALSE(ulang_tag_ok(erased.data()));
}

TEST(UserLangTag, TextIsLanguageDashCountry) {
    uint32_t t[ULANG_TEXT_WORDS];
    ulang_tag_text(t, tag("haw", "", "US").data());
    const uint32_t want[ULANG_TEXT_WORDS] = {'h', 'a', 'w', '-', 'U', 'S', 0};
    for (uint32_t i = 0; i < ULANG_TEXT_WORDS; i++) EXPECT_EQ(t[i], want[i]);
    ulang_tag_text(t, tag("sr", "Latn", "RS").data());          // the script is not drawn
    const uint32_t want2[ULANG_TEXT_WORDS] = {'s', 'r', '-', 'R', 'S', 0, 0};
    for (uint32_t i = 0; i < ULANG_TEXT_WORDS; i++) EXPECT_EQ(t[i], want2[i]);
}

TEST(UserLangTag, CodePartsSplitAtTheDash) {
    uint32_t text[ULANG_TEXT_WORDS], part[4];
    ulang_tag_text(text, tag("haw", "", "US").data());
    ulang_code_part(text, 0, part);
    EXPECT_EQ(std::u32string(reinterpret_cast<char32_t *>(part)), U"haw");
    ulang_code_part(text, 1, part);
    EXPECT_EQ(std::u32string(reinterpret_cast<char32_t *>(part)), U"US");
    const uint32_t de[] = {'d', 'e', '-', 'D', 'E', 0};   // a built-in's "xx-YY"
    ulang_code_part(de, 0, part);
    EXPECT_EQ(std::u32string(reinterpret_cast<char32_t *>(part)), U"de");
    ulang_code_part(de, 1, part);
    EXPECT_EQ(std::u32string(reinterpret_cast<char32_t *>(part)), U"DE");
    const uint32_t empty[] = {0};                          // an empty slot
    ulang_code_part(empty, 1, part);
    EXPECT_EQ(part[0], 0u);
}

TEST(UserLangCode, FixedCodePerSlot) {
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        char c[4];
        ulang_slot_code(s, c);
        const std::string want = {'q', (char)('a' + s), 'Z', 'Z'};
        EXPECT_EQ(std::string(c, 4), want);
    }
    EXPECT_EQ(ulang_code_u32("enUS"), 0x656E5553u);   // the form decode_lang() returns
}

TEST(UserLangNumbers, FixedAboveEveryBuiltIn) {
    // v51: 16 user languages, 8176 + index, at the top of the language keycode range.
    EXPECT_EQ(ULANG_SLOTS, 16u);
    EXPECT_EQ(ULANG_FIRST_LANG, 8176u);
    EXPECT_EQ(ULANG_FIRST_LANG + ULANG_SLOTS, LANG_KEYCODE_SPAN);
    for (uint8_t i = 0; i < ULANG_SLOTS; i++) {
        EXPECT_EQ(user_lang_number(i), 8176u + i);
        EXPECT_EQ(user_lang_index(user_lang_number(i)), i);
        EXPECT_TRUE(lang_is_user_lang(user_lang_number(i)));
    }
    EXPECT_FALSE(lang_is_user_lang(8175));
    EXPECT_LT(ULANG_FIRST_LANG + ULANG_SLOTS - 1u, (unsigned)LANG_NONE);
}

TEST(UserLangNumbers, ByteFormKeepsTheOldSlotNumbers) {
    // EEPROM and MRU bytes written before v49 still mean the same language: 252..254
    // are 8189..8191, user languages 13..15 since v51.
    for (unsigned b = 0; b < 252u; b++) EXPECT_EQ(lang_from_byte((uint8_t)b), b);
    for (unsigned s = 0; s < 3u; s++) {
        EXPECT_EQ(lang_from_byte((uint8_t)(252u + s)), user_lang_number((uint8_t)(13u + s)));
        EXPECT_EQ(lang_to_byte(user_lang_number((uint8_t)(13u + s))), 252u + s);
    }
    for (uint8_t i = 0; i < 13u; i++) EXPECT_FALSE(lang_has_byte(user_lang_number(i)));
    EXPECT_EQ(lang_from_byte(0xFF), LANG_NONE);
    EXPECT_EQ(lang_to_byte(LANG_NONE), 0xFFu);
    EXPECT_EQ(lang_to_byte(252), 0xFFu);     // a built-in from 252 up has no byte form
    EXPECT_FALSE(lang_has_byte(300));
    EXPECT_TRUE(lang_has_byte(251));
}

ulang_header_t valid_header(uint8_t slot) {
    ulang_header_t h;
    std::memset(&h, 0, sizeof(h));
    h.magic     = ULANG_MAGIC;
    h.version   = ULANG_VERSION;
    h.slot      = slot;
    const auto t = tag("haw", "", "US");
    std::memcpy(h.tag, t.data(), ULANG_TAG_BYTES);
    h.base_lang = ULANG_NO_BASE_BYTE;   // v3 "no base": 0xFFFF
    h.base_hi   = ULANG_NO_BASE_BYTE;
    h.flag_lang = ULANG_NO_BASE_BYTE;
    ulang_tag_text(h.code_text, h.tag);
    return h;
}

TEST(UserLangHeader, HeaderFromBeforeV51CountsAtIndices13To15) {
    // Before v51 the sectors of indices 13..15 held user languages 0..2.
    for (uint8_t old = 0; old < 3u; old++) {
        ulang_header_t h = valid_header(old);
        EXPECT_TRUE(ulang_header_fields_ok(&h, (uint8_t)(13u + old)));
        EXPECT_FALSE(ulang_header_fields_ok(&h, (uint8_t)(12u + old)));
    }
    ulang_header_t h = valid_header(3);
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    EXPECT_FALSE(ulang_header_fields_ok(&h, 3 + 13));     // no index 16
}

TEST(UserLangHeader, FieldsMustMatchTheSlotAndTheOverrideFlag) {
    ulang_header_t h = valid_header(2);
    EXPECT_TRUE(ulang_header_fields_ok(&h, 2));
    EXPECT_FALSE(ulang_header_fields_ok(&h, 1));          // another slot's sector
    h.flags = ULANG_FLAG_OVERRIDE;                         // override needs a base
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));
    h.base_lang = 1;
    h.base_hi   = 0;
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));          // an override shows its base's flag
    h.flag_lang = 1;
    EXPECT_TRUE(ulang_header_fields_ok(&h, 2));
    EXPECT_EQ(ulang_base(&h), 1u);
    h.flags = 0;                                           // a base without override
    EXPECT_FALSE(ulang_header_fields_ok(&h, 2));
    h = valid_header(0);
    h.flags = 0x80;                                        // unknown flag
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.version = ULANG_VERSION + 1;
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.code_text[3] = 'X';                                  // text that is not the tag's
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.tag[0] = 'H';                                        // not a tag
    ulang_tag_text(h.code_text, h.tag);
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.base_lang = 0xFF;                                    // 0x00FF: a base without override
    h.base_hi   = 0;
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.version = 1;                                         // a v41..v47 slot reads as empty
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    h = valid_header(0);
    h.magic = 0xFFFFFFFFu;                                 // begun, never committed
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
    std::memset(&h, 0xFF, sizeof(h));                      // erased sector
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
}

TEST(UserLangHeader, A16BitBaseUsesTheHighByte) {
    ulang_header_t h = valid_header(1);
    h.flags     = ULANG_FLAG_OVERRIDE;
    h.base_lang = 0x2C;                                    // 300 = 0x012C
    h.base_hi   = 0x01;
    h.flag_lang = 0x2C;
    EXPECT_TRUE(ulang_header_fields_ok(&h, 1));
    EXPECT_EQ(ulang_base(&h), 300u);
    h.base_hi = 0x20;                                      // 0x202C: past the built-ins
    EXPECT_FALSE(ulang_header_fields_ok(&h, 1));
}

TEST(UserLangHeader, AVersion2SlotStillReads) {
    // Written by firmware v48 (1.23.x): 8-bit base, 0xFF for none, flag stored.
    ulang_header_t h = valid_header(0);
    h.version   = ULANG_VERSION_V2;
    h.base_lang = 0xFF;
    h.base_hi   = 0;                                       // was `reserved`
    h.flag_lang = 16;                                      // the flag of a same-country built-in
    EXPECT_TRUE(ulang_header_fields_ok(&h, 0));
    EXPECT_EQ(ulang_base(&h), ULANG_NO_BASE);
    h.flags     = ULANG_FLAG_OVERRIDE;
    h.base_lang = 16;
    EXPECT_TRUE(ulang_header_fields_ok(&h, 0));
    EXPECT_EQ(ulang_base(&h), 16u);
    h.base_hi = 1;                                         // a v2 header has no high byte
    EXPECT_FALSE(ulang_header_fields_ok(&h, 0));
}

TEST(UserLangFlag, OnlyAStoredBuiltInIsAChoice) {
    const ulang_flag_t de = ulang_flag_make(1);
    EXPECT_EQ(ulang_flag_choice(&de, 243), 1u);
    const ulang_flag_t first = ulang_flag_make(0);            // en-US is a choice too
    EXPECT_EQ(ulang_flag_choice(&first, 243), 0u);
    const ulang_flag_t high = ulang_flag_make(300);           // 16 bits
    EXPECT_EQ(ulang_flag_choice(&high, 301), 300u);
    EXPECT_EQ(ulang_flag_choice(&high, 300), LANG_NONE);      // not a built-in of this firmware
    const ulang_flag_t none = ulang_flag_make(LANG_NONE);
    EXPECT_EQ(ulang_flag_choice(&none, 243), LANG_NONE);
    ulang_flag_t erased;                                      // a slot written before v53
    std::memset(&erased, 0xFF, sizeof(erased));
    EXPECT_EQ(std::memcmp(&erased, &none, sizeof(none)), 0);
    EXPECT_EQ(ulang_flag_choice(&erased, 0xFFFF), LANG_NONE);
    ulang_flag_t damaged = de;
    damaged.lang = 2;
    EXPECT_EQ(ulang_flag_choice(&damaged, 243), LANG_NONE);
}

TEST(UserLangFlag, TheHalvesSeeADifferentFlag) {
    ulang_header_t h = valid_header(0);
    h.header_crc = 0x12345678u;
    const ulang_flag_t none = ulang_flag_make(LANG_NONE), de = ulang_flag_make(1), fr = ulang_flag_make(2);
    const ulang_dir_t  automatic = ulang_dir_make(ULANG_DIR_AUTO);
    EXPECT_EQ(ulang_slot_crc(&h, &none, 0, &automatic), h.header_crc);    // as firmware before v53 compares
    EXPECT_NE(ulang_slot_crc(&h, &de, 0, &automatic), h.header_crc);
    EXPECT_NE(ulang_slot_crc(&h, &de, 0, &automatic), ulang_slot_crc(&h, &fr, 0, &automatic));
}

TEST(UserLangDirection, OnlyAStoredDirectionIsAChoice) {
    const ulang_dir_t ltr = ulang_dir_make(ULANG_DIR_LTR), rtl = ulang_dir_make(ULANG_DIR_RTL);
    EXPECT_EQ(ulang_dir_choice(&ltr), ULANG_DIR_LTR);
    EXPECT_EQ(ulang_dir_choice(&rtl), ULANG_DIR_RTL);
    ulang_dir_t erased;                                       // a slot written before v56
    std::memset(&erased, 0xFF, sizeof(erased));
    const ulang_dir_t none = ulang_dir_make(ULANG_DIR_AUTO), unknown = ulang_dir_make(3);
    EXPECT_EQ(std::memcmp(&erased, &none, sizeof(none)), 0);
    EXPECT_EQ(std::memcmp(&erased, &unknown, sizeof(unknown)), 0);
    EXPECT_EQ(ulang_dir_choice(&erased), ULANG_DIR_AUTO);
    ulang_dir_t damaged = ltr;
    damaged.dir = ULANG_DIR_RTL;
    EXPECT_EQ(ulang_dir_choice(&damaged), ULANG_DIR_AUTO);
    ulang_dir_t newer = {3u, (uint8_t)~3u};                   // a direction this firmware does not know
    EXPECT_EQ(ulang_dir_choice(&newer), ULANG_DIR_AUTO);
}

TEST(UserLangDirection, TheRequestFlagsAreNotStoredInTheHeader) {
    EXPECT_EQ(ulang_req_dir(ULANG_FLAG_OVERRIDE | ULANG_REQ_LTR), ULANG_DIR_LTR);
    EXPECT_EQ(ulang_req_strip(ULANG_FLAG_OVERRIDE | ULANG_REQ_LTR), ULANG_FLAG_OVERRIDE);
    EXPECT_EQ(ulang_req_dir(ULANG_REQ_RTL), ULANG_DIR_RTL);
    EXPECT_EQ(ulang_req_strip(ULANG_REQ_RTL), 0u);
    EXPECT_EQ(ulang_req_dir(ULANG_FLAG_OVERRIDE), ULANG_DIR_AUTO);
    EXPECT_EQ(ulang_req_strip(0x10u), 0x10u);                 // an unknown flag stays, BEGIN refuses it
    const uint8_t both = ULANG_REQ_LTR | ULANG_REQ_RTL;       // no direction: the bits stay
    EXPECT_EQ(ulang_req_dir(both), ULANG_DIR_AUTO);
    EXPECT_EQ(ulang_req_strip(both), both);
}

TEST(UserLangDirection, TheHalvesSeeADifferentDirection) {
    ulang_header_t h = valid_header(0);
    h.header_crc = 0x12345678u;
    const ulang_flag_t none = ulang_flag_make(LANG_NONE), de = ulang_flag_make(1);
    const ulang_dir_t  automatic = ulang_dir_make(ULANG_DIR_AUTO), ltr = ulang_dir_make(ULANG_DIR_LTR),
                       rtl = ulang_dir_make(ULANG_DIR_RTL);
    for (const ulang_flag_t *f : {&none, &de}) {
        EXPECT_NE(ulang_slot_crc(&h, f, 0, &ltr), ulang_slot_crc(&h, f, 0, &automatic));
        EXPECT_NE(ulang_slot_crc(&h, f, 0, &rtl), ulang_slot_crc(&h, f, 0, &automatic));
        EXPECT_NE(ulang_slot_crc(&h, f, 0, &ltr), ulang_slot_crc(&h, f, 0, &rtl));
    }
}

TEST(UserLangPicture, IsNoLanguageAndIsAfterTheLegends) {
    const ulang_flag_t own = ulang_flag_make((poly_lang_t)ULANG_FLAG_PICTURE), de = ulang_flag_make(1);
    ulang_flag_t erased;
    std::memset(&erased, 0xFF, sizeof(erased));
    EXPECT_TRUE(ulang_flag_is_picture(&own));
    EXPECT_FALSE(ulang_flag_is_picture(&de));
    EXPECT_FALSE(ulang_flag_is_picture(&erased));
    EXPECT_EQ(ulang_flag_choice(&own, LANG_MAX_BUILTIN), LANG_NONE);   // firmware v53: the country's flag
    EXPECT_EQ(ULANG_PIC_BYTES, 280u);
    EXPECT_EQ(ULANG_PIC_OFFSET, ULANG_CELLS_OFFSET + ULANG_CELLS_BYTES);
    EXPECT_EQ(ulang_upload_bytes(&de), ULANG_CELLS_BYTES);
    EXPECT_EQ(ulang_upload_bytes(&own), ULANG_CELLS_BYTES + 284u);
    EXPECT_LE(ULANG_PIC_OFFSET + ULANG_PIC_STORED, ULANG_SECTOR_BYTES);
}

TEST(UserLangPicture, TheOtherHalfGetsAllOfIt) {
    const ulang_flag_t own = ulang_flag_make((poly_lang_t)ULANG_FLAG_PICTURE), none = ulang_flag_make(LANG_NONE);
    EXPECT_EQ(ulang_slot_pages(&none), ULANG_IMAGE_PAGES);
    uint32_t i = 0, off = 0, len = 0, end = 0;
    while (ulang_copy_step(i, 32, ulang_slot_pages(&own), &off, &len)) {
        if (off + len > end) end = off + len;
        i++;
    }
    EXPECT_GE(end, ULANG_PIC_OFFSET + ULANG_PIC_STORED);
    EXPECT_LE(end, ULANG_SECTOR_BYTES);
    EXPECT_EQ(off + len, ULANG_PAGE_BYTES);                   // page 0 is still the last
    ulang_header_t h = valid_header(0);
    h.header_crc = 0x12345678u;
    const ulang_dir_t automatic = ulang_dir_make(ULANG_DIR_AUTO);
    EXPECT_NE(ulang_slot_crc(&h, &own, 1u, &automatic), ulang_slot_crc(&h, &own, 2u, &automatic));   // another picture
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
    while (ulang_copy_step(i, chunk, ULANG_IMAGE_PAGES, &off, &len)) {
        EXPECT_EQ(len, chunk);
        for (uint32_t b = off; b < off + len; b++) EXPECT_TRUE(seen.insert(b).second) << b;
        last_off = off;
        i++;
    }
    EXPECT_EQ(i, ULANG_IMAGE_PAGES * (ULANG_PAGE_BYTES / chunk));
    EXPECT_EQ(seen.size(), ULANG_IMAGE_PAGES * ULANG_PAGE_BYTES);
    // The first message is the first legend page; the last ones are page 0.
    ASSERT_TRUE(ulang_copy_step(0, chunk, ULANG_IMAGE_PAGES, &off, &len));
    EXPECT_EQ(off, ULANG_PAGE_BYTES);
    EXPECT_LT(last_off, ULANG_PAGE_BYTES);
    // Within a page the offsets rise in order: the receiver accepts no other order.
    uint32_t prev = 0;
    for (uint32_t k = 0; k < ULANG_PAGE_BYTES / chunk; k++) {
        ASSERT_TRUE(ulang_copy_step(k, chunk, ULANG_IMAGE_PAGES, &off, &len));
        if (k) EXPECT_EQ(off, prev + chunk);
        prev = off;
    }
}

}  // namespace
