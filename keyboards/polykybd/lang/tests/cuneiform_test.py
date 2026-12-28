"""ut-SY and op-IR: every sign of the two cuneiform alphabets is on a key, and the keyboard
types it when it types Unicode (docs/lang/cuneiform.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import unittest

import typed_legends_test as typed

sa = typed.sa


def chars(first, last):
    return {chr(cp) for cp in range(first, last + 1)}


class CuneiformTest(unittest.TestCase):
    def types(self, tag, os_name=None):
        """{character: ["KC_A shift"]}: what each legend types, taken through the firmware's C code.
        `os_name`: with the cells of os_legends.yaml for that system."""
        own = (sa.legends.load("os_legends.yaml").get(tag) or {}).get(os_name) or {}
        glyph = {n: int(str(h), 16) for n, h in sa.legends.load("lut/named_glyphs.yaml")["glyphs"]}
        out = {}
        for column, level, shift, altgr in ((0, "", False, False), (1, "shift", True, False),
                                            (3, "altgr", False, True), (3, "shift+altgr", True, True)):
            name = ("base", "shift", "caps", "altgr")[column]
            rows = [(row, own.get(row, {}).get(name, cells[column])) for row, cells in sa.legends.tables()[tag].items()
                    if row.startswith("KC_") and cells]
            rows = [(row, cell) for row, cell in rows if cell]
            legends = []
            for _row, cell in rows:
                cps = sa.resolve_cell(cell, glyph)
                legends.append(([ord(c) for c in str(cell)] if cps is None else cps, False))
            for (row, _cell), text in zip(rows, typed.type_all(legends, shift, altgr)):
                out.setdefault(text, []).append(f"{row} {level}".strip())
        return out

    def test_every_ugaritic_letter_and_the_word_divider(self):
        types = self.types("ut-SY")
        self.assertEqual((chars(0x10380, 0x1039D) | {"\U0001039F"}) - set(types), set())
        self.assertEqual(types["\U0001039F"], ["KC_B"])

    def test_every_old_persian_sign(self):
        types = self.types("op-IR")
        signs = chars(0x103A0, 0x103C3) | chars(0x103C8, 0x103D5)
        self.assertEqual(signs - set(types), set())
        for sign, key in (("\U000103B7", ["KC_M shift"]),               # mi, which the Keyman keyboard lacks
                          ("\U000103D0", ["KC_QUOTE"]),                 # the word divider
                          ("'", ["KC_QUOTE altgr", "KC_QUOTE shift+altgr"]),
                          ("\U000103C8", ["KC_A altgr"]), ("\U000103C9", ["KC_A shift+altgr"]),
                          ("\U000103CC", ["KC_D altgr"]), ("\U000103CD", ["KC_D shift+altgr"]),
                          ("\U000103CE", ["KC_B altgr"]), ("\U000103CF", ["KC_B shift+altgr"])):
            self.assertEqual(types[sign], key)


if __name__ == "__main__":
    unittest.main()
