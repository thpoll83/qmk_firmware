"""The 8 layouts of language set 13: which letters of the language are on a key, and that the
keyboard types them when it types Unicode (docs/lang/language-set-13.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import set10_test

legends = set10_test.legends
SYSTEMS = set10_test.SYSTEMS
# The characters beside the ones of en-US. Shift types no capital for Nez Perce and Lushootseed.
LETTERS = {
    "cw-US": "ʋ Ʋ ʼ", "ci-US": "ʼ á í ó Á Í Ó", "mu-US": "ē Ē q", "ap-US": "ł Ł ʼ á é í ó ú",
    "np-US": "á é í ó ú ł x̣ ʼ ·",
    "ls-US": "ə š ʷ ʔ ǰ x̌ č ɬ q̓ w̓ t̓ y̓ p̓ dᶻ k̓ l̓ c̓ č̓ ƛ̓",
    "mc-CA": "ɨ Ɨ ô Ô ʼ", "pq-CA": "ĩ Ĩ ô Ô ə Ə",
}
# The dead keys: row, level and the glyph
DEAD = {
    "cw-US": {"KC_RBRC": ["DK_LINE_BELOW"]},
    "ci-US": {"KC_LBRC": ["DK_ACUTE", "DK_LINE_BELOW_ACUTE"], "KC_RBRC": ["DK_CIRCUMFLEX", "DK_LINE_BELOW_CIRCUMFLEX"],
              "KC_SEMICOLON": ["DK_LINE_BELOW"]},
    "mu-US": {"KC_BACKSLASH": ["DK_CIRCUMFLEX", "DK_OGONEK"]},
    "ap-US": {"KC_GRAVE": ["DK_GRAVE", "DK_TILDE"], "KC_LBRC": ["DK_OGONEK", "DK_OGONEK_MACRON"],
              "KC_RBRC": ["DK_OGONEK_ACUTE", "DK_OGONEK_GRAVE"], "KC_SLASH": ["DK_ACUTE"]},
    "mc-CA": {"KC_SEMICOLON": ["DK_BREVE"], "KC_SLASH": ["DK_MACRON"]},
}


class Set13Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed
    setUpClass = classmethod(set10_test.Set10Test.setUpClass.__func__)

    def test_the_letters(self):
        for tag, letters in LETTERS.items():
            for os_name in SYSTEMS:
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(set(letters.split()) - set(self.types(tag, os_name)) - self.typed(tag, os_name), set())

    def test_only_macos_has_a_layout_and_the_others_show_it(self):
        contract = legends.load("os_layouts.yaml")["languages"]
        for tag in LETTERS:
            for os_name in SYSTEMS:
                entry = contract[tag][os_name]
                with self.subTest(tag=tag, os_name=os_name):
                    self.assertEqual(entry.get("same_as"), None if os_name == "macos" else "macos")
                    self.assertEqual("none" in entry, os_name != "macos")
                    self.assertEqual(self.types(tag, os_name), self.types(tag, "macos"))

    def test_the_dead_keys(self):
        for tag in LETTERS:
            rows = legends.tables()[tag]
            shown = {row: [c for c in cells[:2] if str(c).startswith("DK_")] for row, cells in rows.items()}
            self.assertEqual({row: cells for row, cells in shown.items() if cells}, DEAD.get(tag, {}), tag)

    def test_the_shift_letters_show_only_while_shift_is_held(self):
        for tag, keys in (("np-US", "A E I O U L X"), ("ls-US", "Q W T Y P D K L SEMICOLON C V")):
            held = {row for row, cells in legends.tables()[tag].items() if "\\x19" in str(cells[1])}
            self.assertEqual(held, {"KC_" + key for key in keys.split()}, tag)


if __name__ == "__main__":
    unittest.main()
