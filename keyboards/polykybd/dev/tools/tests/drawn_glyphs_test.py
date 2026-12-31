"""fonts/drawn_glyphs.py: the drawings are what the generated font has, and only they change.

Run: python3 -m unittest discover -s keyboards/polykybd/dev/tools/tests -p "*_test.py"
"""
import pathlib
import sys
import unittest
import unittest.mock

FONTS = pathlib.Path(__file__).resolve().parents[3] / "fonts"
sys.path.insert(0, str(FONTS))
import drawn_glyphs  # noqa: E402

FONT = """const uint8_t FBitmaps[] PROGMEM = {
  /* range 0 (0x41 - 0x41): */  , 0x11, 0x22,
  0x33
  /* range 1 (0x2122 - 0x2122): */  , 0x44, 0x55 };

const GFXglyph FGlyphs[] PROGMEM = {
// bmpOff,   w,   h,xAdv, xOff, yOff
  {     0,   2,   8,   4,    1,   -8 },   // 0x41 A  (#0)
  {     2,   3,   8,   5,    1,   -8 } };   // 0x2122 trademark  (#1)
"""


class DrawnGlyphsTest(unittest.TestCase):
    def test_the_generated_font_has_the_drawings(self):
        text = (FONTS / "generated" / "latin_fonts.h").read_text(encoding="utf-8")
        blocks = [f"const uint8_t{b}" for b in text.split("const uint8_t")[1:]]
        for cp in drawn_glyphs.GLYPHS:
            mine = [b for b in blocks if f"// 0x{cp:X} " in b]
            self.assertEqual(len(mine), 1, hex(cp))
            in_place = {c: (art, 0, 0) for c, (art, _right, _down) in drawn_glyphs.GLYPHS.items()}
            with unittest.mock.patch.object(drawn_glyphs, "GLYPHS", in_place):
                self.assertEqual(drawn_glyphs.patch(mine[0], cp, cp), mine[0], "run fonts/generate_fonts.py --only latin")

    def test_only_the_glyph_itself_changes(self):
        with unittest.mock.patch.object(drawn_glyphs, "GLYPHS", {0x2122: ("|".join(["#.#"] + ["#.."] * 7), 2, 1)}):
            out = drawn_glyphs.patch(FONT, 0x41, 0x2122)
            # The glyph begins with the last byte of the line above its comment
            self.assertEqual(out, FONT.replace("0x33", "0xFF").replace("0x44", "0x00").replace("0x55", "0x01")
                             .replace("5,    1,   -8 }", "5,    3,   -7 }"))
            self.assertEqual(drawn_glyphs.patch(FONT, 0x41, 0x41), FONT)

    def test_a_drawing_of_another_size_stops(self):
        with self.assertRaises(ValueError):
            drawn_glyphs.patch(FONT, 0x41, 0x2122)


if __name__ == "__main__":
    unittest.main()
