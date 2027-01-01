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

    def test_a_held_only_cell_has_a_held_only_entry(self):
        self.assertIn("\\x19", sa.legends.tables()["te-IN"]["KC_EQUAL"][3])
        self.assertEqual(self.table["te-IN", "windows", "KC_EQUAL"][0], sa.HELD)
        self.assertEqual(self.table["en-IN", "windows", "KC_A"][:1], [0x100])

    def test_inuktitut_does_not_repeat_a_letter_with_a_dot(self):
        """ᒌ is ᒋ with a dot: no hint, not at rest and not with Shift. Another character is one."""
        layouts = sa.Layouts()
        for tag in ("iu-CA", "nt-CA", "nk-CA"):
            for os_name in sa.SYSTEMS:
                for row, cell in layouts.drawn(tag, os_name).items():
                    with self.subTest(tag=tag, os_name=os_name, row=row):
                        own = layouts.overrides[tag].get(os_name, {}).get(row, {}) if tag in layouts.overrides else {}
                        altgr = str(own.get("altgr", (list(layouts.tabs[tag].get(row) or []) + [None] * 4)[3]))
                        if sa.repeats(cell["base"], cell["altgr"]):
                            self.assertIn("\\x19", altgr)
                        cps = self.table.get((tag, os_name, row)) or []
                        if cps:
                            self.assertEqual(cps[0] == sa.HELD, sa.repeats(cell["shift"], chr(cps[-1])))
        self.assertEqual(self.table["nk-CA", "macos", "KC_F"][-1], ord("#"))
        self.assertEqual(self.table["iu-CA", "windows", "KC_Q"], [sa.HELD, 0x148C])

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
