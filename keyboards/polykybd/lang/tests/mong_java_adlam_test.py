"""mn-CN, jw-ID and ff-GN: every letter of the script is on a key, and the keyboard types it when
it types Unicode (docs/lang/mongolian-javanese-adlam.md).

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import re
import unittest

import cuneiform_test as cuneiform

chars = cuneiform.chars


class MongolianJavaneseAdlamTest(unittest.TestCase):
    types = cuneiform.CuneiformTest.types

    @staticmethod
    def shift_altgr(tag, os_name="windows"):
        """The characters of the Shift+AltGr hints."""
        legends = cuneiform.sa.legends
        names, glyph = legends.names_to_cp(), dict(legends.joined_glyphs())
        glyph |= {int(str(h), 16): chr(names[n]) for n, h in legends.load("lut/named_glyphs.yaml")["glyphs"] if "_DC_" in n}
        return {c for t, o, _row, cps in cuneiform.sa.entries() if (t, o) == (tag, os_name)
                for cp in cps for c in glyph.get(cp, chr(cp))}

    def test_mongolian(self):
        for os_name in ("windows", "linux"):
            types = self.types("mn-CN", os_name)
            self.assertEqual(chars(0x1820, 0x1842) - set(types), set(), os_name)      # the 35 letters of Mongolian
            # The characters without a shape: drawn as a dashed box, typed as themselves
            self.assertEqual(set("\u180b\u180c\u180d\u180e\u202f\u200c\u200d") - set(types), set(), os_name)
        self.assertEqual(self.types("mn-CN")["\u200d"], ["KC_8 shift"])

    def test_javanese(self):
        for os_name in ("windows", "linux"):
            types = self.types("jw-ID", os_name)
            typed = set("".join(types)) | self.shift_altgr("jw-ID", os_name)
            self.assertEqual(chars(0xA980, 0xA9CD) | chars(0xA9CF, 0xA9D9) | chars(0xA9DE, 0xA9DF),
                             {c for c in typed if "\ua980" <= c <= "\ua9df"}, os_name)
        # Keys that type two characters, and a mark on a dotted circle
        types = self.types("jw-ID")
        for text, key in (("ꦄꦼ", "KC_Q"), ("ꦄꦴ", "KC_A altgr"), ("ꦺꦴ", "KC_O shift"), ("꧀", "KC_SLASH")):
            self.assertIn(key, types[text])
        self.assertEqual((types["\u200b"], types["\u200c"]), (["KC_MINUS"], ["KC_EQUAL"]))

    def test_adlam(self):
        types = self.types("ff-GN")
        types_with_both = self.shift_altgr("ff-GN")
        self.assertEqual((chars(0x1E900, 0x1E94A) | chars(0x1E950, 0x1E959) | chars(0x1E95E, 0x1E95F))
                         - set(types) - types_with_both, set())
        self.assertEqual({c for c in types_with_both if c.isupper()}, chars(0x1E91C, 0x1E921))
        self.assertEqual({types[c][0] for c in chars(0x1E950, 0x1E959)}, {f"KC_{d}" for d in "1234567890"})

    def test_two_javanese_letters_at_most_at_rest(self):
        """The third letter shows only while AltGr is held (\\x19), and a Shift letter is small (\\x10)."""
        rows = cuneiform.sa.legends.tables()["jw-ID"]
        for row, (_base, shift, _caps, altgr) in ((r, c) for r, c in rows.items() if re.fullmatch("KC_[A-Z]", r)):
            if shift:
                self.assertIn("\\x10", str(shift), row)
            if shift and altgr:
                self.assertIn("\\x19", str(altgr), row)


if __name__ == "__main__":
    unittest.main()
