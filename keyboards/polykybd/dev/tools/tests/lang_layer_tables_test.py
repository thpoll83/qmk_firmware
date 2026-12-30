#!/usr/bin/env python3
"""Offline checks of the language-layer tables against the language list.

REGION_OFFSET / REGION_LANGS in keys_com/lang_layer.c are pasted from
lang/scripts/_gen_region_tables.py, not cog-generated, so `cog --check` does not see
them. A language added without re-running the generator still compiles: C zero-fills
the missing entry of REGION_LANGS[NUM_LANG], so en-US is listed twice and the new
language is in no tab. These tests read the C tables and the language list, with no
PolyKybdHost checkout, so CI runs them.

The flag index (fonts/generated/lang_flag_glyph.h) is checked too: one valid glyph per
language. Its length is also pinned by a static assert in the build. So are the regional
flags and script badges (fonts/generated/lang_regional.h) against the "regional"
record of fonts/generated/lang_flags.json.

Run: python3 -m unittest discover -s keyboards/polykybd/dev/tools/tests -p '*_test.py'
"""

import pathlib
import re
import sys
import unittest
from collections import Counter

HERE = pathlib.Path(__file__).resolve().parent
PK = HERE.parent.parent.parent
sys.path.insert(0, str(PK / "lang"))
import lang_sets  # noqa: E402


def _c_array(src, name):
    """The integers of `static const ... name[...] = { ... };`, comments removed."""
    start = src.index(name + "[")
    body = src[src.index("{", start) + 1:src.index("};", start)]
    body = re.sub(r"//[^\n]*", "", body)
    return [int(x) for x in re.findall(r"-?\d+", body)]


class LangLayerTablesTest(unittest.TestCase):
    def test_no_language_keycode_becomes_a_one_byte_number(self):
        # The list has more than 256 languages: (uint8_t)(KCL_EOXW - KCL_ENUS) is en-GB
        narrow = re.compile(r"\(\s*uint8_t\s*\)\s*\(\s*\w+\s*-\s*KCL_ENUS\s*\)")
        self.assertTrue(narrow.search("(uint8_t)(keycode - KCL_ENUS)"))
        found = [str(f.relative_to(PK)) for ext in ("c", "h") for f in (PK / "keys_com").rglob("*." + ext)
                 if narrow.search(f.read_text(encoding="utf-8"))]
        self.assertEqual(found, [])


    @classmethod
    def setUpClass(cls):
        cls.codes = [c for _v, add in lang_sets.load() for c in add]
        layer = (PK / "keys_com" / "lang_layer.c").read_text(encoding="utf-8")
        cls.offsets = _c_array(layer, "REGION_OFFSET")
        cls.region_langs = _c_array(layer, "REGION_LANGS")
        flags = (PK / "fonts" / "generated" / "lang_flag_glyph.h").read_text(encoding="utf-8")
        cls.flag_glyph = _c_array(flags, "LANG_FLAG_GLYPH")
        cls.flag_count = int(re.search(r"\((\d+) flags", flags).group(1))
        regional = (PK / "fonts" / "generated" / "lang_regional.h").read_text(encoding="utf-8")
        nums = _c_array(regional, "LANG_REGIONAL")
        cls.regional = [tuple(nums[i:i + 3]) for i in range(0, len(nums), 3)]
        # LANG_BADGE rows: { lang, flag_from, flag_to, edge_top, edge_bottom, { text } }
        cls.badges = [tuple(int(v) for v in m) for m in re.findall(
            r"^\s*\{\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*\{",
            regional[regional.index("LANG_BADGE["):], re.M)]
        cls.badge_langs = [b[0] for b in cls.badges]
        # The "regional" record of lang_flags.json: lang/regional_flags.yaml as the same
        # generator run wrote it (stdlib only; CI's tool job has no PyYAML).
        import json
        with open(PK / "fonts" / "generated" / "lang_flags.json", encoding="utf-8") as f:
            cls.regional_yaml = json.load(f)["regional"]

    def test_every_language_is_in_exactly_one_tab(self):
        n = len(self.codes)
        self.assertEqual(len(self.region_langs), n,
                         "REGION_LANGS has another length than the language list: "
                         "run lang/scripts/_gen_region_tables.py --write")
        twice = sorted(self.codes[i] for i, k in Counter(self.region_langs).items() if k > 1)
        self.assertEqual(twice, [], "listed in more than one place")
        missing = sorted(self.codes[i] for i in set(range(n)) - set(self.region_langs))
        self.assertEqual(missing, [], "in no language-layer tab")

    def test_the_tab_offsets_cover_the_whole_list(self):
        self.assertEqual(self.offsets[0], 0)
        self.assertEqual(self.offsets[-1], len(self.codes))
        self.assertEqual(self.offsets, sorted(self.offsets))

    def test_every_language_has_a_flag(self):
        self.assertEqual(len(self.flag_glyph), len(self.codes),
                         "lang_flag_glyph.h is stale: re-run fonts/gen-lang-fonts.sh")
        bad = [self.codes[i] for i, g in enumerate(self.flag_glyph)
               if not 0 <= g < self.flag_count]
        self.assertEqual(bad, [])

    def test_regional_flags_match_the_yaml(self):
        want = sorted((self.codes.index(lang.replace("-", "")), fl["bit"])
                      for fl in self.regional_yaml["flags"] for lang in fl["langs"])
        have = [(lang, bit) for lang, _glyph, bit in self.regional]
        self.assertEqual(have, want, "lang_regional.h is stale: re-run fonts/gen-lang-fonts.sh")
        bad = [self.codes[lang] for lang, glyph, _bit in self.regional
               if not 0 <= glyph < self.flag_count]
        self.assertEqual(bad, [])

    def test_regional_bits_are_unique_and_fit_the_mask(self):
        bits = [fl["bit"] for fl in self.regional_yaml["flags"]]
        self.assertEqual(len(bits), len(set(bits)))
        self.assertTrue(all(0 <= b < 64 for b in bits))

    def test_badges_match_the_yaml(self):
        want = sorted(self.codes.index(lang.replace("-", "")) for lang in self.regional_yaml["badges"])
        self.assertEqual(self.badge_langs, want,
                         "lang_regional.h is stale: re-run fonts/gen-lang-fonts.sh")

    def test_badge_flags_leave_room_for_the_letter(self):
        # A badge flag shows glyph columns from..to, from column 2 on (render_lang_badge);
        # more than 28 columns reach the letter (gen_regional.py BADGE_MAX_SHOWN).
        for lang, first, last, top, bot in self.badges:
            if last == 0:
                continue                             # a badge without a flag (zh-TW)
            self.assertLess(first, last, self.codes[lang])
            self.assertLess(last, 57, self.codes[lang])
            self.assertLessEqual(last - max(first, 2) + 1, 28, self.codes[lang])
            self.assertTrue(bot == 0 or top < bot, self.codes[lang])


if __name__ == "__main__":
    unittest.main()
