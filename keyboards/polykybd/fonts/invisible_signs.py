"""The signs of the characters that cannot be seen (ZWNJ, NBSP, ...), drawn pixel by pixel.

Each sign stands in a box of 21x21 pixels. Every second pixel of an edge is set; the size is
odd, so the four corners are set too. One line width per sign: 1 px, and 2 px for the digits
and MVS. The decisions are in polykybd-claude/docs/glyph-decisions.md, "Characters that
cannot be seen, and the space bar".

generate_fonts.py writes the glyphs (`synth: invisible` in fonts.yaml).
"""
SIZE = 21

SIGNS = {
    0x180B: ("FVS1", "...##...|..###...|.####...|##.##...|" + "...##...|" * 7 + "########|########"),
    0x180C: ("FVS2", "..#####..|.#######.|##.....##|##.....##|.......##|......##.|.....##..|....##...|...##....|..##.....|.##......|#########|#########"),
    0x180D: ("FVS3", "..#####..|.#######.|##.....##|.......##|.......##|..######.|..######.|.......##|.......##|.......##|##.....##|.#######.|..#####.."),
    # The hook of the box in Noto Sans Mongolian
    0x180E: ("MVS", "#####...|#######.|.....##.|......##|......##|......##|.....##.|.....##.|....##..|...##...|..##....|..##....|.##.....|.##.....|..##...."),
    # Two arrows press a line to no width
    0x200B: ("ZWSP", ".......#.......|" * 4 + "..#....#....#..|...#...#...#...|#####..#..#####|...#...#...#...|..#....#....#.." + "|.......#......." * 4),
    # A space (the sign U+2423), pressed narrow by two arrows
    0x2009: ("THSP", "......#...#......|..#...#...#...#..|...#..#...#..#...|#####.#...#.#####|...#..#...#..#...|..#...#...#...#..|......#...#......|......#####......"),
    # Chooses the form of a letter, as FVS1
    0xFE00: ("VS1", "...##...|..###...|.####...|##.##...|" + "...##...|" * 7 + "########|########"),
    # IEC 60417, 6077-1 and 6077-2
    0x200C: ("ZWNJ", "#######|..###.." + "|...#..." * 11),
    0x200D: ("ZWJ", "#..#..#|##.#.##|.#####." + "|...#..." * 7 + "|.#####.|##.#.##|#..#..#"),
    # A flag on a pole that points in the direction of the text
    0x200E: ("LRM", "#......|###....|#####..|#######|#####..|###...." + "|#......" * 7),
    0x200F: ("RLM", "......#|....###|..#####|#######|..#####|....###" + "|......#" * 7),
    # NBSP, pressed narrow by two arrows
    0x202F: ("NNBSP", ".....##...##.....|......#...#......|..#...#...#...#..|...#..#...#..#...|#####.#...#.#####|...#..#...#..#...|..#...#...#...#..|......#...#......|......#####......"),
    # ISO/IEC 9995-7. U+237D is the sign for U+00A0
    0x237D: ("NBSP", "###.........###" + "|..#.........#.." * 5 + "|..###########.."),
}


def pixels(cp):
    """The set pixels (x, y) of a sign with its box."""
    rows = SIGNS[cp][1].split("|")
    height, width = len(rows), len(rows[0])
    assert all(len(r) == width for r in rows) and max(width, height) <= SIZE - 4, SIGNS[cp][0]
    x0, y0 = (SIZE - width) // 2, (SIZE - height) // 2
    ink = {(x0 + x, y0 + y) for y, r in enumerate(rows) for x, c in enumerate(r) if c == "#"}
    for i in range(0, SIZE, 2):
        ink |= {(i, 0), (i, SIZE - 1), (0, i), (SIZE - 1, i)}
    return ink
