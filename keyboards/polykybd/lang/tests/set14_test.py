"""The 8 layouts of language set 14: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-14.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS
# The letters beside the ones of en-US, or beside the ones of the related language. A letter with a
# dot below (U+095C) is one code point here and in the tables.
LETTERS = {
    "jh-IN": "अ आ इ उ ऊ ए ऐ ओ औ \u093c ा ि ु ू े ै ो ौ ् ं ँ",
    "jk-IN": "ऎ ऒ ॲ ऑ ॳ ॴ ॵ ॶ ॷ \u095b \u093a \u093b \u094f \u0956 \u0957 \u0946 \u094a \u0945 \u0949",
    "sd-IN": "ॻ ॼ ॾ ॿ \u095c \u095b \u095e \u0958 \u095a \u0959 \u095d",
    "mb-IN": "ৱ র ৎ \u09dc \u09dd \u09df অ আ ই উ এ ও ং",
    "gz-MD": "ä ç ê ı ö ş ţ ü Ä Ç Ê İ Ö Ş Ţ Ü q w x",
    "ry-RS": "а б в г ґ д е є ж з и ї й к л м н о п р с т у ф х ц ч ш щ ю я ь Ґ Є Ї",
    "zm-LT": "ą č ę ė į š ų ū ž Ą Č Ę Ė Į Š Ų Ū Ž \u0304",
    "eo-XW": "ĉ ĝ ĥ ĵ ŝ ŭ Ĉ Ĝ Ĥ Ĵ Ŝ Ŭ q w x y",
}
# The system with a layout for the language. The others show the same characters.
OWN = {"jk-IN": "macos", "sd-IN": "macos", "mb-IN": "macos",
       "gz-MD": "linux", "ry-RS": "linux", "zm-LT": "linux", "eo-XW": "linux"}


class Set14Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(set(letters.split()) - set(self.types(tag, os_name)) - self.typed(tag, os_name), set())

    def test_one_system_has_a_layout_and_the_others_show_it(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag, own in OWN.items():
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual("none" in entry, os_name != own)
                    self.assertEqual(self.types(tag, os_name), self.types(tag, own))
        self.assertFalse(any("none" in contract["jh-IN"][os_name] for os_name in SYSTEMS))

    def test_the_macron_of_samogitian_is_no_dead_key(self):
        # Linux types it after the letter: e and the macron give ē
        self.assertEqual(legends.tables()["zm-LT"]["KC_GRAVE"][0], "OSGE_DC_0304")
        self.assertEqual(self.types("zm-LT", "linux")["\u0304"], ["KC_GRAVE"])

    def test_the_vowel_signs_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it
        for tag in ("jk-IN", "sd-IN", "mb-IN"):
            for row, cells in legends.tables()[tag].items():
                for cell in cells if row.startswith("KC_") else ():
                    with self.subTest(tag=tag, row=row):
                        self.assertFalse(any(0x0900 <= ord(c) <= 0x0903 or 0x093A <= ord(c) <= 0x094F and c != "ऽ"
                                             or 0x0951 <= ord(c) <= 0x0957 for c in str(cell or "")))


if __name__ == "__main__":
    unittest.main()
