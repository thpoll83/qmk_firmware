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


def _write(sets, pins=None, tag_overrides=None):
    """`pins` maps a version to (count, crc32 text); by default each set is pinned to
    what it holds, as when it was added."""
    fd, path = tempfile.mkstemp(suffix=".json")
    out, codes, all_tags = [], [], []
    for v, add in sets:
        codes = codes + list(add)
        count, crc = (pins or {}).get(v, (len(codes), f"0x{zlib.crc32(''.join(codes).encode()):08x}"))
        tags = [f"{c[:2]}-{c[2:]}" for c in add]
        tags = (tag_overrides or {}).get(v, tags)
        all_tags = all_tags + tags
        try:
            tag_crc = f"0x{lang_sets.tag_crc32(all_tags):08x}"
        except ValueError:  # a malformed code the test expects check() to refuse first
            tag_crc = None
        out.append({"version": v, "count": count, "crc32": crc, "add": add, "tags": tags,
                    "tag_crc32": tag_crc})
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        json.dump({"sets": out}, fh)
    return path


class RulesTest(unittest.TestCase):
    def check(self, sets, languages, pins=None, tags=None):
        path = _write(sets, pins, tags)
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


class TagTest(unittest.TestCase):
    def check(self, sets, languages, tags):
        path = _write(sets, None, tags)
        try:
            return lang_sets.check(languages, path)
        finally:
            os.unlink(path)

    def test_record_is_nine_bytes_padded_with_nul(self):
        self.assertEqual(lang_sets.tag_record("de-DE"), b"de\0\0\0\0\0DE")
        self.assertEqual(lang_sets.tag_record("haw-US"), b"haw\0\0\0\0US")
        self.assertEqual(lang_sets.tag_record("sr-Latn-RS"), b"sr\0LatnRS")
        for bad in ("de", "deDE", "de-de", "DE-DE", "dede-DE", "sr-latn-RS", "de-DEU", "de-DE\n", " de-DE"):
            with self.assertRaises(ValueError, msg=bad):
                lang_sets.tag_record(bad)

    def test_a_three_letter_tag_may_stand_for_a_private_code(self):
        self.check([(1, ["enUS", "hwUS"])], ["enUS", "hwUS"], {1: ["en-US", "haw-US"]})

    def test_tag_must_name_the_code_country_and_language(self):
        with self.assertRaisesRegex(ValueError, "another country"):
            self.check([(1, ["enUS"])], ["enUS"], {1: ["en-GB"]})
        with self.assertRaisesRegex(ValueError, "another language"):
            self.check([(1, ["enUS"])], ["enUS"], {1: ["es-US"]})
        # a 3-letter language only for the private code that stands for it
        with self.assertRaisesRegex(ValueError, "another language"):
            self.check([(1, ["frAU"])], ["frAU"], {1: ["haw-AU"]})
        with self.assertRaisesRegex(ValueError, "another language"):
            self.check([(1, ["hwUS"])], ["hwUS"], {1: ["hw-US"]})

    def test_every_code_needs_a_tag(self):
        with self.assertRaisesRegex(ValueError, "2 codes and 1 tags"):
            self.check([(1, ["enUS", "deDE"])], ["enUS", "deDE"], {1: ["en-US"]})

    def test_a_published_tag_cannot_change(self):
        path = _write([(1, ["enUS", "hwUS"])], None, {1: ["en-US", "haw-US"]})
        try:
            data = json.loads(pathlib.Path(path).read_text())
            data["sets"][0]["tags"][1] = "haw-Latn-US"   # valid, but not the pinned tag
            pathlib.Path(path).write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "tag_crc32"):
                lang_sets.check(["enUS", "hwUS"], path)
        finally:
            os.unlink(path)


class RealTreeTest(unittest.TestCase):
    def test_every_pseudo_code_has_its_iso_639_3_language(self):
        import iso_lang_country
        # "qa".."qc" are the user slots' fixed codes (protocol v48), not stand-ins for
        # a built-in language: a slot's tag comes from the slot.
        slots = {"qa", "qb", "qc"}
        self.assertTrue(slots <= set(iso_lang_country.PRIVATE_LANGS))
        # A second layout of a built-in language has its tag in PRIVATE_TAG_VARIANTS.
        self.assertFalse(set(lang_sets.PRIVATE_TAG_LANGS) & set(lang_sets.PRIVATE_TAG_VARIANTS))
        ours = {*lang_sets.PRIVATE_TAG_LANGS, *lang_sets.PRIVATE_TAG_VARIANTS}
        self.assertLessEqual(set(iso_lang_country.PRIVATE_LANGS) - slots, ours)

    def test_a_private_code_is_no_other_language(self):
        """The frozen table takes no new code, so nothing else compares a stand-in with ISO
        639-1 (Shan as "ho" would name Hiri Motu) or with the user languages "qa".."qp"."""
        import iso_lang_country
        ours = {*lang_sets.PRIVATE_TAG_LANGS, *lang_sets.PRIVATE_TAG_VARIANTS}
        self.assertFalse(ours & set(iso_lang_country._LANG))
        self.assertFalse(ours & {"q" + chr(ord("a") + i) for i in range(16)})

    def test_a_host_knows_every_country(self):
        """A host drops the whole cmd 53 list when one country is not in its table."""
        import iso_lang_country
        codes = lang_sets.codes_of(lang_sets.load(), lang_sets.load()[-1][0])
        self.assertLessEqual({c[2:] for c in codes}, set(iso_lang_country.COUNTRY_CODES) - {"ZZ"})

    def test_every_language_key_has_its_own_label(self):
        """trTR and tfTR would both read "tr-TR" without KEY_LABELS."""
        codes = lang_sets.codes_of(lang_sets.load(), lang_sets.load()[-1][0])
        labels = [lang_sets.key_label(c, t) for c, t in zip(codes, lang_sets.tags_of())]
        self.assertEqual(len(set(labels)), len(labels))
        self.assertEqual(labels[codes.index("tfTR")], "trf-TR")
        self.assertTrue(all(len(label) <= 6 for label in labels))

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
        self.assertIn(f"#define LANG_SET_TAG_CRC32 0x{lang_sets.tag_crc32(lang_sets.tags_of()):08x}u", src)
        self.assertEqual(len(lang_sets.tags_of()), len(languages))
        self.assertTrue(re.search(r"#define LANG_SET_TAGS_PER_REPORT  6u", src))
        # The op 1 page holds 14 codes: 3 header bytes, 3 fields, 14 x 4 = 62 <= 64.
        self.assertTrue(re.search(r"#define LANG_SET_CODES_PER_REPORT 14u", src))


if __name__ == "__main__":
    unittest.main()
