"""The 8 layouts of language set 12: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-12.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS
RUSSIAN = "абвгдежзийклмнопрстуфхцчшщъыьэюяё"
# CLDR has no alphabet of the first seven. Small letters; the capitals follow from them.
ALPHABETS = {
    "kv-RU": RUSSIAN + "ӧі", "ma-RU": RUSSIAN + "ӓӧӱӹҥ", "xl-RU": RUSSIAN + "әһҗңөү",
    "um-RU": RUSSIAN + "ӝӟӥӧӵ", "ih-RU": RUSSIAN + "Ӏ",
    "ab-GE": "абвгдежзиклмнопрстуфхцчшыьџҟҩҽҿәҵқӷӡҳԥҷҭ",
    "az-IR": "ابپتثجچحخدذرزژسشصضطظعغفقکگلمنوهیءئؤآۆۇؽ",
    "ht-HT": "òèqx",         # the other letters are the ones of en-US
}
OWN = {"ih-RU": "macos", "ht-HT": "macos"}      # the system with a layout; Linux for the others


class Set12Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, small in ALPHABETS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(set(small + small.upper()) - self.typed(tag, os_name), set())

    def test_only_one_system_has_a_layout(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag in ALPHABETS:
            own = OWN.get(tag, "linux")
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual("none" in entry, os_name != own)

    def test_a_system_without_a_layout_shows_the_one_of_the_other(self):
        for tag in ALPHABETS.keys() - {"ht-HT"}:    # its § key on macOS is the one of en-US
            types = [self.types(tag, os_name) for os_name in SYSTEMS]
            self.assertEqual(types[0], types[1], tag)
            self.assertEqual(types[1], types[2], tag)

    def test_the_shift_letters_of_azerbaijani(self):
        """At rest only the letters that Azerbaijani uses, the others while Shift is held (\\x19)."""
        rest = ""
        for row, cells in legends.tables()["az-IR"].items():
            if len(row) == 4 and row[3].isalpha() and cells[1] and "\\x19" not in cells[1]:
                rest += legends.norm(legends.text(cells[1], legends.names_to_cp())) or ""
        self.assertEqual({c for c in rest if c.isalpha()}, {legends.norm(c)[0] for c in "ۇۆؽئآژ"})


if __name__ == "__main__":
    unittest.main()
