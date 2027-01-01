#!/usr/bin/env python3
"""Generate the PolyKybd per-keycap pixel-font headers from fonts.yaml.

This replaces the old dev/scripts/create_fonts.sh.  It reads fonts/fonts.yaml (the single
source of truth), invokes the `fontconvert` tool once per font entry, groups the
resulting GFXfont definitions into a small set of per-category headers in
fonts/generated/, and composes fonts/gfx_used_fonts.h with the
ALL_FONTS[] lookup table.

Usage:
    python3 fonts/generate_fonts.py [options]

Options:
    --fontconvert PATH   Path to the fontconvert binary (default: $FONTCONVERT
                         or `fontconvert` on PATH).
    --config PATH        Path to the YAML config (default: fonts/fonts.yaml next
                         to this script).
    --check              Generate in memory and diff against the committed
                         headers; exit non-zero on any drift (no files written).
                         Handy for CI to catch a stale checkout of the headers.
    -q, --quiet          Only print warnings and errors.

Font files must be present first (run fonts/dl-fonts.sh).  See fonts/README.md.
"""
from __future__ import annotations
import argparse, json, os, re, shutil, subprocess, sys
from pathlib import Path

try:
    import yaml
except ImportError:
    sys.exit("PyYAML is required:  pip install pyyaml")

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fontpack  # noqa: E402  (sibling module: PlyF font-pack serializer/validator)
import drawn_glyphs  # noqa: E402
import invisible_signs  # noqa: E402
import vithkuqi_letters  # noqa: E402

# Committed structural manifest for the external-flash font pack (the build
# artifact that ships to the host). The manifest pins the pack's font order and
# ranges so a checkout is verifiable and step-3 firmware can derive its index map.
PACK_MANIFEST = "fontpack.manifest.json"
# Split-pack: per-bundle ABI contract + the C flash-layout header (firmware/host).
BUNDLES_MANIFEST = "fontpack_bundles.manifest.json"
BUNDLE_LAYOUT_H = "fontpack_layout.h"
# Per-font render settings (global ALL_FONTS index -> the fonts.yaml options it was
# generated with), shipped to the host so its font-pack *edit* dialog can prefill
# the exact settings a glyph was built with.  Mirrored in PolyKybdHost
# (polyhost/res/fontpack/fontpack_render_settings.json) — keep in sync.
RENDER_SETTINGS = "fontpack_render_settings.json"

# Order in which a font entry's fields map onto fontconvert flags.  Flag order
# does not affect the rendered bytes (fontconvert parses options order-free); it
# only shapes the provenance comment fontconvert prints on the first line.
FIELD_FLAGS = [
    ("size", "-s"),
    ("pixel_size", "-p"),
    ("hinting", "-H"),
    ("variant", "-v"),
    ("grayscale", "-g"),
    ("normalize", "-N"),
    ("render_height", "-r"),
    ("yadvance", "-Y"),
    ("xshift", "-X"),
    ("max_width", "-W"),
    ("weight", "-w"),
    ("dither", "-D"),
    ("exposure", "-e"),
    ("contrast", "-c"),
    ("gamma", "-G"),
    ("saturation", "-B"),
    ("sharpness", "-U"),
    ("outline", "-O"),
    ("invert", "-I"),
    ("edge", "-E"),
    ("offset", "-o"),
    ("neg_offset", "-n"),
    ("bits", "-b"),
]
GFXFONT_RE = re.compile(r"const\s+GFXfont\s+(\w+)\s+PROGMEM", re.M)


def log(msg: str, quiet: bool = False) -> None:
    if not quiet:
        print(msg)


def resolve(entry: dict, categories: dict) -> dict:
    """Merge a font entry on top of its category defaults."""
    cat = entry.get("category")
    if cat not in categories:
        sys.exit(f"font entry references unknown category {cat!r}: {entry}")
    merged = dict(categories[cat].get("defaults", {}))
    merged.update({k: v for k, v in entry.items() if k != "category"})
    merged = {k: v for k, v in merged.items() if v is not None}   # null drops a default
    # -s and -p both set is a config mistake, not a combination: fontconvert lets
    # pixel_size win, so the -s here would be silently ignored and the font would
    # render at a size nobody asked for. Fail loudly instead.
    if merged.get("size") and merged.get("pixel_size"):
        sys.exit(f"font entry sets BOTH size ({merged['size']}) and pixel_size "
                 f"({merged['pixel_size']}) — they are mutually exclusive: {entry}")
    return merged


def build_argv(fc: str, e: dict, sources: dict, root: Path) -> list[str]:
    src = e.get("source")
    if src not in sources:
        sys.exit(f"font entry references unknown source {src!r}: {e}")
    argv = [fc, "-f", str(root / sources[src])]
    for field, flag in FIELD_FLAGS:
        val = e.get(field)
        if val in (None, False):  # absent / disabled (also 0)
            continue
        if val is True:  # bare boolean flag (-g/-N/-I/-E/…)
            argv.append(flag)
        else:  # flag with a value
            argv += [flag, str(val)]
    argv += [str(a) for a in e.get("extra_args", [])]
    if e.get("sequence"):
        argv += ["-S", str(e["sequence"])]  # sequence mode ignores ranges
    else:
        for pair in e.get("ranges", []):
            if isinstance(pair, (list, tuple)):
                argv += [str(pair[0]), str(pair[1])]
            else:  # single value: last cp, first=0x20
                argv.append(str(pair))
    return argv


def synth_braille(e: dict) -> str:
    """A Braille glyph-script font drawn in Python rather than rendered by fontconvert.

    Every Braille cell is the same six-dot grid, so there is nothing a TTF adds, and
    grid-fitting DejaVu at this size squared the dots (hardware round 45: "the square
    dots are not as nice as round dots would be"). Emits the same header text
    fontconvert would: bitmaps column-native (cb bytes per column, LSB = top), each
    glyph trimmed to its ink with offsets kept on the full cell.
    """
    d, pitch = int(e["dot"]), int(e["pitch"])
    first = int(str(e["extra_args"][0]).replace("-F", ""), 0)
    seq = [int(t, 16) for t in str(e["sequence"]).replace(" ", "").split(",")]
    name = e["symbol"]
    c, r = (d - 1) / 2, d / 2
    disc = [[(x - c)**2 + (y - c)**2 <= (r - 0.15)**2 + 0.5 for x in range(d)] for y in range(d)]
    cell_h = 2 * pitch + d
    top = -(cell_h + (int(e["yadvance"]) - cell_h) // 2)  # centre the full cell
    xoff = int(e.get("x_offset", 6))
    xadv = pitch + d + 2 * xoff
    bitmaps, glyphs = [], []
    for cp in seq:
        bits = cp - 0x2800
        ink = set()
        for b in range(6):
            if bits >> b & 1:
                cx, cy = (0, b) if b < 3 else (1, b - 3)
                for y in range(d):
                    for x in range(d):
                        if disc[y][x]:
                            ink.add((cx * pitch + x, cy * pitch + y))
        x0, y0 = min(x for x, _ in ink), min(y for _, y in ink)
        w = max(x for x, _ in ink) - x0 + 1
        h = max(y for _, y in ink) - y0 + 1
        cb = (h + 7) >> 3
        off = len(bitmaps)
        for x in range(w):
            for pg in range(cb):
                v = 0
                for k in range(8):
                    if (x0 + x, y0 + pg * 8 + k) in ink:
                        v |= 1 << k
                bitmaps.append(v)
        glyphs.append((off, w, h, xadv, xoff + x0, top + y0, cp))
    seq_txt = ", ".join(f"{cp:X}" for cp in seq)
    out = [f"// synthesized by generate_fonts.py synth_braille: {d} px round dots, pitch {pitch} px", "", f"/* sequence: {seq_txt} */", f"const uint8_t {name}Bitmaps[] PROGMEM = {{"]
    rows = [", ".join(f"0x{v:02X}" for v in bitmaps[i:i + 12]) for i in range(0, len(bitmaps), 12)]
    out += [f"  {r_}," for r_ in rows[:-1]] + [f"  {rows[-1]} }};", ""]
    out.append(f"const GFXglyph {name}Glyphs[] PROGMEM = {{")
    out.append("// bmpOff,   w,   h,xAdv, xOff, yOff      sequence")
    for i, (off, w, h, xa, xo, yo, cp) in enumerate(glyphs):
        end = " };" if i == len(glyphs) - 1 else ","
        out.append(f"  {{ {off:5d}, {w:3d}, {h:3d}, {xa:3d}, {xo:4d}, {yo:4d} }}{end}   // seq[{i}] U+{cp:04X}")
    out += [
        "", f"const GFXfont {name} PROGMEM = {{", f"  (uint8_t  *){name}Bitmaps,", f"  (GFXglyph *){name}Glyphs,", f"  0x{first:X}, // first", f"  0x{first + len(seq) - 1:X}, // last", f"  {int(e['yadvance'])}   //height", " };", "",
        f"// Approx. {len(bitmaps) + 7 * len(glyphs) + 7} bytes"
    ]
    return "\n".join(out) + "\n"


def synth_invisible(e: dict) -> str:
    """The boxes of the characters that cannot be seen, drawn in invisible_signs.py."""
    signs = sorted(cp for lo, hi in e["ranges"] for cp in invisible_signs.SIGNS if lo <= cp <= hi)
    size = invisible_signs.SIZE
    return drawn(e, "synth_invisible from fonts/invisible_signs.py", f"{size}px",
                 {cp: (invisible_signs.SIGNS[cp][0], invisible_signs.pixels(cp), size, size, size + 2, 1, -22) for cp in signs})


def synth_vithkuqi(e: dict) -> str:
    """The letters of Vithkuqi that no current font has, drawn in vithkuqi_letters.py."""
    glyphs = {}
    for cp, (name, advance, x, y, text) in vithkuqi_letters.LETTERS.items():
        rows = text.split()
        ink = {(i, j) for j, r in enumerate(rows) for i, c in enumerate(r) if c == "#"}
        glyphs[cp] = (name, ink, len(rows[0]), len(rows), advance, x, y)
    return drawn(e, "synth_vithkuqi from fonts/vithkuqi_letters.py", "16pt", glyphs)


def drawn(e: dict, source: str, unit: str, signs: dict) -> str:
    """The header text fontconvert would write for the glyphs {code point: (name, pixels, width,
    height, advance, x, y)}, with skip entries for the gaps. `offset` moves the code points, as
    for a font that fontconvert renders."""
    first, last, shift = min(signs), max(signs), int(e.get("offset") or 0)
    name = f"PolyKybd{e['variant']}{unit}"
    bitmaps, glyphs = [], []
    for cp in range(first, last + 1):
        if cp not in signs:
            glyphs.append((0, 0, 0, 0, 0, 0, f"0x{cp + shift:X} (skip)"))
            continue
        label, ink, width, height, advance, x0, y0 = signs[cp]
        glyphs.append((len(bitmaps), width, height, advance, x0, y0, f"0x{cp + shift:X} {label}"))
        bitmaps += [sum(1 << k for k in range(8) if (x, pg * 8 + k) in ink) for x in range(width) for pg in range((height + 7) >> 3)]
    rows = [", ".join(f"0x{v:02X}" for v in bitmaps[i:i + 12]) for i in range(0, len(bitmaps), 12)]
    out = [f"// drawn by generate_fonts.py {source}", "", f"const uint8_t {name}Bitmaps[] PROGMEM = {{"]
    out += [f"  {r_}," for r_ in rows[:-1]] + [f"  {rows[-1]} }};", "", f"const GFXglyph {name}Glyphs[] PROGMEM = {{", "// bmpOff,   w,   h,xAdv, xOff, yOff"]
    for i, (*g, note) in enumerate(glyphs):
        end = " };" if i == len(glyphs) - 1 else ","
        out.append("  {{ {:5d}, {:3d}, {:3d}, {:3d}, {:4d}, {:4d} }}".format(*g) + f"{end}   // {note}")
    out += [
        "", f"const GFXfont {name} PROGMEM = {{", f"  (uint8_t  *){name}Bitmaps,", f"  (GFXglyph *){name}Glyphs,", f"  0x{first + shift:X}, // first", f"  0x{last + shift:X}, // last", f"  {int(e.get('yadvance') or e['render_height'])}   //height", " };", "",
        f"// Approx. {len(bitmaps) + 7 * len(glyphs) + 7} bytes"
    ]
    return "\n".join(out) + "\n"


def render(fc: str, entries, sources, categories, root: Path, quiet: bool):
    """Run fontconvert for each entry. Returns (cat_blocks, ordered_symbols)."""
    if not (shutil.which(fc) or Path(fc).exists()):
        sys.exit(f"fontconvert not found: {fc!r}\n"
                 f"Build it (see ../AdafruitGFX/fontconvert/README.md) and pass "
                 f"--fontconvert PATH or set $FONTCONVERT.")
    cat_blocks: dict[str, list[str]] = {c: [] for c in categories}
    symbols: list[str] = []
    for i, entry in enumerate(entries):
        e = resolve(entry, categories)
        if e.get("synth") == "braille":
            out = synth_braille(e)
        elif e.get("synth") == "invisible":
            out = synth_invisible(e)
        elif e.get("synth") == "vithkuqi":
            out = synth_vithkuqi(e)
        else:
            argv = build_argv(fc, e, sources, root)
            res = subprocess.run(argv, capture_output=True, text=True)
            if res.returncode != 0:
                sys.exit(f"fontconvert failed for entry {i} ({e.get('variant')}):\n"
                         f"  cmd: {' '.join(argv)}\n{res.stderr}")
            out = res.stdout
            if not e.get("offset") and not e.get("sequence"):       # else the code points are other ones
                cps = [cp for pair in e.get("ranges", []) for cp in (pair if isinstance(pair, (list, tuple)) else [pair])]
                out = drawn_glyphs.patch(out, min(cps), max(cps))
        m = GFXFONT_RE.search(out)
        if not m:
            sys.exit(f"no GFXfont symbol in fontconvert output for entry {i} "
                     f"({e.get('variant')})")
        symbols.append(m.group(1))
        cat_blocks[entry["category"]].append(out.rstrip() + "\n")
        log(f"  [{i+1:>2}/{len(entries)}] {e.get('variant'):<16} -> {m.group(1)}", quiet)
    return cat_blocks, symbols


def compose_category(blocks: list[str]) -> str:
    return "#pragma once\n\n" + "\n".join(blocks)


# Render-option fields a host can re-apply when rebuilding a glyph (the fontconvert
# flags), plus a little provenance.  Booleans/numbers as fonts.yaml carries them.
_SETTINGS_FIELDS = [f for f, _ in FIELD_FLAGS] + ["source", "variant", "category", "sequence", "seq_first"]


def render_settings(entries, symbols, order, categories, sources) -> dict:
    """Map each generated font's GLOBAL ALL_FONTS index -> the fonts.yaml render
    settings it was generated with.  `symbols[i]` is the GFXfont symbol for
    `entries[i]`; the global index is its position in `order` (the full ALL_FONTS
    priority list).  Consumed by the host edit dialog to prefill the controls.

    Also records `source_file` (the basename of the source font), so the host can
    auto-resolve the .ttf from its download cache (basename matches noto-fonts.yaml)
    instead of making the user re-pick it."""
    pos = {sym: i for i, sym in enumerate(order)}
    by_idx = {}
    for entry, sym in zip(entries, symbols):
        gi = pos.get(sym)
        if gi is None:
            continue
        e = resolve(entry, categories)
        rec = {k: e[k] for k in _SETTINGS_FIELDS if k in e}
        # Sequence-mode glyphs carry their composite (-C) flag and base codepoint
        # (-F) in extra_args; surface them explicitly so the host editor doesn't have
        # to infer them (the matra/combining-mark fonts use `-F0xE1xx -C`).
        xa = [str(a) for a in e.get("extra_args", [])]
        if "-C" in xa:
            rec["composite"] = True
        for a in xa:
            if a.startswith("-F") and len(a) > 2:
                try:
                    rec["seq_first"] = int(a[2:], 0)
                except ValueError:
                    pass
        src = e.get("source")
        if src in sources:
            rec["source_file"] = os.path.basename(sources[src])
        by_idx[str(gi)] = rec
    return {"by_global_index": by_idx}


def full_order(index: dict, symbols: list[str]) -> list[str]:
    """The full font priority order: prepended fonts, then the generated ones,
    then any pack-only extras (e.g. flags) appended at the end of the pack, then
    the resident `append_fonts`. ⚠️ Those go LAST so that adding one moves no pack
    font's position — the position is the gidx every bundle stores."""
    extras = [e["symbol"] for e in index.get("pack_extra_fonts", [])]
    return (list(index.get("prepend_fonts", [])) + list(symbols) + extras + list(index.get("append_fonts", [])))


def compose_index(index: dict, categories: dict, cat_blocks: dict, symbols: list[str], resident: set[str]) -> str:
    """gfx_used_fonts.h: the firmware compiles only RESIDENT_FONTS[] (the
    functional minimum). The remaining fonts live in the external-flash font
    pack and are appended at runtime by fontpack_assemble() into g_all_fonts[].
    The full order (for the build tooling) is written to all_fonts_order.json.
    """
    lines = ["#pragma once", ""]
    for cat, meta in categories.items():
        if cat_blocks.get(cat):  # only include non-empty categories
            lines.append(f'#include "generated/{meta["output"]}"')
    lines.append("")
    for inc in index.get("extra_includes", []):
        lines.append(f'#include "{inc}"')
    lines += [
        "", "// Functional-minimum fonts compiled into the firmware image. The rest live", "// in the external-flash font pack (base/fontpack.h) and are appended at", "// runtime into g_all_fonts[]. Unreferenced pack-font data is dropped by the",
        "// linker (--gc-sections), shrinking the image. See fonts/README.md.", "const GFXfont* const RESIDENT_FONTS [] = {"
    ]
    for sym in full_order(index, symbols):
        if sym in resident:
            lines.append(f"  &{sym},")
    lines += ["};", "", "#define RESIDENT_FONT_COUNT (sizeof(RESIDENT_FONTS) / sizeof(GFXfont*))", ""]
    return "\n".join(lines)


def main() -> None:
    here = Path(__file__).resolve().parent
    root = here.parent  # the keyboard directory

    ap = argparse.ArgumentParser(description="Generate PolyKybd pixel-font headers from fonts.yaml")
    ap.add_argument("--fontconvert", default=os.environ.get("FONTCONVERT", "fontconvert"))
    ap.add_argument("--config", default=str(here / "fonts.yaml"))
    ap.add_argument("--check", action="store_true", help="diff against committed headers, write nothing, fail on drift")
    ap.add_argument("--only", metavar="CATEGORY", help="regenerate only this category's header (skips the ALL_FONTS "
                    "index and the stale-header cleanup, so the other category "
                    "headers and their source fonts are left untouched)")
    ap.add_argument(
        "--emit-pack",
        metavar="PATH",
        default="",
        help="also write all pack fonts as ONE PlyF to PATH, for size "
        "checks and the offline validator. It is built for no flash slot "
        "(load_addr 0), so the keyboard rejects it; flash the per-slot "
        "bundles from --emit-bundles. The manifest is always (re)written "
        "next to the generated headers."
    )
    ap.add_argument("--content-version", type=int, default=0, help="content_version stamped into the emitted pack header")
    ap.add_argument("--emit-bundles", metavar="DIR", default="", help="also write each split-pack bundle PlyF as <id>.plyf into "
                    "DIR (the per-family release artifacts shipped to the host)")
    ap.add_argument("--bundle-version", metavar="ID=N", action="append", default=[], help="content_version for one bundle, e.g. --bundle-version emoji=3 "
                    "(repeatable; bundles default to 0)")
    ap.add_argument("--no-dedupe", action="store_true", help="keep byte-identical shadowed glyphs in the bundles (skip the "
                    "dead-weight prune of glyphs a higher-priority font overdraws)")
    ap.add_argument("-q", "--quiet", action="store_true")
    args = ap.parse_args()

    cfg = yaml.safe_load(Path(args.config).read_text())
    sources, categories = cfg["sources"], cfg["categories"]
    index, entries = cfg["index"], cfg["fonts"]
    if args.only:
        if args.only not in categories:
            sys.exit(f"--only: unknown category {args.only!r}")
        entries = [e for e in entries if e.get("category") == args.only]
        if not entries:
            sys.exit(f"--only: no font entries in category {args.only!r}")

    log(f"Generating {len(entries)} fonts via {args.fontconvert} ...", args.quiet)
    cat_blocks, symbols = render(args.fontconvert, entries, sources, categories, root, args.quiet)

    gen_dir = root / "fonts" / "generated"
    outputs: dict[Path, str] = {}
    for cat, meta in categories.items():
        if cat_blocks.get(cat):
            outputs[gen_dir / meta["output"]] = compose_category(cat_blocks[cat])
    pack_data = None
    bundles = None
    if not args.only:  # --only never rewrites the index
        # Resident set: prepend + index.resident_fonts + every resident category.
        resident = (set(index.get("prepend_fonts", [])) | set(index.get("append_fonts", [])) | set(index.get("resident_fonts", [])))
        for cat, meta in categories.items():
            if meta.get("resident") and cat_blocks.get(cat):
                resident |= set(fontpack.parse_gfx_header(compose_category(cat_blocks[cat])).keys())
        order = full_order(index, symbols)
        outputs[root / "fonts" / index["output"]] = \
            compose_index(index, categories, cat_blocks, symbols, resident)
        # Full priority order for the build tooling (firmware index has resident only).
        outputs[gen_dir / "all_fonts_order.json"] = \
            json.dumps({"order": order}, indent=2) + "\n"
        # Per-font render settings keyed by global index, for the host edit dialog.
        outputs[gen_dir / RENDER_SETTINGS] = \
            json.dumps(render_settings(entries, symbols, order, categories, sources),
                       indent=2) + "\n"
        # Derive the font-pack manifest from the freshly composed (in-memory)
        # headers so it stays consistent with them under --check.
        cat_texts = {c: compose_category(b) for c, b in cat_blocks.items() if b}
        # ⚠️ `dedupe` must match what the BUNDLE path below does, or the manifest
        # describes a pack nobody builds: it was emitted here unpruned while the
        # shipped bundles were pruned, so the committed total_size and the
        # regenerated one could never agree and --check drifted on this file
        # forever (documented as "already stale" rather than fixed).
        pack_data, manifest = fontpack.manifest_from_texts(order, cat_texts, cfg, root / "fonts", content_version=args.content_version, dedupe=not args.no_dedupe)
        outputs[gen_dir / PACK_MANIFEST] = fontpack.manifest_json(pack_data, manifest)

        # Split-pack bundles: one PlyF per family + their committed manifest + the
        # C flash-layout header shared with firmware/host. Built from the same
        # in-memory headers so --check catches drift; binaries emitted below.
        if "bundles" in cfg:
            parsed_all: dict = {}
            for txt in cat_texts.values():
                parsed_all.update(fontpack.parse_gfx_header(txt))
            parsed_all.update(fontpack.extra_pack_fonts(cfg, root / "fonts"))
            sym2cat = fontpack.symbol_categories_from_texts(cat_texts)
            # Empty glyphs a higher-priority font already draws identically — dead
            # weight in flash (they never render). Zero visual change; asserted.
            if not args.no_dedupe:
                saved = fontpack.prune_shadowed_glyphs(order, resident, parsed_all)
                if saved:
                    log(f"dedupe: emptied {sum(c for _, c, _ in saved)} shadowed glyphs, "
                        f"{sum(b for _, _, b in saved):,} B reclaimed across "
                        f"{len(saved)} pack fonts", args.quiet)
            bundle_vers = {}
            for spec in args.bundle_version:
                bid, _, num = spec.partition("=")
                if not num.isdigit():
                    sys.exit(f"--bundle-version: bad spec {spec!r} (want ID=N)")
                bundle_vers[bid] = int(num)
            emitted_bundles, layout = fontpack.build_bundles(order, resident, parsed_all, sym2cat, cfg, content_versions=bundle_vers)
            bundles = emitted_bundles
            outputs[gen_dir / BUNDLES_MANIFEST] = fontpack.bundles_manifest_json(bundles, layout)
            outputs[gen_dir / BUNDLE_LAYOUT_H] = fontpack.bundle_layout_header(bundles, layout)

    if args.check:
        drift = False
        for path, content in outputs.items():
            old = path.read_text() if path.exists() else None
            if old != content:
                drift = True
                print(f"DRIFT: {path.relative_to(root)}")
        # Flag any stale per-font headers left over from the old pipeline.  Skipped
        # under --only for the same reason the write path skips deleting them: that
        # run deliberately produces ONE category, so every other committed header is
        # absent from `outputs` and would be reported as stale -- which made
        # `--only <cat> --check` impossible to pass.
        if not args.only:
            for stale in sorted(gen_dir.glob("*.h")):
                if stale not in outputs:
                    drift = True
                    print(f"STALE: {stale.relative_to(root)} (not produced by config)")
        if drift:
            sys.exit("font headers are out of date; run fonts/generate_fonts.py")
        log("OK: generated headers match the committed ones.", args.quiet)
        return

    gen_dir.mkdir(parents=True, exist_ok=True)
    # remove leftover per-font headers from the old shell pipeline (full runs only;
    # --only regenerates a single header and must not touch the other categories)
    if not args.only:
        keep = {p.name for p in outputs if p.parent == gen_dir}
        for stale in gen_dir.glob("*.h"):
            if stale.name not in keep:
                stale.unlink()
    for path, content in outputs.items():
        path.write_text(content)
        log(f"wrote {path.relative_to(root)}", args.quiet)
    if args.emit_pack and pack_data is not None:
        Path(args.emit_pack).write_bytes(pack_data)
        log(f"wrote {args.emit_pack} ({len(pack_data):,} B font pack)", args.quiet)
    if args.emit_bundles and bundles is not None:
        out_dir = Path(args.emit_bundles)
        out_dir.mkdir(parents=True, exist_ok=True)
        for b in bundles:
            (out_dir / f"{b['id']}.plyf").write_bytes(b["data"])
            log(f"wrote {out_dir / (b['id'] + '.plyf')} "
                f"({len(b['data']):,} B / {b['slot']['size']:,} B slot, "
                f"{len(b['fonts'])} fonts)", args.quiet)
    log(f"Done: {len(symbols)} fonts in ALL_FONTS "
        f"(+{len(index.get('prepend_fonts', []))} prepended).", args.quiet)


if __name__ == "__main__":
    main()
