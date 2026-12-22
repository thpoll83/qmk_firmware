# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""Tests for fonts/fontpack.py compute_bundle_layout(): slot placement from
fonts.yaml, including reserve_kb / offset_kb (the emojidict slot inside emoji's
reserve, layout v4), the 256 KB asia slot (layout v5), the compose slot (layout v7)
and the overlap check."""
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

# Slot starts and sizes of layout v7. A change here moves a deployed bundle: it reads
# as missing and the host flashes it again, so it needs a new layout_version and a
# gate the host can use (PROTOCOL_VERSION, or here FONTPACK_ABI_VERSION).
V7 = {"symbol": (0x1000, 0x1C000), "mideast": (0x1D000, 0x14000),
      "syllabic": (0x31000, 0x18000), "asia": (0x49000, 0x40000),
      "flags": (0x89000, 0x20000), "emoji": (0xA9000, 0x60000),
      "emojidict": (0x109000, 0x20000), "fantasy": (0x129000, 0x1E000),
      "latinbig": (0x149000, 0x37000), "icons": (0x180000, 0x80000),
      "compose": (0x147000, 0x2000)}

# Layout v5 slots. v6 came with pack ABI 4 (12-byte glyph records): every v5
# bundle is ABI 3, which the ABI 4 loaders refuse, so a v5 bundle at any start reads
# as missing.
V5 = {"symbol": (0x1000, 0x18000), "mideast": (0x19000, 0x18000)}


@unittest.skipUnless(HAVE_YAML, "PyYAML is not installed: fonts.yaml cannot be read")
class LayoutTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cfg = fontpack._load_yaml(fontpack.Path(POLY) / "fonts" / "fonts.yaml")
        cls.layout = fontpack.compute_bundle_layout(cls.cfg)
        cls.slots = {s["id"]: s for s in cls.layout["slots"]}

    def test_v7_slots(self):
        self.assertEqual(self.layout["layout_version"], 7)
        for sid, (off, size) in V7.items():
            self.assertEqual((self.slots[sid]["offset"], self.slots[sid]["size"]),
                             (off, size), sid)

    def test_v6_moved_only_symbol_and_mideast(self):
        """symbol grew into mideast; mideast still ends where it did, so no later
        slot moved."""
        self.assertEqual(V5["mideast"][0] + V5["mideast"][1],
                         self.slots["mideast"]["offset"] + self.slots["mideast"]["size"])
        self.assertEqual(self.slots["symbol"]["offset"] + self.slots["symbol"]["size"],
                         self.slots["mideast"]["offset"])

    def test_old_bundles_are_refused_by_abi(self):
        self.assertEqual(fontpack.ABI_VERSION, 4)
        h = (fontpack.Path(POLY) / "base" / "fontpack.h").read_text()
        self.assertIn("#define FONTPACK_ABI_VERSION 4u", h)

    def test_emojidict_sits_in_emoji_reserve(self):
        e, d = self.slots["emoji"], self.slots["emojidict"]
        self.assertEqual(e["size"], 0x60000)
        self.assertEqual(d["index"], 9)
        self.assertEqual(d["kind"], "emojidict")
        self.assertEqual((d["offset"], d["size"]), (e["offset"] + e["size"], 0x20000))
        self.assertEqual(d["offset"] + d["size"], self.slots["fantasy"]["offset"])

    def test_compose_sits_in_fantasy_reserve(self):
        """v7 moved no slot: fantasy gave its last 8 KB."""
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
