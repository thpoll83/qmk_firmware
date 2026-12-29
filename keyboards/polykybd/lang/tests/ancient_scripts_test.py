"""fk-SE, gt-UA and og-IE: every sign of the script is on a key, and the keyboard types it when
it types Unicode (docs/lang/ancient-scripts.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import cuneiform_test as cuneiform

ELDER = "ᚠᚢᚦᚨᚱᚲᚷᚹᚺᚾᛁᛃᛇᛈᛉᛊᛏᛒᛖᛗᛚᛜᛞᛟ"
YOUNGER = "ᚠᚢᚦᚬᚱᚴᚼᚾᛁᛅᛋᛏᛒᛘᛚᛦ"
ANGLO_SAXON = "ᚠᚢᚦᚩᚱᚳᚷᚹᚻᚾᛁᛄᛇᛈᛉᛋᛏᛒᛖᛗᛚᛝᛟᛞᚪᚫᚣᛡᛠ"
VARIANTS = "ᚭᚽᛆᛌᛓᛙᛧ"           # Windows types these with the dead key \


class AncientScriptsTest(unittest.TestCase):
    types = cuneiform.CuneiformTest.types

    def test_both_rows_of_runes(self):
        types = self.types("fk-SE")
        self.assertEqual((len(ELDER), len(YOUNGER)), (24, 16))
        self.assertEqual((set(ELDER) | set(YOUNGER)) - set(types), set())
        self.assertEqual({r for r in ELDER if types[r][0].endswith("shift")}, set())
        self.assertEqual((types["ᚲ"], types["ᚴ"]), (["KC_K"], ["KC_K shift"]))

    def test_more_runes_without_a_system_layout(self):
        self.assertEqual((len(ANGLO_SAXON), len(VARIANTS)), (29, 7))
        for os_name in ("linux", "macos"):
            types = self.types("fk-SE", os_name)
            self.assertEqual(set(ELDER + YOUNGER + ANGLO_SAXON + VARIANTS) - set(types), set())
            self.assertEqual((types["ᛆ"], types["1"]), (["KC_1"], ["KC_1 altgr", "KC_1 shift+altgr"]))
        self.assertNotIn("ᛆ", self.types("fk-SE", "windows"))

    def test_ogham_on_macos_is_the_windows_layout(self):
        # The keys without a sign show the US character with every other line dark, and type nothing.
        types = self.types("og-IE", "macos")
        self.assertEqual(types, self.types("og-IE", "windows"))
        self.assertEqual((types["1"], types["\u1680"]), (["KC_1 altgr", "KC_1 shift+altgr"], ["KC_QUOTE"]))
        self.assertNotIn("/", types)

    def test_every_gothic_letter(self):
        types = self.types("gt-UA")
        self.assertEqual(cuneiform.chars(0x10330, 0x1034A) - set(types), set())
        # Keys that type two characters, and a mark on a dotted circle
        for text, key in (("\U00010339\u0308", "KC_Y"), ("\u0331\u0304", "KC_GRAVE"), ("\u0305", "KC_BACKSLASH")):
            self.assertEqual(types[text], [key])

    def test_every_ogham_sign(self):
        types = self.types("og-IE")
        self.assertEqual(cuneiform.chars(0x1680, 0x169C) - set(types), set())
        self.assertEqual(types["\u1680"], ["KC_QUOTE"])


if __name__ == "__main__":
    unittest.main()
