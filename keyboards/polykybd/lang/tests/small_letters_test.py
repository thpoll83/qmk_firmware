"""The small letters of the Sami, Burmese, Mon and set 16 layouts: the glyphs made for that size
(docs/lang/burmese-mon-hints.md, docs/lang/language-set-15.md, docs/lang/language-set-16.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import os
import re
import unittest

import cuneiform_test as cuneiform
import indic_small_test as indic

legends, cover, resolve_cell = indic.legends, indic.cover, indic.resolve_cell
SMALL, FULL, CUT, HINT_FACE = 0x10, 0x17, 0x1C, 0xD0000
SAMI = "se-NO se-SE se-FI lj-SE lj-NO aj-SE nj-FI tj-FI pj-SE uj-SE dj-RU".split()
BURMESE = ("my-MM", "mw-MM", "hn-MM")
SIGNS = set(map(ord, "$%&*@^"))     # of dj-RU: Indian layouts show them at half size too
SHAN = (0xA9E0, 0xA9E3, 0xAA61, 0xAA6A, 0xAA6E)     # letters of hn-MM outside the Myanmar block
TOO_WIDE = 0x102A                   # ] of my-MM, cut to half


class SmallLettersTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.glyphs = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
                      if re.fullmatch("[0-9A-Fa-f]+", str(h))}
        cls.tables, cls.systems = legends.tables(), legends.load("os_legends.yaml")
        cls.shifted = list(cuneiform.sa.entries())
        cls.fonts = [f for f in cover.load_font_table() if f[2] >= HINT_FACE]

    def cells(self, lang, *levels):
        """(system, key, level, code points) of each cell of a layout, and the Shift+AltGr hints."""
        index = {"shift": 1, "altgr": 3}
        for row, cells in self.tables[lang].items():
            for level in levels if row.startswith("KC_") else ():
                if cells[index[level]]:
                    yield "windows", row, level, resolve_cell(cells[index[level]], self.glyphs)
        for system, rows in (self.systems.get(lang) or {}).items():
            for row, cells in rows.items():
                for level in levels:
                    if cells.get(level):
                        yield system, row, level, resolve_cell(cells[level], self.glyphs)
        if "altgr" in levels:
            for code, system, row, cps in self.shifted:
                if code == lang:
                    yield system, row, "altgr", cps

    def small(self, lang, system_cells):
        """The characters that a layout draws with the small font, where it has them."""
        cats = {c: (self.tables[lang].get(f"{{{c}.altgrhalf}}") or [None] * 4)[3] for c in ("letter", "num", "sym")}
        for system, row, level, cps in system_cells:
            cat = "letter" if re.fullmatch("KC_[A-Z]", row) else "num" if re.fullmatch("KC_[0-9]", row) else "sym"
            if cps is None:
                continue
            half = level == "altgr" and str(cats[cat]) == "1" and FULL not in cps
            if (SMALL in cps or half) and CUT not in cps:
                for cp in cps:
                    if cp > 0x20:
                        yield system, row, cp

    def has(self, cp):
        return cover.font_for(self.fonts, HINT_FACE + cp) is not None

    def test_each_small_letter_of_sami_has_its_own_glyph(self):
        for lang in SAMI:
            found = list(self.small(lang, self.cells(lang, "altgr")))
            self.assertGreater(len(found), 10, lang)
            for system, row, cp in found:
                if chr(cp).isalpha():    # a sign like ” is so low that it keeps its size
                    self.assertTrue(self.has(cp), (lang, system, row, hex(cp)))
                elif cp in SIGNS:
                    self.assertFalse(self.has(cp), (lang, system, row, hex(cp)))

    def test_no_other_layout_mixes_the_small_latin_font_with_halved_letters(self):
        # The font has only the letters of Sami. Beside letters that are cut to half its strokes
        # look thinner, so a layout with other Latin letters sets altgrhalf to 2.
        # Inuktitut has only š ř ł ŋ beside the syllables, and š cut to half cannot be read.
        for lang in self.tables:
            if lang not in SAMI and lang not in ("nt-CA", "iu-CA"):
                mixed = {cp for _s, _r, cp in self.small(lang, self.cells(lang, "shift", "altgr"))
                         if cp < 0x600 and self.has(cp)}
                self.assertEqual(mixed, set(), lang)

    def test_the_labels_of_the_settings_keys_have_one_size(self):
        with open(os.path.join(legends.LANG, "named_glyphs.h"), encoding="utf-8") as f:
            self.assertIn('#define HINT_SMALL       U"\\x10\\x1C"', f.read())

    def test_shift_letters_of_burmese_mon_and_shan_are_small_with_their_own_glyph(self):
        for lang in BURMESE:
            found = 0
            for system, row, _level, cps in self.cells(lang, "shift"):
                letters = [c for c in cps if 0x1000 <= c <= 0x109F and c not in (0x104A, 0x104B)
                           or 0xE2C0 <= c <= 0xE2D0 or 0xE5D0 <= c <= 0xE5D5
                           or 0xE5DC <= c <= 0xE5E5 or c in SHAN]
                for cp in letters:
                    found += 1
                    self.assertEqual(cps[0], SMALL, (lang, system, row))
                    self.assertEqual(self.has(cp), cp != TOO_WIDE, (lang, system, row, hex(cp)))
                    self.assertEqual(CUT in cps, cp == TOO_WIDE, (lang, system, row))
            self.assertGreater(found, 25, lang)

    def test_small_letters_of_tai_lue_hmong_and_wancho_have_their_own_glyph(self):
        for lang, first, last in (("tu-CN", 0x1980, 0x19DF), ("hm-US", 0x16B00, 0x16B8F), ("wn-IN", 0x1E2C0, 0x1E2FF)):
            cells = list(self.cells(lang, "shift", "altgr"))
            script = [c for c in self.small(lang, cells) if first <= c[2] <= last]
            self.assertGreater(len(script), 15, lang)
            for system, row, cp in script:
                self.assertTrue(self.has(cp), (lang, system, row, hex(cp)))
            for system, row, level, cps in cells:   # every Shift letter is small (Tai Lue: not the digits)
                if level == "shift" and first <= cps[-1] <= last and (lang != "tu-CN" or row[3:].isalpha() and len(row) == 4):
                    self.assertEqual(cps[0], SMALL, (lang, system, row))

    def test_shift_hints_of_inuktitut_are_cut_to_half(self):
        # A sign that is this low keeps its size; a held-only cell (\x19) is no hint at rest.
        held, low = 0x19, set(map(ord, "_=:\"~'"))
        for lang in ("nt-CA", "nk-CA", "iu-CA"):
            found = 0
            for system, row, _level, cps in self.cells(lang, "shift"):
                if cps[0] == held or cps[-1] in low or cps[-1] <= 0x20:
                    continue
                found += 1
                self.assertEqual(cps[:2], [SMALL, CUT], (lang, system, row))
            self.assertGreater(found, 30, lang)


if __name__ == "__main__":
    unittest.main()
