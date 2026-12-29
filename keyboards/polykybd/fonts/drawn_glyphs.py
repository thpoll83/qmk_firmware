"""Glyphs of a rendered font that are drawn pixel by pixel instead.

At a small size fontconvert can round the strokes of one glyph to different widths: the T of ™
had 1 px and the M 2 px. A drawing here has one stroke width in whole pixels and the width and
height of the rendered glyph, so only the bitmap bytes and the position change.

generate_fonts.py puts them into the output of fontconvert (patch()).
"""
import re

# code point: (drawing, pixels to move right, pixels to move down)
GLYPHS = {
    # ™. As AltGr hint it stood directly beside the @ or % of the Shift legend, with 2 px free on
    # its right.
    0x2122: ("########..##.....##|########..###...###|...##.....####.####|...##.....##.###.##|...##.....##..#..##" + "|...##.....##.....##" * 4, 2, 1),
}


def column_bytes(art):
    """The bytes of a drawing: column by column, 8 pixels per byte, the lowest bit on top."""
    rows = art.split("|")
    if len({len(r) for r in rows}) != 1:
        raise ValueError("the rows have different lengths")
    return [sum(1 << k for k, r in enumerate(rows[top:top + 8]) if r[x] == "#") for x in range(len(rows[0])) for top in range(0, len(rows), 8)]


def patch(text, first, last):
    """The header text of a font with the code points first to last, its glyphs of GLYPHS drawn."""
    for cp, (art, right, down) in GLYPHS.items():
        glyph = re.search(rf"^\s*\{{\s*(\d+),\s*(\d+),\s*(\d+),\s*-?\d+,(\s*-?\d+),(\s*-?\d+) \}}.*?// 0x{cp:X} ", text, re.M)
        if not first <= cp <= last or not glyph:
            continue
        offset, width, height = map(int, glyph.groups()[:3])
        rows = art.split("|")
        if (len(rows[0]), len(rows)) != (width, height):
            raise ValueError(f"U+{cp:04X} is rendered at {width}x{height}, the drawing has {len(rows[0])}x{len(rows)}")
        for n, move in ((5, down), (4, right)):         # from the back, so the first position stays valid
            field = glyph.group(n)
            text = text[:glyph.start(n)] + f"{int(field) + move:{len(field)}d}" + text[glyph.end(n):]
        start = text.index("Bitmaps[]")
        body = text[start:text.index("};", start)]
        spots = [m.span() for m in re.finditer(r"0x[0-9A-Fa-f]{2}\b", re.sub(r"/\*.*?\*/", lambda m: " " * len(m.group()), body, flags=re.S))]
        for (a, b), value in zip(spots[offset:], column_bytes(art)):
            body = body[:a] + f"0x{value:02X}" + body[b:]
        text = text[:start] + body + text[start + len(body):]
    return text
