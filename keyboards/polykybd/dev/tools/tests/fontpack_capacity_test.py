# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""The firmware holds at most FONTPACK_MAX_FONTS pack fonts (every font of every
bundle) and FONTPACK_MAX_RESIDENT resident ones. Until 2026-12-25 one limit of 255
covered both, and fontpack_assemble() cut the list there without an error: 24 resident
+ 234 pack fonts lost the flags font, so every language key showed its letters."""
import json
import os
import re
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
POLY = os.path.abspath(os.path.join(HERE, "..", "..", ".."))


def _read(*parts):
    with open(os.path.join(POLY, *parts), encoding="utf-8") as f:
        return f.read()


class FontpackCapacityTest(unittest.TestCase):

    def test_resident_and_pack_fonts_fit_the_font_table(self):
        header = _read("base", "fontpack.h")
        limit = int(re.search(r"#define\s+FONTPACK_MAX_FONTS\s+(\d+)", header).group(1))
        res_limit = int(re.search(r"#define\s+FONTPACK_MAX_RESIDENT\s+(\d+)", header).group(1))
        body = re.search(r"RESIDENT_FONTS\s*\[\]\s*=\s*\{(.*?)\};",
                         _read("fonts", "gfx_used_fonts.h"), re.S).group(1)
        resident = len(re.findall(r"&\w+", body))
        manifest = json.loads(_read("fonts", "generated", "fontpack_bundles.manifest.json"))
        bundles = manifest["bundles"] if isinstance(manifest, dict) else manifest
        pack = sum(b.get("font_count", 0) for b in bundles)
        self.assertGreater(resident, 0)
        self.assertGreater(pack, 0)
        self.assertLessEqual(pack, limit,
                             f"{pack} pack fonts > FONTPACK_MAX_FONTS {limit}: the loader "
                             f"refuses the bundle that passes it")
        self.assertLessEqual(resident, res_limit,
                             f"{resident} resident fonts > FONTPACK_MAX_RESIDENT {res_limit}")

    def test_the_limit_fits_the_uint8_t_counters(self):
        limit = int(re.search(r"#define\s+FONTPACK_MAX_FONTS\s+(\d+)",
                              _read("base", "fontpack.h")).group(1))
        self.assertLessEqual(limit, 255)

    def test_both_manifests_list_the_same_fonts(self):
        """reship_bundles.py writes the bundle manifest only. The index is not compared:
        the bundles give the fonts of the tail (flags, hint icons) fixed numbers."""
        def fonts(entries):
            return sorted((f["symbol"], f["first"], f["last"]) for f in entries)
        full = json.loads(_read("fonts", "generated", "fontpack.manifest.json"))
        bundles = json.loads(_read("fonts", "generated", "fontpack_bundles.manifest.json"))
        self.assertEqual(
            fonts(full["fonts"]), fonts(f for b in bundles["bundles"] for f in b["fonts"]),
            "run: cd fonts && python3 fontpack.py build --out /tmp/fontpack.bin "
            "--manifest generated/fontpack.manifest.json")
        self.assertEqual(full["font_count"], len(full["fonts"]))


if __name__ == "__main__":
    unittest.main()
