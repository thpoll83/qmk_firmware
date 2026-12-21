#!/usr/bin/env python3
"""List, or rewrite, the key_lut cells that show a dead key's accent.

    python3 scripts/dead_key_cells.py --host <PolyKybdHost>            # report only
    python3 scripts/dead_key_cells.py --host <PolyKybdHost> --apply    # rewrite the cells
    python3 scripts/dead_key_cells.py --host <PolyKybdHost> --only de-DE,cs-CZ --apply

A cell becomes the larger accent glyph (DK_ACUTE, … from dev/tools/accent_glyphs.py)
when all of these hold:
  * it is the base or the Caps cell of a key (not Shift, which is also the small
    preview on the unshifted keycap, and not AltGr, which is a hint);
  * on Linux the key's BASE level is a dead key, in the xkb layout the host picks for
    the language (lang/scripts/gen_altgr_levels.py: linux_picker, libxkbcommon);
  * the cell draws exactly one character, and that character is the spacing form of
    the same accent (´ for dead_acute, ° or ˚ for dead_abovering, ^ or ˆ for
    dead_circumflex, …). A leading cursor nudge (\\f, \\v) is dropped with it: the
    nudge was tuned for the 27 px face and the new glyph carries its own position.

A language with no xkb layout is skipped and listed. Windows and macOS are not consulted:
a key that is dead only there keeps its small legend. Run dev/scripts/run_cog.sh after
--apply.
"""
import argparse
import os
import sys

import yaml

HERE = os.path.dirname(os.path.abspath(__file__))
LANG = os.path.dirname(HERE)
sys.path[:0] = [HERE, LANG]
import gen_altgr_levels as gal  # noqa: E402
import lut_edit  # noqa: E402
from shift_preview import resolve_cell  # noqa: E402

# xkb dead keysym -> (macro, the characters a cell may show for it)
DK = {"dead_acute": ("DK_ACUTE", "´"), "dead_grave": ("DK_GRAVE", "`"),
      "dead_diaeresis": ("DK_DIAERESIS", "¨"), "dead_circumflex": ("DK_CIRCUMFLEX", "^ˆ"),
      "dead_tilde": ("DK_TILDE", "~˜"), "dead_abovering": ("DK_RING", "°˚"),
      "dead_caron": ("DK_CARON", "ˇ"), "dead_breve": ("DK_BREVE", "˘"),
      "dead_doubleacute": ("DK_DOUBLE_ACUTE", "˝"), "dead_ogonek": ("DK_OGONEK", "˛"),
      "dead_cedilla": ("DK_CEDILLA", "¸"), "dead_abovedot": ("DK_DOT_ABOVE", "˙"),
      "dead_macron": ("DK_MACRON", "¯")}
CELLS = (0, 2)   # base, Caps


def base_dead_syms(xkb, layout, variant):
    """{iso: dead keysym name} for the base level of an xkb layout, or None."""
    import ctypes
    X = xkb.X
    names = xkb.Names(b"evdev", b"pc105", layout.encode(), (variant or "").encode(), b"")
    km = X.xkb_keymap_new_from_names(xkb.ctx, ctypes.byref(names), 0)
    if not km:
        return None
    st = X.xkb_state_new(km)
    buf = ctypes.create_string_buffer(64)
    out = {}
    for iso, code in gal.EVDEV.items():
        sym = X.xkb_state_key_get_one_sym(st, code)
        if sym:
            X.xkb_keysym_get_name(sym, buf, 64)
            if buf.value.decode() in DK:
                out[iso] = buf.value.decode()
    X.xkb_state_unref(st)
    return out


def names_to_cp():
    out = {}
    for n, h in yaml.safe_load(open(os.path.join(LANG, "lut", "named_glyphs.yaml"), encoding="utf-8"))["glyphs"]:
        try:
            out[n] = int(str(h), 16)
        except ValueError:
            pass
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True, help="PolyKybdHost checkout (for the xkb layout the host picks)")
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--only", help="comma-separated language codes")
    a = ap.parse_args()
    pick = gal.linux_picker(a.host)
    xkb = gal.Xkb()
    named = names_to_cp()
    row_names, layouts = lut_edit._key_lut()
    only = set(a.only.split(",")) if a.only else None
    changes, skipped = [], []
    for _, cells in layouts:
        tag = (cells.get("header") or [None])[0]
        if not tag or (only and tag not in only):
            continue
        lay = pick(tag)
        dead = base_dead_syms(xkb, *lay) if lay else None
        if dead is None:
            skipped.append(tag)
            continue
        for iso, sym in dead.items():
            kc = gal.ISO_KC.get(iso)
            macro, forms = DK[sym]
            for row in [kc] + ([gal.TWIN[kc]] if kc in gal.TWIN else []):
                quad = cells.get(row)
                if not quad:
                    continue
                for i in CELLS:
                    cps = resolve_cell(quad[i], named) if quad[i] is not None else None
                    glyphs = [c for c in (cps or []) if c >= 0x20]
                    if len(glyphs) == 1 and chr(glyphs[0]) in forms:
                        changes.append((tag, row, i, quad[i], macro))
                        quad[i] = macro
    for tag, row, i, old, new in changes:
        print(f"{tag:7} {row:20} {('base', 'shift', 'caps', 'altgr')[i]:5} {str(old):28} -> {new}")
    print(f"{len(changes)} cells in {len({c[0] for c in changes})} languages; "
          f"no xkb layout: {', '.join(skipped) or 'none'}")
    if a.apply and changes:
        lut_edit._save_key_lut(row_names, layouts)
        print("written; now run dev/scripts/run_cog.sh")
    return 0


if __name__ == "__main__":
    sys.exit(main())
