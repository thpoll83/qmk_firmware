"""The keyboard types what AltGr and Shift+AltGr type on the OS (base/legend_typing.h).

With no layout on the computer the keyboard types the legend that the keycap shows. This
test takes every legend of shift_altgr[] and altgr_held[] (lang/shift_altgr.py) through
ltype_text(), built with the C compiler, and compares it with the character of the reference layout.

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
    unsigned n, cp, shift;
    while (scanf("%%u %%u", &shift, &n) == 2 && n < 32u) {
        for (unsigned i = 0; i < n; i++) { if (scanf("%%u", &cp) != 1) return 1; legend[i] = cp; }
        legend[n] = 0;
        const unsigned typed = ltype_text(legend, true, shift != 0, mark, out);
        for (unsigned i = 0; i < typed; i++) printf("%%u ", (unsigned)out[i]);
        puts("");
    }
    return 0;
}
"""


def type_all(legends, shift):
    """What ltype_text() types for each legend, a list of code points."""
    with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
        block = f.read().split("mark_text[][2] = {", 1)[1].split("//[[[end]]]", 1)[0]
    marks = re.findall(r"^\{0x.*$", block, re.M)
    with tempfile.TemporaryDirectory() as tmp:
        source, program = os.path.join(tmp, "typed.c"), os.path.join(tmp, "typed")
        with open(source, "w", encoding="utf-8") as f:
            f.write(PROGRAM % "\n".join(marks))
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-I", os.path.dirname(LANG), "-o", program, source], check=True)
        lines = "".join(f"{int(shift)} {len(cps)} {' '.join(map(str, cps))}\n" for cps in legends)
        done = subprocess.run([program], input=lines, capture_output=True, text=True, check=True)
    return ["".join(chr(int(cp)) for cp in line.split()) for line in done.stdout.splitlines()]


class TypedLegendsTest(unittest.TestCase):
    def test_every_shift_altgr_legend_types_the_character_of_the_os(self):
        self.check(sa.entries(), 1)

    def test_every_legend_shown_with_altgr_only_types_the_character_of_the_os(self):
        self.check(sa.held_entries(), 0)

    def check(self, entries, level):
        shown = [e for e in entries if e[3]]
        typed = type_all([cps for _, _, _, cps in shown], level)
        self.assertGreater(len(shown), 1000)
        self.assertEqual(len(typed), len(shown))
        contract, typed_by = sa.legends.load("os_layouts.yaml")["languages"], sa.legends.load("os_typed.yaml")
        altgr_levels, wrong = sa.legends.load("altgr_levels.yaml"), []
        for (tag, os_name, row, _), got in zip(shown, typed):
            want = sa._typed(contract, typed_by, altgr_levels, tag, os_name)[row][level]
            if tag[:2] in sa.legends.RTL or tag in sa.legends.RTL_TAGS:
                want = want.translate(sa.legends.MIRROR)    # the keycap shows the other bracket
            want = want.rstrip(" ") or want         # Apple Yoruba: a caron and a space
            if unicodedata.normalize("NFC", got) != unicodedata.normalize("NFC", want):
                wrong.append(f"{tag} {os_name} {row}: types {got!r}, the layout has {want!r}")
        self.assertEqual(wrong, [])


if __name__ == "__main__":
    unittest.main()
