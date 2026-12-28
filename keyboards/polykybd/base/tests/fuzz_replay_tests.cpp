// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Replays the fuzz corpus (dev/fuzz/corpus/<target>/) and a fixed-seed set of
// mutated inputs through the fuzz entry points (dev/fuzz/poly_fuzz.h), so a
// normal `make test:polykybd_fuzz_replay` checks the invariants the fuzzers
// check. This build has no sanitizers: a memory error shows up only in the
// libFuzzer build (dev/fuzz/README.md). A crash input a fuzzer saves belongs in
// the corpus, which this suite then replays.

#include "gtest/gtest.h"

// fontpack.h uses C11 _Static_assert; C++ spells it static_assert.
#define _Static_assert static_assert

extern "C" {
#include "poly_fuzz.h"
#include "fontpack.h"
#include "polymod_crc32.h"
}

#include <dirent.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

typedef int (*entry_fn)(const uint8_t *, size_t);

struct Target {
    const char *name;
    entry_fn    fn;
    size_t      min_seeds;
};

const Target kTargets[] = {
    {"overlay_roi", poly_fuzz_overlay_roi, 6},
    {"prc_report", poly_fuzz_prc_report, 9},
    {"fontpack", poly_fuzz_fontpack, 4},
    {"iconlib", poly_fuzz_iconlib, 3},
    {"emjdict", poly_fuzz_emjdict, 3},
    {"compose", poly_fuzz_compose, 3},
    {"host_tut", poly_fuzz_host_tut, 8},
    {"macro_decode", poly_fuzz_macro_decode, 6},
    {"attn_guide", poly_fuzz_attn_guide, 3},
    {"ai_events", poly_fuzz_ai_events, 3},
    {"combo_store", poly_fuzz_combo_store, 3},
    {"map_codec", poly_fuzz_map_codec, 5},
    {"fw_staging", poly_fuzz_fw_staging, 8},
};

// make test runs from the repository root.
const std::string kCorpus = "keyboards/polykybd/dev/fuzz/corpus/";

std::vector<std::vector<uint8_t>> load_corpus(const char *target) {
    std::vector<std::vector<uint8_t>> out;
    std::string dir = kCorpus + target;
    DIR        *d   = opendir(dir.c_str());
    if (!d) return out;
    std::vector<std::string> names;
    while (struct dirent *e = readdir(d)) {
        if (e->d_name[0] != '.') names.push_back(e->d_name);
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (const std::string &n : names) {
        FILE *f = fopen((dir + "/" + n).c_str(), "rb");
        if (!f) continue;
        std::vector<uint8_t> buf;
        uint8_t              tmp[4096];
        size_t               r;
        while ((r = fread(tmp, 1, sizeof tmp, f)) > 0) buf.insert(buf.end(), tmp, tmp + r);
        fclose(f);
        out.push_back(buf);
    }
    return out;
}

// xorshift32: the same inputs on every run and every machine.
struct Rng {
    uint32_t s;
    uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    uint32_t below(uint32_t n) { return n ? next() % n : 0; }
};

// One mutation of the kind libFuzzer makes: flip bits, set bytes to edge values,
// truncate, or append random bytes. Big inputs (dictionaries) get their changes
// in the first 4 KB, where the headers and tables are.
std::vector<uint8_t> mutate(const std::vector<uint8_t> &seed, Rng &rng) {
    std::vector<uint8_t> v     = seed;
    const uint32_t       edits = 1 + rng.below(8);
    for (uint32_t k = 0; k < edits; ++k) {
        const size_t span = v.size() < 4096 ? v.size() : 4096;
        switch (rng.below(5)) {
            case 0:
                if (span) v[rng.below(span)] ^= (uint8_t)(1u << rng.below(8));
                break;
            case 1: {
                static const uint8_t edge[] = {0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF};
                if (span) v[rng.below(span)] = edge[rng.below(sizeof edge)];
                break;
            }
            case 2:
                if (span) v[rng.below(span)] = (uint8_t)rng.next();
                break;
            case 3:
                if (!v.empty()) v.resize(rng.below((uint32_t)v.size()));
                break;
            default:
                for (uint32_t n = 1 + rng.below(16); n; --n) v.push_back((uint8_t)rng.next());
                break;
        }
    }
    return v;
}

const int kRandomPerTarget = 2000;

TEST(FuzzReplay, CorpusPassesEveryTarget) {
    for (const Target &t : kTargets) {
        auto corpus = load_corpus(t.name);
        ASSERT_GE(corpus.size(), t.min_seeds) << "corpus for " << t.name << " not found or short; "
                                              << "run the suite from the repository root";
        for (size_t i = 0; i < corpus.size(); ++i) {
            EXPECT_EQ(t.fn(corpus[i].data(), corpus[i].size()), POLY_FUZZ_OK) << t.name << " seed " << i;
        }
    }
}

TEST(FuzzReplay, MutatedCorpusPassesEveryTarget) {
    for (const Target &t : kTargets) {
        auto corpus = load_corpus(t.name);
        ASSERT_FALSE(corpus.empty()) << t.name;
        Rng rng{0x504B4642u};   // fixed seed
        for (int i = 0; i < kRandomPerTarget; ++i) {
            auto in = mutate(corpus[rng.below((uint32_t)corpus.size())], rng);
            ASSERT_EQ(t.fn(in.data(), in.size()), POLY_FUZZ_OK) << t.name << " mutated input " << i;
        }
    }
}

TEST(FuzzReplay, RandomBytesPassEveryTarget) {
    for (const Target &t : kTargets) {
        Rng rng{0x46555A5Au};   // fixed seed
        for (int i = 0; i < kRandomPerTarget; ++i) {
            std::vector<uint8_t> in(rng.below(512));
            for (auto &b : in) b = (uint8_t)rng.next();
            ASSERT_EQ(t.fn(in.data(), in.size()), POLY_FUZZ_OK) << t.name << " random input " << i;
        }
    }
}

TEST(FuzzReplay, EmptyAndTinyInputs) {
    const uint8_t zero[40] = {0};
    for (const Target &t : kTargets) {
        for (size_t n = 0; n <= sizeof zero; ++n) {
            EXPECT_EQ(t.fn(zero, n), POLY_FUZZ_OK) << t.name << " size " << n;
        }
    }
}

// A PlyF image with `n` one-glyph fonts whose global indices (`reserved`) run
// backwards, so fontpack_assemble() has to reverse them.
std::vector<uint8_t> reversed_pack(uint32_t n, uint32_t load_addr = 0) {
    const uint32_t       table = 32 + 20 * n;
    const uint32_t       gsz   = (uint32_t)sizeof(GFXglyph);   // 12 since pack ABI 4
    const uint32_t       total = table + gsz * n + 4 * n;
    std::vector<uint8_t> b(total, 0);
    fontpack_header_t    h = {};
    memcpy(h.magic, "PlyF", 4);
    h.abi_version    = FONTPACK_ABI_VERSION;
    h.font_count     = n;
    h.font_table_off = 32;
    h.total_size     = total;
    h.load_addr      = load_addr;
    for (uint32_t i = 0; i < n; ++i) {
        fontpack_font_t f = {};
        f.glyph_addr      = load_addr + table + gsz * i;
        f.bitmap_addr     = load_addr + table + gsz * n + 4 * i;
        f.first = f.last = 0x10000u + i;
        f.yAdvance        = 8;
        f.reserved        = (uint16_t)(n - 1 - i);
        memcpy(&b[32 + 20 * i], &f, sizeof f);
    }
    h.crc32 = crc32_large(&b[32], total - 32, 0);
    memcpy(&b[0], &h, sizeof h);
    return b;
}

// ABI 3: a record holds load_addr + offset. On a 64-bit host the loader reads
// the font from base + (address - load_addr); an address below load_addr or past
// the pack is refused.
TEST(FuzzReplay, PackAddressesAreRelativeToLoadAddr) {
    const uint32_t la   = 0x10401000u;
    auto           pack = reversed_pack(3, la);
    ASSERT_TRUE(fontpack_load_at(pack.data()));
    fontpack_assemble(nullptr, 0);
    ASSERT_EQ(g_all_font_count, 3u);
    const uint32_t table = 32 + 20 * 3;
    EXPECT_EQ((const uint8_t *)g_all_fonts[2]->glyph, pack.data() + table);   // font 0 has gidx 2

    for (uint32_t bad : {la - 8u, la + (uint32_t)pack.size()}) {
        auto            b = reversed_pack(3, la);
        fontpack_font_t f;
        memcpy(&f, &b[32], sizeof f);
        f.glyph_addr = bad;
        memcpy(&b[32], &f, sizeof f);
        fontpack_header_t h;
        memcpy(&h, &b[0], sizeof h);
        h.crc32 = crc32_large(&b[32], h.total_size - 32, 0);
        memcpy(&b[0], &h, sizeof h);
        EXPECT_FALSE(fontpack_load_at(b.data())) << std::hex << bad;
        EXPECT_EQ(fontpack_font_count(), 0u) << "a refused pack appends nothing";
    }
    (void)fontpack_load_at(nullptr);
    fontpack_assemble(nullptr, 0);
}

// Recompute the CRC after a test edits a pack built by reversed_pack().
void reseal_pack(std::vector<uint8_t>& b) {
    fontpack_header_t h;
    memcpy(&h, &b[0], sizeof h);
    h.crc32 = crc32_large(&b[32], h.total_size - 32, 0);
    memcpy(&b[0], &h, sizeof h);
}

// Pack ABI 4: GFXglyph starts with a uint32_t, so a glyph array that is only
// 2-byte aligned would make every lookup an unaligned 32-bit read (HardFault on
// the M0+). The loader refuses it.
TEST(FuzzReplay, PackGlyphArrayMustBeFourByteAligned) {
    auto            b = reversed_pack(3);
    fontpack_font_t f;
    memcpy(&f, &b[32], sizeof f);
    f.glyph_addr += 2;
    memcpy(&b[32], &f, sizeof f);
    reseal_pack(b);
    EXPECT_FALSE(fontpack_load_at(b.data()));
    EXPECT_EQ(fontpack_font_count(), 0u);
    (void)fontpack_load_at(nullptr);
    fontpack_assemble(nullptr, 0);
}

// Pack ABI 4: bitmapOffset is a uint32_t, so the loader checks that every
// non-empty glyph's bitmap (width * ((height + 7) / 8) bytes) lies in the pack.
TEST(FuzzReplay, PackGlyphBitmapMustLieInsideThePack) {
    const uint32_t n     = 3;
    const uint32_t table = 32 + 20 * n;
    const uint32_t gsz   = (uint32_t)sizeof(GFXglyph);
    // Each font's bitmap blob is 4 bytes: a 4x8 glyph at offset 0 fits exactly
    // in the last font's blob. Offsets that run past the pack are refused.
    struct Case {
        uint32_t bo;
        int8_t   w, h;
        bool     ok;
    };
    for (const Case& c : {Case{0, 4, 8, true}, Case{0, 1, 1, true}, Case{0, 5, 8, false},
                          Case{0, 4, 9, false}, Case{1, 4, 8, false}, Case{0x80000000u, 1, 1, false},
                          Case{0xFFFFFFFFu, 1, 1, false}, Case{0x80000000u, 0, 8, true}}) {
        auto     b = reversed_pack(n);
        GFXglyph g = {};
        g.bitmapOffset = c.bo;
        g.width        = c.w;
        g.height       = c.h;
        memcpy(&b[table + gsz * (n - 1)], &g, sizeof g);   // the last font's glyph
        reseal_pack(b);
        EXPECT_EQ(fontpack_load_at(b.data()), c.ok) << std::hex << c.bo << std::dec << " " << (int)c.w << "x" << (int)c.h;
        (void)fontpack_load_at(nullptr);
        fontpack_assemble(nullptr, 0);
    }
}

// Regression: g_all_fonts held 255 entries in all, so 24 resident fonts plus a pack of
// 234 dropped the 3 pack fonts with the highest global index. The flags font (global
// index 61440) was one of them, and every language key showed its letters instead
// (a host bundle with 74 asia fonts, 2026-12-25). Now the whole pack fits.
TEST(FuzzReplay, AssembleKeepsEveryPackFontAfterTheResidentOnes) {
    static const GFXfont        resident_font = {0};
    static const GFXfont *const resident[24]  = {
        &resident_font, &resident_font, &resident_font, &resident_font, &resident_font, &resident_font,
        &resident_font, &resident_font, &resident_font, &resident_font, &resident_font, &resident_font,
        &resident_font, &resident_font, &resident_font, &resident_font, &resident_font, &resident_font,
        &resident_font, &resident_font, &resident_font, &resident_font, &resident_font, &resident_font};
    for (uint32_t n : {234u, 255u, 256u, 300u, (uint32_t)FONTPACK_MAX_FONTS}) {
        auto pack = reversed_pack(n);
        ASSERT_TRUE(fontpack_load_at(pack.data())) << n;
        fontpack_assemble(resident, 24);
        ASSERT_EQ(g_all_font_count, 24u + n) << n;
        EXPECT_EQ(fontpack_font_count(), n);
        // The font with the highest global index is the last one, not cut off.
        EXPECT_EQ(g_all_fonts[24u + n - 1u]->first, 0x10000u) << n;
        EXPECT_EQ(g_all_fonts[24]->first, 0x10000u + (n - 1u)) << n;
    }
    (void)fontpack_load_at(nullptr);
    fontpack_assemble(nullptr, 0);
}

// One font more than the table holds: the pack is refused, not cut.
TEST(FuzzReplay, PackWithMoreFontsThanTheLimitIsRefused) {
    auto pack = reversed_pack(FONTPACK_MAX_FONTS + 1u);
    EXPECT_FALSE(fontpack_load_at(pack.data()));
    EXPECT_EQ(fontpack_font_count(), 0u);
    (void)fontpack_load_at(nullptr);
    fontpack_assemble(nullptr, 0);
}

// Regression: fontpack_assemble() sorted with an int8_t index. From the 130th
// font on (i = 129) the index went negative, the sort wrote order[-127] (below
// the stack array) and the fonts after it kept their table order. Found while
// writing the fontpack fuzzer's order invariant (UBSan reports the write);
// dev/fuzz/corpus/fontpack/regress_130_fonts_reversed is the same input.
TEST(FuzzReplay, AssembleSortsPacksWithMoreThan128Fonts) {
    for (uint32_t n : {2u, 127u, 128u, 129u, 130u, 199u, 255u, 256u, 257u, 300u, (uint32_t)FONTPACK_MAX_FONTS}) {
        auto pack = reversed_pack(n);
        ASSERT_TRUE(fontpack_load_at(pack.data())) << n;
        fontpack_assemble(nullptr, 0);
        ASSERT_EQ(g_all_font_count, n);
        for (uint32_t k = 0; k < n; ++k) {
            // Global index k is the font with first == 0x10000 + (n - 1 - k).
            ASSERT_EQ(g_all_fonts[k]->first, 0x10000u + (n - 1 - k)) << "n=" << n << " position " << k;
        }
        EXPECT_EQ(poly_fuzz_fontpack(pack.data(), pack.size()), POLY_FUZZ_OK) << n;
    }
    (void)fontpack_load_at(nullptr);
    fontpack_assemble(nullptr, 0);
}

} // namespace
