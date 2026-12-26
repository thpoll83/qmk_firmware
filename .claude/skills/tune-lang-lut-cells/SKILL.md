---
name: tune-lang-lut-cells
description: Change the per-language keycap LUT across MANY layouts at once — a category offset for every layout, a glyph nudged the same way everywhere, a cell body rewritten wherever it appears — and prove the result. Use when asked to "set X for all languages", "populate the default offsets", "this glyph sits too low / too high on every layout", "make the nudges uniform", "apply these tuner values", or after a render change leaves the hand-tuned cells inconsistent. Drives lang/lut/ through apply_tuner.py and lut_edit.py, re-cogs, confines the generated diff, and MEASURES the realised pixel effect. NOT for placing a new element on a keycap (that is keycap-layout-preview), NOT for adding a language (add-polykybd-language), and NOT for a single cell you can edit by hand.
---

# Bulk-tuning the language LUT

`lang/lut/key_lut/` holds ~200 layouts × 54 key rows × 4 variations plus a block of
per-category settings rows. A tuning pass touches tens to hundreds of cells at
once, and every step below has a way of failing that leaves the tree looking
correct — so this is a measure-it loop, not an edit.

⚠️ **Assume a data-only commit here gets no real review.** When the tables were a
workbook, CodeRabbit skipped such a PR (*"selected files did not have any reviewable
changes"*), and cppcheck sees no C change. A YAML diff is readable, but a reviewer
cannot judge pixel positions from it. §6 is therefore the entire review.

Run the Python from `PolyKybdHost` (`.venv/bin/python`); the tables are in
`qmk_firmware/keyboards/polykybd/lang/lut/`.

## 1. Survey first — never edit what you have not counted

The point of the survey is that "some layouts already have it" is almost always an
understatement. Resolve every candidate cell and histogram what is actually there.

```python
import os, sys, re; sys.path.insert(0, 'tools')
import oled_preview as op
# ⚠️ `tools/oled_preview.py` is the HOST repo's, so this runs with cwd=PolyKybdHost
# and `git rev-parse --show-toplevel` resolves to PolyKybdHost, NOT qmk_firmware -
# `pk` then points at a directory that does not exist and the table load fails a
# few lines later with no hint why. Resolve the firmware root explicitly and ASSERT
# the tables are there, so a wrong root says so instead of failing open.
qmk = os.environ.get('QMK_HOME') or os.path.join('..', 'qmk_firmware')
pk  = os.path.join(qmk, 'keyboards', 'polykybd')
assert os.path.isdir(f'{pk}/lang/lut'), (
    f'no lang/lut/ under {pk!r} - set QMK_HOME to the qmk_firmware checkout')
named = op.load_named_glyphs(f'{pk}/lang/named_glyphs.h')
L     = op.Lang(f'{pk}/lang', named)
R     = op.load_renderer(f'{pk}/base/fonts')          # NOT Renderer(load_all_fonts(...)) - see §5
# key rows are 2..55; variation = (col-2)%4  ->  0 base / 1 shift / 2 caps / 3 altgr
```

For a **glyph** pass, match the cell shape before trusting a count — assert every
hit is `[U"<ops>" ]TOKEN` and bail on anything else, so a multi-glyph legend can
never be rewritten by a rule written for a lone symbol.

For a **depth** question ("which glyphs sit under the baseline"), rank distinct
codepoints by `R.bbox([cp])[3]` and group by the owning font's
`f.yAdvance - R.base_yadv`. That separates a font-shifted symbol from a real
descender; a per-cell scan cannot.

## 2. Write through apply_tuner.py or lut_edit.py

`PolyKybdHost/tools/apply_tuner.py` writes `lang/lut/key_lut/NNN-<code>.yaml`
through the firmware's `lang/scripts/lut_edit.py`.

- **Offsets / settings rows** → generate its export grammar and run the CLI:
  `[offset] <letter|num|sym> <small|shift|altgr|held> <H|V> = <n>`, under a
  `=== <lang> ===` header. `--dry-run` first, always.
- **Key cells in the `caps` column** → ⚠️ the grammar has no `caps` (its regex is
  `base|shift|altgr`, matching what the tuner emits). Use
  `lut_edit.py set-cell <code> <KC_x> 2 <value>`, or edit the YAML in a script
  (`lut_edit._key_lut()` / `_save_key_lut()`), rather than widening a grammar
  nothing exercises.

## 3. Check the YAML diff before re-cogging

`git diff -- keyboards/polykybd/lang/lut/` shows each changed cell as a changed
`KEY: [base, shift, caps, altgr]` line. Count the changed lines per layout and
compare with the number of cells you meant to change.

## 4. Re-cog, then confine the diff

⚠️ **Run `dev/scripts/run_cog.sh`, not `cog -r lang_lut.c`.** The tables feed **seven**
generated files — `lang/lang_lut.c`, `lang/lang_lut.h`, `lang/named_glyphs.h`,
`poly_keymap.c`, `keycode_helper.h`, `uni.h` and `hid_com.c` — and which of them a
given edit reaches depends on what you touched: an offset row reaches only
`lang_lut.c`, a named glyph or a language-list change reaches several. Regenerating
one file leaves the rest stale with nothing to say so. `dev/scripts/run_cog.sh` is **idempotent**
(verified: a full run on a clean tree changes nothing), so running all seven costs
only seconds and removes the judgement call.

```bash
# subshell: §6 does `export QMK_HOME=$PWD`, so this must NOT leave you in polykybd/
(cd keyboards/polykybd && PATH="/root/.qmk_venv/bin:$PATH" dev/scripts/run_cog.sh)
```

Then **assert the generated diff contains only what you meant** — this is the check
that replaces a reviewer:

```bash
# EVERY generated file dev/scripts/run_cog.sh touches, and BOTH directions: a line that
# disappeared is as much a surprise as one that appeared.
# ⚠️ Capture the count and TEST it. `grep -c` exits 0 when it matched something
# and 1 when it matched nothing, i.e. its status is the OPPOSITE of the intent
# here - a bare pipe ending in `grep -cvE` "succeeds" precisely when there ARE
# unexpected lines, so in any `&&` chain it fails open on the case you care about.
n=$(git diff -U0 -- keyboards/polykybd/lang/ keyboards/polykybd/*.c keyboards/polykybd/*.h \
  | grep -E '^[+-]' | grep -Ev '^(\+\+\+|---)' \
  | grep -cvE '<the token or pattern you changed>')
echo "unexpected diff lines: $n"
[ "$n" = 0 ] || { echo "UNEXPECTED lines in the generated diff - inspect before committing" >&2; exit 1; }
```

⚠️ **Do NOT expect one contiguous hunk** — the count depends entirely on how the
changed cells are distributed through the emitted tables, and it is not a signal.
The two passes on 2026-09-03 measured **1** hunk (six settings rows, adjacent in the
table) and **53** (117 key cells scattered across 19 rows). Judge the *content* of
the changed lines, not their grouping.

⚠️ Line counts will not match cell counts either — the emitter writes one line per
(language, row) carrying all four variations.

## 5. Measure the REALISED effect, not the requested one

The number in the cell is not the number on the keycap.

- **The panel clamp eats part of a nudge** when the glyph is already jammed against
  an edge: a −6 px lift came out 1–4 px on 13 of 92 elements, all previously pinned
  at the south edge. Render before and after (`op.render_key(..., report=rep)`,
  `rep['box']`) and report the distribution, not the intent.
- **Check off-panel ink both sides** (`rep['oob']`) — it must not grow.
- Fetch the "before" tables from git rather than reconstructing them:
  `git worktree add --detach <tmp> HEAD`, then build a second `op.Lang` on
  `<tmp>/keyboards/polykybd/lang`.

⚠️ Two renderer traps:
- `op.load_renderer(fonts)` — plain `Renderer(load_all_fonts(d))` omits the
  standalone mid face, so `HINT_MID` silently renders full size.
- `R.draw(setpix, cps, x, y)` takes **buffer** coordinates and `plot` subtracts
  `BUFFER_X` (28). Drawing at `x=2` puts everything off the viewport and you get a
  blank sheet that looks like a broken font.

## 6. Gates

From the **firmware root** (`QMK_HOME` is taken from `$PWD`):

```bash
export QMK_HOME=$PWD && export PATH="/root/.qmk_venv/bin:$PATH"
qmk compile -kb polykybd/split72 -km default -e POLYKYBD_DOOM_PACK=yes
qmk compile -kb polykybd/split72 -km default -e POLYKYBD_DOOM=yes   # RAM-tight; CI never builds it
qmk compile -kb polykybd/split42 -km default
qmk lint --strict --keyboard polykybd/split72 && qmk lint --strict --keyboard polykybd/split42
qmk ci-validate-keyboard-targets && qmk ci-validate-aliases
```

⚠️ **Run them SERIALLY.** Every flavour shares one `.build/` tree, so a
backgrounded build beside another one corrupts the link — and it presents as a
missing symbol (`undefined reference to doom_shim_menu_key_tile`), not as a
collision.

**Then the host tests that read these tables.** A pull request here does not run them.
From `PolyKybdHost`, with this checkout beside it as `../qmk_firmware` (about a minute):

```bash
xvfb-run -a .venv/bin/python scripts/run_tests.py --firmware --timeout 600
```

A failure is often a test that names a key whose legend you changed. Choose another key
for it, and check that the new key draws what the test compares. After the legend changes
of firmware 1.28.0, 6 of the 16 tests in `oled_preview_hint_pair_test.py` failed, and
nobody saw it for a release (2026-12-23).

## Pitfalls

- **A settings row must be INSERTED, not appended** (`lut_edit.py insert-setting`):
  cog reads the settings rows until the first row of another kind.
- **`HIDE_KEY` (−128) is a position sentinel, not a delta.** A delta row (the held
  offsets) takes real negatives, and the firmware maps `HIDE_KEY` to 0 there.
- **Say what did NOT move.** A pass that reports only the changed cells hides the
  layouts the clamp pinned, which are exactly the ones a human should look at.
- **Hand over a rendered contact sheet**, not just numbers, when the question was visual.
