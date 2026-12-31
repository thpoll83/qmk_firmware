# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tests for fonts/fontpack.py compute_bundle_layout(): slot placement from
fonts.yaml (layout v8), including reserve_kb / offset_kb (a slot inside the reserve of
another one) and the overlap check."""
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

# Slot starts and sizes of layout v8. A change here moves a deployed bundle: it reads
# as missing and the host flashes it again, so it needs a new layout_version, a new
# PROTOCOL_VERSION and a gate in the host (PolyCore._bundle_fits_device).
V8 = {"symbol": (0x1000, 0x1C000), "mideast": (0x1D000, 0x16000),
      "syllabic": (0x33000, 0x12000), "asia": (0x45000, 0x54000),
      "ancient": (0x99000, 0x10000), "emoji": (0xA9000, 0x40000),
      "flags": (0xE9000, 0x20000), "emojidict": (0x109000, 0x20000),
      "fantasy": (0x129000, 0x1E000), "compose": (0x147000, 0x2000),
      "latinbig": (0x149000, 0x37000), "icons": (0x180000, 0x80000)}


@unittest.skipUnless(HAVE_YAML, "PyYAML is not installed: fonts.yaml cannot be read")
class LayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cfg = fontpack._load_yaml(fontpack.Path(POLY) / "fonts" / "fonts.yaml")
        cls.layout = fontpack.compute_bundle_layout(cls.cfg)
        cls.slots = {s["id"]: s for s in cls.layout["slots"]}

    def test_v8_slots(self):
        self.assertEqual(self.layout["layout_version"], 8)
        self.assertEqual({sid: (s["offset"], s["size"]) for sid, s in self.slots.items()}, V8)

    def test_the_slots_fill_the_region_without_a_gap(self):
        end = 0x1000                                    # the directory sector
        for off, size in sorted((s["offset"], s["size"]) for s in self.slots.values()):
            self.assertEqual(off, end)
            end = off + size
        self.assertEqual(end, 2048 * 1024)

    def test_the_new_bundle_is_last(self):
        """A bundle id is its position in the list, so the ids before it did not change."""
        self.assertEqual(self.slots["ancient"]["index"], 11)
        self.assertEqual([s["index"] for s in self.slots.values()], list(range(12)))

    def test_the_abi_is_the_one_of_the_firmware(self):
        self.assertEqual(fontpack.ABI_VERSION, 4)
        h = (fontpack.Path(POLY) / "base" / "fontpack.h").read_text()
        self.assertIn("#define FONTPACK_ABI_VERSION 4u", h)

    def test_flags_and_emojidict_sit_in_emoji_reserve(self):
        e, f, d = self.slots["emoji"], self.slots["flags"], self.slots["emojidict"]
        self.assertEqual((d["index"], d["kind"]), (9, "emojidict"))
        self.assertEqual(f["offset"], e["offset"] + e["size"])
        self.assertEqual(d["offset"], f["offset"] + f["size"])
        self.assertEqual(d["offset"] + d["size"], self.slots["fantasy"]["offset"])

    def test_compose_sits_in_fantasy_reserve(self):
        f, c = self.slots["fantasy"], self.slots["compose"]
        self.assertEqual((c["index"], c["kind"]), (10, "compose"))
        self.assertEqual(c["offset"], f["offset"] + f["size"])
        self.assertEqual(c["offset"] + c["size"], self.slots["latinbig"]["offset"])
        self.assertIn("#define FONTPACK_COMPOSE_BUNDLE_ID 10u", fontpack.bundle_layout_header([], self.layout))

    def test_header_names_the_dictionary_slot(self):
        h = fontpack.bundle_layout_header([], self.layout)
        self.assertIn("#define FONTPACK_EMOJIDICT_BUNDLE_ID 9u", h)
        self.assertIn("#define FONTPACK_ICONS_BUNDLE_ID 8u", h)
        self.assertIn("X(emojidict, 9, 0x109000UL, 0x20000UL)", h)

    def test_overlap_is_refused(self):
        cfg = copy.deepcopy(self.cfg)
        for e in cfg["bundles"]["list"]:
            if e["id"] == "emojidict":
                e["offset_kb"] = 1060 - 4         # one sector into the flags slot
        with self.assertRaises(ValueError):
            fontpack.compute_bundle_layout(cfg)

    def test_reserve_smaller_than_slot_is_refused(self):
        cfg = copy.deepcopy(self.cfg)
        for e in cfg["bundles"]["list"]:
            if e["id"] == "emoji":
                e["reserve_kb"] = 252
        with self.assertRaises(ValueError):
            fontpack.compute_bundle_layout(cfg)


if __name__ == "__main__":
    unittest.main()
