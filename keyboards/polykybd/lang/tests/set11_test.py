"""The 9 layouts of language set 11: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-11.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS
INDIA = ("sa-IN", "kq-IN", "bx-IN", "dg-IN", "mq-IN")
# CLDR has no alphabet of Lule, Southern and Skolt Sami
SAMI = {"lj-SE": "áäåŋö", "aj-SE": "åäæïöø", "nj-FI": "áâäčđŋšž", "tj-FI": "âčʒǯđǧǥǩŋõšžåäʹ"}


class Set11Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters_of_the_sami_languages(self):
        for tag, letters in SAMI.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    # ʹ is only on Apple's layout
                    lacks = {"ʹ"} if tag == "tj-FI" and os_name != "macos" else set()
                    self.assertEqual(set(letters + letters.upper()) - self.typed(tag, os_name), lacks)

    def test_the_letters_of_the_cldr_alphabets_of_india(self):
        writing = legends.load("cldr_writing.yaml")
        lacks = {("sa-IN", "macos"): "॒॑", ("kq-IN", "macos"): "ऍ", ("bx-IN", "macos"): "ऍऑॅॉ",
                 ("dg-IN", "macos"): "ँळ॒॑"}
        for tag in INDIA:
            letters = set("".join(writing[tag]["letters"].split()))
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(letters - self.typed(tag, os_name), set(lacks.get((tag, os_name), "")))

    def test_the_indian_columns_are_the_one_of_hindi(self):
        """Windows and Linux have one Devanagari layout for all of them."""
        tables = legends.tables()
        for tag in INDIA:
            for row, cells in tables["hi-IN"].items():
                if row.startswith("KC_"):
                    self.assertEqual(tables[tag][row], cells, (tag, row))

    def test_a_letter_with_a_dot_below_waits_for_shift(self):
        """न ऩ, र ऱ and य य़ look the same, so the Shift letter is not there at rest (\\x19)."""
        for tag in ("hi-IN", "mr-IN") + INDIA:
            for row, name in (("KC_V", "0929"), ("KC_J", "0931"), ("KC_SLASH", "095F")):
                shift = legends.tables()[tag][row][1]
                if (tag, row) != ("mr-IN", "KC_V"):
                    self.assertEqual(shift, f'U"\\x19" DEVANAGARI_{name}', (tag, row))

    def test_the_apostrophe_letter_of_macos(self):
        for tag in ("bx-IN", "dg-IN", "mq-IN"):
            self.assertIn("ʼ", self.typed(tag, "macos"), tag)


if __name__ == "__main__":
    unittest.main()
