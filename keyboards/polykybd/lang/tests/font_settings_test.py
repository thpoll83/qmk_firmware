"""fontpack_render_settings.json has the settings of fonts.yaml.

The host draws a glyph again from this file. generate_fonts.py with --only writes the font
and not this file, so the two can differ (the joined Avestan letters did, 2027-01-01)."""
import json
import pathlib
import sys
import unittest

import yaml

FONTS = pathlib.Path(__file__).resolve().parents[2] / "fonts"
sys.path.insert(0, str(FONTS))
import generate_fonts  # noqa: E402

GENERATED = FONTS / "generated"


class FontSettingsTest(unittest.TestCase):
    def test_the_settings_are_those_of_fonts_yaml(self):
        cfg = yaml.safe_load((FONTS / "fonts.yaml").read_text(encoding="utf-8"))
        queues = {}
        for name, meta in cfg["categories"].items():
            header = GENERATED / meta["output"]
            if header.exists():
                text = header.read_text(encoding="utf-8")
                queues[name] = [m.group(1) for m in generate_fonts.GFXFONT_RE.finditer(text)]
        symbols = [queues[entry["category"]].pop(0) for entry in cfg["fonts"]]
        order = json.loads((GENERATED / "all_fonts_order.json").read_text(encoding="utf-8"))["order"]
        want = generate_fonts.render_settings(cfg["fonts"], symbols, order, cfg["categories"], cfg["sources"])
        found = json.loads((GENERATED / generate_fonts.RENDER_SETTINGS).read_text(encoding="utf-8"))
        self.assertGreater(len(want["by_global_index"]), 300)
        self.assertEqual(json.loads(json.dumps(want)), found)


if __name__ == "__main__":
    unittest.main()
