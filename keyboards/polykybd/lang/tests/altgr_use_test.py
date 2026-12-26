"""lang/altgr_use.py: the AltGr characters a keycap shows."""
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

    def test_decisions_name_a_layout_and_a_reason(self):
        for tag, d in self.use.decided.items():
            self.assertTrue(tag in self.use.tabs or any(t[:2] == tag for t in self.use.tabs), tag)
            self.assertLessEqual(set(d), {"also", "letters", "show", "keep", "why"}, tag)
            self.assertGreater(len(d["why"]), 20, tag)
            self.assertEqual(d.get("letters", "all"), "all", tag)

    def test_a_key_the_maintainer_chose_is_shown(self):
        for tag, d in self.use.decided.items():
            for os_name, rows in (d.get("show") or {}).items():
                for t in [t for t in self.use.tabs if self.use.decision(t) is d]:
                    shown = self.rest(t, os_name)
                    self.assertEqual([r for r in rows if not shown.get(r)], [], (t, os_name))
        self.assertEqual(self.rest("ar-AE", "macos")["KC_2"], "ط")

    def test_every_language_has_its_writing_data(self):
        self.assertLessEqual(set(self.use.tabs), set(self.use.writing))

    def test_the_letters_of_the_language_are_shown_and_no_others(self):
        shown = self.rest("pl-PL", "linux")
        self.assertEqual([shown.get(k) for k in ("KC_A", "KC_L", "KC_Z")], ["ą", "ł", "ż"])
        for row in ("KC_F", "KC_G", "KC_D", "KC_T"):        # æ ŋ ð ŧ
            self.assertNotIn(row, shown)

    def test_what_the_national_layout_types_is_shown(self):
        shown = self.rest("de-DE", "linux")
        self.assertEqual([shown.get(k) for k in ("KC_Q", "KC_E", "KC_7", "KC_M", "KC_2")],
                         ["@", "€", "{", "µ", "²"])

    def test_us_international_is_no_national_layout(self):
        shown = self.rest("nl-NL", "windows")
        self.assertEqual(shown["KC_E"], "é")                # a letter of Dutch
        for row in ("KC_L", "KC_Z", "KC_1", "KC_6"):        # ø æ ¡ ¼
            self.assertNotIn(row, shown)

    def test_everyday_signs_are_on_digit_and_symbol_keys_only(self):
        shown = self.rest("en-US", "macos")
        self.assertEqual((shown["KC_4"], shown["KC_MINUS"]), ("¢", "–"))
        self.assertFalse([row for row in shown if altgr_use.is_letter_key(row)])

    def test_shift_altgr_alone_shows_at_rest_when_it_is_an_everyday_character(self):
        def rows(tag, os_name):
            return {r[3:] for r in self.use.at_rest(tag, os_name)}
        self.assertEqual(rows("ru-RU", "macos"), {"0", "1", "9", "BACKSLASH"})     # } ™ { |
        self.assertEqual(rows("lv-LV", "windows"), {"5", "7", "8"})                              # ° ± ×
        self.assertEqual(rows("hi-IN", "windows"), {"H"})       # फ़, and not the religious ॐ on X
        self.assertEqual(rows("fa-IR", "linux"), {"9", "0"})        # 1 to 8 have an AltGr hint

    def test_a_rare_shift_altgr_character_does_not_show_at_rest(self):
        for tag, os_name, row, char in (("en-GB", "linux", "KC_NONUS_BACKSLASH", "¦"), ("mr-IN", "windows", "KC_Z", "ऽ"),
                                        ("kn-IN", "windows", "KC_F", "ಌ"), ("bn-BD", "macos", "KC_1", "৴")):
            self.assertEqual(self.use.wanted(tag, os_name)[row], ("", char))        # with Shift held
            self.assertNotIn(row, self.use.at_rest(tag, os_name), (tag, char))

    def test_the_arabic_mark_pairs_show_only_with_altgr_held(self):
        """Too small to read in the corner (maintainer, 2026-12-26)."""
        for tag in ("ar-DZ", "ar-MA", "ar-TN"):
            for key in "QWERCV":
                cell = self.use.tabs[tag]["KC_" + key][3]
                self.assertTrue(str(cell).startswith('U"\\x19'), (tag, key, cell))
                self.assertTrue(self.use.drawn(tag, "windows")["KC_" + key]["altgr"].endswith("\u0651"), (tag, key))

    def test_a_character_is_shown_on_one_key(self):
        for tag in self.use.tabs:
            for os_name in altgr_use.SYSTEMS:
                chars = [a or both for a, both in (self.use.wanted(tag, os_name) or {}).values()]
                self.assertEqual(len(chars), len(set(chars)), (tag, os_name))

    def test_keep_and_layouts_without_a_reference_are_left_alone(self):
        self.assertIsNone(self.use.wanted("ja-JP", "windows"))
        self.assertEqual(self.use.wanted("nv-US", "windows"), {})

    def test_no_hint_repeats_a_legend_of_its_key(self):
        for tag in self.use.tabs:
            for os_name in altgr_use.SYSTEMS:
                for row, v in self.use.drawn(tag, os_name).items():
                    if v["altgr"]:
                        same = {legends.norm(c) for c in (v["base"], v["shift"]) if c}
                        self.assertNotIn(legends.norm(v["altgr"]), same, (tag, os_name, row))


if __name__ == "__main__":
    unittest.main()
