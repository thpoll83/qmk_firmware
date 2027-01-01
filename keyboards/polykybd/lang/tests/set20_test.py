"""The 7 African layouts of language set 20: which letters and tone marks are on a key, that each
system without a layout shows the one of Linux, and how the marks are drawn (docs/lang/language-set-20.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unicodedata
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS

# Letters that the US keyboard does not have, and the marks that come after a letter
LETTERS = {
    "gh-GH": set("ŋɔɛ"),
    "vn-GH": set("ŋƒɔɖɛɩʊʋ\u0300\u0301\u0303\u0304"),
    "rf-MA": set("ɛɣḍḥṣṭẓ"),
    "mx-CM": set("ŋǝɛωœæøš\u0300\u0301\u0302\u0303\u0304\u0306\u0307\u0308\u030a\u030b\u030c"
                 "\u030d\u030f\u0311\u0323"),
    "ag-CM": set("æøŋœƴɑɓɔɗəɛɨʉẅꞌʼ\u0300\u0301\u0302\u0303\u0304\u0308\u030c\u030d\u0323\u0327\u0330"
                 "\u1dc4\u1dc5\u1dc6\u1dc7"),
}


class Set20Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(sorted(letters - self.typed(tag, os_name)), [])

    def test_windows_and_macos_show_the_linux_layout(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag in LETTERS:
            for os_name in ("windows", "macos"):
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(contract[tag][os_name]["same_as"], "linux")
                    self.assertEqual(self.types(tag, os_name), self.types(tag, "linux"))

    def test_french_of_togo_has_the_letters_of_ewe_and_kabiye_on_linux(self):
        self.assertEqual(set("ǝɲʒ") - self.typed("fr-TG", "linux"), set())

    def test_tamazight_has_the_keys_of_kabyle(self):
        for os_name in SYSTEMS:
            kabyle = self.types("kb-DZ", os_name)
            kabyle.pop("«", None)       # a hint: « is a quotation mark of Kabyle, not of Tamazight (CLDR)
            with self.subTest(os_name=os_name):
                self.assertEqual(self.types("tz-DZ", os_name), kabyle)

    def test_the_marks_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it
        for tag in LETTERS:
            with self.subTest(tag=tag):
                self.assertEqual(set10_test.bare_marks(tag), [])

    def test_mmuock_shows_every_tone_mark_of_altgr(self):
        """Without `again` in altgr_use.yaml, 9, S and D have no hint, and the row has gaps."""
        rows = legends.tables()["mx-CM"]
        for key in "67890" + "ASDFGJKL":
            with self.subTest(key=key):
                self.assertRegex(str(rows["KC_" + key][3]), "^(LATN|VIET)_DC_")

    def test_the_switch_key_shows_no_character(self):
        """/ of mx-CM and ; of ag-CM type nothing alone: the next key then types its AltGr letter."""
        self.assertEqual(self.types("mx-CM", "linux")[""], ["KC_SLASH"])
        self.assertEqual(self.types("ag-CM", "linux")[""], ["KC_SEMICOLON"])

    def test_the_marks_have_their_unicode_category(self):
        for tag, letters in LETTERS.items():
            for char in letters:
                self.assertIn(unicodedata.category(char), ("Ll", "Lo", "Lm", "Mn"), f"{tag} U+{ord(char):04X}")


if __name__ == "__main__":
    unittest.main()
