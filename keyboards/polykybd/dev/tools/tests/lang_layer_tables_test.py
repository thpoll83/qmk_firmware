#!/usr/bin/env python3
"""Offline checks of the language-layer tables against the language list.

REGION_OFFSET / REGION_LANGS in keys_com/lang_layer.c are pasted from
lang/scripts/_gen_region_tables.py, not cog-generated, so `cog --check` does not see
them. A language added without re-running the generator still compiles: C zero-fills
the missing entry of REGION_LANGS[NUM_LANG], so en-US is listed twice and the new
language is in no tab. These tests read the C tables and the language list, with no
PolyKybdHost checkout, so CI runs them.

The flag index (fonts/generated/lang_flag_glyph.h) is checked too: one valid glyph per
language. Its length is also pinned by a static assert in the build.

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

    @classmethod
    def setUpClass(cls):
        cls.codes = [c for _v, add in lang_sets.load() for c in add]
        layer = (PK / "keys_com" / "lang_layer.c").read_text(encoding="utf-8")
        cls.offsets = _c_array(layer, "REGION_OFFSET")
        cls.region_langs = _c_array(layer, "REGION_LANGS")
        flags = (PK / "fonts" / "generated" / "lang_flag_glyph.h").read_text(encoding="utf-8")
        cls.flag_glyph = _c_array(flags, "LANG_FLAG_GLYPH")
        cls.flag_count = int(re.search(r"\((\d+) flags", flags).group(1))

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


if __name__ == "__main__":
    unittest.main()
