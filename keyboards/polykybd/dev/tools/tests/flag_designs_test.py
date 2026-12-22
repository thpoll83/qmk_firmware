"""Every flag the firmware draws has a colour design in fonts/regional_flags.py ICONS.

PolyKybdHost draws its flag icons from a copy of regional_flags.py: a drawn flag
without a design there has no icon on the host.
"""
import pathlib
import sys
import unittest

FONTS = pathlib.Path(__file__).resolve().parents[3] / "fonts"
sys.path.insert(0, str(FONTS))

import custom_flags  # noqa: E402
import regional_flags  # noqa: E402


class FlagDesignsTest(unittest.TestCase):
    def test_every_drawn_flag_has_a_colour_design(self):
        self.assertEqual(sorted(custom_flags.FLAGS), sorted(regional_flags.ICONS))

    def test_every_design_fills_the_grid_with_known_colours(self):
        colours = set(regional_flags.COL)
        for fid, design in regional_flags.ICONS.items():
            cells = {design(i, j) for i in range(regional_flags.FW) for j in range(regional_flags.FH)}
            self.assertLessEqual(cells, colours, fid)


if __name__ == "__main__":
    unittest.main()
