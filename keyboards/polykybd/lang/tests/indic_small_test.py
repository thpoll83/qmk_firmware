"""The small Shift and AltGr letters of the Devanagari and Bengali layouts
(docs/lang/indic-hints.md): each Shift letter is marked as small, and each small letter has a glyph
that was made for that size. Without one the firmware cuts the full-size glyph to half, which fills
the gaps of these letters.

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import re
import unicodedata
import unittest

import cuneiform_test as cuneiform

legends = cuneiform.sa.legends
cover = cuneiform.sa.cover
resolve_cell = cuneiform.sa.resolve_cell
LANGS = ("hi-IN mr-IN ne-NP sa-IN kq-IN bx-IN dg-IN mq-IN jh-IN jk-IN sd-IN "
         "bn-IN bn-BD as-IN mb-IN").split()
HINT_FACE = 0xD0000
SMALL, FULL, HELD = 0x10, 0x17, 0x19


class IndicSmallTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        glyphs = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
                  if re.fullmatch("[0-9A-Fa-f]+", str(h))}
        # The combined glyphs of the two scripts: a sign on a dotted circle, and joined letters
        cls.combined = {cp for n, cp in glyphs.items() if re.match("(DEVA|BENG)_(DC|CJ)_", n)}
        cls.fonts = [f for f in cover.load_font_table() if f[2] >= HINT_FACE]
        cls.cells = []      # (language, system, key, level, code points)
        for lang in LANGS:
            table = legends.tables()[lang]
            found = [("windows", row, "shift", cells[1]) for row, cells in table.items() if row.startswith("KC_")]
            found += [("windows", row, "altgr", cells[3]) for row, cells in table.items() if row.startswith("KC_")]
            found += [(os_name, row, level, cells[level])
                      for os_name, rows in (legends.load("os_legends.yaml").get(lang) or {}).items()
                      for row, cells in rows.items() for level in ("shift", "altgr") if level in cells]
            cls.cells += [(lang, o, row, level, resolve_cell(cell, glyphs)) for o, row, level, cell in found if cell]

    def script(self, cp):
        # A mark alone (॒) and the danda stay at full size
        return cp in self.combined or (0x900 <= cp <= 0x9FF and cp not in (0x964, 0x965)
                                       and unicodedata.category(chr(cp)) != "Mn")

    def test_every_shift_letter_is_small_at_rest(self):
        found = 0
        for lang, os_name, row, level, cps in self.cells:
            if level == "shift" and any(map(self.script, cps)):
                self.assertIn(cps[0], (SMALL, HELD), (lang, os_name, row))
                found += 1
        self.assertGreater(found, 400)

    def test_every_small_letter_has_its_own_glyph(self):
        for lang, os_name, row, level, cps in self.cells:
            half = SMALL in cps or level == "altgr" and re.fullmatch("KC_[A-Z]", row) and FULL not in cps
            for cp in cps if half else ():
                if self.script(cp):
                    self.assertIsNotNone(cover.font_for(self.fonts, HINT_FACE + cp), (lang, os_name, row, hex(cp)))

    def test_every_small_shift_altgr_hint_has_its_own_glyph(self):
        for lang, os_name, row, cps in cuneiform.sa.entries():
            half = SMALL in cps or re.fullmatch("KC_[A-Z]", row) and FULL not in cps
            for cp in cps if lang in LANGS and half else ():
                if self.script(cp):
                    self.assertIsNotNone(cover.font_for(self.fonts, HINT_FACE + cp), (lang, os_name, row, hex(cp)))


if __name__ == "__main__":
    unittest.main()
