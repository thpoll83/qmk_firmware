"""The compact legend tables (lang/lang_compact.h) give the legends of lang_lut.c.

Builds the lookups of lang/lang_lookup.h with the C compiler (CC, else cc) next to the
readable tables and compares every language, key, variant and OS bit.

Run: python3 -m unittest discover -s keyboards/polykybd/lang/tests -p "*_test.py"
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest

LANG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEYBOARD = os.path.dirname(LANG)
sys.path.insert(0, os.path.join(LANG, "scripts"))
import gen_compact_lang as gen  # noqa: E402

PROGRAM = r"""
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "lang/lang_lut.h"
#include "keys_com/poly_os.h"
#include "tables.h"
#include "lang/lang_lookup.h"

static bool same(const uint32_t* a, const uint32_t* b) {
    if (!a || !b) return a == b;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

int main(void) {
    long bad = 0, cells = 0, os_hits = 0, both_hits = 0;
    for (int l = 0; l < NUM_LANG; l++) for (int r = 0; r < ALPHA + NUM + ADDITIONAL; r++) for (int o = -1; o < 8; o++) {
        const uint8_t bit = o < 0 ? 0 : (uint8_t)(1u << o);
        for (int v = 0; v < 4; v++) {
            const uint32_t *x = NULL, *y = NULL;
            bool f = false;
            for (int i = os_legend_start[l]; i < os_legend_start[l + 1] && !f; i++) {
                const os_legend_t* e = &os_legends[i];
                if (e->index == r && e->variant == v && (e->os_mask & bit)) { x = e->glyph; f = true; }
            }
            const bool g = compact_os_legend(l, r, v, bit, &y);
            os_hits += f;
            bad += f != g || !same(x, y);
            if (o < 0) {
                cells += lang_plane[r][l * 4 + v] != NULL;
                bad += !same(lang_plane[r][l * 4 + v], compact_plane_cell(l, r, v));
            }
        }
        const uint32_t *x = NULL, *y = NULL;
        bool f = false, p = false, q = false;
        for (int i = shift_altgr_start[l]; i < shift_altgr_start[l + 1] && !f; i++) {
            const shift_altgr_t* e = &shift_altgr[i];
            if ((e->index & 0x7F) == r && (e->os_mask & bit)) { x = e->glyph; p = e->index >> 7; f = true; }
        }
        const bool g = compact_shift_altgr(l, r, bit, &y, &q);
        both_hits += f;
        bad += f != g || !same(x, y) || p != q;
    }
    printf("%ld %ld %ld %ld\n", bad, cells, os_hits, both_hits);
    return 0;
}
"""


def readable_tables(src):
    """The C of the tables that POLYKYBD_FULL_LANG_TABLES compiles."""
    blocks = re.findall(r"^#ifdef POLYKYBD_FULL_LANG_TABLES\n(.*?)^#(?:endif|else)", src, re.S | re.M)
    defines = re.findall(r"^#define (?:OS_LEGEND_|SHIFT_ALTGR_AT_REST).*$", src, re.M)
    return "\n".join(defines + [re.sub(r"/\*\[\[\[cog.*?\]\]\]\*/", "", b, flags=re.S) for b in blocks])


class CompactTablesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(gen.SRC, encoding="utf-8") as f:
            cls.src = f.read()
        with open(gen.OUT, encoding="utf-8") as f:
            cls.compact = f.read()

    def compare(self, compact):
        """(mismatches, filled cells, OS legends found, Shift+AltGr legends found)"""
        with tempfile.TemporaryDirectory() as tmp:
            os.mkdir(os.path.join(tmp, "lang"))
            with open(os.path.join(LANG, "lang_lookup.h"), encoding="utf-8") as f:
                lookup = f.read()
            for name, text in (("tables.h", readable_tables(self.src)), ("main.c", PROGRAM),
                               ("lang/lang_compact.h", compact), ("lang/lang_lookup.h", lookup)):
                with open(os.path.join(tmp, name), "w", encoding="utf-8") as f:
                    f.write(text)
            exe = os.path.join(tmp, "compare")
            subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-w", "-I", tmp, "-I", KEYBOARD,
                            os.path.join(tmp, "main.c"), "-o", exe], check=True)
            return tuple(map(int, subprocess.check_output([exe], text=True).split()))

    def test_generated_file_is_current(self):
        self.assertEqual(self.compact, gen.generate(self.src), "run lang/scripts/gen_compact_lang.py")

    def test_every_legend_is_the_same(self):
        bad, *found = self.compare(self.compact)
        self.assertEqual(bad, 0)
        for n in found:
            self.assertGreater(n, 0)

    def test_a_wrong_entry_is_found(self):
        wrong = re.sub(r"(compact_os\[\] = \{\n    \{\d+, \w+, )\d+", r"\g<1>0", self.compact, count=1)
        self.assertNotEqual(wrong, self.compact)
        self.assertGreater(self.compare(wrong)[0], 0)


class CellsTest(unittest.TestCase):
    def test_a_comma_or_quote_in_a_string_does_not_split(self):
        self.assertEqual(gen.cells(r'/* x */ U",", U"\"," A_B, NULL,'), ['U","', r'U"\"," A_B', "NULL"])


if __name__ == "__main__":
    unittest.main()
