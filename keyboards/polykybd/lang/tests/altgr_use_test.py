"""lang/altgr_use.py: the class of a layout and the AltGr characters its keycaps show."""
import os
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [LANG, os.path.join(LANG, "scripts")]
import altgr_use  # noqa: E402
import check_legends_os as legends  # noqa: E402


class AltgrUseTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.use = altgr_use.Use()

    def rest(self, tag, os_name):
        return {row: pair[0] for row, pair in self.use.wanted(tag, os_name).items()}

    def test_decisions_name_a_layout_an_os_a_class_and_a_reason(self):
        for tag, per_os in self.use.decided.items():
            self.assertIn(tag, self.use.tabs)
            for os_name, (word, why) in per_os.items():
                self.assertIn(os_name, altgr_use.SYSTEMS + ("all",), tag)
                self.assertIn(word, altgr_use.CLASSES, tag)
                self.assertGreater(len(why), 20, tag)

    def test_every_language_has_its_writing_data(self):
        self.assertEqual(set(self.use.tabs), set(self.use.writing) & set(self.use.tabs))

    def test_a_language_with_letters_on_altgr_shows_every_character(self):
        self.assertEqual(self.use.classify("pl-PL", "linux")[0], "common")
        shown = self.rest("pl-PL", "linux")
        self.assertEqual((shown["KC_A"], shown["KC_F"]), ("ą", "æ"))

    def test_a_dead_key_makes_a_letter_reachable(self):
        # Spanish types á with the ´ dead key, so AltGr+A on Linux is not needed for it.
        self.assertEqual(self.use.classify("es-ES", "linux")[0], "signs")

    def test_signs_shows_what_is_printed_and_used(self):
        self.assertEqual(self.use.classify("de-DE", "linux")[0], "signs")
        shown = self.rest("de-DE", "linux")
        self.assertEqual([shown.get(k) for k in ("KC_Q", "KC_E", "KC_7", "KC_M")], ["@", "€", "{", "µ"])
        for row in ("KC_D", "KC_G", "KC_T"):        # ð ŋ ŧ
            self.assertNotIn(row, shown)

    def test_rare_shows_digit_and_symbol_keys_only(self):
        self.assertEqual(self.use.classify("en-US", "macos")[0], "rare")
        shown = self.rest("en-US", "macos")
        self.assertEqual(shown["KC_4"], "¢")
        self.assertFalse([row for row in shown if altgr_use.is_letter_key(row)])

    def test_keep_and_layouts_without_a_reference_are_left_alone(self):
        self.assertIsNone(self.use.wanted("ja-JP", "windows"))
        self.assertIsNone(self.use.wanted("nv-US", "windows"))

    def test_no_hint_repeats_a_legend_of_its_key(self):
        for tag in self.use.tabs:
            for os_name in altgr_use.SYSTEMS:
                for row, v in self.use.drawn(tag, os_name).items():
                    if v["altgr"]:
                        same = {legends.norm(c) for c in (v["base"], v["shift"]) if c}
                        self.assertNotIn(legends.norm(v["altgr"]), same, (tag, os_name, row))


if __name__ == "__main__":
    unittest.main()
