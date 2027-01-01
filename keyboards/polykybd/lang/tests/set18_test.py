"""The 18 layouts of language set 18: which letters of the language are on a key, and that each
system without a layout shows the one of the other system (docs/lang/language-set-18.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unicodedata
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS


def span(first, last):
    return {chr(c) for c in range(first, last + 1)}


LONG = "\u1404\u1406\u140b\u1432\u1434\u1439\u144f\u1451\u1456\u146e\u1470\u1473\u148c\u148e\u1491"
# The letters that make the layout differ from the one of another language here
LETTERS = {
    "me-ME": set("абвгдђежзијклљмнњопрстћуфхцчџш"),
    "nt-CA": span(0x11AB0, 0x11ABB) | set(LONG),
    "nk-CA": set(LONG) | set("ᐁᑌᑫᒉᒣᓀᓓᓭᔦᕓ"),
    "kt-CA": set("áéíóúǂʔʾ·¢\u0313"),
    "sp-CA": set("áéíóú\u0313"),
    "cd-US": set("ʷʔ√əɫɛɪǰʕščɔ\u0323"),
    "ax-US": set("áéíóúθčɔʔ\u0313"),
    "oh-US": set("áéíóúščñ\u0324"),
    "wx-MX": set("ɨƗʔˀñ"),
    "ld-IT": set("àáèéëìòùć"),
    "ov-SE": set("åäöðłŋ\u0328"),
    "ct-RO": set("ıĭñğüşiöçâj"),
    "fx-TW": set("éʉɨḻʼ"),
    "xs-TW": set("ʼː"),
    "cx-RU": set("ăĕĭşšüöçğı"),
    "bl-BY": set("ćčłńśšŭźž"),
    "pe-ID": set("ابتثجحخدذرزسشصضطظعغفقكلمنهويءڎڟڠڤڮۑچ"),
    "gc-IE": set("áéíóúḃċḋḟġṁṗṡṫ"),
}
# Characters that a layout does not type: Windows has 𑪲 on Shift+2, and once more with AltGr
NOT_THERE = {("nt-CA", "windows"): "\U00011AB3"}
# The system with a layout for the language, where only one has it. The others show the same characters.
OWN = {**{tag: "linux" for tag in ("kt-CA", "sp-CA", "cd-US", "ax-US", "ld-IT", "ov-SE", "ct-RO", "fx-TW", "xs-TW",
                                   "cx-RU", "bl-BY", "pe-ID", "gc-IE")},
       **{tag: "macos" for tag in ("nk-CA", "oh-US", "wx-MX")}}


class Set18Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    have = self.typed(tag, os_name)
                    self.assertEqual("".join(sorted(letters - have)), NOT_THERE.get((tag, os_name), ""))

    def test_one_system_has_a_layout_and_the_others_show_it(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag, own in OWN.items():
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual("none" in entry, os_name != own)
                    self.assertEqual(self.types(tag, os_name), self.types(tag, own))

    def test_nattilik_differs_between_windows_and_macos(self):
        contract = legends.load("os_layouts.yaml")["languages"]["nt-CA"]
        self.assertEqual(contract["linux"]["same_as"], "macos")
        self.assertEqual(self.types("nt-CA", "linux"), self.types("nt-CA", "macos"))
        self.assertNotEqual(self.types("nt-CA", "windows"), self.types("nt-CA", "macos"))

    def test_montenegrin_in_cyrillic_is_serbian(self):
        for os_name in SYSTEMS:
            with self.subTest(os_name=os_name):
                self.assertEqual(self.types("me-ME", os_name), self.types("sr-RS", os_name))

    def test_the_marks_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it
        for tag in LETTERS:
            for row, cells in legends.tables()[tag].items():
                for cell in cells if row.startswith("KC_") else ():
                    with self.subTest(tag=tag, row=row):
                        self.assertFalse([c for c in str(cell or "") if unicodedata.category(c) == "Mn"])


if __name__ == "__main__":
    unittest.main()
