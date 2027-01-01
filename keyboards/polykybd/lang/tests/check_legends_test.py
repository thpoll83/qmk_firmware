"""The legend check itself: today's tables pass, and each kind of mistake is reported."""
import copy
import os
import re
import subprocess
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [LANG, os.path.join(LANG, "scripts")]
try:
    import yaml  # noqa: F401
except ImportError as ex:
    raise unittest.SkipTest("needs PyYAML") from ex
import check_legends_os as check  # noqa: E402


class LegendCheckTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.found, cls.compared, cls.skipped, cls.errors = check.compare()
        cls.doc = check.load("legend_os_accept.yaml")
        cls.names = check.names_to_cp()
        cls.typed = check.load("os_typed.yaml")

    def _lines(self, found):
        return check.problems(found, self.compared, self.doc)

    def _diff(self, tag, os_name, layout, row, column, cell):
        """The differences of one table after one cell is changed."""
        tabs = check.tables()
        cells = copy.deepcopy(tabs[tag])
        cells[row] = (list(cells.get(row) or []) + [None] * 4)[:4]
        cells[row][column] = cell
        mine = check.drawn(tag, os_name, cells, tabs["en-US"], check.load("os_legends.yaml"), self.names)
        data = self.typed[os_name][layout]
        return check.differences(tag, mine, data["keys"], data.get("caps") or {})

    def test_the_tables_match_their_layouts(self):
        self.assertEqual(self.errors + self._lines(self.found), [])

    def test_every_language_has_a_status_on_windows_and_linux(self):
        pairs = self.compared | {s[:2] for s in self.skipped}
        self.assertEqual(pairs, {(t, o) for t in check.tables() for o in check.SYSTEMS})
        self.assertFalse(self.compared & {s[:2] for s in self.skipped})

    def test_a_wrong_cell_is_reported(self):
        for tag, os_name, layout, row, column, cell, level in (
                ("de-DE", "windows", "00000407", "KC_Z", 0, "z", "base"),
                ("de-DE", "linux", "de", "KC_2", 1, "@", "shift"),
                ("pl-PL", "windows", "00000415", "KC_A", 3, "UMLAUT_A_SMALL", "altgr"),
                ("ar-MA", "windows", "00020401", "KC_1", 0, "1", "base"),
                ("he-IL", "windows", "0002040d", "KC_1", 2, None, "caps"),
                ("en-US", "linux", "us", "KC_COMMA", 2, None, "caps"),
                ("de-DE", "windows", "00000407", "KC_1", 2, 1, "caps")):
            before = self._diff(tag, os_name, layout, "KC_ESCAPE", 0, None).get(row, {})
            after = self._diff(tag, os_name, layout, row, column, cell).get(row, {})
            self.assertNotIn(level, before, (tag, row))
            self.assertIn(level, after, (tag, row))

    def test_a_layout_of_another_arrangement_is_not_skipped(self):
        """ar-MA was a copy of ar-SA: nearly every number key and many letters differ."""
        tabs = check.tables()
        mine = check.drawn("ar-MA", "windows", tabs["ar-SA"], tabs["en-US"], {}, self.names)
        out = check.differences("ar-MA", mine, self.typed["windows"]["00020401"]["keys"])
        self.assertGreater(sum(len(v) for v in out.values()), 25)

    def test_a_listed_difference_that_changes_or_goes_is_reported(self):
        cell, pair = next(iter(self.found.items()))
        self.assertTrue(self._lines({**self.found, cell: [pair[0], "?"]}))
        self.assertTrue(self._lines({c: p for c, p in self.found.items() if c != cell}))

    def test_a_caps_lock_legend_is_compared_with_the_character_of_caps_lock(self):
        mine = {"KC_I": {"base": "i", "shift": "İ", "altgr": None, "caps": "İ"}}
        self.assertEqual(check.differences("az-AZ", mine, {"KC_I": ["i", "İ"]}, {"KC_I": "İ"}), {})
        self.assertIn("caps", check.differences("az-AZ", mine, {"KC_I": ["i", "İ"]}, {"KC_I": "I"})["KC_I"])

    def test_the_keyboard_type_of_macos_follows_windows_and_not_the_legends(self):
        """The check chose the type that fits the legends, so ₹ of Tamil stayed on the key
        beside Shift, and Russian had the Latin Ë."""
        contract = check.load("os_layouts.yaml")["languages"]
        for tag, left, iso in (("en-US", "`", "§"), ("de-DE", "^", "<"), ("pt-PT", "§", "<"), ("es-ES", "º", "<"),
                               ("ta-IN", "₹", None), ("tg-TJ", "ё", "]"), ("ky-KG", "ё", "]"),
                               ("rl-RS", "“", "<"), ("hr-HR", "“", "<")):
            keys = check.as_typed(tag, "macos", self.typed, contract)["keys"]
            self.assertEqual([check.norm((keys.get(r) or [None])[0]) for r in ("KC_GRAVE", "KC_NONUS_BACKSLASH")],
                             [left, iso], tag)
        self.assertEqual(check.as_typed("ru-RU", "macos", self.typed, contract)["keys"]["KC_GRAVE"][:2], ["ё", "Ё"])

    def test_a_character_without_a_shape_is_compared_by_its_name(self):
        for char, name in check.INVISIBLE.items():
            self.assertEqual((check.norm(char), check.norm(name)), (name, name))
        mine = {"KC_GRAVE": {"base": "ZWNJ", "shift": None, "altgr": None, "caps": None}}
        self.assertEqual(check.differences("km-KH", mine, {"KC_GRAVE": ["\u200c", "\u200d"]}),
                         {"KC_GRAVE": {"shift": ["ZWJ", None]}})
        self.assertEqual(check.norm("\u25cc\u0dca\u200d\u0dbb"), "\u0dca\u200d\u0dbb")     # a joiner in a sign counts

    def test_the_tables_have_the_bracket_that_the_key_types(self):
        # Also for a right-to-left language: only the drawing mirrors it (base/bidi_mirror.h).
        names = {"base": None, "altgr": None, "caps": None}
        for tag in ("ar-SA", "en-US"):
            self.assertTrue(check.differences(tag, {"KC_9": {**names, "shift": "("}}, {"KC_9": [None, ")"]}))
            self.assertEqual(check.differences(tag, {"KC_9": {**names, "shift": ")"}}, {"KC_9": [None, ")"]}), {})

    def test_the_right_to_left_languages(self):
        rtl = check.right_to_left()
        self.assertEqual({tag[:2] for tag in rtl} - {"az", "ku", "uz"}, {"ae", "ar", "dv", "fa", "ff", "he", "ks", "md", "mj", "nq", "ok", "ot", "pe", "ps", "rh", "rv", "sd", "sy", "ug", "ur", "yi"})
        # az-AZ, ku-TR and uz-UZ are Latin, ac-AZ and uc-UZ are Cyrillic
        self.assertEqual({tag for tag in rtl if tag[:2] in ("az", "ku", "uz")}, {"az-IR", "ku-IQ", "uz-AF"})
        with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
            cases = f.read().split("bool lang_is_rtl(", 1)[1].split("return true;", 1)[0]
        self.assertEqual({f"{c[:2].lower()}-{c[2:]}" for c in re.findall(r"^case LANG_(\w+):$", cases, re.M)}, rtl)

    def test_similar_characters_stay_different(self):
        for a, b in (("º", "o"), ("²", "2"), ("ş", "ș"), ("ě", "ĕ"), ("ő", "ŏ"), ("|", "¦"), ("…", ".")):
            self.assertNotEqual(check.norm(a), check.norm(b))

    def test_the_review_lists_every_exception_and_the_unconfirmed_ones_first(self):
        out = subprocess.run([sys.executable, os.path.join(LANG, "scripts", "check_legends_os.py"),
                              "--review"], capture_output=True, text=True, check=True).stdout
        heads = [line for line in out.split("\n") if line and not line.startswith(" ")]
        self.assertEqual({h.split(":")[0] for h in heads}, set(self.doc))
        states = ["NOT CONFIRMED" in h for h in heads]
        self.assertEqual(states, sorted(states, reverse=True))

    def test_a_reason_that_the_maintainer_did_not_confirm_is_a_problem(self):
        cells = {"cs-CZ": {"linux": {"KC_1": {"shift": ["1", "!"]}}}}
        found = check.flat(cells)
        for reason, problem in (({"why": "x", "cells": cells}, True),
                                ({"why": "x", "confirmed": "2026-12-25", "cells": cells}, False)):
            lines = check.problems(found, {("cs-CZ", "linux")}, {"new": reason})
            self.assertEqual([line.split()[0] for line in lines], ["NOT"] if problem else [])


if __name__ == "__main__":
    unittest.main()
