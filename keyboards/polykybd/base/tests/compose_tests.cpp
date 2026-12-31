// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Tests for base/compose.h (the dead keys that wait for a letter) and base/compose_table.c
// (the loader and lookup of the `compose` bundle). The bundle is built here by
// features/compose/compose_table.py, whose `vectors` are the expected pairs.

#include "gtest/gtest.h"

#define _Static_assert static_assert
extern "C" {
#include "compose.h"
#include "compose_table.h"
#include "fontpack.h"
#include "polymod_crc32.h"
}

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

constexpr uint32_t ACUTE = 0x301, GRAVE = 0x300, CIRC = 0x302, DIAER = 0x308, HOOK = 0x309, PERISPOMENI = 0x342;
constexpr uint32_t OGONEK_ACUTE = 0xE003;       // two marks (compose_two[])
const char*        kTool = "python3 keyboards/polykybd/features/compose/compose_table.py ";
constexpr uint32_t SLOT  = 0x2000;

const std::vector<uint8_t>& bundle() {   // kept: the loader reads the table in place
    static const std::vector<uint8_t> built = [] {
        const std::string path = "/tmp/polykybd_compose_" + std::to_string(getpid()) + ".plyc";
        EXPECT_EQ(system((kTool + ("build --revision 7 -o " + path) + " > /dev/null").c_str()), 0);
        std::ifstream        f(path, std::ios::binary);
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(f), {});
        remove(path.c_str());
        return bytes;
    }();
    return built;
}

void sign(std::vector<uint8_t>& b) {
    const uint32_t total = b.size(), crc = crc32_large(b.data() + 32, total - 32, 0);
    memcpy(&b[20], &total, 4);
    memcpy(&b[24], &crc, 4);
}

bool loads(const std::vector<uint8_t>& b, uint32_t cap = SLOT, uint16_t* ver = nullptr) { return compose_load_at(b.data(), cap, ver); }

TEST(ComposeTable, EveryPairOfTheBuilder) {
    uint16_t ver = 0;
    ASSERT_TRUE(loads(bundle(), SLOT, &ver));
    EXPECT_EQ(ver, 7);
    FILE* p = popen((std::string(kTool) + "vectors").c_str(), "r");
    ASSERT_NE(p, nullptr);
    unsigned mark, letter, cp, n = 0;
    while (fscanf(p, "%x %x %x", &mark, &letter, &cp) == 3) {
        EXPECT_EQ(compose_pair(mark, letter), cp) << std::hex << mark << " " << letter;
        n++;
    }
    EXPECT_EQ(pclose(p), 0);
    EXPECT_GT(n, 700u);
    EXPECT_EQ(compose_pair(ACUTE, 'e'), 0xE9u);
    for (uint32_t letter : {(uint32_t)'b', 0u, 0xFFFFu, 0x10065u}) EXPECT_EQ(compose_pair(ACUTE, letter), 0u);
    EXPECT_EQ(compose_pair(0x36F, 'e'), 0u);
}

TEST(ComposeTable, RefusesWhatIsNotATable) {
    const auto good = bundle();
    ASSERT_GT(good.size(), 44u);
    EXPECT_FALSE(compose_load_at(nullptr, SLOT, nullptr));
    EXPECT_FALSE(loads(good, good.size() - 1));
    EXPECT_FALSE(loads(good, 16));
    EXPECT_FALSE(loads(std::vector<uint8_t>(SLOT, 0xFF)));
    struct { const char* what; size_t at; uint8_t value; } bad[] = {
        {"the magic", 0, 'X'}, {"the ABI", 4, 4}, {"the data flag", 6, 0}, {"fonts", 12, 1}, {"the table's magic", 32, 'X'},
        {"the format", 36, 2}, {"the mark count", 38, 200}, {"the pair count", 40, 1}, {"a mark's first pair", 47, 0xFF},
        {"a mark's pair count", 49, 0xFF}};
    for (const auto& t : bad) {
        auto b  = good;
        b[t.at] = t.value;
        sign(b);
        EXPECT_FALSE(loads(b)) << t.what;
        EXPECT_EQ(compose_pair(ACUTE, 'e'), 0u) << t.what;
    }
    auto crc = good;
    crc[60] ^= 1;
    EXPECT_FALSE(loads(crc));
}

TEST(ComposeTable, TheWipeSentinelIsAnEmptyTable) {
    auto b = bundle();
    ASSERT_TRUE(loads(b));
    b.resize(32);
    sign(b);
    uint16_t ver = 0;
    EXPECT_TRUE(loads(b, SLOT, &ver));
    EXPECT_EQ(ver, 7);
    EXPECT_EQ(compose_pair(ACUTE, 'e'), 0u);
}

TEST(Compose, MarksOfTheLegends) {
    EXPECT_EQ(compose_mark(0x10004E), ACUTE);      // DK_ACUTE
    EXPECT_EQ(compose_mark(0x10005A), 0x304u);     // DK_MACRON
    EXPECT_EQ(compose_mark(0x10005B), PERISPOMENI);
    EXPECT_EQ(compose_mark(0x100060), 0x1FCEu);    // DK_PSILI_OXIA
    EXPECT_EQ(compose_mark(0x100066), 0x1FEDu);    // DK_DIALYTIKA_VARIA
    EXPECT_EQ(compose_mark(0x100067), 0x331u);     // DK_LINE_BELOW
    EXPECT_EQ(compose_mark(0x10006A), OGONEK_ACUTE);
    EXPECT_EQ(compose_mark(0x10006C), 0xE005u);    // DK_OGONEK_MACRON, the last
    EXPECT_EQ(compose_mark(0x10006D), 0u);
    EXPECT_EQ(compose_mark(OGONEK_ACUTE), 0u);     // a mark is no legend
    EXPECT_EQ(compose_mark('^'), CIRC);
    EXPECT_EQ(compose_mark(0xA8), DIAER);
    for (uint32_t vowel : {0x12A1, 0x12A3, 0x12A5, 0x12A6, 0x12B0, 0x12B2, 0x12B5}) EXPECT_EQ(compose_mark(vowel), vowel);
    for (uint32_t letter : {0x12A0, 0x12A7, 0x12A8, 0x12B1, 0x1208}) EXPECT_EQ(compose_mark(letter), 0u);
    EXPECT_EQ(compose_mark('a'), 0u);
    EXPECT_EQ(compose_mark(0), 0u);
}

// Presses dead keys (marks) and letters; the result is what is typed.
std::vector<uint32_t> types(std::vector<uint32_t> presses, bool flush = false) {
    EXPECT_TRUE(loads(bundle()));
    compose_t             c = {};
    std::vector<uint32_t> typed;
    uint32_t              out[COMPOSE_MAX_OUT];
    for (uint32_t p : presses) {
        const bool two = p == 0x385 || p == 0x1FED || (p >= 0x1FCD && p <= 0x1FCF) || (p >= 0x1FDD && p <= 0x1FDF);
        const bool vowel = p >= 0x12A1 && p <= 0x12B5 && p != 0x12A7 && p != 0x12A8;
        if (two || vowel || (p >= 0xE001 && p <= 0xE005) || (p >= 0x300 && p <= 0x36F)) {
            const uint8_t n = compose_dead(&c, p, out);
            typed.insert(typed.end(), out, out + n);
            continue;
        }
        const uint32_t cp = compose_letter(&c, p, compose_pair);
        uint32_t       stack[COMPOSE_STACK_MAX];
        if (const uint8_t n = cp ? 0 : compose_stack(&c, p, compose_pair, stack)) {
            typed.insert(typed.end(), stack, stack + n);
            EXPECT_EQ(c.n, 0);
            continue;
        }
        if (!cp) {
            const uint8_t n = compose_flush(&c, out);
            typed.insert(typed.end(), out, out + n);
        }
        typed.push_back(cp ? cp : p);
        EXPECT_EQ(c.n, 0);
    }
    if (flush) {
        const uint8_t n = compose_flush(&c, out);
        typed.insert(typed.end(), out, out + n);
    }
    return typed;
}

using V = std::vector<uint32_t>;

TEST(Compose, OneDeadKey) {
    EXPECT_EQ(types({ACUTE, 'e', 'e'}), (V{0xE9, 'e'}));
    EXPECT_EQ(types({ACUTE, 'b'}), (V{0xB4, 'b'}));
    EXPECT_EQ(types({ACUTE}), V{});
    EXPECT_EQ(types({ACUTE}, true), V{0xB4});       // Space
    EXPECT_EQ(types({HOOK}, true), (V{0xA0, HOOK}));
    EXPECT_EQ(types({'e'}), V{'e'});
}

TEST(Compose, SeveralDeadKeys) {
    EXPECT_EQ(types({ACUTE, DIAER, 'u'}), V{0x1D8});    // ǘ, in both orders
    EXPECT_EQ(types({DIAER, ACUTE, 'u'}), V{0x1D8});
    EXPECT_EQ(types({ACUTE, CIRC, 'e'}), V{0x1EBF});
    EXPECT_EQ(types({ACUTE, GRAVE, 'e'}), (V{0xB4, '`', 'e'}));
    EXPECT_EQ(types({CIRC, CIRC, 'e'}), (V{'^', '^', 'e'}));
    EXPECT_EQ(types({ACUTE, GRAVE, CIRC, 'e'}), (V{0xB4, '`', 0xEA}));
    EXPECT_EQ(types({HOOK, GRAVE, GRAVE}), (V{0xA0, HOOK, '`', '`'}));
}

// Greek polytonic: a key with two accents, and the iota subscript as a second key.
TEST(Compose, GreekPolytonic) {
    constexpr uint32_t ALPHA = 0x3B1, IOTA_BELOW = 0x345, PSILI_OXIA = 0x1FCE, DASIA_PERISPOMENI = 0x1FDF, DIALYTIKA_TONOS = 0x385;
    EXPECT_EQ(types({PERISPOMENI, ALPHA}), V{0x1FB6});
    EXPECT_EQ(types({ACUTE, ALPHA}), V{0x3AC});
    EXPECT_EQ(types({PSILI_OXIA, ALPHA}), V{0x1F04});
    EXPECT_EQ(types({PSILI_OXIA, IOTA_BELOW, ALPHA}), V{0x1F84});
    EXPECT_EQ(types({IOTA_BELOW, PSILI_OXIA, ALPHA}), V{0x1F84});
    EXPECT_EQ(types({DASIA_PERISPOMENI, 0x3C9}), V{0x1F67});
    EXPECT_EQ(types({DIALYTIKA_TONOS, 0x3B9}), V{0x390});
    EXPECT_EQ(types({0x1FED, 0x3C5}), V{0x1FE2});
    EXPECT_EQ(types({PSILI_OXIA}, true), V{0x1FCE});                // Space: the two in one
    EXPECT_EQ(types({PSILI_OXIA, PSILI_OXIA}), (V{0x1FCE, 0x1FCE}));
    EXPECT_EQ(types({PSILI_OXIA, 'x'}), (V{0x1FCE, 'x'}));
}

// Choctaw, Chickasaw, Western Apache and Mvskoke: vowels that have no character of their own.
TEST(Compose, LineBelowAndOgonek) {
    constexpr uint32_t LINE = 0x331, LINE_ACUTE = 0xE001, LINE_CIRC = 0xE002, OGONEK = 0x328, OGONEK_GRAVE = 0xE004, OGONEK_MACRON = 0xE005, MACRON = 0x304;
    EXPECT_EQ(types({LINE, 'a', 'a'}), (V{'a', LINE, 'a'}));
    EXPECT_EQ(types({LINE, 'O'}), (V{'O', LINE}));
    EXPECT_EQ(types({LINE_ACUTE, 'i'}), (V{0xED, LINE}));       // í and the line, not i with two marks
    EXPECT_EQ(types({LINE, ACUTE, 'i'}), (V{0xED, LINE}));      // the two dead keys one after the other
    EXPECT_EQ(types({LINE_CIRC, 'A'}), (V{0xC2, LINE}));
    EXPECT_EQ(types({OGONEK, 'a'}), V{0x105});
    EXPECT_EQ(types({OGONEK_ACUTE, 'a'}), (V{0x105, ACUTE}));   // ą́
    EXPECT_EQ(types({OGONEK_GRAVE, 'e'}), (V{0x119, GRAVE}));
    EXPECT_EQ(types({OGONEK_MACRON, 'o'}), V{0x1ED});           // ǭ has a character
    EXPECT_EQ(types({OGONEK_MACRON, 'u'}), (V{0x173, MACRON}));
    EXPECT_EQ(types({OGONEK, 0x113}), (V{0x113, OGONEK}));      // ē of Mvskoke
    EXPECT_EQ(types({CIRC, 0x112}), (V{0x112, CIRC}));
    EXPECT_EQ(types({ACUTE, 0x113}), V{0x1E17});
    EXPECT_EQ(types({DIAER, 0x113}), (V{0xA8, 0x113}));
    EXPECT_EQ(types({LINE, 'n'}), V{0x1E49});                   // ṉ
    EXPECT_EQ(types({LINE, 'x'}), (V{'_', 'x'}));
    EXPECT_EQ(types({LINE_ACUTE, 'x'}), (V{'_', 0xB4, 'x'}));
    EXPECT_EQ(types({OGONEK_ACUTE, 0xE001, 'y'}), (V{0x2DB, 0xB4, '_', 0xB4, 'y'}));
    EXPECT_EQ(types({OGONEK_MACRON, LINE_CIRC, 0x113}), (V{0x2DB, 0xAF, '_', '^', 0x113}));    // more than one press types
    EXPECT_EQ(types({LINE}, true), V{'_'});                     // Space
    EXPECT_EQ(types({OGONEK_ACUTE}, true), (V{0x2DB, 0xB4}));
    EXPECT_EQ(types({OGONEK_ACUTE, LINE_ACUTE, OGONEK_GRAVE, 'x'}), (V{0x2DB, 0xB4, '_', 0xB4, 0x2DB, '`', 'x'}));
}

// The Ethiopic layout of Linux: the vowel comes first.
TEST(Compose, EthiopicVowels) {
    constexpr uint32_t A = 0x12A3, U = 0x12A1, SCHWA = 0x12A5, WA = 0x12B3, WU = 0x12B5, LE = 0x1208, KE = 0x12A8;
    EXPECT_EQ(types({A, LE}), V{0x120B});               // ላ
    EXPECT_EQ(types({SCHWA, LE}), V{0x120D});           // ል
    EXPECT_EQ(types({WA, LE}), V{0x120F});              // ሏ
    EXPECT_EQ(types({WU, KE}), V{0x12B5});              // ኵ
    EXPECT_EQ(types({WU, LE}), (V{WU, LE}));            // no such syllable
    EXPECT_EQ(types({A}, true), V{A});                  // Space
    EXPECT_EQ(types({A, 'x'}), (V{A, 'x'}));
    EXPECT_EQ(types({A, U, LE}), (V{A, 0x1209}));       // ኣሉ: two vowels do not combine
    EXPECT_EQ(types({A, A, LE}), (V{A, 0x120B}));
    EXPECT_EQ(types({ACUTE, A, LE}), (V{0xB4, 0x120B}));
    EXPECT_EQ(types({A, ACUTE, 'e'}), (V{A, 0xE9}));
}

} // namespace
