"""The 8 layouts of language set 17: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-17.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unicodedata
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS


def span(*ranges):
    return {chr(c) for first, last in ranges for c in range(first, last + 1)}


# All letters, signs and digits of the script, or the ones of the language
LETTERS = {
    "bu-ID": span((0x1A00, 0x1A1B), (0x1A1E, 0x1A1F)),
    "rj-ID": span((0xA930, 0xA953), (0xA95F, 0xA95F)),
    "fb-PH": span((0x1700, 0x170C), (0x170D, 0x1714), (0x1735, 0x1736)),
    "md-IQ": span((0x0840, 0x085B), (0x085E, 0x085E)),
    "oy-SO": span((0x10480, 0x1049D), (0x104A0, 0x104A9)),
    "mz-CN": set("ᠠᡝᡳᠣᡠᡡᠨᡴᡤᡥᠪᡦᠰᡧᡨᡩᠯᠮᠴᠵᠶᡵᡶᠸᡢᠺᡬᡭᡮᡯᡰᡱᡲ"),
    "xb-CN": set("ᠠᡝᡞᠣᡠᡡᠨᡣᡤᡥᠪᡦᠰᡧᡨᡩᠯᠮᠴᡪᠶᠷᡫᠸᡢᠺᡬᡭᡮᡯᡰᡱᡲ"),
    "oi-CN": set("ᠠᡄᡅᡆᡇᡈᡉᠨᡊᡋᡌᡍᡎᡏᠯᠰᠱᡐᡑᡒᡓᡔᡕᠷᡖᡗᡘᡙᡚᡜᡃ"),
}
# Letters of the script that the layout has not
NOT_THERE = {"rj-ID": "\ua93b\ua953"}
# The system with a layout for the language. The others show the same characters.
OWN = {"bu-ID": "windows", "rj-ID": "macos", "fb-PH": "linux", "md-IQ": "macos", "oy-SO": "windows",
       "mz-CN": "linux", "xb-CN": "linux", "oi-CN": "linux"}


class Set17Test(unittest.TestCase):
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

    def test_the_brackets_of_mandaic_are_the_typed_ones(self):
        # The keyboard mirrors them when it draws a right-to-left layout (base/bidi_mirror.h)
        self.assertEqual(self.types("md-IQ", "macos"), self.types("md-IQ", "windows"))
        cells = legends.tables()["md-IQ"]
        self.assertEqual([cells["KC_9"][1], cells["KC_0"][1]], [")", "("])

    def test_the_signs_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it. The variation
        # selectors of Mongolian (U+180B to U+180D) have a sign in a box.
        for tag in OWN:
            for row, cells in legends.tables()[tag].items():
                for cell in cells if row.startswith("KC_") else ():
                    with self.subTest(tag=tag, row=row):
                        self.assertFalse([c for c in str(cell or "") if unicodedata.category(c) == "Mn"
                                          and not "\u180b" <= c <= "\u180d"])


if __name__ == "__main__":
    unittest.main()
