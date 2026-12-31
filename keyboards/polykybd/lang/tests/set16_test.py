"""The 8 layouts of language set 16: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-16.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import re
import unicodedata
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS


def span(*ranges):
    return {chr(c) for first, last in ranges for c in range(first, last + 1)}


# The letters beside the ones of en-US, or all letters, signs and digits of the script
LETTERS = {
    "hn-MM": set("ၵၶငၸသၺတထၼပၽၾမယရလဝႁဢ") | span((0x1082, 0x108A)) | set("\u1062\u102d\u102e\u102f\u1030\u1031"
                                                                 "\u1035\u1038\u103a\u103b\u103c\u103d"),
    "lz-CN": span((0xA4D0, 0xA4FF)),
    "td-CN": span((0x1950, 0x196D), (0x1970, 0x1974), (0x1040, 0x1049)),
    "tu-CN": span((0x1980, 0x19AB), (0x19B0, 0x19C9), (0x19D0, 0x19DA), (0x19DE, 0x19DF)),
    "sb-IN": span((0x110D0, 0x110E8), (0x110F0, 0x110F9)),
    "hm-US": span((0x16B00, 0x16B36), (0x16B50, 0x16B59)),
    "wn-IN": span((0x1E2C0, 0x1E2F9), (0x1E2FF, 0x1E2FF)),
    "lj-NO": set("áåæøŋÁÅÆØŊ"),
}
# Letters of the script that the layout has not
NOT_THERE = {}
# The system with a layout for the language. The others show the same characters.
OWN = {"hn-MM": "linux", "lz-CN": "windows", "td-CN": "windows", "tu-CN": "windows", "sb-IN": "windows",
       "hm-US": "macos", "wn-IN": "macos"}


class Set16Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    have = set("".join(self.types(tag, os_name))) | set("".join(self.typed(tag, os_name)))
                    self.assertEqual("".join(sorted(letters - have)), NOT_THERE.get(tag, ""))

    def test_one_system_has_a_layout_and_the_others_show_it(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag, own in OWN.items():
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual("none" in entry, os_name != own)
                    self.assertEqual(self.types(tag, os_name), self.types(tag, own))
        self.assertFalse(any("none" in contract["lj-NO"][os_name] for os_name in SYSTEMS))

    def test_a_turned_letter_of_lisu_waits_for_shift(self):
        # The other Shift legends are tone marks and signs
        cells = legends.tables()["lz-CN"]
        held = {row for row in cells if row.startswith("KC_") and str(cells[row][1] or "").startswith(r'U"\x19"')}
        self.assertEqual(held, {f"KC_{c}" for c in "ABCDEFGJKLPRTUV"})

    def test_the_latin_letters_of_shan(self):
        for row, cells in legends.tables()["hn-MM"].items():
            if re.fullmatch("KC_[A-Z]", row):
                self.assertEqual(cells[3], row[3].lower())

    def test_the_shift_and_altgr_letters_of_tai_lue_are_small(self):
        cells = legends.tables()["tu-CN"]
        self.assertEqual(cells["{letter.altgrhalf}"][3], 1)
        for row in cells:
            if re.fullmatch("KC_[A-Z]", row):
                with self.subTest(row=row):
                    self.assertTrue(cells[row][1].startswith(r'U"\x10"'))

    def test_the_signs_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it
        for tag in OWN:
            for row, cells in legends.tables()[tag].items():
                for cell in cells if row.startswith("KC_") else ():
                    with self.subTest(tag=tag, row=row):
                        self.assertFalse([c for c in str(cell or "") if unicodedata.category(c) == "Mn"])


if __name__ == "__main__":
    unittest.main()
