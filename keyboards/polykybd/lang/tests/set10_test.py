"""The 11 layouts of language set 10: every letter of the script is on a key, and the keyboard
types it when it types Unicode (docs/lang/language-set-10.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import functools
import re
import unicodedata
import unittest
from unittest import mock

import cuneiform_test as cuneiform
from indic_small_test import resolve_cell

chars = cuneiform.chars
legends = cuneiform.sa.legends
SYSTEMS = ("windows", "linux", "macos")
# The tests of the later sets use it too. It takes half a minute, so one run builds it once.
ENTRIES = functools.cache(cuneiform.sa.entries)


def bare_marks(tag, allowed=()):
    """[(key, code point)]: the combining marks that a legend of the language draws without a dotted
    circle, also through a named glyph. Such a mark has no width and is drawn over the letter beside it."""
    glyphs = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
              if re.fullmatch("[0-9A-Fa-f]+", str(h))}
    found = []
    for row, cells in legends.tables()[tag].items():
        for cell in cells if row.startswith("KC_") else ():
            cps = resolve_cell(str(cell), glyphs) if cell not in (None, "") else []
            found += [(row, cell)] if cps is None else [
                (row, hex(c)) for c in cps if unicodedata.category(chr(c)) == "Mn" and c not in allowed]
    return found


class Set10Test(unittest.TestCase):
    types = cuneiform.CuneiformTest.types

    @classmethod
    def setUpClass(cls):
        """The characters of the Shift+AltGr hints: {(language, system): characters}. The table of
        all languages takes seconds to build, so it is read once, like the YAML files."""
        for name in ("load", "tables", "names_to_cp", "joined_glyphs"):
            cls.enterClassContext(mock.patch.object(legends, name, functools.cache(getattr(legends, name))))
        names = legends.names_to_cp()
        glyph = dict(legends.joined_glyphs())
        glyph |= {int(str(h), 16): chr(names[n]) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"] if "_DC_" in n}
        cls.shift_altgr = {}
        for tag, os_name, _row, cps in ENTRIES():
            cls.shift_altgr.setdefault((tag, os_name), set()).update(c for cp in cps for c in glyph.get(cp, chr(cp)))

    def typed(self, tag, os_name):
        return set("".join(self.types(tag, os_name))) | self.shift_altgr.get((tag, os_name), set())

    def test_the_letters_of_the_cldr_alphabets(self):
        writing = legends.load("cldr_writing.yaml")
        for tag in ("uc-UZ", "fa-AF", "yk-RU", "bc-BA", "ac-AZ"):
            letters = set("".join(writing[tag]["letters"].split())) - ({"й"} if tag == "ac-AZ" else set())
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(letters - self.typed(tag, os_name), set())

    def test_syriac(self):
        # U+072D to U+072F are letters of Persian, which no Syriac layout has
        signs = chars(0x0700, 0x070D) | chars(0x070F, 0x072C) | chars(0x0730, 0x074A)
        for os_name in ("windows", "linux"):
            self.assertEqual(signs - self.typed("sy-SY", os_name), set(), os_name)
        # Apple's layout has the harklean asterisk nowhere
        self.assertEqual(signs - self.typed("sy-SY", "macos"), {"\u070b"})

    def test_ol_chiki(self):
        for os_name in SYSTEMS:
            self.assertEqual(chars(0x1C50, 0x1C7F) - self.typed("ol-IN", os_name), set(), os_name)

    def test_osage(self):
        for os_name in ("windows", "macos"):
            self.assertEqual((chars(0x104B0, 0x104D3) | chars(0x104D8, 0x104FB)) - self.typed("oz-US", os_name),
                             set(), os_name)

    def test_meetei_mayek(self):
        signs = chars(0xABC0, 0xABEA) | chars(0xABF0, 0xABF9)
        for os_name in SYSTEMS:
            self.assertEqual(signs - self.typed("mm-IN", os_name), set(), os_name)
        # Two signs that macOS does not have are on keys that are empty there
        types = self.types("mm-IN")
        self.assertEqual((types["\uabed"], types["\uabec"]), (["KC_D"], ["KC_RBRC"]))

    def test_jawi(self):
        letters = set("ابتةثجحخچدذرزسشصضطظعغڠفڤقکݢلمنوۏهءيىڽ")
        self.assertEqual(letters - self.typed("mj-MY", "windows"), set())
        # xkb has ک twice, گ for ݢ, and no key for two letters
        self.assertEqual(letters - self.typed("mj-MY", "linux"), {"ح", "ذ", "ݢ"})
        # Apple has ك for ک
        self.assertEqual(letters - self.typed("mj-MY", "macos"), {"ک"})

    def test_sesotho_sa_leboa(self):
        self.assertIn("š", self.types("ns-ZA"))

    def test_two_meetei_letters_at_most_at_rest(self):
        """The third letter shows only while AltGr is held (\\x19)."""
        for row, (_base, shift, _caps, altgr) in legends.tables()["mm-IN"].items():
            if re.fullmatch("KC_[A-Z]", row) and shift and altgr:
                self.assertIn("\\x19", str(altgr), row)

    def test_the_sakha_letter_pairs(self):
        """нь and дь are two characters on one key. Their capitals wait for Shift, like all others."""
        types = self.types("yk-RU")
        self.assertEqual([types[t] for t in ("нь", "Нь", "дь", "Дь")],
                         [["KC_2"], ["KC_2 shift"], ["KC_3"], ["KC_3 shift"]])
        rows = legends.tables()["yk-RU"]
        self.assertTrue(all("\\x19" in str(rows[k][1]) for k in ("KC_2", "KC_3")))


if __name__ == "__main__":
    unittest.main()
