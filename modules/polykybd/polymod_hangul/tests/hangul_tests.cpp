// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Hangul composer against a reference that takes syllables apart: keys_of() has its
// own tables, written as the keys a typist presses, and shares nothing with the module.

#include "gtest/gtest.h"

extern "C" {
#include "polymod_hangul.h"
}

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace {

// The keys of each part of a syllable, in Unicode order. One character is one key; ㄲ ㄸ ㅃ
// ㅆ ㅉ ㅒ ㅖ are one key with Shift.
const std::u32string              INITIALS = U"ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ";
const std::vector<std::u32string> VOWELS   = {
    U"ㅏ", U"ㅐ", U"ㅑ", U"ㅒ", U"ㅓ", U"ㅔ", U"ㅕ", U"ㅖ", U"ㅗ", U"ㅗㅏ", U"ㅗㅐ", U"ㅗㅣ", U"ㅛ", U"ㅜ", U"ㅜㅓ", U"ㅜㅔ", U"ㅜㅣ", U"ㅠ", U"ㅡ", U"ㅡㅣ", U"ㅣ",
};
const std::vector<std::u32string> FINALS = {
    U"", U"ㄱ", U"ㄲ", U"ㄱㅅ", U"ㄴ", U"ㄴㅈ", U"ㄴㅎ", U"ㄷ", U"ㄹ", U"ㄹㄱ", U"ㄹㅁ", U"ㄹㅂ", U"ㄹㅅ", U"ㄹㅌ", U"ㄹㅍ", U"ㄹㅎ", U"ㅁ", U"ㅂ", U"ㅂㅅ", U"ㅅ", U"ㅆ", U"ㅇ", U"ㅈ", U"ㅊ", U"ㅋ", U"ㅌ", U"ㅍ", U"ㅎ",
};
// Every key of the two-set layout: 26 keys, 7 of them with a second jamo on Shift.
const std::u32string KEYS = U"ㅂㅈㄷㄱㅅㅛㅕㅑㅐㅔㅁㄴㅇㄹㅎㅗㅓㅏㅣㅋㅌㅊㅍㅠㅜㅡㅃㅉㄸㄲㅆㅒㅖ";

bool is_syllable(char32_t c) {
    return c >= 0xAC00 && c <= 0xD7A3;
}

std::u32string keys_of(const std::u32string &text) {
    std::u32string keys;
    for (char32_t c : text) {
        if (!is_syllable(c)) {
            keys += c;
            continue;
        }
        const uint32_t i = c - 0xAC00;
        keys += INITIALS[i / 588] + VOWELS[i % 588 / 28] + FINALS[i % 28];
    }
    return keys;
}

std::u32string cp(uint32_t c) {
    return c ? std::u32string(1, (char32_t)c) : std::u32string();
}

// Compatibility jamo to the conjoining one that the keycaps show.
char32_t conjoining(char32_t c) {
    const size_t i = INITIALS.find(c);
    return i != std::u32string::npos ? 0x1100 + (char32_t)i : c - 0x314F + 0x1161;
}

// A text field and a keyboard. '<' is Backspace, '\n' ends the typing, every other key that
// is no jamo types its character after the syllable that waited.
struct Typist {
    hangul_t       h = {0, 0, 0};
    std::u32string field;

    void press(char32_t key) {
        const bool           bs = key == U'<';
        const hangul_press_t p  = hangul_press(&h, hangul_is_jamo(key) ? key : 0, bs, false);
        field += cp(p.text);
        if (p.done || key == U'\n') return;
        if (!bs) {
            field += key;
        } else if (!field.empty()) {
            field.pop_back();
        }
    }
    std::u32string type(const std::u32string &keys) {
        for (char32_t k : keys)
            press(k);
        press(U'\n');
        return field;
    }
};

std::u32string typed(const std::u32string &keys) {
    return Typist().type(keys);
}

bool same(const hangul_t &a, const hangul_t &b) {
    return a.initial == b.initial && a.vowel == b.vowel && a.final == b.final;
}

std::vector<char32_t> all_syllables() {
    std::vector<char32_t> v;
    for (char32_t c = 0xAC00; c <= 0xD7A3; c++)
        v.push_back(c);
    return v;
}

} // namespace

TEST(Hangul, NothingWaitsAtTheStart) {
    hangul_t h = {0, 0, 0};
    uint32_t keys[HANGUL_MAX_KEYS];
    EXPECT_FALSE(hangul_waiting(&h));
    EXPECT_EQ(hangul_char(&h), 0u);
    EXPECT_EQ(hangul_flush(&h), 0u);
    EXPECT_FALSE(hangul_backspace(&h));
    EXPECT_EQ(hangul_keys(&h, keys), 0);
}

// The table of the README: what waits and what is typed, key by key.
TEST(Hangul, TheLastConsonantMovesToTheNextSyllable) {
    hangul_t h = {0, 0, 0};
    EXPECT_EQ(hangul_type(&h, U'ㅎ'), 0u);
    EXPECT_EQ(hangul_char(&h), (uint32_t)U'ㅎ');
    EXPECT_EQ(hangul_type(&h, U'ㅏ'), 0u);
    EXPECT_EQ(hangul_char(&h), (uint32_t)U'하');
    EXPECT_EQ(hangul_type(&h, U'ㄴ'), 0u);
    EXPECT_EQ(hangul_char(&h), (uint32_t)U'한');
    EXPECT_EQ(hangul_type(&h, U'ㅏ'), (uint32_t)U'하');
    EXPECT_EQ(hangul_char(&h), (uint32_t)U'나');
    EXPECT_EQ(hangul_flush(&h), (uint32_t)U'나');
    EXPECT_FALSE(hangul_waiting(&h));
}

TEST(Hangul, Words) {
    // Keys written by hand, not by keys_of().
    EXPECT_EQ(typed(U"ㅎㅏㄴㄱㅜㄱㅇㅓ"), U"한국어");
    EXPECT_EQ(typed(U"ㅇㅏㄴㄴㅕㅇㅎㅏㅅㅔㅇㅛ"), U"안녕하세요");
    EXPECT_EQ(typed(U"ㄱㅏㅁㅅㅏㅎㅏㅂㄴㅣㄷㅏ"), U"감사합니다");
    EXPECT_EQ(typed(U"ㄱㅏㅂㅅㅇㅣ"), U"값이"); // a pair stays before ㅇ
    EXPECT_EQ(typed(U"ㄱㅏㅂㅅㅣ"), U"갑시");   // and is split before a vowel
    EXPECT_EQ(typed(U"ㅇㅓㅄㅓ"), U"어ㅄㅓ");   // ㅄ is no key: it ends the syllable
    EXPECT_EQ(typed(U"ㅇㅓㅂㅅㅇㅓㅇㅛ"), U"없어요");
    EXPECT_EQ(typed(U"ㅇㅣㄹㄱㅇㅓ"), U"읽어");
    EXPECT_EQ(typed(U"ㅇㅣㄹㄱㅓ"), U"일거");
    EXPECT_EQ(typed(U"ㅇㅗㅐ ㄷㅏㄹㄱ"), U"왜 닭");
    EXPECT_EQ(typed(U"ㅇㅢ"), U"의");
    EXPECT_EQ(typed(U"ㅇㅡㅣㅅㅏ"), U"의사");
    EXPECT_EQ(typed(U"ㅃㅏㄹㄹㅣ"), U"빨리");
    EXPECT_EQ(typed(U"ㅇㅣㅆㅇㅓㅆㅇㅓ"), U"있었어");
    EXPECT_EQ(typed(U"ㅇㅣㅆㅓㅆㅇㅓ"), U"이썼어"); // ㅆ is one key and moves whole
    EXPECT_EQ(typed(U"ㅂㅏㄲㅏㅌ"), U"바깥");
    EXPECT_EQ(typed(U"ㅂㅏㄲㄱㅗㅏ"), U"밖과");
}

TEST(Hangul, JamoThatFormNoSyllable) {
    EXPECT_EQ(typed(U"ㅋㅋㅋ"), U"ㅋㅋㅋ");
    EXPECT_EQ(typed(U"ㅠㅠ"), U"ㅠㅠ");
    EXPECT_EQ(typed(U"ㅗㅏ"), U"ㅘ");
    EXPECT_EQ(typed(U"ㄱㅅ"), U"ㄱㅅ");   // two initials do not become ㄳ
    EXPECT_EQ(typed(U"ㅏㄱㅏ"), U"ㅏ가"); // a vowel alone takes no final
    EXPECT_EQ(typed(U"ㄱㅏㅏ"), U"가ㅏ");
    EXPECT_EQ(typed(U"ㄱㅗㅓ"), U"고ㅓ");
}

TEST(Hangul, InitialsThatAreNoFinals) {
    for (char32_t c : std::u32string(U"ㄸㅃㅉ")) {
        EXPECT_EQ(typed(std::u32string(U"ㄱㅏ") + c + U"ㅏ"), U"가" + typed(std::u32string(1, c) + U"ㅏ"));
        EXPECT_EQ(typed(std::u32string(U"ㄱㅏ") + c), U"가" + std::u32string(1, c));
    }
}

TEST(Hangul, EverySyllable) {
    size_t n = 0;
    for (char32_t c : all_syllables()) {
        ASSERT_EQ(typed(keys_of(std::u32string(1, c))), std::u32string(1, c)) << std::hex << (uint32_t)c;
        n++;
    }
    EXPECT_EQ(n, 11172u);
}

// Where one syllable ends and the next starts: every final before every initial, with every
// vowel after it.
TEST(Hangul, EveryBoundaryBetweenTwoSyllables) {
    for (uint32_t t = 0; t < 28; t++) {
        for (uint32_t l = 0; l < 19; l++) {
            for (uint32_t v = 0; v < 21; v++) {
                const std::u32string text = {(char32_t)(0xAC00 + t), (char32_t)(0xAC00 + (l * 21 + v) * 28)};
                const std::u32string keys = keys_of(text);
                ASSERT_EQ(typed(keys), text) << "final " << t << " initial " << l << " vowel " << v;
            }
        }
    }
}

TEST(Hangul, RandomText) {
    std::mt19937                            rng(20261229);
    std::uniform_int_distribution<uint32_t> syllable(0xAC00, 0xD7A3), length(1, 12), other(0, 9);
    for (int round = 0; round < 50000; round++) {
        std::u32string text;
        for (uint32_t n = length(rng); n; n--) {
            const uint32_t o = other(rng);
            text += o == 0 ? U' ' : o == 1 ? U'.' : (char32_t)syllable(rng);
        }
        ASSERT_EQ(typed(keys_of(text)), text);
    }
}

// Random keys, not words: what is typed has the same keys, in the same order.
TEST(Hangul, NoKeyIsLostOrAdded) {
    std::mt19937                          rng(7);
    std::uniform_int_distribution<size_t> key(0, KEYS.size() - 1);
    for (int round = 0; round < 50000; round++) {
        std::u32string keys;
        for (int i = 0; i < 12; i++)
            keys += KEYS[key(rng)];
        std::u32string back;
        for (char32_t c : keys_of(typed(keys))) {
            // Vowel pairs without an initial are one character: ㅗ ㅏ is ㅘ.
            if (c >= 0x314F && c <= 0x3163) {
                back += VOWELS[c - 0x314F];
            } else {
                back += c;
            }
        }
        ASSERT_EQ(back, keys);
    }
}

TEST(Hangul, BackspaceTakesBackOneKey) {
    for (char32_t c : all_syllables()) {
        const std::u32string  keys = keys_of(std::u32string(1, c));
        std::vector<hangul_t> states(1, hangul_t{0, 0, 0});
        hangul_t              h = {0, 0, 0};
        for (char32_t k : keys) {
            ASSERT_EQ(hangul_type(&h, k), 0u);
            states.push_back(h);
        }
        for (size_t i = keys.size(); i-- > 0;) {
            ASSERT_TRUE(hangul_backspace(&h));
            ASSERT_TRUE(same(h, states[i])) << std::hex << (uint32_t)c << " key " << i;
        }
        ASSERT_FALSE(hangul_backspace(&h));
    }
}

TEST(Hangul, BackspaceInText) {
    EXPECT_EQ(typed(U"ㅎㅏㄴ<"), U"하");
    EXPECT_EQ(typed(U"ㅎㅏㄴ<ㅇ"), U"항");
    EXPECT_EQ(typed(U"ㅎㅏㄴ<<<"), U"");
    EXPECT_EQ(typed(U"ㄷㅏㄹㄱ<"), U"달");
    EXPECT_EQ(typed(U"ㅇㅗㅐ<"), U"오");
    // Nothing waits any more: Backspace reaches the computer and deletes a typed syllable.
    EXPECT_EQ(typed(U"ㅎㅏㄴㅏ<<<"), U"");
    EXPECT_EQ(typed(U"ㅎㅏㄴㅏ<<"), U"하");
}

TEST(Hangul, OtherKeysComeAfterTheSyllable) {
    hangul_t h = {0, 0, 0};
    hangul_press(&h, U'ㅎ', false, false);
    hangul_press(&h, U'ㅏ', false, false);
    const hangul_press_t space = hangul_press(&h, 0, false, false);
    EXPECT_EQ(space.text, (uint32_t)U'하');
    EXPECT_FALSE(space.done);
    const hangul_press_t again = hangul_press(&h, 0, false, false);
    EXPECT_EQ(again.text, 0u);
    EXPECT_FALSE(again.done);
}

TEST(Hangul, AJamoUsesUpItsPress) {
    hangul_t             h = {0, 0, 0};
    const hangul_press_t p = hangul_press(&h, U'ㅎ', false, false);
    EXPECT_TRUE(p.done);
    EXPECT_EQ(p.text, 0u);
}

TEST(Hangul, BackspaceIsTheComputersWhenNothingWaits) {
    hangul_t             h = {0, 0, 0};
    const hangul_press_t p = hangul_press(&h, 0, true, false);
    EXPECT_FALSE(p.done);
    EXPECT_EQ(p.text, 0u);
}

// Ctrl+C on the ㅊ key copies; Ctrl+Backspace deletes a word. Both after the syllable.
TEST(Hangul, AShortcutEndsTheSyllable) {
    for (const bool backspace : {false, true}) {
        hangul_t h = {0, 0, 0};
        hangul_press(&h, U'ㅎ', false, false);
        hangul_press(&h, U'ㅏ', false, false);
        const hangul_press_t p = hangul_press(&h, backspace ? 0 : U'ㅊ', backspace, true);
        EXPECT_EQ(p.text, (uint32_t)U'하');
        EXPECT_FALSE(p.done);
        EXPECT_FALSE(hangul_waiting(&h));
    }
}

TEST(Hangul, ConjoiningAndCompatibilityJamoAreTheSameKeys) {
    for (char32_t k : KEYS) {
        ASSERT_TRUE(hangul_is_jamo(k));
        ASSERT_TRUE(hangul_is_jamo(conjoining(k)));
        hangul_t a = {0, 0, 0}, b = {0, 0, 0};
        hangul_type(&a, k);
        hangul_type(&b, conjoining(k));
        EXPECT_TRUE(same(a, b)) << std::hex << (uint32_t)k;
    }
    std::u32string keys;
    for (char32_t k : keys_of(U"괁뷁"))
        keys += conjoining(k);
    EXPECT_EQ(typed(keys), U"괁뷁");
}

TEST(Hangul, OnlyKeysAreJamo) {
    size_t n = 0;
    for (uint32_t c = 0; c < 0x11000; c++)
        n += hangul_is_jamo(c);
    EXPECT_EQ(n, 2u * (19u + 21u));
    for (uint32_t c : {0x0u, 0x61u, 0x10FFu, 0x1113u, 0x1160u, 0x1176u, 0x11A8u, 0x3130u, 0x3133u /* ㄳ */, 0x3164u, 0xAC00u, 0x110001u}) {
        EXPECT_FALSE(hangul_is_jamo(c)) << std::hex << c;
    }
}

TEST(Hangul, OtherCharactersEndTheSyllable) {
    hangul_t h = {0, 0, 0};
    hangul_press(&h, U'ㅏ', false, false);
    EXPECT_TRUE(hangul_waiting(&h)) << "a vowel alone waits too";
    const hangul_press_t p = hangul_press(&h, U'a', false, false);
    EXPECT_EQ(p.text, char32_t(U'ㅏ'));
    EXPECT_FALSE(p.done) << "the caller types the a";
}

TEST(Hangul, AnythingElseTypesNothing) {
    hangul_t h = {0, 0, 0};
    hangul_type(&h, U'ㅎ');
    const hangul_t before = h;
    EXPECT_EQ(hangul_type(&h, U'a'), 0u);
    EXPECT_TRUE(same(h, before));
}

TEST(Hangul, ATypedCharacterSplitsIntoTheKeysThatMadeIt) {
    auto split = [](char32_t c) {
        const hangul_t h = hangul_split(c);
        uint32_t       out[HANGUL_MAX_KEYS];
        const uint8_t  n = hangul_keys(&h, out);
        return std::u32string(out, out + n);
    };
    auto conjoined = [](std::u32string keys) {
        for (char32_t &k : keys)
            k = conjoining(k);
        return keys;
    };
    for (char32_t c = 0xAC00; c <= 0xD7A3; c++) {
        ASSERT_EQ(split(c), conjoined(keys_of(std::u32string(1, c)))) << std::hex << (uint32_t)c;
        const hangul_t h = hangul_split(c);
        ASSERT_EQ(hangul_char(&h), (uint32_t)c);
    }
    EXPECT_EQ(split(U'ㅋ'), conjoined(U"ㅋ"));
    EXPECT_EQ(split(U'ㅘ'), conjoined(U"ㅗㅏ"));
    for (char32_t c : {0x0, 0x20, 0x41, 0xABFF, 0xD7A4, 0x1F600})
        EXPECT_EQ(split(c), U"") << std::hex << (uint32_t)c;
}

TEST(Hangul, TheKeysOfTheWaitingSyllable) {
    for (char32_t c : all_syllables()) {
        const std::u32string keys = keys_of(std::u32string(1, c));
        hangul_t             h    = {0, 0, 0};
        for (char32_t k : keys)
            hangul_type(&h, k);
        uint32_t      out[HANGUL_MAX_KEYS];
        const uint8_t n = hangul_keys(&h, out);
        ASSERT_EQ(n, keys.size());
        ASSERT_LE(n, HANGUL_MAX_KEYS);
        for (uint8_t i = 0; i < n; i++)
            ASSERT_EQ(out[i], (uint32_t)conjoining(keys[i])) << std::hex << (uint32_t)c;
    }
}
