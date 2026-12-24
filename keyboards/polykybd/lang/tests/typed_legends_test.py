"""The keyboard types what the keycap shows (base/legend_typing.h).

With no layout on the computer the keyboard types the legend that the keycap shows. This
test takes legends through ltype_text(), built with the C compiler: every legend of
shift_altgr[] (lang/shift_altgr.py) must type the character of the reference layout, and
every legend with a combining mark must be typed whole.

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import os
import re
import subprocess
import sys
import tempfile
import unicodedata
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, LANG)
import shift_altgr as sa  # noqa: E402

PROGRAM = r"""
#include <stdio.h>
#include "base/legend_typing.h"
static const uint32_t marks[][2] = {%s};
static uint32_t mark(uint32_t glyph) {
    for (unsigned i = 0; i < sizeof marks / sizeof marks[0]; i++) if (marks[i][0] == glyph) return marks[i][1];
    return 0;
}
int main(void) {
    uint32_t legend[32], out[UOUT_MAX_TEXT];
    unsigned n, cp;
    while (scanf("%%u", &n) == 1 && n < 32u) {
        for (unsigned i = 0; i < n; i++) { if (scanf("%%u", &cp) != 1) return 1; legend[i] = cp; }
        legend[n] = 0;
        const unsigned typed = ltype_text(legend, true, %s, mark, out);
        for (unsigned i = 0; i < typed; i++) printf("%%u ", (unsigned)out[i]);
        puts("");
    }
    return 0;
}
"""


def type_all(legends, shift):
    """What ltype_text() types for each legend, a list of code points, with AltGr held."""
    with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
        block = f.read().split("mark_text[][2] = {", 1)[1].split("//[[[end]]]", 1)[0]
    marks = re.findall(r"^\{0x.*$", block, re.M)
    with tempfile.TemporaryDirectory() as tmp:
        source, program = os.path.join(tmp, "typed.c"), os.path.join(tmp, "typed")
        with open(source, "w", encoding="utf-8") as f:
            f.write(PROGRAM % ("\n".join(marks), "true" if shift else "false"))
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-I", os.path.dirname(LANG), "-o", program, source], check=True)
        lines = "".join(f"{len(cps)} {' '.join(map(str, cps))}\n" for cps in legends)
        done = subprocess.run([program], input=lines, capture_output=True, text=True, check=True)
    return ["".join(chr(int(cp)) for cp in line.split()) for line in done.stdout.splitlines()]


class TypedLegendsTest(unittest.TestCase):
    def test_every_shift_altgr_legend_types_the_character_of_the_os(self):
        shown = [e for e in sa.entries() if e[3]]
        typed = type_all([cps for _, _, _, cps in shown], shift=True)
        self.assertGreater(len(shown), 1000)
        self.assertEqual(len(typed), len(shown))
        levels, wrong = sa.typed_levels(), []
        for (tag, os_name, row, _), got in zip(shown, typed):
            want = levels[tag][os_name][row][1]
            if unicodedata.normalize("NFC", got) != unicodedata.normalize("NFC", want):
                wrong.append(f"{tag} {os_name} {row}: types {got!r}, the layout has {want!r}")
        self.assertEqual(wrong, [])

    def test_a_legend_with_a_combining_mark_is_typed_whole(self):
        overrides, names = sa.legends.load("os_legends.yaml"), sa.legends.names_to_cp()
        glyph = {n: int(str(h), 16) for n, h in sa.legends.load("lut/named_glyphs.yaml")["glyphs"] if n in names}
        shown = {}
        for tag, rows in sa.legends.tables().items():
            for row, cells in rows.items():
                own = {("all systems", row): list(cells or [])}
                own.update({(name, row): list((keys.get(row) or {}).values())
                            for name, keys in (overrides.get(tag) or {}).items()})
                for key, legends in own.items():
                    for cps in (sa.resolve_cell(cell, glyph) for cell in legends):
                        text = "".join(chr(cp) for cp in cps or [] if cp >= 0x20).lstrip(" ")
                        if len(text) > 1 and unicodedata.category(text[1]).startswith("M"):
                            shown[(tag, *key, text)] = cps
        self.assertIn(("ar-MA", "all systems", "KC_Q", "\u064e\u0651"), shown)
        typed = type_all(list(shown.values()), shift=False)
        self.assertEqual(len(typed), len(shown))
        self.assertEqual([(*key, got) for key, got in zip(shown, typed) if got != key[-1]], [])


if __name__ == "__main__":
    unittest.main()
