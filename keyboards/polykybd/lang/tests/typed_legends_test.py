"""The keyboard types what the keycap shows (base/legend_typing.h).

With no layout on the computer the keyboard types the legend that the keycap shows. This
test takes legends through ltype_resolve(), built with the C compiler: every base and Shift
legend, and every legend of shift_altgr[] and altgr_held[] (lang/shift_altgr.py), must type the
character of the reference layout, and every legend with a combining mark must be typed whole.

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

TWO_ACCENTS = (".´", ".`", "˛´")        # Yoruba, Navajo on macOS: dead keys the keyboard cannot compose
IME = ("ja", "ko", "zh")                # needs_input_method() in keys_com/user_lang_type.c

PROGRAM = r"""
#include <stdio.h>
#include "base/legend_typing.h"
static const uint16_t marks[][1 + UOUT_PRESS_TEXT] = {%s};
static uint8_t mark(uint32_t glyph, uint32_t out[UOUT_PRESS_TEXT]) {
    uint8_t n = 0;
    for (unsigned i = 0; i < sizeof marks / sizeof marks[0]; i++) {
        if (marks[i][0] != glyph) continue;
        for (; n < UOUT_PRESS_TEXT && marks[i][1 + n]; n++) out[n] = marks[i][1 + n];
        break;
    }
    return n;
}
int main(void) {
    uint32_t legend[32];
    unsigned n, cp, dead;
    while (scanf("%%u %%u", &dead, &n) == 2 && n < 32u) {
        for (unsigned i = 0; i < n; i++) { if (scanf("%%u", &cp) != 1) return 1; legend[i] = cp; }
        legend[n] = 0;
        const uout_mods_t   m = {.shift = %s, .altgr = %s};
        const uout_action_t a = ltype_resolve(legend, legend, 4, m, UOUT_TYPE_LEGENDS, dead, mark);
        printf("%%u ", a.what);
        for (unsigned i = 0; i < a.n; i++) printf("%%u ", (unsigned)a.text[i]);
        puts("");
    }
    return 0;
}
"""
KEY, DEAD = "key", "dead"               # the physical key goes to the computer; a dead key


def type_all(legends, shift, altgr=True):
    """What each legend types: the characters, KEY or DEAD. A legend is (its code points, the
    level is a dead key)."""
    with open(os.path.join(LANG, "lang_lut.c"), encoding="utf-8") as f:
        source = f.read()
    marks = []
    for table in ("mark_text[][2] = {", "joined_text[][1 + UOUT_PRESS_TEXT] = {"):
        found = re.findall(r"^ *(\{0x.*,)(?: *//.*)?$", source.split(table, 1)[1].split("//[[[end]]]", 1)[0], re.M)
        assert found, table
        marks += found
    with tempfile.TemporaryDirectory() as tmp:
        source, program = os.path.join(tmp, "typed.c"), os.path.join(tmp, "typed")
        with open(source, "w", encoding="utf-8") as f:
            f.write(PROGRAM % ("\n".join(marks), str(shift).lower(), str(altgr).lower()))
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-I", os.path.dirname(LANG), "-o", program, source], check=True)
        lines = "".join(f"{int(dead)} {len(cps)} {' '.join(map(str, cps))}\n" for cps, dead in legends)
        done = subprocess.run([program], input=lines, capture_output=True, text=True, check=True)
    out = []
    for line in done.stdout.splitlines():
        what, *cps = map(int, line.split())
        out.append({0: KEY, 3: DEAD}.get(what) or "".join(map(chr, cps)))
    return out


def shown_and_typed(level):
    """[(tag, OS, row, cell, its code points, what the reference layout types)] for "base" or "shift"."""
    use = sa.Layouts()
    glyph = {n: int(str(h), 16) for n, h in sa.legends.load("lut/named_glyphs.yaml")["glyphs"] if n in use.names}
    at, out = ("base", "shift").index(level), []

    def quad(tag, os_name, row):
        cells = (list(use.tabs[tag].get(row) or []) + [None] * 4)[:4]
        for lv, cell in (((use.overrides.get(tag) or {}).get(os_name) or {}).get(row) or {}).items():
            cells[sa.legends.CELL[lv]] = cell or None
        return cells

    for tag in use.tabs:
        for os_name in sa.legends.SYSTEMS:
            for row, types in use.quads(tag, os_name).items():
                cells = quad(tag, os_name, row)
                cell = (cells if cells[0] else quad("en-US", os_name, row))[at]
                if cell and types[at] != sa.legends.UNKNOWN:
                    cps = sa.resolve_cell(cell, glyph)
                    out.append((tag, os_name, row, str(cell), [ord(c) for c in str(cell)] if cps is None else cps, types[at]))
    return out


class TypedLegendsTest(unittest.TestCase):
    def test_every_shift_altgr_legend_types_the_character_of_the_os(self):
        self.check_altgr(sa.entries(), 1)

    def test_every_legend_shown_with_altgr_only_types_the_character_of_the_os(self):
        self.check_altgr(sa.held_entries(), 0)

    def check_altgr(self, entries, level):
        layouts, shown, wrong = sa.Layouts(), [e for e in entries if e[3]], []
        typed = type_all([(cps, False) for _, _, _, cps in shown], shift=bool(level))
        self.assertGreater(len(shown), 1000)
        self.assertEqual(len(typed), len(shown))
        levels = {key: layouts.levels(*key) for key in {e[:2] for e in shown}}
        for (tag, os_name, row, _), got in zip(shown, typed):
            want = levels[tag, os_name][row][level]
            want = want.rstrip(" ") or want         # Apple Yoruba: a caron and a space
            if unicodedata.normalize("NFC", got) != unicodedata.normalize("NFC", want):
                wrong.append(f"{tag} {os_name} {row}: types {got!r}, the layout has {want!r}")
        self.assertEqual(wrong, [])

    def test_every_base_and_shift_legend_types_the_character_of_the_os(self):
        norm, dead = sa.legends.norm, sa.legends.load("dead_levels.yaml")
        accepted = sa.legends.accepted(sa.legends.load("legend_os_accept.yaml"))[1]
        for level in ("base", "shift"):
            wrong = []
            shown = [e for e in shown_and_typed(level) if (*e[:3], level) not in accepted and e[0][:2] not in IME]
            typed = type_all([(cps, level in ((dead.get(tag) or {}).get(row) or ()))
                              for tag, _, row, _, cps, _ in shown], shift=level == "shift", altgr=False)
            self.assertGreater(len(shown), 25000)
            self.assertEqual(len(typed), len(shown))
            for (tag, os_name, row, cell, _, want), got in zip(shown, typed):
                if got == KEY and want in (*TWO_ACCENTS, sa.legends.SPACE):
                    continue
                if got != DEAD and norm(got) != norm(want):
                    wrong.append(f"{tag} {os_name} {row} {level} {cell}: types {got!r}, the layout has {want!r}")
            self.assertEqual(wrong, [])

    def test_a_right_to_left_bracket_is_typed_as_the_layout_types_it(self):
        shown = {e[:3]: e for e in shown_and_typed("shift")}
        for tag, char in (("he-IL", "("), ("ar-SA", "("), ("en-US", ")")):
            _, _, _, _, cps, want = shown[tag, "windows", "KC_0"]
            self.assertEqual(want, char)
            self.assertEqual(type_all([(cps, False)], shift=True, altgr=False), [char])

    def test_allah_is_one_character(self):
        _, _, _, _, cps, want = {e[:3]: e for e in shown_and_typed("shift")}["dv-MV", "windows", "KC_F"]
        self.assertEqual(type_all([(cps, False)], shift=True, altgr=False), [want])
        self.assertEqual(want, "\ufdf2")

    def test_the_afghani_sign_is_the_character_of_the_standard(self):
        # xkb af(ps) types the private code U+E60B of old Pashto fonts (legend_os_accept.yaml,
        # private-code). Decision of the maintainer, 2026-12-25: the keycap shows U+060B, and
        # the keyboard types it when it types Unicode.
        shown = {e[:3]: e for e in shown_and_typed("shift")}
        for os_name, want in (("windows", "\u060b"), ("linux", "\ue60b"), ("macos", "\u060b")):
            _, _, _, _, cps, types = shown["ps-AF", os_name, "KC_4"]
            self.assertEqual(type_all([(cps, False)], shift=True, altgr=False), ["\u060b"], os_name)
            self.assertIn(types, (want, None), os_name)

    def test_inuktitut_types_syllables_and_the_latin_entry_letters(self):
        shown = {e[:3]: e for e in shown_and_typed("base")}
        for os_name in sa.legends.SYSTEMS:
            for tag, want in (("iu-CA", "\u1591"), ("il-CA", "a")):
                cps, types = shown[tag, os_name, "KC_A"][4:]
                self.assertEqual([types, *type_all([(cps, False)], shift=False, altgr=False)], [want] * 2, (tag, os_name))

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
        typed = type_all([(cps, False) for cps in shown.values()], shift=False)
        self.assertEqual(len(typed), len(shown))
        self.assertEqual([(*key, got) for key, got in zip(shown, typed) if got != key[-1]], [])


if __name__ == "__main__":
    unittest.main()
