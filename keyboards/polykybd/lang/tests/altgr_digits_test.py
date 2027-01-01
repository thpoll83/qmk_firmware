"""The digits the keyboard types itself with AltGr (lang/altgr_digits.py).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import os
import sys
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path[:0] = [LANG, os.path.join(LANG, "scripts")]
import altgr_digits as ad  # noqa: E402
import check_legends_os as legends  # noqa: E402

ALL = "1234567890"
INDIC = "bn-IN bn-BD as-IN gu-IN pa-IN kn-IN ml-IN or-IN te-IN".split()
# {(language, OS): (digits, digits whose AltGr character moves to Shift+AltGr)}
EXPECTED = {
    **{(t, "windows"): (ALL, "") for t in ("th-TH", "kk-KZ", "as-IN", "ku-IQ", "bo-CN", "bn-IN")},
    ("ba-RU", "windows"): (ALL, "8"),
    ("nq-GN", "windows"): (ALL, ""),
    **{(t, "linux"): (ALL, "") for t in ("th-TH", "kk-KZ", "hy-AM", "am-ET", "ti-ER", "ti-ET", "lo-LA", "ne-NP")},
    **{(t, "linux"): (ALL, "4") for t in INDIC},
    ("vi-VN", "linux"): (ALL, "578"),
    ("ck-US", "linux"): ("4567890", ""),
    ("fk-SE", "windows"): ("123456789", ""),
    ("gt-UA", "linux"): (ALL, ""),
    ("jw-ID", "linux"): (ALL, ""),
    ("ff-GN", "windows"): (ALL, "190"),
    ("ol-IN", "windows"): (ALL, ""),
    ("ol-IN", "linux"): (ALL, "4"),
    ("fa-AF", "windows"): (ALL, ""),
    ("yk-RU", "windows"): (ALL, "8"),
    ("mm-IN", "linux"): (ALL, ""),
    **{(t, "windows"): (ALL, "") for t in ("td-CN", "tu-CN", "sb-IN", "oy-SO")},
    ("fb-PH", "linux"): (ALL, ""),
    ("cl-BG", "linux"): (ALL, ""),
    ("ae-IR", "linux"): (ALL, ""),
    ("ec-IT", "windows"): (ALL, ""),
    **{("og-IE", o): (ALL, "") for o in ("windows", "linux")},
}


def layout(rows, caps=None):
    return {"keys": {"KC_" + k: v for k, v in rows.items()}, "caps": caps or {}}


class RuleTest(unittest.TestCase):
    def test_a_layout_with_the_digits_gets_none(self):
        self.assertEqual(ad.of_layout(layout({d: [d, "x"] for d in ALL})), {})
        self.assertEqual(ad.of_layout(layout({d: ["x", d] for d in ALL})), {})

    def test_a_digit_on_any_level_or_with_caps_lock_is_not_missing(self):
        rows = {d: ["x", "y"] for d in ALL} | {"Q": ["q", "Q", "4", "5"]}
        self.assertEqual("".join(ad.of_layout(layout(rows, {"KC_6": "6", "KC_7": "7"}))), "123890")

    def test_an_altgr_character_moves_to_shift_altgr(self):
        self.assertEqual(ad.of_layout(layout({d: ["x", "y"] for d in ALL} | {"4": ["x", "y", "₹"]}))["4"], "₹")

    def test_a_repeated_base_or_shift_character_does_not_move(self):
        got = ad.of_layout(layout({d: ["x", "y", "x", "y"] for d in ALL}))
        self.assertEqual(got, dict.fromkeys(ALL))

    def test_a_number_row_that_altgr_uses_stays(self):
        rows = {d: ["x", "y"] for d in ALL}
        used = lambda n: rows | {d: ["x", "y", "@"] for d in ALL[:n]}
        self.assertEqual(len(ad.of_layout(layout(used(ad.MOVED_MAX)))), 10)
        self.assertEqual(ad.of_layout(layout(used(ad.MOVED_MAX + 1))), {})

    def test_a_key_with_both_levels_in_use_stays(self):
        self.assertEqual(ad.of_layout(layout({d: ["x", "y"] for d in ALL} | {"4": ["x", "y", "₹", "€"]})), {})


class TableTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.contract, cls.raw = legends.load("os_layouts.yaml")["languages"], legends.load("os_typed.yaml")
        cls.entries = ad.entries(cls.contract, cls.raw)

    def test_the_languages(self):
        text = lambda mask: "".join(d for i, d in enumerate(ALL) if mask >> i & 1)
        self.assertEqual({(t, o): (text(d), text(m)) for t, o, d, m in self.entries}, EXPECTED)

    def test_the_keycap_shows_the_digit(self):
        tabs, over, names = legends.tables(), legends.load("os_legends.yaml"), legends.names_to_cp()
        for tag, os_name, digits, _ in self.entries:
            drawn = legends.drawn(tag, os_name, tabs[tag], tabs["en-US"], over, names)
            for i, d in enumerate(ALL):
                if digits >> i & 1:
                    self.assertEqual(legends.norm(drawn["KC_" + d]["altgr"]), d, (tag, os_name))

    def test_the_moved_characters_show_while_shift_is_held(self):
        import shift_altgr
        table = {(t, o, r): "".join(chr(c) for c in cps if c >= 0x20) for t, o, r, cps in shift_altgr.entries()}
        for tag in INDIC:
            self.assertEqual(table[tag, "linux", "KC_4"], "₹", tag)
        self.assertEqual(table["ba-RU", "windows", "KC_8"], "₽")
        self.assertEqual([table["vi-VN", "linux", "KC_" + d] for d in "578"], ["`", "~", "´"])
        self.assertEqual(table["bo-CN", "windows", "KC_6"], "༉")       # was on Shift+AltGr already
        self.assertEqual(table["th-TH", "windows", "KC_1"], "")         # Shift+AltGr types nothing

    def test_the_layouts_themselves_are_not_changed(self):
        before = repr(self.raw["linux"]["in(ben)"])
        self.assertEqual(ad.typed(self.raw)["linux"]["in(ben)"]["keys"]["KC_4"][2:], ["4", "₹"])
        self.assertEqual(repr(self.raw["linux"]["in(ben)"]), before)


if __name__ == "__main__":
    unittest.main()
