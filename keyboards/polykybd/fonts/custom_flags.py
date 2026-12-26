#!/usr/bin/env python3
"""Flags that have no emoji, drawn in code and appended to fonts/flag_fonts.h.

The emoji flags come from NotoColorEmoji regional-indicator pairs (one per
country, gen-lang-fonts.sh). A language whose flag is not a country's flag is
listed in CUSTOM_FLAG in gen-lang-fonts.sh and drawn here. Each flag is drawn
pixel by pixel into the box the emoji flags fill, so it sits on the keycap the
same way: a 57x54 glyph, flag in x 2..54 and y 7..46, white (lit) field with a
1 px lit edge.

    custom_flags.py replace FLAG_FONTS_H INDEX:ID [...]  draw ID over glyph INDEX
    custom_flags.py append FLAG_FONTS_H ID [ID ...]   append the glyphs in order
    custom_flags.py png ID FLAG_FONTS_H OUT.png [SCALE]  render one flag for review
"""
import math
import re
import sys

W, H = 57, 54                       # the emoji flag glyph size
X0, Y0, X1, Y1 = 2, 7, 54, 46       # the box the emoji flags fill
X_ADVANCE, X_OFFSET, Y_OFFSET = 57, 0, -42
MENORAH = (4, 20, 14)              # yi: branch spacing, top row, stem length


def _blank():
    return [[0] * W for _ in range(H)]


def _wave(px, x, y0=8, y1=20):
    """The middle row of the top stripe (the dark run) in column x."""
    dark = [y for y in range(y0, y1) if not px[y][x]]
    return sum(dark) / len(dark) if dark else None


def _yiddish(base, header=None):
    """The Israeli flag (the waving emoji glyph) with the star replaced by a
    seven-branch menorah. Each menorah column moves up or down with the cloth."""
    px = [row[:] for row in base]
    cx = 28
    ref = _wave(px, cx)
    off = {}
    for x in range(W):
        w = _wave(px, x)
        off[x] = 0 if w is None or ref is None else round(w - ref)
    # 1) remove the star: field texture from 17 columns to the left, same wave
    for x in range(19, 39):
        for y in range(19, 37):
            sx = x - 17
            sy = y + off[sx] - off[x]
            if Y0 <= sy <= Y1:
                px[y][x] = base[sy][sx]
    # 2) the menorah, drawn into a mask first
    mask = set()
    step, top, height = MENORAH   # branch spacing, top row, stem length

    def v(x, y0, y1):
        mask.update((x, y) for y in range(y0, y1 + 1))

    def h(x0, x1, y):
        mask.update((x, y) for x in range(x0, x1 + 1))

    arm_y = top + step
    for d in (3 * step, 2 * step, step):
        ry = d * 0.55
        for i in range(181):
            a = math.radians(i)
            mask.add((round(cx + d * math.cos(a)), round(arm_y + ry * math.sin(a))))
        v(cx - d, top + 1, arm_y)
        v(cx + d, top + 1, arm_y)
    cup = 1 if step >= 4 else 0       # 3 px cups only where they do not touch
    for d in (3 * step, 2 * step, step, 0):
        for s in ((-1, 1) if d else (1,)):
            h(cx + s * d - cup, cx + s * d + cup, top)
    v(cx, top, top + height)
    h(cx - 2, cx + 2, top + height)
    h(cx - 4, cx + 4, top + height + 1)
    # 3) a 1 px lit margin around the menorah, then the menorah itself, both
    #    moved with the wave
    for (x, y) in mask:
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                xx = x + dx
                yy = y + dy + off[xx]
                if (xx, y + dy) not in mask and Y0 <= yy <= Y1:
                    px[yy][xx] = 1
    for (x, y) in mask:
        px[y + off[x]][x] = 0
    return px


# The Tifinagh letter yaz (U+2D63), 16x17, traced from Noto Sans Tifinagh at
# 24 px and made symmetric. Drawn dark with a lit margin, like the menorah.
YAZ = """
##.....##.....##
##.....##.....##
.##....##....##.
.###...##...###.
..###..##..###..
...##########...
.....######.....
.......##.......
.......##.......
.......##.......
.....######.....
...##########...
..###..##..###..
.###...##...###.
.##....##....##.
##.....##.....##
##.....##.....##
""".split()


def _cloth(px, x):
    """The top and bottom outline rows of the waving cloth in column x, or None
    for a column outside it or on its left or right edge."""
    lit = [y for y in range(H) if px[y][x]]
    if not lit or not (Y0 - 3 <= lit[0] <= Y0 + 6) or lit[-1] - lit[0] < 30:
        return None
    if all(px[y][x] for y in range(lit[0], lit[-1] + 1)):
        return None                               # the left or right edge
    return lit[0], lit[-1]


def _amazigh(base, header):
    """The Amazigh flag: blue, green and yellow stripes with the yaz ⵣ.

    The 1-bit emoji flags keep each colour as its own dither pattern, and all of
    them wave the same way. So each stripe is copied from a flag that has that
    colour in a stripe: blue from the top of Estonia (the base), green from the
    middle of Lithuania, yellow from the top of Lithuania."""
    lt = flag_bits(header, country_index(header, "LT"))
    px = [row[:] for row in base]
    cx = 28
    ref = _cloth(base, cx)
    off = {}
    for x in range(W):
        c = _cloth(base, x)
        if c is None:
            continue
        top, bot = c
        off[x] = top - ref[0]
        third = (bot - top - 1) / 3
        for y in range(top + 1, bot):
            k = int((y - top - 1) // third)
            if k == 1:
                px[y][x] = lt[y][x]                           # green
            elif k >= 2:
                px[y][x] = lt[y - round(2 * third)][x]        # yellow
    # the yaz, centred on the middle stripe and moved with the cloth
    yh, yw = len(YAZ), len(YAZ[0])
    x0, y0 = cx - yw // 2, (ref[0] + ref[1]) // 2 - yh // 2 + 1
    mask = {(x0 + i, y0 + j) for j, row in enumerate(YAZ) for i, c in enumerate(row) if c == "#"}
    for (x, y) in mask:
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                xx = x + dx
                if (xx, y + dy) not in mask:
                    px[y + dy + off.get(xx, 0)][xx] = 1
    for (x, y) in mask:
        px[y + off.get(x, 0)][x] = 0
    return px


def _sign(art):
    """A white sign on a black flag. The sign is solid: no dither dots break its thin
    lines, and each column moves up or down with the cloth as a whole."""
    rows = art.strip("\n").split("\n")

    def draw(base, header):
        px = [row[:] for row in base]
        cols = [x for x in range(W) if _cloth(base, x)]
        for x in cols:
            top, bot = _cloth(base, x)
            for y in range(top + 1, bot):
                px[y][x] = 0
        x0 = min(cols) + (len(cols) - len(rows[0])) // 2
        for c in range(len(rows[0])):
            top, bot = _cloth(base, x0 + c)
            y0 = top + 1 + (bot - top - 1 - len(rows)) // 2
            for r, row in enumerate(rows):
                if row[c] == "#":
                    px[y0 + r][x0 + c] = 1
        return px
    return draw


def flag_bits(header, index):
    """Glyph `index` of a flag_fonts.h text as rows of 0/1."""
    bm = header[header.index("Bitmaps[]"):]
    bm = bm[bm.index("{") + 1:bm.index("};")]
    data = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", bm)]
    glyphs = re.findall(r"\{\s*(\d+),\s*(\d+),\s*(\d+),", header[header.index("Glyphs[]"):])
    off, w, h = map(int, glyphs[index])
    cb = (h + 7) // 8
    return [[(data[off + x * cb + y // 8] >> (y % 8)) & 1 for x in range(w)] for y in range(h)]


def country_index(header, cc):
    """The glyph index of a country's emoji flag in a flag_fonts.h text."""
    pair = " ".join(f"{0x1F1E6 + ord(c) - 65:X}" for c in cc)
    seq = header.split(" -S ", 1)[1].split("\n", 1)[0].split(", ")
    return [s.strip() for s in seq].index(pair)


# id -> (country whose emoji flag it starts from, drawing function). The regional
# flags of lang/regional_flags.yaml and the cuneiform signs are added from
# regional_flags.py below.
FLAGS = {"yi": ("IL", _yiddish), "amazigh": ("EE", _amazigh)}


def column_bytes(px):
    """Column-native OLED page order, as fontconvert writes it: for each column,
    ceil(H/8) bytes, bit b of page p = row p*8+b."""
    out = []
    for x in range(W):
        for page in range((H + 7) // 8):
            byte = 0
            for b in range(8):
                y = page * 8 + b
                if y < H and px[y][x]:
                    byte |= 1 << b
            out.append(byte)
    return out


def append(path, ids):
    src = open(path, encoding="utf-8").read()
    m = re.search(r"(Bitmaps\[\]\s*PROGMEM\s*=\s*\{)(.*?)(\s*\};)", src, re.S)
    body = m.group(2)
    size = len(re.findall(r"0x[0-9A-Fa-f]{2}", body))
    n = len(re.findall(r"//\s*seq\[\d+\]", src))
    new_bytes, new_glyphs = [], []
    for i, fid in enumerate(ids):
        cc, draw = FLAGS[fid]
        data = column_bytes(draw(flag_bits(src, country_index(src, cc)), src))
        new_glyphs.append(f"  {{ {size + len(new_bytes):5d}, {W:3d}, {H:3d}, {X_ADVANCE:3d}, "
                          f"{X_OFFSET:4d}, {Y_OFFSET:4d} }},   // custom[{n + i}] {fid}")
        new_bytes += data
    hexes = [f"0x{b:02X}" for b in new_bytes]
    lines = [", ".join(hexes[k:k + 12]) for k in range(0, len(hexes), 12)]
    bm_add = ",\n  /* custom flags (fonts/custom_flags.py): " + " ".join(ids) + " */\n  " + \
        ",\n  ".join(lines)
    src = src[:m.end(2)] + bm_add + src[m.end(2):]
    # the last glyph line ends with "} };"; turn it into "}," and close after ours
    gm = re.search(r"(\{[^{}]*\})\s*\}\s*;(\s*//[^\n]*seq\[\d+\][^\n]*)\n", src)
    src = (src[:gm.start()] + gm.group(1) + ",   " + gm.group(2).lstrip() + "\n" +
           "\n".join(new_glyphs[:-1] + [new_glyphs[-1].replace("},   //", "} }; //")]) +
           "\n" + src[gm.end():])
    lm = re.search(r"0x([0-9A-Fa-f]+), // last", src)
    last = int(lm.group(1), 16) + len(ids)
    src = src[:lm.start()] + f"0x{last:X}, // last" + src[lm.end():]
    am = re.search(r"// Approx\. (\d+) bytes", src)
    if am:
        total = int(am.group(1)) + len(new_bytes) + 7 * len(ids)
        src = src[:am.start()] + f"// Approx. {total} bytes" + src[am.end():]
    open(path, "w", encoding="utf-8").write(src)


def replace(path, pairs):
    """Draw each ID over glyph INDEX. gen-lang-fonts.sh renders the ID's base country
    flag (FLAGS) at that index, so the glyph has the drawn flag's size and the bitmap
    offsets of every other glyph stay as they are."""
    src = open(path, encoding="utf-8").read()
    m = re.search(r"(Bitmaps\[\]\s*PROGMEM\s*=\s*\{)(.*?)(\s*\};)", src, re.S)
    tokens = list(re.finditer(r"0x[0-9A-Fa-f]{2}", m.group(2)))
    glyphs = re.findall(r"\{\s*(\d+),\s*(\d+),\s*(\d+),", src[src.index("Glyphs[]"):])
    body = list(m.group(2))
    for pair in pairs:
        index, fid = pair.split(":", 1)
        index = int(index)
        off, w, h = map(int, glyphs[index])
        if (w, h) != (W, H):
            sys.exit(f"glyph {index} is {w}x{h}, a drawn flag is {W}x{H}")
        _cc, draw = FLAGS[fid]
        data = column_bytes(draw(flag_bits(src, index), src))
        for k, byte in enumerate(data):
            t = tokens[off + k]
            body[t.start():t.end()] = list(f"0x{byte:02X}")
    src = src[:m.start(2)] + "".join(body) + src[m.end(2):]
    open(path, "w", encoding="utf-8").write(src)


def png(fid, header_path, out, scale=6):
    from PIL import Image
    src = open(header_path, encoding="utf-8").read()
    cc, draw = FLAGS[fid]
    px = draw(flag_bits(src, country_index(src, cc)), src)
    im = Image.new("L", (W, H))
    im.putdata([255 if px[y][x] else 0 for y in range(H) for x in range(W)])
    im.resize((W * scale, H * scale), Image.NEAREST).save(out)


def _add_regional():
    sys.path.insert(0, __file__.rsplit("/", 1)[0] if "/" in __file__ else ".")
    import regional_flags
    for fid in regional_flags.D:
        FLAGS[fid] = ("EE", regional_flags.drawer(fid))
    for fid, art in regional_flags.SIGNS.items():
        FLAGS[fid] = ("EE", _sign(art))


_add_regional()


if __name__ == "__main__":
    if len(sys.argv) >= 4 and sys.argv[1] == "replace":
        replace(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) >= 4 and sys.argv[1] == "append":
        append(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) >= 5 and sys.argv[1] == "png":
        png(sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]) if len(sys.argv) > 5 else 6)
    else:
        sys.exit(__doc__)
