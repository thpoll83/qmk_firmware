"""Unit tests for the AltGr hint while Shift is held (lang/shift_altgr.py).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import os
import re
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, LANG)
import shift_altgr as sa  # noqa: E402


class HintTest(unittest.TestCase):
    """hint(what the cell shows, what AltGr types, what Shift+AltGr types)"""

    def test_shows_the_shift_altgr_character(self):
        self.assertEqual(sa.hint("ā", "ā", "Ā"), "Ā")

    def test_nothing_typed_hides_the_hint(self):
        self.assertEqual(sa.hint("€", "€", None), "")

    def test_the_same_character_keeps_the_cell(self):
        self.assertIsNone(sa.hint("€", "€", "€"))

    def test_an_orientation_hint_is_kept(self):
        # Cherokee's Latin letter: AltGr types something else, so the cell is no answer
        self.assertIsNone(sa.hint("e", "ꭱ", "Ꭱ"))

    def test_a_cell_with_the_shift_altgr_character_is_kept(self):
        self.assertIsNone(sa.hint("Ā", "ā", "Ā"))

    def test_both_characters_become_the_shift_altgr_one(self):
        self.assertEqual(sa.hint("< «", "<", "«"), "«")
        self.assertEqual(sa.hint("<«", "<", "«"), "«")

    def test_no_legend_gets_no_hint(self):
        self.assertIsNone(sa.hint(None, "ā", "Ā"))


class EntriesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.table = {(t, o, r): c for t, o, r, c in sa.entries()}

    def test_english_india(self):
        self.assertEqual(self.table["en-IN", "windows", "KC_A"], [0x100])
        self.assertEqual(self.table["en-IN", "windows", "KC_4"], [])
        self.assertNotIn(("en-IN", "linux", "KC_A"), self.table)      # no AltGr there

    def test_a_key_without_a_hint_has_its_character(self):
        self.assertEqual(self.table["de-DE", "linux", "KC_A"], [0xC6])      # Æ
        self.assertEqual(self.table["az-AZ", "macos", "KC_1"], [0x2044])    # ⁄

    def test_a_key_without_a_hint_gets_no_empty_entry(self):
        tabs, names = sa.legends.tables(), sa.legends.names_to_cp()
        over = sa.legends.load("os_legends.yaml")
        for (tag, os_name, row), cps in self.table.items():
            if tag in ("de-DE", "ba-RU", "ar-AE") and not cps:
                drawn = sa.legends.drawn(tag, os_name, tabs[tag], tabs["en-US"], over, names)
                self.assertTrue(drawn[row]["altgr"], (tag, os_name, row))

    def test_no_entry_repeats_the_shift_legend(self):
        names, tabs = sa.legends.names_to_cp(), sa.legends.tables()
        over = sa.legends.load("os_legends.yaml")
        for tag in ("de-DE", "ba-RU", "ar-AE", "ar-DZ"):
            for os_name in sa.SYSTEMS:
                drawn = sa.legends.drawn(tag, os_name, tabs[tag], tabs["en-US"], over, names)
                for (t, o, row), cps in self.table.items():
                    if (t, o) == (tag, os_name) and cps and not drawn[row]["altgr"]:
                        self.assertNotEqual("".join(map(chr, cps)), drawn[row]["shift"], (t, o, row))

    def test_one_entry_per_key(self):
        self.assertEqual(len(self.table), len(sa.entries()))

    def test_exceptions_keep_their_hint(self):
        accept = sa.legends.flat(sa.legends.load("legend_os_accept.yaml")["kana-hint"]["cells"])
        self.assertTrue(accept)
        self.assertFalse([c for c in accept if c[:3] in self.table])

    def test_macos_never_hides_a_hint_without_a_source(self):
        layouts = sa.Layouts()
        for tag, os_name, row in self.table:
            if os_name == "macos":
                self.assertIn(row, layouts.quads(tag, "macos"))

    def test_altgr_held_shows_what_altgr_types(self):
        held = {(t, o, r): c for t, o, r, c in sa.held_entries()}
        self.assertEqual(held["de-DE", "linux", "KC_A"], [0xE6])            # æ, no hint at rest
        self.assertNotIn(("de-DE", "linux", "KC_Q"), held)                  # the @ cell has it
        self.assertNotIn(("ja-JP", "windows", "KC_Q"), held)
        self.assertNotIn(("ne-NP", "linux", "KC_Q"), held)                  # AltGr changes nothing
        self.assertTrue(all(held.values()))

    def test_no_key_takes_the_altgr_hint_of_en_us(self):
        # drawn() in check_legends_os.py has the same rule: a key that takes its base from
        # en-US would show the – of en-US on macOS, where Korean types - with Option.
        with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
            self.assertNotRegex(f.read(), r"lang_cell\(0, index, VAR_ALTGR\)")

    def test_every_layout_has_a_place_for_the_hints(self):
        # Every key can show its Shift+AltGr character; without offsets it covers the legend.
        for tag, cells in sa.legends.tables().items():
            for cat in ("letter", "num", "sym"):
                for axis in ("hoffset", "voffset"):
                    row = "{%s.%s}" % (cat, axis)
                    self.assertIsNotNone((cells.get(row) or [None] * 4)[3], (tag, row))

    def test_the_c_table_is_this_table(self):
        with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
            src = f.read()
        start = src.rindex("static const shift_altgr_t shift_altgr[]")
        rows = src[start:src.index("\n};", start)].split("\n")[1:]
        self.assertEqual(sum(len(re.findall("OS_LEGEND_", r)) for r in rows), len(self.table))

    def test_khmer_lunar_dates(self):
        self.assertIn([0x19E0], self.table.values())


class TypedLevelsTest(unittest.TestCase):
    """--typed: the characters the keycap tuner offers."""
    @classmethod
    def setUpClass(cls):
        cls.typed = sa.typed_levels()

    def test_both_levels(self):
        self.assertEqual(self.typed["en-IN"]["windows"]["KC_A"], ["ā", "Ā"])

    def test_only_altgr(self):
        self.assertEqual(self.typed["ar-AE"]["linux"]["KC_SLASH"], ["٭", ""])

    def test_a_right_to_left_language_has_the_brackets_that_it_types(self):
        self.assertEqual(self.typed["ar-AE"]["linux"]["KC_BACKSLASH"][0], "⟨")
        self.assertEqual(self.typed["en-IE"]["linux"]["KC_Z"], ["⟨", "⟩"])

    def test_the_iso_key_has_no_row_of_its_own(self):
        # It has the key code of the backslash key: legend_row() in lang_lut.c.
        rows = {r for o in self.typed.values() for keys in o.values() for r in keys}
        self.assertIn("KC_BACKSLASH", rows)
        self.assertNotIn("KC_NONUS_HASH", rows)

    def test_no_empty_pair(self):
        self.assertFalse([1 for o in self.typed.values() for k in o.values()
                          for pair in k.values() if not any(pair)])


class RestHintTest(unittest.TestCase):
    """The hints of keys without an AltGr hint, drawn at rest with every other line dark."""

    @classmethod
    def setUpClass(cls):
        cls.rest = sa.rest_hints()
        cls.table = {(t, o, r): c for t, o, r, c in sa.entries()}

    def test_each_has_a_character_and_no_altgr_legend(self):
        use = sa.legends
        tabs, over, names = use.tables(), use.load("os_legends.yaml"), use.names_to_cp()
        self.assertGreater(len(self.rest), 50)
        for tag, os_name, row in self.rest:
            self.assertTrue(self.table[tag, os_name, row], (tag, os_name, row))
            drawn = use.drawn(tag, os_name, tabs[tag], tabs["en-US"], over, names)
            self.assertFalse(drawn[row]["altgr"], (tag, os_name, row))

    def test_a_character_that_moved_for_a_digit_is_not_one(self):
        for tag, os_name, row in (("bn-IN", "linux", "KC_4"), ("ba-RU", "windows", "KC_8"), ("vi-VN", "linux", "KC_5")):
            self.assertNotIn((tag, os_name, row), self.rest)

    def test_the_c_table_has_the_flag_on_the_same_keys(self):
        with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
            flagged = re.findall(r"^    \{LANG_(\w+), ([^,]+), \d+ \| SHIFT_ALTGR_AT_REST, .*/\* (KC_\w+) \*/", f.read(), re.M)
        got = {(lang, os_name.strip()[len("OS_LEGEND_"):].lower(), row) for lang, mask, row in flagged for os_name in mask.split("|")}
        self.assertEqual(got, {(t.replace("-", "").upper(), o, r) for t, o, r in self.rest})


if __name__ == "__main__":
    unittest.main()
