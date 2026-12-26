"""The rules that keep every keycap equal to the OS layout (docs/lang/os-legends.md).

check_legends_test.py compares the legends that are there. These tests also fail when a
legend is missing, when a layout cannot type the letters of its language, and when a cell is
in a place that the firmware does not read.

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import collections
import os
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [LANG, os.path.join(LANG, "scripts")]
import check_layout_letters as letters  # noqa: E402
import check_legends_os as legends  # noqa: E402
import gen_altgr_hints  # noqa: E402
import gen_os_legends  # noqa: E402

# Characters that a layout types and no font of the keyboard has. A font that gets one of
# them makes the test fail: run the generators then, and take it out here.
NO_GLYPH = {"\u20C1", "\u0310"}


class EveryKeyShowsWhatTheLayoutTypesTest(unittest.TestCase):
    def test_no_base_shift_or_caps_legend_is_missing_or_different(self):
        gen = gen_os_legends.Generator()
        todo = {tag: count for tag in gen.tabs if (count := gen.language(tag))}
        self.assertEqual(todo, {}, "run lang/scripts/gen_os_legends.py --write")
        self.assertLessEqual({m[4] for m in gen.missing}, NO_GLYPH)

    def test_no_altgr_hint_is_missing_or_different(self):
        new, missing = gen_altgr_hints.plan()
        self.assertEqual({k: v for k, v in new.items() if v}, {}, "run lang/scripts/gen_altgr_hints.py")
        self.assertEqual({char for *_, char in missing}, NO_GLYPH)

    def test_no_legend_is_on_the_iso_row(self):
        # The # key left of Enter has the code of the backslash key: the firmware reads its
        # legends from KC_BACKSLASH, and a cell here is never drawn.
        over = legends.load("os_legends.yaml")
        self.assertEqual([t for t, rows in legends.tables().items() if any(rows.get("KC_NONUS_HASH") or [])], [])
        self.assertEqual([(t, o) for t, per_os in over.items() for o, rows in per_os.items() if "KC_NONUS_HASH" in rows], [])


class JapaneseTest(unittest.TestCase):
    def test_ja_jp_is_the_jis_keyboard_and_ja_us_the_101_key_one(self):
        # Windows types the symbols of the hardware keyboard type. The machines that the
        # layouts are read on have the 101-key type, so a measurement of the Japanese layout
        # shows the symbols of ja-US.
        contract = legends.load("os_layouts.yaml")["languages"]
        self.assertTrue(contract["ja-JP"]["windows"].get("not_compared"))
        tabs, over, names = legends.tables(), legends.load("os_legends.yaml"), legends.names_to_cp()
        for tag, keys in (("ja-JP", {"KC_2": '2"', "KC_EQUAL": "^~", "KC_LBRC": "@`", "KC_QUOTE": ":*"}),
                          ("ja-US", {"KC_2": "2@", "KC_EQUAL": "=+", "KC_LBRC": "[{", "KC_QUOTE": "'\""})):
            for system in ("windows", "linux"):
                drawn = legends.drawn(tag, system, tabs[tag], tabs["en-US"], over, names)
                for row, (base, shift) in keys.items():
                    self.assertEqual([drawn[row]["base"], drawn[row]["shift"]], [base, shift], (tag, system, row))
            # Left of 1: the JIS key switches the input method, the 101-key one types a `.
            self.assertEqual(drawn["KC_GRAVE"]["base"], {"ja-JP": "\U00100027", "ja-US": "`"}[tag])


class LettersOfTheLanguageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.found = letters.find()

    def test_every_gap_has_a_reason(self):
        self.assertEqual(letters.problems(self.found, letters.known()), [])

    def test_a_new_gap_and_an_old_entry_are_found(self):
        listed = collections.defaultdict(set, {("fo-FO", "windows"): {"ð"}})
        self.assertEqual(letters.problems({"xx-XX": {"linux": ["q"]}}, listed),
                         [("xx-XX", "linux", "cannot type", ["q"]),
                          ("fo-FO", "windows", "can type now (remove from layout_lacks.yaml)", ["ð"])])

    def test_the_layout_that_windows_installs_for_faroese_has_no_eth(self):
        typed = legends.typed_layouts()["windows"]
        danish, faroese = (letters.typable(c for quad in typed[k]["keys"].values() for c in quad)
                           for k in ("00000406", "00000438"))
        self.assertEqual(letters.lacking(["ð", "ø", "á"], danish), ["ð"])
        self.assertEqual(letters.lacking(["ð", "ø", "á"], faroese), [])

    def test_accents_and_sequences_count_as_typed(self):
        chars = letters.typable(["DEAD:´", "a", "d", "ž", "'"])
        self.assertEqual(letters.lacking(["á", "dž", "ʻ", "ě"], chars), ["ě"])


if __name__ == "__main__":
    unittest.main()
