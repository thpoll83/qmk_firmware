"""The 12 layouts of language set 19, scripts of the past: which letters are on a key, that each
system without a layout shows the one of the other system, and the small letters of the crowded
scripts (docs/lang/language-set-19.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import re
import unittest

import indic_small_test as indic
import set10_test

legends, cover, resolve_cell = set10_test.legends, indic.cover, indic.resolve_cell
SYSTEMS = set10_test.SYSTEMS
SMALL, HELD, HINT_FACE = 0x10, 0x19, 0xD0000


def span(*ranges):
    return {chr(c) for first, last in ranges for c in range(first, last + 1)}


# Letters of the script, or the ones of the language
LETTERS = {
    "cu-RU": set("абвгдежзийклмнопрстуфхцчшщъыьюѣѧѫѡѿѯѱѳѵєѕіїꙋꙗѥѩѭѻ"),
    "cl-BG": span((0x2C00, 0x2C2B)),
    "cp-EG": set("ⲁⲃⲅⲇⲉⲍⲏⲑⲓⲕⲗⲙⲛⲝⲟⲡⲣⲥⲧⲩⲫⲭⲯⲱϣϥϧϩϫϭϯ"),
    "ot-TR": set("ابپتثجچحخدذرزژسشصضطظعغفقکگڭلمنوهیءآأؤئ"),
    "ae-IR": span((0x10B00, 0x10B35)),
    "ok-MN": span((0x10C00, 0x10C48)),
    "rv-HU": span((0x10CC0, 0x10CF2), (0x10CFA, 0x10CFF)),
    "ec-IT": span((0x10300, 0x1031F)),
    "gk-GE": span((0x2D00, 0x2D25), (0x10A0, 0x10C5)),
    "pg-CN": span((0xA840, 0xA873)),
    "mv-IN": span((0x11600, 0x11640), (0x11650, 0x11659)),
    "vq-AL": span((0x10570, 0x1057A), (0x10597, 0x105A1)),
}
# Characters of the block without a legend. Ⱕ is on Shift+AltGr+E, the layouts do not type the others.
NOT_THERE = {"cl-BG": "ⰢⰥ", "ec-IT": "\U0001031F", "gk-GE": "ႿჂჃჅⴣ", "vq-AL": "\U00010572\U00010599"}
# The system with a layout. The others show the same characters.
OWN = {**{tag: "linux" for tag in LETTERS}, "ec-IT": "windows", "gk-GE": "windows", "pg-CN": "windows"}
# Layouts whose Shift letters are small, with the blocks of their letters
SMALL_LETTERS = {"cl-BG": (0x2C00, 0x2C5F), "ae-IR": (0x10B00, 0x10B35), "ok-MN": (0x10C00, 0x10C48),
                 "pg-CN": (0xA840, 0xA873), "mv-IN": (0x11600, 0x11640)}


class Set19Test(unittest.TestCase):
    types = set10_test.Set10Test.types
    typed = set10_test.Set10Test.typed

    @classmethod
    def setUpClass(cls):
        set10_test.Set10Test.setUpClass.__func__(cls)
        cls.glyphs = {n: int(str(h), 16) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"]
                      if re.fullmatch("[0-9A-Fa-f]+", str(h))}

    def cells(self, tag):
        for row, cells in legends.tables()[tag].items():
            for level, cell in enumerate(cells if row.startswith("KC_") else ()):
                if cell not in (None, ""):
                    yield row, level, resolve_cell(str(cell), self.glyphs)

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
                    self.assertEqual("klid" in entry or "xkb" in entry or "source" in entry,
                                     os_name == own or tag == "cu-RU" and "none" not in entry)
                    self.assertEqual(entry.get("same_as"), None if os_name == own else own)
                    self.assertEqual(self.types(tag, os_name), self.types(tag, own))

    def test_the_marks_are_on_a_dotted_circle(self):
        # A combining mark alone has no width and is drawn over the letter beside it. The Arabic fonts
        # draw their vowel signs with a width of their own, and U+FE00 has a sign in a box.
        allowed = {*range(0x64B, 0x671), 0xFE00}
        for tag in LETTERS:
            with self.subTest(tag=tag):
                self.assertEqual(set10_test.bare_marks(tag, allowed), [])

    def test_the_shift_letters_of_the_crowded_scripts_are_small(self):
        fonts = [f for f in cover.load_font_table() if f[2] >= HINT_FACE]
        for tag, (first, last) in SMALL_LETTERS.items():
            found = [(row, cps) for row, level, cps in self.cells(tag) if level == 1 and first <= cps[-1] <= last]
            self.assertGreater(len(found), 15, tag)
            for row, cps in found:
                with self.subTest(tag=tag, row=row):
                    self.assertEqual(cps[0], SMALL)
                    self.assertIsNotNone(cover.font_for(fonts, HINT_FACE + cps[-1]))

    def test_the_characters_without_an_official_code_point_have_legends(self):
        """Joined letters of Avestan at private code points of the font Ahuramazda, and gj rr xh zh
        of Vithkuqi, which are only in the proposal of the script."""
        want = {("ae-IR", "KC_H", "shift"): "\U00010B00\U00010B35", ("ae-IR", "KC_K", "shift"): "\U00010B31\U00010B00",
                ("ae-IR", "KC_C", "shift"): "\U00010B31\U00010B17", ("ae-IR", "KC_L", "shift"): "\U00010B31\U00010B19",
                ("vq-AL", "KC_G", "altgr"): "\U000105A2", ("vq-AL", "KC_R", "altgr"): "\U000105B2",
                ("vq-AL", "KC_X", "altgr"): "\U000105BA", ("vq-AL", "KC_Z", "altgr"): "\U000105BD"}
        tabs, over, names = legends.tables(), legends.load("os_legends.yaml"), legends.names_to_cp()
        for (tag, row, level), text in want.items():
            for os_name in ("windows", "linux", "macos"):
                drawn = legends.drawn(tag, os_name, tabs[tag], tabs["en-US"], over, names)
                self.assertEqual(legends.norm(drawn[row][level]), text, (tag, row, os_name))
        for tag, row, level, text in (("ps-AF", "KC_Y", "altgr", "\u0656"), ("ps-AF", "KC_U", "altgr", "\u0659"),
                                      ("uz-AF", "KC_Y", "altgr", "\u0656"), ("uz-AF", "KC_U", "altgr", "\u0659"),
                                      ("kn-IN", "KC_B", "shift", "\u0cde")):
            drawn = legends.drawn(tag, "linux", tabs[tag], tabs["en-US"], over, names)
            self.assertEqual(legends.norm(drawn[row][level]), text, (tag, row))

    def test_altgr_legends_go_to_the_top_left_while_altgr_is_held(self):
        for tag in LETTERS:
            cells = legends.tables()[tag]
            kinds = {"num" if row[3:].isdigit() else "letter" if len(row) == 4 else "sym"
                     for row, level, _cps in self.cells(tag) if level == 3}
            for kind in kinds:
                with self.subTest(tag=tag, kind=kind):
                    self.assertLess((cells.get(f"{{{kind}.heldhoffset}}") or [0] * 4)[3] or 0, 0)

    def test_the_letters_above_a_letter_show_only_while_altgr_is_held(self):
        above = [cps for _row, level, cps in self.cells("cu-RU") if level == 3 and 0xE610 <= cps[-1] <= 0xE62F]
        self.assertGreater(len(above), 20)
        self.assertEqual({cps[0] for cps in above}, {HELD})


if __name__ == "__main__":
    unittest.main()
