#!/usr/bin/env python3
"""Offline tests for lang/lang_sets.py, the language sets behind HID cmd 53 (protocol v46).

A host that knows set N uses its own list without asking the keyboard, so a set that
changes after release, or a firmware list the sets do not describe, names the wrong
languages on every board with that set. These pin the rules cog enforces, then check
the real lang_sets.json against the real key_lut and the constants in hid_com.c.

Run: python3 -m unittest discover -s keyboards/polykybd/dev/tools/tests -p '*_test.py'
"""

import json
import os
import pathlib
import re
import sys
import tempfile
import unittest
import zlib

HERE = pathlib.Path(__file__).resolve().parent
PK = HERE.parent.parent.parent
sys.path.insert(0, str(PK / "lang"))
import lang_sets  # noqa: E402


def _write(sets, pins=None):
    """`pins` maps a version to (count, crc32 text); by default each set is pinned to
    what it holds, as when it was added."""
    fd, path = tempfile.mkstemp(suffix=".json")
    out, codes = [], []
    for v, add in sets:
        codes = codes + list(add)
        count, crc = (pins or {}).get(v, (len(codes), f"0x{zlib.crc32(''.join(codes).encode()):08x}"))
        out.append({"version": v, "count": count, "crc32": crc, "add": add})
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        json.dump({"sets": out}, fh)
    return path


class RulesTest(unittest.TestCase):
    def check(self, sets, languages, pins=None):
        path = _write(sets, pins)
        try:
            return lang_sets.check(languages, path)
        finally:
            os.unlink(path)

    def test_newest_set_and_crc_of_all_codes(self):
        ver, crc = self.check([(1, ["enUS", "deDE"]), (2, ["akGH"])], ["enUS", "deDE", "akGH"])
        self.assertEqual(ver, 2)
        self.assertEqual(crc, zlib.crc32(b"enUSdeDEakGH"))

    def test_a_published_set_cannot_grow_with_the_firmware_list(self):
        # akGH appended to set 1 AND to key_lut: the prefix check passes, the pin does not.
        set1 = (2, f"0x{zlib.crc32(b'enUSdeDE'):08x}")
        with self.assertRaisesRegex(ValueError, "set 1 no longer matches its pinned"):
            self.check([(1, ["enUS", "deDE", "akGH"])], ["enUS", "deDE", "akGH"], pins={1: set1})

    def test_a_published_set_cannot_be_reordered(self):
        set1 = (2, f"0x{zlib.crc32(b'enUSdeDE'):08x}")
        with self.assertRaisesRegex(ValueError, "pinned"):
            self.check([(1, ["deDE", "enUS"])], ["deDE", "enUS"], pins={1: set1})

    def test_set_n_is_sets_1_to_n(self):
        sets = [(1, ["enUS", "deDE"]), (2, ["akGH"]), (3, ["eeGH"])]
        self.assertEqual(lang_sets.codes_of(sets, 2), ["enUS", "deDE", "akGH"])

    def test_new_language_without_a_set_names_the_next_set(self):
        with self.assertRaisesRegex(ValueError, r"akGH.*Add set 2"):
            self.check([(1, ["enUS", "deDE"])], ["enUS", "deDE", "akGH"])

    def test_reordered_or_inserted_language_is_refused(self):
        with self.assertRaisesRegex(ValueError, "position 1 is deDE, the firmware has akGH"):
            self.check([(1, ["enUS", "deDE"])], ["enUS", "akGH", "deDE"])

    def test_removed_language_is_refused(self):
        with self.assertRaisesRegex(ValueError, "more languages than the firmware"):
            self.check([(1, ["enUS", "deDE"])], ["enUS"])

    def test_versions_must_count_up_from_one(self):
        with self.assertRaisesRegex(ValueError, "numbered 3"):
            self.check([(1, ["enUS"]), (3, ["deDE"])], ["enUS", "deDE"])

    def test_empty_set_duplicate_and_bad_code_are_refused(self):
        with self.assertRaisesRegex(ValueError, "adds no language"):
            self.check([(1, ["enUS"]), (2, [])], ["enUS"])
        with self.assertRaisesRegex(ValueError, "twice"):
            self.check([(1, ["enUS"]), (2, ["enUS"])], ["enUS", "enUS"])
        with self.assertRaisesRegex(ValueError, "4-character"):
            self.check([(1, ["en-US"])], ["en-US"])


class RealTreeTest(unittest.TestCase):
    def test_sets_match_the_generated_codes_in_hid_com(self):
        # k_lang_codes is cog output from key_lut; CI's "Generated files match their
        # inputs" keeps it current, so this needs no YAML reader.
        src = (PK / "lib" / "hid" / "hid_com.c").read_text(encoding="utf-8")
        block = re.search(r"static const char k_lang_codes\[\] =.*?\]\]\]\*/(.*?)//\[\[\[end\]\]\]",
                          src, re.S).group(1)
        languages = re.findall(r'"([A-Za-z]{4})"', block)
        self.assertGreater(len(languages), 200)
        ver, crc = lang_sets.check(languages)
        self.assertIn(f"#define LANG_SET_VERSION {ver}u", src)
        self.assertIn(f"#define LANG_SET_CRC32   0x{crc:08x}u", src)
        # The op 1 page holds 14 codes: 3 header bytes, 3 fields, 14 x 4 = 62 <= 64.
        self.assertTrue(re.search(r"#define LANG_SET_CODES_PER_REPORT 14u", src))


if __name__ == "__main__":
    unittest.main()
