// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// lib/drivers/disp_array.c draws into its buffer; base/font_lookup.c measures the same text.
// The drawing functions have a font search of their own, so these tests compare the pixels
// with the measured box, for every size.

#include "gtest/gtest.h"

#define _Static_assert static_assert
extern "C" {
#include "font_lookup.h"
#include "lib/drivers/disp_array.h"

extern const GFXfont NotoSans_Regular_Mid_19px7b;
const GFXfont NotoSans_Regular_Mid_19px7b = {NULL, NULL, 1, 0, 40};   // the middle size: no character
void peripherals_reset(void) {}
void spi_hw_setup(void) {}
void spi_prepare_commands(void) {}
void spi_prepare_data(void) {}
void sr_hw_setup(void) {}
void sr_init(void) {}
void sr_shift_once_latch(void) {}
void sr_shift_out_0_latch(uint8_t) {}
void sr_shift_out_latch(uint8_t) {}
void sr_shift_out_buffer_latch(const uint8_t *, uint8_t) {}
}

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using Pixels = std::set<std::pair<int, int>>;

// A solid glyph per character, each with a size of its own: ( is 4 wide, ) is 8 wide.
struct Fonts {
    std::vector<uint8_t>  bits = std::vector<uint8_t>(64, 0xFF);
    std::vector<GFXglyph> glyphs = std::vector<GFXglyph>(0x60, GFXglyph{0, 0, 0, 0, 0, 0});
    GFXfont               font{};
    const GFXfont        *list[1] = {&font};
    Fonts() {
        font.bitmap = bits.data(); font.glyph = glyphs.data();
        font.first = 0x20; font.last = 0x7F; font.yAdvance = 40;
        glyphs['(' - 0x20] = {0, 4, 16, 6, 0, -16};
        glyphs[')' - 0x20] = {0, 8, 16, 12, 4, -16};
        glyphs['a' - 0x20] = {0, 12, 8, 14, 0, -8};
        glyphs['!' - 0x20] = {0, 2, 8, 4, 0, -8};
    }
};

Pixels draw(const Fonts &f, const std::u32string &text) {
    kdisp_set_buffer(0);
    kdisp_write_gfx_text(f.list, 1, 40, 30, (const uint32_t *)text.c_str());
    Pixels p;
    const uint8_t *b = get_scratch_buffer();
    for (int y = 0; y < BUFFER_BYTE_HEIGHT * 8; y++)
        for (int x = 0; x < BUFFER_BYTE_WIDTH; x++)
            if (b[(y >> 3) * BUFFER_BYTE_WIDTH + x] >> (y & 7) & 1) p.insert({x, y});
    return p;
}

void expect_box(const Fonts &f, const std::u32string &text, const Pixels &p) {
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox(f.list, 1, (const uint32_t *)text.c_str(), &xmin, &xmax, &ymin, &ymax);
    ASSERT_FALSE(p.empty());
    int x0 = 999, x1 = -1, y0 = 999, y1 = -1;
    for (auto [x, y] : p) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    EXPECT_EQ(x0, 40 + xmin); EXPECT_EQ(x1, 40 + xmax);
    EXPECT_EQ(y0, 30 + ymin); EXPECT_EQ(y1, 30 + ymax);
}

const std::u32string SIZES[] = {U"", U"\x10", U"\x1B"};   // full, half, three quarters

TEST(DispDraw, ABracketOfARightToLeftLanguageIsDrawnMirrored) {
    Fonts f;
    for (const auto &size : SIZES) {
        const Pixels open = draw(f, size + U"("), close = draw(f, size + U")"), a = draw(f, size + U"a");
        EXPECT_NE(open, close);
        kdisp_set_mirror_brackets(true);
        EXPECT_EQ(draw(f, size + U"("), close) << size.size();
        EXPECT_EQ(draw(f, size + U")"), open) << size.size();
        EXPECT_EQ(draw(f, size + U"a"), a) << size.size();
        kdisp_set_mirror_brackets(false);
        EXPECT_EQ(draw(f, size + U"("), open) << size.size();
    }
}

TEST(DispDraw, TheMeasuredBoxIsTheDrawnOne) {
    Fonts f;
    for (bool mirror : {false, true})
        for (const auto &size : SIZES)
            for (const char32_t *text : {U"(", U")", U"a", U"(a)", U"a)"}) {
                kdisp_set_mirror_brackets(mirror);
                const Pixels p = draw(f, size + text);
                expect_box(f, size + text, p);
                kdisp_set_mirror_brackets(false);
            }
}

// An unused key: every other line dark, the top line of the ink lit.
TEST(DispDraw, EveryOtherLineDark) {
    Fonts f;
    const Pixels full = draw(f, U"a");
    kdisp_set_gfx_scanline(true, 30 - 8);
    const Pixels half = draw(f, U"a");
    kdisp_set_gfx_scanline(false, 0);
    Pixels want;
    for (auto [x, y] : full) if ((y - (30 - 8)) % 2 == 0) want.insert({x, y});
    EXPECT_EQ(half, want);
    EXPECT_EQ(half.size() * 2, full.size());
}

} // namespace
