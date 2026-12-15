# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tests for fonts/fontpack.py compute_bundle_layout(): slot placement from
fonts.yaml, including reserve_kb / offset_kb (the emojidict slot inside emoji's
reserve, layout v4), the 256 KB asia slot (layout v5) and the overlap check."""
import copy
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
POLY = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(POLY, "fonts"))

import fontpack  # noqa: E402

try:
    import yaml  # noqa: F401  (fontpack._load_yaml reads fonts.yaml with it)
    HAVE_YAML = True
except ImportError:
    HAVE_YAML = False

# Slot starts and sizes of layout v5. A change here moves a deployed bundle: it reads
# as missing and the host flashes it again, so it needs a new layout_version and a
# PROTOCOL_VERSION the host can gate on.
V5 = {"symbol": (0x1000, 0x18000), "mideast": (0x19000, 0x18000),
      "syllabic": (0x31000, 0x18000), "asia": (0x49000, 0x40000),
      "flags": (0x89000, 0x20000), "emoji": (0xA9000, 0x60000),
      "emojidict": (0x109000, 0x20000), "fantasy": (0x129000, 0x20000),
      "latinbig": (0x149000, 0x37000), "icons": (0x180000, 0x80000)}

# Layout v4 slots and the size of the bundle each one held when v5 was made.
V4 = {"asia": (0x49000, 84128), "flags": (0x69000, 55812),
      "emoji": (0x89000, 220628), "emojidict": (0xE9000, None),
      "fantasy": (0x109000, 32564), "latinbig": (0x129000, 162528)}


@unittest.skipUnless(HAVE_YAML, "PyYAML is not installed: fonts.yaml cannot be read")
class LayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cfg = fontpack._load_yaml(fontpack.Path(POLY) / "fonts" / "fonts.yaml")
        cls.layout = fontpack.compute_bundle_layout(cls.cfg)
        cls.slots = {s["id"]: s for s in cls.layout["slots"]}

    def test_v5_slots(self):
        self.assertEqual(self.layout["layout_version"], 5)
        for sid, (off, size) in V5.items():
            self.assertEqual((self.slots[sid]["offset"], self.slots[sid]["size"]),
                             (off, size), sid)

    def test_an_old_bundle_at_a_new_start_is_rejected(self):
        """Where a v5 slot starts at a v4 slot's start, the old bundle there must
        fail the loader's checks so the slot reads as missing: a font pack larger
        than the new slot (fontpack.c `cap`), or a font pack in the emojidict slot
        (emoji_dict.c refuses font_count != 0)."""
        for sid, s in self.slots.items():
            for old, (off, size) in V4.items():
                if off != s["offset"] or old == sid:
                    continue
                if sid == "emojidict":
                    self.assertIsNotNone(size, f"{old} at the emojidict start")
                else:
                    self.assertGreater(size, s["size"], f"old {old} at the {sid} start")

    def test_emojidict_sits_in_emoji_reserve(self):
        e, d = self.slots["emoji"], self.slots["emojidict"]
        self.assertEqual(e["size"], 0x60000)
        self.assertEqual(d["index"], 9)
        self.assertEqual(d["kind"], "emojidict")
        self.assertEqual((d["offset"], d["size"]), (e["offset"] + e["size"], 0x20000))
        self.assertEqual(d["offset"] + d["size"], self.slots["fantasy"]["offset"])

    def test_header_names_the_dictionary_slot(self):
        h = fontpack.bundle_layout_header([], self.layout)
        self.assertIn("#define FONTPACK_EMOJIDICT_BUNDLE_ID 9u", h)
        self.assertIn("#define FONTPACK_ICONS_BUNDLE_ID 8u", h)
        self.assertIn("X(emojidict, 9, 0x109000UL, 0x20000UL)", h)

    def test_overlap_is_refused(self):
        cfg = copy.deepcopy(self.cfg)
        for e in cfg["bundles"]["list"]:
            if e["id"] == "emojidict":
                e["offset_kb"] = 1060 - 4         # one sector into emoji's slot
        with self.assertRaises(ValueError):
            fontpack.compute_bundle_layout(cfg)

    def test_reserve_smaller_than_slot_is_refused(self):
        cfg = copy.deepcopy(self.cfg)
        for e in cfg["bundles"]["list"]:
            if e["id"] == "emoji":
                e["reserve_kb"] = 256
        with self.assertRaises(ValueError):
            fontpack.compute_bundle_layout(cfg)


if __name__ == "__main__":
    unittest.main()
