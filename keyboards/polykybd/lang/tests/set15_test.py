"""The 6 layouts of language set 15: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-15.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import re
import unicodedata
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS
VOWELS = "аяюеоэ"          # Kildin Sami: Unicode has no long form of them, ӣ and ӯ it has
# The letters beside the ones of en-US, or all letters of the script
LETTERS = {
    "pj-SE": "á å ä đ ŋ ŧ ö Á Å Ä Đ Ŋ Ŧ Ö",
    "uj-SE": "á å ä đ ï ŋ ŧ ü ö Á Å Ä Đ Ï Ŋ Ŧ Ü Ö",
    "dj-RU": "а б в г д е ё ж з и й к л м н о п р с т у ф х ц ч ш щ ъ ы ь э ю я ӓ ӭ ӣ ӯ ҋ ј ҍ ҏ ӆ ӊ ӎ ӈ һ "
             "Ӓ Ӭ Ӣ Ӯ Ҋ Ј Ҍ Ҏ Ӆ Ӊ Ӎ Ӈ Һ " + " ".join(c + "\u0304" for c in VOWELS + VOWELS.upper()),
    "uz-AF": "ا ب پ ت ث ج چ ح خ د ذ ر ز ژ س ش ص ض ط ظ ع غ ف ق ک گ ل م ن و ۇ ۉ ه ی ې",
    "mw-MM": "က ခ ဂ ဃ ၚ စ ဆ ဇ ၛ ည ဉ ဋ ဌ ဍ ဎ ဏ တ ထ ဒ ဓ န ပ ဖ ဗ ဘ မ ယ ရ လ ဝ သ ဟ ဠ ၜ အ ၝ ဣ ဥ ဨ ဩ "
             "\u102b \u102c \u102d \u102e \u102f \u1030 \u1031 \u1032 \u1033 \u1034 \u1035 \u1036 \u1038 "
             "\u1039 \u103a \u103b \u103c \u103d \u103e \u105e \u105f \u1060",
    "rh-MM": " ".join(map(chr, [*range(0x10D00, 0x10D28), *range(0x10D30, 0x10D3A)])),
}
# Ume Sami: the Sami layout of Windows types ü with the dead key ¨ on AltGr+Å
DEAD = {("uj-SE", "windows"): {"ü", "Ü"}}
# The system with a layout for the language. The others show the same characters.
OWN = {"dj-RU": "macos", "mw-MM": "linux", "rh-MM": "macos"}


class Set15Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def hints(self, tag, os_name):
        """The AltGr legends of the keys that are only in os_legends.yaml: types() has no such key."""
        names = legends.names_to_cp()
        keys = (legends.load("os_legends.yaml").get(tag) or {}).get(os_name) or {}
        return {legends.norm(legends.text(cells["altgr"], names)) for row, cells in keys.items()
                if cells.get("altgr") and row not in legends.tables()[tag]}

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(set(letters.split()) - set(self.types(tag, os_name)) - self.typed(tag, os_name)
                                     - self.hints(tag, os_name),
                                     DEAD.get((tag, os_name), set()))

    def test_one_system_has_a_layout_and_the_others_show_it(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag, own in OWN.items():
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual("none" in entry, os_name != own)
                    self.assertEqual(self.types(tag, os_name), self.types(tag, own))
        for tag in LETTERS.keys() - OWN.keys():
            self.assertFalse(any("none" in contract[tag][os_name] for os_name in SYSTEMS), tag)

    def test_a_capital_on_a_number_key_waits_for_shift(self):
        # Kildin Sami has ten vowels there, and the digit is the AltGr hint
        for n in range(10):
            cells = legends.tables()["dj-RU"][f"KC_{n}"]
            with self.subTest(n=n):
                self.assertTrue(cells[1].startswith(r'U"\x19"'))
                self.assertEqual(str(cells[3]), str(n))

    def test_the_latin_letters_of_mon(self):
        cells = legends.tables()["mw-MM"]
        for row in cells:
            if re.fullmatch("KC_[A-Z]", row):
                self.assertEqual(cells[row][3], row[3].lower())

    def test_the_signs_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it
        for tag in ("dj-RU", "mw-MM", "rh-MM"):
            for row, cells in legends.tables()[tag].items():
                for cell in cells if row.startswith("KC_") else ():
                    with self.subTest(tag=tag, row=row):
                        self.assertFalse([c for c in str(cell or "") if unicodedata.category(c).startswith("M")])


if __name__ == "__main__":
    unittest.main()
