// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Host-side tests for base/font_lookup.c: the glyph resolver and the display-list
// bounding-box interpreter (kdisp_gfx_text_bbox_in), against synthetic fonts with
// hand-written metrics. Pinned: the '!' substitution, skipping op arguments (a MOVE
// coordinate can be an op byte, e.g. HINT_SZ_STOPSQ = HALF HALF), floor rounding when
// halving negative offsets, and the per-glyph MID baseline.

#include "gtest/gtest.h"

extern "C" {
#include "font_lookup.h"
#include "bidi_mirror.h"
}

#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Synthetic fonts. Bitmap contents are irrelevant to the bbox (it reads only
// metrics), so every font shares one dummy bitmap byte.

uint8_t g_dummy_bitmap[1] = {0};

struct TestFont {
    std::vector<GFXglyph> glyphs;
    GFXfont               font;

    TestFont(uint32_t first, uint32_t last, int8_t yadv) {
        glyphs.resize(last - first + 1, GFXglyph{0, 0, 0, 0, 0, 0});
        font.bitmap   = g_dummy_bitmap;
        font.glyph    = glyphs.data();
        font.first    = first;
        font.last     = last;
        font.yAdvance = yadv;
    }
    void set(uint32_t cp, int8_t w, int8_t h, int8_t adv, int8_t xo, int8_t yo) {
        glyphs[cp - font.first] = GFXglyph{0, w, h, adv, xo, yo};
    }
};

// The caller's pool font (stands in for the resident keycap face, yAdvance 40).
//   space: zero-extent, advance-only — what makes whitespace-only report zeros.
//   '!':   deliberately DISTINCT metrics so the missing-glyph substitution is
//          visible in the box, not just presumed.
//   'a':   the ordinary glyph most expectations are computed from.
//   'b':   ODD negative offsets — the floor-vs-truncate discriminator for SMALL.
TestFont make_base() {
    TestFont f(0x20, 0x7A, 40);
    f.set(' ', 0, 0, 9, 0, 0);
    f.set('!', 2, 12, 4, 0, -12);
    for (uint32_t cp = 'a'; cp <= 'z'; ++cp) f.set(cp, 6, 10, 8, 1, -10);
    f.set('b', 5, 9, 7, 3, -9);
    // 'w'/'h'/'x'/'y' keep the ordinary 'a' metrics (set in the loop above);
    // the truncated-op tests measure them as glyphs.
    return f;
}

// A second, TALLER face in the pool (stands in for a pack font, yAdvance 54):
// drawn through a multi-font array its glyphs shift by 54-40 = +14, through a
// single-font array by 0 — the documented baseline-align rule.
TestFont make_tall() {
    TestFont f(0xE000, 0xE00F, 54);
    for (uint32_t cp = 0xE000; cp <= 0xE00F; ++cp) f.set(cp, 20, 30, 22, 2, -28);
    return f;
}

// The HINT_MID face (stands in for the 19px _Mid_ UI face, ASCII-only).
TestFont make_mid() {
    TestFont f(0x20, 0x7E, 26);
    f.set(' ', 0, 0, 5, 0, 0);
    for (uint32_t cp = '!'; cp <= 0x7E; ++cp) f.set(cp, 4, 7, 5, 0, -7);
    return f;
}

// A font with a GAP record mid-range (the generated headers' padding for
// non-contiguous ranges) plus a second font really covering the gapped cp.
TestFont make_gappy() {
    TestFont f(0x100, 0x10F, 40);
    for (uint32_t cp = 0x100; cp <= 0x10F; ++cp) f.set(cp, 3, 5, 4, 0, -5);
    f.set(0x105, 0, 0, 0, 0, 0);   // gap: w == h == xAdvance == 0
    return f;
}

TestFont make_gap_filler() {
    TestFont f(0x100, 0x10F, 44);
    f.set(0x105, 7, 8, 9, 1, -8);
    return f;
}

struct Box {
    int8_t xmin, xmax, ymin, ymax;
    bool   operator==(const Box &o) const {
        return xmin == o.xmin && xmax == o.xmax && ymin == o.ymin && ymax == o.ymax;
    }
};

std::ostream &operator<<(std::ostream &os, const Box &b) {
    return os << "x[" << int(b.xmin) << ".." << int(b.xmax) << "] y[" << int(b.ymin) << ".." << int(b.ymax) << "]";
}

class FontBboxTest : public ::testing::Test {
   protected:
    TestFont base_ = make_base();
    TestFont tall_ = make_tall();
    TestFont mid_  = make_mid();

    const GFXfont *pool_[2]  = {&base_.font, &tall_.font};
    const GFXfont *midarr_[1] = {&mid_.font};

    Box measure(std::initializer_list<uint32_t> cps, const GFXfont *const *mid = nullptr, uint8_t mid_count = 0) {
        std::vector<uint32_t> text(cps);
        text.push_back(0);
        Box b{};
        kdisp_gfx_text_bbox_in(pool_, 2, mid, mid_count, text.data(), &b.xmin, &b.xmax, &b.ymin, &b.ymax);
        return b;
    }
    Box measure_mid(std::initializer_list<uint32_t> cps) {
        return measure(cps, midarr_, 1);
    }
    // The ABSOLUTE-frame measurement, at a draw origin — what the idle jitter uses.
    Box measure_abs(std::initializer_list<uint32_t> cps, int8_t ox, int8_t oy,
                    const GFXfont *const *mid = nullptr, uint8_t mid_count = 0) {
        std::vector<uint32_t> text(cps);
        text.push_back(0);
        Box b{};
        kdisp_gfx_text_bbox_abs_in(pool_, 2, mid, mid_count, text.data(), ox, oy, &b.xmin, &b.xmax, &b.ymin, &b.ymax);
        return b;
    }
};

// ---------------------------------------------------------------------------
// Plain glyph arithmetic

TEST_F(FontBboxTest, SingleGlyphBoxMatchesItsMetrics) {
    // 'a': xOffset 1 + width 6, yOffset -10 + height 10, own-font yadj 0.
    EXPECT_EQ(measure({'a'}), (Box{1, 6, -10, -1}));
}

TEST_F(FontBboxTest, AdvanceAccumulatesAcrossGlyphs) {
    // second 'a' starts at x = 8 (the advance), so its right edge is 8+1+6-1.
    EXPECT_EQ(measure({'a', 'a'}), (Box{1, 14, -10, -1}));
}

TEST_F(FontBboxTest, EmptyAndWhitespaceOnlyReportAllZero) {
    EXPECT_EQ(measure({}), (Box{0, 0, 0, 0}));
    // space is advance-only (w == h == 0), so nothing sets the box.
    EXPECT_EQ(measure({' ', ' '}), (Box{0, 0, 0, 0}));
}

TEST_F(FontBboxTest, LeadingSpaceAdvancesWithoutInk) {
    EXPECT_EQ(measure({' ', 'a'}), (Box{10, 15, -10, -1}));
}

// The cell markers draw nothing (disp_array.c), so they measure nothing either:
// \x19 HINT_HELD and \x1A HINT_TOP, in the relative and the absolute walk.
TEST_F(FontBboxTest, CellMarkersHaveNoExtent) {
    EXPECT_EQ(measure({0x19, 'a'}), measure({'a'}));
    EXPECT_EQ(measure({0x1A, 'a'}), measure({'a'}));
    EXPECT_EQ(measure({0x19, 0x1A, 'a'}), measure({'a'}));
    EXPECT_EQ(measure_abs({0x19, 'a'}, 10, 20), measure_abs({'a'}, 10, 20));
    EXPECT_EQ(measure_abs({0x1A, 'a'}, 10, 20), measure_abs({'a'}, 10, 20));
}

TEST_F(FontBboxTest, MissingGlyphIsMeasuredAsBang) {
    // 0x4000 is in no pool font; the fallback substitutes '!' from fonts[0],
    // whose metrics are deliberately distinct from every letter's.
    EXPECT_EQ(measure({0x4000}), measure({'!'}));
    EXPECT_EQ(measure({'!'}), (Box{0, 1, -12, -1}));
}

// ---------------------------------------------------------------------------
// The per-glyph yAdvance baseline shift (the language-flag regression rule)

TEST_F(FontBboxTest, TallerFontShiftsByYAdvanceDifferenceInAMultiFontPool) {
    // tall glyph: yadj = 54-40 = +14, so top = 14-28 = -14, bottom = -14+30-1.
    EXPECT_EQ(measure({0xE000}), (Box{2, 21, -14, 15}));
}

TEST_F(FontBboxTest, SingleFontArrayZeroesTheBaselineShift) {
    const GFXfont *only_tall[1] = {&tall_.font};
    const uint32_t text[]       = {0xE000, 0};
    Box            b{};
    kdisp_gfx_text_bbox_in(only_tall, 1, nullptr, 0, text, &b.xmin, &b.xmax, &b.ymin, &b.ymax);
    // own font is fonts[0], adjustment 0: top = -28, bottom = 1.
    EXPECT_EQ(b, (Box{2, 21, -28, 1}));
}

TEST_F(FontBboxTest, MixedRunUnionsBothFontsBoxes) {
    // 'a' then the tall glyph at x = 8: x right = 8+2+20-1 = 29.
    EXPECT_EQ(measure({'a', 0xE000}), (Box{1, 29, -14, 15}));
}

// ---------------------------------------------------------------------------
// Cursor ops

TEST_F(FontBboxTest, VerticalNudgesMoveTheBaseline) {
    EXPECT_EQ(measure({0x05, 'a'}), (Box{1, 6, -8, 1}));            // down 2
    // ⚠️ Up 2 really moves the RELATIVE box up 2. The draw clamps its cursor at buffer
    // 0, which in a relative walk starting at 0 would swallow the lift and report the
    // op as a no-op — the disagreement that let 73 layout legends (`\f\f <letter>` on
    // AZERTY) measure up to 12 px below their own ink.
    EXPECT_EQ(measure({'\f', 'a'}), (Box{1, 6, -12, -3}));          // up 2
    EXPECT_EQ(measure({0x05, 0x05, '\f', 'a'}), (Box{1, 6, -8, 1})); // 4 down, 2 back up
}

TEST_F(FontBboxTest, HorizontalNudgesMoveTheCursor) {
    EXPECT_EQ(measure({0x06, 'a'}), (Box{3, 8, -10, -1}));   // right 2
    EXPECT_EQ(measure({'\b', 'a'}), (Box{-1, 4, -10, -1})); // back 2 (same rule as \f)
    EXPECT_EQ(measure({'a', '\b', 'a'}), (Box{1, 12, -10, -1})); // second at x=6
}

// The property that makes the relative form usable as a CLAMP input: shifting the
// origin shifts the box by exactly that much, for a legend that carries the leading
// cursor nudges. It failed before the saturation was scoped to the absolute walk —
// which is the whole reason render_key()'s panel clamp could not see the overrun.
TEST_F(FontBboxTest, RelativeAndAbsoluteAgreeAcrossTheCursorNudges) {
    for (std::initializer_list<uint32_t> t : {std::initializer_list<uint32_t>{'\f', 'a'},
                                              {'\f', '\f', 'a'},
                                              {'\b', 'a'},
                                              {0x05, 0x06, 'a'}}) {
        const Box rel = measure(t);
        const Box abs = measure_abs(t, 28, 23);
        EXPECT_EQ(abs.xmin, (int8_t)(rel.xmin + 28));
        EXPECT_EQ(abs.xmax, (int8_t)(rel.xmax + 28));
        EXPECT_EQ(abs.ymin, (int8_t)(rel.ymin + 23));
        EXPECT_EQ(abs.ymax, (int8_t)(rel.ymax + 23));
    }
}

TEST_F(FontBboxTest, CarriageReturnRestartsXOnly) {
    EXPECT_EQ(measure({'a', 'a', '\r', 'a'}), (Box{1, 14, -10, -1}));
}

TEST_F(FontBboxTest, TabAddsA36pxStopSizedStep) {
    // \t is x += (x/36 + 1) * 36 — an ADDITIVE step, not a snap-to-stop: after
    // 'a' x = 8, the tab adds 36 and the next glyph starts at 44 (the draw's
    // rule, mirrored).
    EXPECT_EQ(measure({'a', '\t', 'a'}), (Box{1, 50, -10, -1}));
}

TEST_F(FontBboxTest, LineFeedStepsAFixed15AndKeepsX) {
    // \v from y=0 lands on 15: box = 15-10 .. 15-1.
    EXPECT_EQ(measure({'\v', 'a'}), (Box{1, 6, 5, 14}));
}

TEST_F(FontBboxTest, NewlineAdvancesByFontsZeroYAdvanceAndRestartsX) {
    // \n: y += 40, x = 0 — second 'a' spans y 30..39 at x 1..6.
    EXPECT_EQ(measure({'a', 'a', '\n', 'a'}), (Box{1, 14, -10, 39}));
}

TEST_F(FontBboxTest, ResetReturnsTheCursorToTheOrigin) {
    EXPECT_EQ(measure({'a', 0x05, 0x06, 0x18, 'a'}), measure({'a'}));
}

// ---------------------------------------------------------------------------
// Display-list op argument consumption. The rule: an op's argument codepoints
// are DATA, never glyphs and never ops — 13 of the 31 HINT_POS_*/HINT_SZ_*/
// MTB_* macros carry an argument byte that is also an op byte.

TEST_F(FontBboxTest, HalfAndThinConsumeTheirGlyphArgument) {
    // The composited glyph does not advance and is not measured.
    EXPECT_EQ(measure({0x0F, 'a'}), (Box{0, 0, 0, 0}));
    EXPECT_EQ(measure({0x11, 'a'}), (Box{0, 0, 0, 0}));
    // ...and a following real glyph measures from the unmoved cursor.
    EXPECT_EQ(measure({0x0F, 0xE000, 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, AnArgumentThatIsAnOpByteIsStillJustAnArgument) {
    // HINT_SZ_STOPSQ's shape: \x0F consumes the following \x0F as its argument,
    // so the 'a' after them is an ordinary glyph.
    EXPECT_EQ(measure({0x0F, 0x0F, 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, MoveConsumesBothCoordinates) {
    EXPECT_EQ(measure({0x0E, 'x', 'y', 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, MoveCoordinatesThatAreOpBytesDoNotLatchAFont) {
    // The 2026-08-26 regression class: a MOVE whose coordinates are \x16 bytes.
    // If the arguments leak into the switch, MID latches and 'a' measures in the
    // mid face (box x[0..3] y[-7..-1]) instead of the base face.
    EXPECT_EQ(measure_mid({0x0E, 0x16, 0x16, 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, RotFrameAndBadgeConsumeTheirArguments) {
    EXPECT_EQ(measure({0x15, 'r', 0xE000, 'a'}), measure({'a'}));       // ROT (angle, glyph)
    EXPECT_EQ(measure({0x12, 'w', 'h', 'a'}), measure({'a'}));          // FRAME (w, h)
    EXPECT_EQ(measure({0x13, 'w', 'h', 's', 'a'}), measure({'a'}));     // BADGE (w, h, style)
}

TEST_F(FontBboxTest, EraseIsAModeWithNoExtentAndNoArguments) {
    EXPECT_EQ(measure({0x14, 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, ATruncatedOpNeverSkipsPastTheTerminator) {
    // MOVE with only one byte before the NUL: the guard refuses the skip, the
    // stray byte measures as a glyph, and the walk stops at the terminator
    // instead of running past it.
    EXPECT_EQ(measure({0x0E, 'a'}), measure({'a'}));
    // BADGE one argument short: 'w' and 'h' measure as ordinary glyphs.
    EXPECT_EQ(measure({0x13, 'w', 'h'}), measure({'a', 'a'}));
}

// ---------------------------------------------------------------------------
// HINT_SMALL (\x10): halved extents/offsets with FLOOR rounding, halved
// (round-up) advance, unhalved baseline.

TEST_F(FontBboxTest, SmallHalvesExtentsOffsetsAndAdvance) {
    // 'a' small: gx = floor(1/2) = 0, gw = (6+1)/2 = 3, gy = floor(-10/2) = -5,
    // gh = (10+1)/2 = 5.
    EXPECT_EQ(measure({0x10, 'a'}), (Box{0, 2, -5, -1}));
    // advance halves round-up: second 'a' at x = (8+1)/2 = 4.
    EXPECT_EQ(measure({0x10, 'a', 'a'}), (Box{0, 6, -5, -1}));
}

TEST_F(FontBboxTest, SmallFloorsANegativeOffsetInsteadOfTruncating) {
    // 'b' has yOffset -9 / xOffset 3: floor gives gy -5 and gx 1; C truncation
    // would give -4 — the 1px-off-baseline bug the floor exists to prevent.
    EXPECT_EQ(measure({0x10, 'b'}), (Box{1, 3, -5, -1}));
}

TEST_F(FontBboxTest, SmallSkipsAMissingGlyphInsteadOfSubstitutingBang) {
    // ⚠️ The one place the measure and the draw used to disagree by construction.
    // kdisp_write_gfx_char_half returns 0 for a glyph it cannot find — no ink, no
    // advance — while this function substituted '!' unconditionally. So a SMALL run
    // containing an uncovered codepoint measured a half-'!' AND spent its advance,
    // putting every following glyph at the wrong x. 0x4000 is in no pool font.
    EXPECT_EQ(measure({0x10, 0x4000}), (Box{0, 0, 0, 0}));
    // ...and the phantom advance is gone too: the run measures as if it weren't there.
    EXPECT_EQ(measure({0x10, 0x4000, 'a'}), measure({0x10, 'a'}));
    // FULL size still substitutes, because kdisp_write_gfx_char does.
    EXPECT_EQ(measure({0x4000}), measure({'!'}));
}

TEST_F(FontBboxTest, SmallLatchesForTheRestOfTheRun) {
    // No back-to-full op exists, and \x18 resets only the cursor.
    EXPECT_EQ(measure({0x10, 'a', 0x18, 'a'}), (Box{0, 2, -5, -1}));
}

// The hint face: a SMALL run takes the glyph at KDISP_HINT_FACE_BASE + ch as it is,
// and halves the full-size glyph when no font has one.
TEST_F(FontBboxTest, SmallDrawsTheHintFaceGlyphAsItIs) {
    TestFont full(0xF00, 0xF01, 40), hint(KDISP_HINT_FACE_BASE + 0xF00, KDISP_HINT_FACE_BASE + 0xF00, 40);
    full.set(0xF00, 20, 30, 22, 2, -28);
    full.set(0xF01, 20, 30, 22, 2, -28);
    hint.set(KDISP_HINT_FACE_BASE + 0xF00, 9, 15, 11, 1, -13);
    const GFXfont *pool[] = {&base_.font, &full.font, &hint.font};
    auto box = [&](uint8_t n, std::vector<uint32_t> t) {
        t.push_back(0);
        Box b{};
        kdisp_gfx_text_bbox_in(pool, n, NULL, 0, t.data(), &b.xmin, &b.xmax, &b.ymin, &b.ymax);
        return b;
    };
    EXPECT_EQ(box(3, {0x10, 0xF00}), (Box{1, 9, -13, 1}));
    EXPECT_EQ(box(3, {0x10, 0xF00, 0xF00}), (Box{1, 20, -13, 1}));          // advance 11, not halved
    EXPECT_EQ(box(3, {0x10, 0x1B, 0xF00, 0xF00}), (Box{1, 20, -13, 1}));    // SMALL before 3Q: no 3/4 advance
    EXPECT_EQ(box(3, {0xF00}), (Box{2, 21, -28, 1}));                       // full size is not affected
    EXPECT_EQ(box(3, {0x10, 0xF01}), (Box{1, 10, -14, 0}));                 // no hint glyph: halved
    EXPECT_EQ(box(2, {0x10, 0xF00}), (Box{1, 10, -14, 0}));                 // a pack without the hint face
    // HINT_CUT (\x1C): halved although a hint glyph exists; alone it changes nothing
    EXPECT_EQ(box(3, {0x10, 0x1C, 0xF00}), (Box{1, 10, -14, 0}));
    EXPECT_EQ(box(3, {0x1C, 0x10, 0xF00}), (Box{1, 10, -14, 0}));
    EXPECT_EQ(box(3, {0x1C, 0xF00}), box(3, {0xF00}));
    EXPECT_EQ(box(3, {0x10, 0x1C, 0x17, 0x10, 0xF00}), box(3, {0x10, 0xF00}));   // BASE ends it
    // A Latin letter takes the hint glyph too; a label (\x10\x1C) halves it
    TestFont latin(KDISP_HINT_FACE_BASE + 'a', KDISP_HINT_FACE_BASE + 'a', 40);
    latin.set(KDISP_HINT_FACE_BASE + 'a', 9, 15, 11, 1, -13);
    pool[1] = &latin.font;
    EXPECT_EQ(box(2, {0x10, 'a'}), (Box{1, 9, -13, 1}));
    EXPECT_EQ(box(2, {0x10, 0x1C, 'a'}), measure({0x10, 'a'}));
    // A character above U+FFFF (Pahawh Hmong, Wancho) takes it too
    TestFont hmong(0x16B26, 0x16B26, 40), hmong_hint(KDISP_HINT_FACE_BASE + 0x16B26, KDISP_HINT_FACE_BASE + 0x16B26, 40);
    hmong.set(0x16B26, 20, 30, 22, 2, -28);
    hmong_hint.set(KDISP_HINT_FACE_BASE + 0x16B26, 9, 15, 11, 1, -13);
    pool[1] = &hmong.font;
    pool[2] = &hmong_hint.font;
    EXPECT_EQ(box(3, {0x10, 0x16B26}), (Box{1, 9, -13, 1}));
    EXPECT_EQ(box(2, {0x10, 0x16B26}), (Box{1, 10, -14, 0}));
}

// ---------------------------------------------------------------------------
// HINT_3Q (\x1B): 3/4 extents and offsets with FLOOR rounding, 3/4 (round-up)
// advance, as kdisp_write_gfx_char_3q draws them. SMALL takes priority.

TEST_F(FontBboxTest, ThreeQuarterScalesExtentsOffsetsAndAdvance) {
    // 'a' (6x10 at xo 1, yo -10): gx = floor(3/4) = 0, gw = 5*3/4 + 1 = 4,
    // gy = floor(-30/4) = -8, gh = 9*3/4 + 1 = 7.
    EXPECT_EQ(measure({0x1B, 'a'}), (Box{0, 3, -8, -2}));
    // advance (8*3 + 3)/4 = 6: the second 'a' spans x 6..9.
    EXPECT_EQ(measure({0x1B, 'a', 'a'}), (Box{0, 9, -8, -2}));
}

TEST_F(FontBboxTest, SmallTakesPriorityOverThreeQuarter) {
    // the preview keeps its half size; only the held view (no \x10) is 3/4
    EXPECT_EQ(measure({0x10, 0x1B, 'a'}), measure({0x10, 'a'}));
    EXPECT_EQ(measure({0x1B, 0x10, 'a'}), measure({0x10, 'a'}));
}

TEST_F(FontBboxTest, ThreeQuarterSkipsAMissingGlyphAndBaseEndsIt) {
    EXPECT_EQ(measure({0x1B, 0x4000}), (Box{0, 0, 0, 0}));
    // \x17 BASE returns to full size for the rest of the run
    EXPECT_EQ(measure({0x1B, 0x17, 'a'}), measure({'a'}));
}

// ---------------------------------------------------------------------------
// HINT_MID (\x16): per-glyph face switch with per-glyph baseline reference.

TEST_F(FontBboxTest, MidMeasuresFromTheMidFaceWithItsOwnBaseline) {
    // mid 'a': w 4 h 7 xo 0 yo -7, and the baseline reference is the mid face
    // itself (yadj 0) — NOT fonts[0], which would shift it by 26-40 = -14.
    EXPECT_EQ(measure_mid({0x16, 'a'}), (Box{0, 3, -7, -1}));
}

TEST_F(FontBboxTest, MidFallsBackPerGlyphForCodepointsOutsideTheMidFace) {
    // 0xE000 is not ASCII: it falls back to the caller's pool and measures
    // exactly as it would without MID — including the fonts[0] baseline shift.
    EXPECT_EQ(measure_mid({0x16, 0xE000}), measure({0xE000}));
}

TEST_F(FontBboxTest, MidMixedRunAdvancesWithEachGlyphsOwnFace) {
    // mid 'a' advances 5, so the tall fallback glyph starts at x = 5.
    EXPECT_EQ(measure_mid({0x16, 'a', 0xE000}), (Box{0, 26, -14, 15}));
}

TEST_F(FontBboxTest, MidMissingEverywhereSubstitutesBangFromThePool) {
    // 0x4000 is neither in the mid face nor the pool: '!' from fonts[0].
    EXPECT_EQ(measure_mid({0x16, 0x4000}), measure({'!'}));
}

TEST_F(FontBboxTest, ANullMidPoolMakesEveryMidGlyphFallBack) {
    // The wrapper always passes the resident face, but the pure function
    // tolerates measuring with none: \x16 then changes nothing.
    EXPECT_EQ(measure({0x16, 'a'}, nullptr, 0), measure({'a'}));
}

// ---------------------------------------------------------------------------
// HINT_BASE (\x17): the one op that UNDOES \x10 and \x16.
//
// Both of those latch for the rest of the run and there was no way out of them
// until this existed — \x10 after \x16 half-scales the mid face rather than
// returning to the base one — so a small LABEL over a bigger VALUE could not be
// written at all. That is what the RGB preset keycaps are made of.

TEST_F(FontBboxTest, BaseUndoesSmallForTheRestOfTheRun) {
    // The glyph AFTER \x17 measures at full size again — derived from a plain 'a'
    // rather than hardcoded, so the case still means what it says if the synthetic
    // font's metrics change.
    EXPECT_EQ(measure({0x10, 'a', 0x17, 'a'}).ymin, measure({'a'}).ymin);
    // ...and it starts one HALF advance (4 of the font's 8) past the origin, i.e.
    // the first 'a' was still halved.
    EXPECT_EQ(measure({0x10, 'a', 0x17, 'a'}).xmax, 4 + measure({'a'}).xmax);
    // Without the reset the whole run stays halved — the state this op exists to leave.
    EXPECT_NE(measure({0x10, 'a', 'a'}).ymin, measure({'a'}).ymin);
}

TEST_F(FontBboxTest, BaseUndoesMid) {
    EXPECT_EQ(measure_mid({0x16, 'a', 0x17, 'a'}).ymin, measure({'a'}).ymin);
}

TEST_F(FontBboxTest, BaseAloneChangesNothing) {
    EXPECT_EQ(measure({0x17, 'a'}), measure({'a'}));
}

TEST_F(FontBboxTest, SmallAfterMidHalvesTheMidFaceRatherThanReturningToBase) {
    // ⚠️ The reason HINT_BASE has to exist: this is NOT the base face.
    EXPECT_FALSE(measure_mid({0x16, 'a', 0x10, 'a'}) == measure_mid({0x16, 'a', 0x17, 'a'}));
}

// ---------------------------------------------------------------------------
// The bbox resolves through that same resolver — so a GAP record falls through
// here too. It did not until 2026-08-29: this function ran its own range scan
// with no gap check, so a codepoint inside a padded span measured the empty 0x0
// record while the draw resolved the filler font's real glyph.

TEST(FontBboxGapTest, AGapRecordIsSkippedSoTheFillerFontIsMeasured) {
    TestFont gappy  = make_gappy();
    TestFont filler = make_gap_filler();
    const GFXfont *pool[2] = {&gappy.font, &filler.font};

    auto measure = [&](uint32_t cp) {
        const uint32_t text[] = {cp, 0};
        Box            b{};
        kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, text, &b.xmin, &b.xmax, &b.ymin, &b.ymax);
        return b;
    };
    // 0x105 is a gap in `gappy` and real in `filler` (7x8, xo 1, yo -8, yAdv 44):
    // yadj = 44-40 = +4, so top = 4-8 = -4, bottom = -4+8-1 = 3.
    EXPECT_EQ(measure(0x105), (Box{1, 7, -4, 3}));
    // An ordinary codepoint still measures from the FIRST font, gap or not.
    EXPECT_EQ(measure(0x104), (Box{0, 2, -5, -1}));
}

// ---------------------------------------------------------------------------
// kdisp_gfx_glyph_font: the front-to-back resolver with gap skipping.

TEST(FontLookupTest, GapRecordFallsThroughToTheNextFont) {
    TestFont gappy  = make_gappy();
    TestFont filler = make_gap_filler();
    const GFXfont *fonts[2] = {&gappy.font, &filler.font};

    const GFXfont  *owner = nullptr;
    const GFXglyph *g     = kdisp_gfx_glyph_font(fonts, 2, 0x105, &owner);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(owner, &filler.font);
    EXPECT_EQ(g->width, 7);
}

TEST(FontLookupTest, FrontFontWinsWhenItReallyCoversTheCodepoint) {
    TestFont gappy  = make_gappy();
    TestFont filler = make_gap_filler();
    const GFXfont *fonts[2] = {&gappy.font, &filler.font};

    const GFXfont  *owner = nullptr;
    const GFXglyph *g     = kdisp_gfx_glyph_font(fonts, 2, 0x104, &owner);
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(owner, &gappy.font);
    EXPECT_EQ(g->width, 3);
}

TEST(FontLookupTest, UncoveredCodepointReturnsNullAndNullFont) {
    TestFont gappy = make_gappy();
    const GFXfont *fonts[1] = {&gappy.font};

    const GFXfont *owner = &gappy.font;   // must be overwritten to NULL
    EXPECT_EQ(kdisp_gfx_glyph_font(fonts, 1, 0x1F0, &owner), nullptr);
    EXPECT_EQ(owner, nullptr);
    EXPECT_EQ(kdisp_gfx_glyph(fonts, 0, 0x104), nullptr);   // empty pool
}

// ---------------------------------------------------------------------------
// Brackets of a right-to-left language: every lookup draws the mirrored one, also in the
// big sizes and in the hint face, and only while the flag is on.

TEST(FontLookupTest, BracketsAreMirroredOnlyWhileTheFlagIsOn) {
    TestFont small(0x20, 0x7E, 40), medium(0xF0020, 0xF007E, 54), large(0xF3020, 0xF307E, 66), guil(0xAB, 0xBB, 40);
    for (TestFont *f : {&small, &medium, &large}) {
        const uint32_t at = f->font.first - 0x20;
        f->set(at + '(', 3, 14, 5, 0, -14);
        f->set(at + ')', 4, 14, 6, 1, -14);
        f->set(at + 'a', 6, 10, 8, 1, -10);
    }
    guil.set(0xAB, 7, 6, 9, 0, -8);
    guil.set(0xBB, 8, 6, 9, 0, -8);
    const GFXfont *fonts[4] = {&small.font, &medium.font, &large.font, &guil.font};
    const auto width = [&](uint32_t cp) { return (int)kdisp_gfx_glyph(fonts, 4, cp)->width; };

    kdisp_set_mirror_brackets(true);
    for (uint32_t at : {0u, 0xF0000u, 0xF3000u}) {
        EXPECT_EQ(width(at + '('), 4) << std::hex << at;
        EXPECT_EQ(width(at + ')'), 3) << std::hex << at;
        EXPECT_EQ(width(at + 'a'), 6) << std::hex << at;
    }
    EXPECT_EQ(width(0xAB), 8);
    kdisp_set_mirror_brackets(false);
    EXPECT_EQ(width('('), 3);
    EXPECT_EQ(width(0xF0000u + '('), 3);
    EXPECT_EQ(width(0xAB), 7);
}

TEST(BidiMirror, EveryPairAndNothingElse) {
    int pairs = 0;
    for (uint32_t cp = 0; cp < 0x3000u; ++cp) {
        EXPECT_EQ(bidi_mirror(bidi_mirror(cp)), cp);
        pairs += bidi_mirror(cp) != cp;
    }
    EXPECT_EQ(pairs, 16);
    EXPECT_EQ(bidi_mirror('['), (uint32_t)']');
    EXPECT_EQ(bidi_mirror(0x27E9), 0x27E8u);
    EXPECT_EQ(bidi_mirror(0x2E28), 0x2E29u);
}

TEST(BidiMirror, LettersOfRightToLeftScripts) {
    for (uint32_t cp : {0x05D0u, 0x0627u, 0x0780u, 0x07CAu, 0xFEFBu, 0x10B00u, 0x10C00u, 0x10CF2u, 0x10D00u, 0x1E922u}) EXPECT_TRUE(bidi_rtl_letter(cp)) << std::hex << cp;
    for (uint32_t cp : {(uint32_t)'a', 0x0905u, 0x10D0u, 0xFEFFu, 0x10D40u, 0x1E960u}) EXPECT_FALSE(bidi_rtl_letter(cp)) << std::hex << cp;
}

// ---------------------------------------------------------------------------
// The missing-glyph fallback with the REAL font order: g_all_fonts[0] is IconsFont,
// which lives at U+100000 and has no '!'. The fallback used to take '!' from
// fonts[0] regardless, '!' - 0x100000 underflowed into a wild glyph pointer, and the
// board HardFaulted measuring hy-AM's U+2014 Shift legend (field, 2026-10-01).

TestFont make_icons() {
    TestFont f(0x100000, 0x100003, 40);
    for (uint32_t cp = 0x100000; cp <= 0x100003; ++cp) f.set(cp, 30, 20, 32, 0, -20);
    return f;
}

TEST(FontBboxIconsFirstTest, MissingGlyphTakesBangFromTheFontThatHasIt) {
    TestFont icons = make_icons();
    TestFont base  = make_base();
    const GFXfont *pool[2] = {&icons.font, &base.font};
    const uint32_t missing[] = {0x2014, 0};
    const uint32_t bang[]    = {U'!', 0};
    int8_t a[4] = {}, b[4] = {};
    kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, missing, &a[0], &a[1], &a[2], &a[3]);
    kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, bang, &b[0], &b[1], &b[2], &b[3]);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(a[i], b[i]) << i;
    // ...and it really is base's '!' (2 x 12 at yOffset -12), not an icon's metrics.
    EXPECT_EQ(b[0], 0);
    EXPECT_EQ(b[1], 1);
    EXPECT_EQ(b[2], -12);
    EXPECT_EQ(b[3], -1);
}

TEST(FontBboxIconsFirstTest, NoBangAnywhereMeasuresNothingAndAdvancesNothing) {
    TestFont icons = make_icons();
    TestFont tall  = make_tall();
    const GFXfont *pool[2] = {&icons.font, &tall.font};
    const uint32_t missing[] = {0x2014, 0};
    int8_t a[4] = {1, 1, 1, 1};
    kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, missing, &a[0], &a[1], &a[2], &a[3]);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(a[i], 0) << i;
    // No phantom advance: a glyph after it lands where it would alone.
    const uint32_t after[] = {0x2014, 0xE000, 0};
    const uint32_t alone[] = {0xE000, 0};
    int8_t c[4] = {}, d[4] = {};
    kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, after, &c[0], &c[1], &c[2], &c[3]);
    kdisp_gfx_text_bbox_in(pool, 2, nullptr, 0, alone, &d[0], &d[1], &d[2], &d[3]);
    for (int i = 0; i < 4; ++i) EXPECT_EQ(c[i], d[i]) << i;
}

TEST(FontLookupTest, HalfFloorFloorsNegativeValues) {
    EXPECT_EQ(glyph_half_floor(8), 4);
    EXPECT_EQ(glyph_half_floor(9), 4);
    EXPECT_EQ(glyph_half_floor(-8), -4);
    EXPECT_EQ(glyph_half_floor(-9), -5);   // truncation would give -4
    EXPECT_EQ(glyph_half_floor(0), 0);
    EXPECT_EQ(glyph_half_floor(-1), -1);
}


// ---------------------------------------------------------------------------
// The absolute-frame measurement (kdisp_gfx_text_bbox_abs_in), which the idle jitter
// clamps against: it includes composited art that the relative box leaves out.

TEST_F(FontBboxTest, AbsoluteBoxIsTheRelativeBoxTranslatedToTheOrigin) {
    const Box rel = measure({'a', 'a'});
    const Box abs = measure_abs({'a', 'a'}, 28, 23);
    EXPECT_EQ(abs.xmin, rel.xmin + 28);
    EXPECT_EQ(abs.xmax, rel.xmax + 28);
    EXPECT_EQ(abs.ymin, rel.ymin + 23);
    EXPECT_EQ(abs.ymax, rel.ymax + 23);
}

TEST_F(FontBboxTest, AbsoluteAtOriginZeroMatchesTheRelativeBox) {
    // The two forms are one walk; at origin (0,0) they must agree exactly, which is
    // what makes the relative form's 34 existing expectations evidence for both.
    EXPECT_EQ(measure_abs({'a', 'b', 'a'}, 0, 0), measure({'a', 'b', 'a'}));
    EXPECT_EQ(measure_abs({0x10, 'a', 'b'}, 0, 0), measure({0x10, 'a', 'b'}));
    EXPECT_EQ(measure_abs({'a', 0x16, 'b'}, 0, 0, midarr_, 1), measure_mid({'a', 0x16, 'b'}));
}

TEST_F(FontBboxTest, AbsoluteResolvesMoveWhereRelativeIgnoresIt) {
    // MOVE names an absolute buffer position, so only the absolute form can place
    // what follows it. Relative measures the 'a' at the pre-MOVE cursor; absolute
    // measures it at (60,30) + the glyph's own offsets.
    const Box rel = measure({0x0E, 60, 30, 'a'});
    EXPECT_EQ(rel, measure({'a'}));                       // move ignored
    const Box abs = measure_abs({0x0E, 60, 30, 'a'}, 28, 23);
    EXPECT_EQ(abs.xmin, 61);                              // 60 + xOffset 1
    EXPECT_EQ(abs.xmax, 66);                              // + width 6 - 1
    EXPECT_EQ(abs.ymin, 20);                              // 30 + yOffset -10
    EXPECT_EQ(abs.ymax, 29);                              // + height 10 - 1
}

TEST_F(FontBboxTest, AbsoluteMeasuresCompositeOpsThatRelativeSkips) {
    // HALF/THIN plot the literal top-left at the cursor at ceil(w/2) x ceil(h/2).
    // The tall face is 20x30 -> 10x15.
    EXPECT_EQ(measure({0x0F, 0xE000}), (Box{0, 0, 0, 0}));   // relative: no extent
    EXPECT_EQ(measure_abs({0x0F, 0xE000}, 28, 23), (Box{28, 37, 23, 37}));
    EXPECT_EQ(measure_abs({0x11, 0xE000}, 28, 23), (Box{28, 37, 23, 37}));
}

TEST_F(FontBboxTest, AbsoluteMeasuresBadgeAndFrameRects) {
    // BADGE (w,h,style) and FRAME (w,h) ink inside their own w x h box at the cursor.
    EXPECT_EQ(measure({0x13, 15, 15, 2}), (Box{0, 0, 0, 0}));
    EXPECT_EQ(measure_abs({0x13, 15, 15, 2}, 40, 10), (Box{40, 54, 10, 24}));
    EXPECT_EQ(measure_abs({0x12, 20, 12}, 40, 10), (Box{40, 59, 10, 21}));
}

// ⚠️ Derive the rotated extent from ARITHMETIC, not from the helper — a test that
// computes its expectation by calling the thing under test agrees by construction
// and cannot catch a wrong result. Two angles have a knowable answer: a 0-degree
// turn must give exactly the un-rotated HALF size, and a 90-degree turn the same
// with the axes swapped. (Written after a "don't halve the width" mutation escaped
// a test that had asked the helper what to expect.)
TEST_F(FontBboxTest, RotHalfExtentIsTheHalvedSizeAtZeroDegrees) {
    kdisp_rot_half_t rot;
    kdisp_gfx_rot_half_extent(20, 30, 0, &rot);
    EXPECT_EQ(rot.w, 10);   // ceil(20/2)
    EXPECT_EQ(rot.h, 15);   // ceil(30/2)
    kdisp_gfx_rot_half_extent(21, 31, 0, &rot);
    EXPECT_EQ(rot.w, 11);   // odd sizes round UP, as the drawer's loop bound does
    EXPECT_EQ(rot.h, 16);
}

TEST_F(FontBboxTest, RotHalfExtentSwapsTheAxesAtNinetyDegrees) {
    kdisp_rot_half_t rot;
    kdisp_gfx_rot_half_extent(20, 30, 6, &rot);   // 6 * 15 == 90 degrees
    EXPECT_EQ(rot.w, 15);
    EXPECT_EQ(rot.h, 10);
}

// Steps 25..48 draw the same turn at one THIRD (KDISP_ROT_THIRD_STEP): the known
// answers are again the 0- and 90-degree cases, by arithmetic.
TEST_F(FontBboxTest, RotThirdExtentIsTheThirdSizeAtZeroAndNinetyDegrees) {
    kdisp_rot_half_t rot;
    kdisp_gfx_rot_half_extent(20, 30, 24, &rot);   // 0 degrees, half: 24 % 24 == 0
    EXPECT_EQ(rot.n, 2);
    EXPECT_EQ(rot.w, 10);
    kdisp_gfx_rot_half_extent(20, 30, 48, &rot);   // 0 degrees, third
    EXPECT_EQ(rot.n, 3);
    EXPECT_EQ(rot.w, 7);    // ceil(20/3)
    EXPECT_EQ(rot.h, 10);   // ceil(30/3)
    kdisp_gfx_rot_half_extent(20, 30, 30, &rot);   // 30 - 24 == 6: 90 degrees, third
    EXPECT_EQ(rot.n, 3);
    EXPECT_EQ(rot.w, 10);
    EXPECT_EQ(rot.h, 7);
}

TEST_F(FontBboxTest, AbsoluteMeasuresARotatedCompositeGlyph) {
    // ROT plots at the cursor too. The extent must be the ROTATED one — a rotated
    // box is wider than the original — and it must come from the same helper the
    // drawer uses, so the two cannot disagree about which pixels are touched.
    kdisp_rot_half_t rot;
    kdisp_gfx_rot_half_extent(20, 30, 8, &rot);   // the tall face's 20x30 at 120 deg
    ASSERT_GT(rot.w, 0);
    ASSERT_GT(rot.h, 0);
    const Box abs = measure_abs({0x15, 8, 0xE000}, 50, 12);
    EXPECT_EQ(abs, (Box{50, (int8_t)(50 + rot.w - 1), 12, (int8_t)(12 + rot.h - 1)}));
    // A rotation genuinely widens the 20-wide source, so this is not measuring the
    // un-rotated glyph by accident.
    EXPECT_GT(rot.w, 10);
}

TEST_F(FontBboxTest, AbsoluteCoversMovedCompositeArtBesideCursorText) {
    // The shipped ICON_CONTEXT_MENU shape: a cursor-laid-out glyph, then a MOVE, then
    // composited art. The absolute box must span BOTH — this is exactly the case the
    // relative box under-reports, which let the jitter carry the art off the panel.
    const Box abs = measure_abs({0xE000, 0x0E, 90, 30, 0x0F, 0xE001}, 28, 23);
    EXPECT_EQ(abs.xmin, 30);                 // the tall glyph at 28 + xOffset 2
    EXPECT_EQ(abs.xmax, 99);                 // the half-scale art at 90, 10 wide
    const Box rel_only = measure_abs({0xE000}, 28, 23);
    EXPECT_LT(rel_only.xmax, abs.xmax);      // the art really extends the box
}

TEST_F(FontBboxTest, EmptyTextDegeneratesToThePointAtTheOrigin) {
    // Whitespace-only reports a degenerate box AT the origin, so a caller's clamp
    // sees a point where the legend is rather than a point at buffer (0,0).
    EXPECT_EQ(measure_abs({' ', ' '}, 28, 23), (Box{28, 28, 23, 23}));
    EXPECT_EQ(measure({' ', ' '}), (Box{0, 0, 0, 0}));   // relative form unchanged
}

TEST_F(FontBboxTest, AbsoluteStillSkipsOpArgumentsSoTheyAreNotMeasuredAsGlyphs) {
    // The op-argument skipping is the interpreter's worst bug history, and resolving
    // MOVE must not weaken it: (15,15) is HALF HALF and (19,19) is BADGE BADGE.
    EXPECT_EQ(measure_abs({0x0E, 15, 15, 'a'}, 0, 0), measure_abs({0x0E, 15, 15, 'a'}, 0, 0));
    const Box b = measure_abs({0x0E, 15, 15, 'a'}, 0, 0);
    EXPECT_EQ(b.xmin, 16);   // 'a' at x=15 + xOffset 1 — one glyph, not three
    EXPECT_EQ(b.xmax, 21);
}

}  // namespace
