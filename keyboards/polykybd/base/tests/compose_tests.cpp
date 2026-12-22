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

constexpr uint32_t ACUTE = 0x301, GRAVE = 0x300, CIRC = 0x302, DIAER = 0x308, HOOK = 0x309;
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
    EXPECT_EQ(compose_mark(0x10005A), 0x304u);     // DK_MACRON, the last
    EXPECT_EQ(compose_mark(0x10005B), 0u);
    EXPECT_EQ(compose_mark('^'), CIRC);
    EXPECT_EQ(compose_mark(0xA8), DIAER);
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
        if (p >= 0x300 && p <= 0x36F) {
            const uint8_t n = compose_dead(&c, p, out);
            typed.insert(typed.end(), out, out + n);
            continue;
        }
        const uint32_t cp = compose_letter(&c, p, compose_pair);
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

} // namespace
