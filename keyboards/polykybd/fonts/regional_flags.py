#!/usr/bin/env python3
"""Regional flags, drawn pixel by pixel on the cloth of a waving emoji flag glyph.

lang/regional_flags.yaml lists which language shows which of these flags and where
the host may show it. custom_flags.py draws each id here like the Yiddish and
Amazigh flags: gen-lang-fonts.sh renders the Estonian emoji flag at the glyph's
place, and draw() paints the design over it.

A design is a function (i, j) -> colour letter in flat cloth coordinates (i 0..FW-1,
j 0..FH-1). paint() maps every cloth pixel of the Estonian glyph to (i, j), so the
design waves with the cloth. The 1-bit emoji flags draw each colour as its own
dither pattern, so each colour's pixels are copied from a band of an emoji flag that
has that colour (COL): the dither and the wave match the shipped flags. Emblems are
pixel art drawn at the target size (mask()), never a scaled-down picture.

    regional_flags.py png ID FLAG_FONTS_H OUT.png [SCALE]   render one flag for review
"""
import math
import sys



class _CustomFlags:
    """custom_flags.py, imported on first use: it imports this module to fill FLAGS."""

    def __getattr__(self, name):
        import custom_flags
        return getattr(custom_flags, name)


cf = _CustomFlags()

# colour -> (emoji flag, 'h' horizontal or 'v' vertical bands, band index, bands)
COL = {'B': ('FR', 'v', 0, 3), 'W': ('FR', 'v', 1, 3), 'R': ('FR', 'v', 2, 3),
       'K': ('DE', 'h', 0, 3), 'Y': ('DE', 'h', 2, 3), 'G': ('IT', 'v', 0, 3),
       'L': ('AR', 'h', 0, 3), 'O': ('IN', 'h', 0, 3), 'D': ('PL', 'h', 1, 2)}
FW, FH = 51, 34          # the flat design grid; checked against the cloth in paint()


class _Refs:
    """The reference emoji flags of one flag_fonts.h text."""

    def __init__(self, header, base):
        self.header, self.base, self.cache = header, base, {}

    def __call__(self, cc):
        if cc not in self.cache:
            self.cache[cc] = cf.flag_bits(self.header, cf.country_index(self.header, cc))
        return self.cache[cc]


def _cols(px):
    return [x for x in range(cf.W) if cf._cloth(px, x)]


def _sample(refs, c, x, y):
    cc, o, k, n = COL[c]
    src = refs(cc)
    if o == 'h':
        cl = cf._cloth(src, x) or cf._cloth(src, min(_cols(src), key=lambda q: abs(q - x)))
        top, bot = cl
        h = bot - top - 1
        lo = top + 1 + math.ceil(k * h / n) + 1
        hi = top + 1 + (k + 1) * h // n - 2
        return src[lo + (y % max(1, hi - lo + 1))][x]
    cs = _cols(src)
    xa, xb = min(cs), max(cs)
    w = xb - xa + 1
    lo = xa + math.ceil(k * w / n) + 1
    hi = xa + (k + 1) * w // n - 2
    xs = lo + (x % max(1, hi - lo + 1))
    tb, ts = cf._cloth(refs.base, x), cf._cloth(src, xs)
    ys = min(max(y - tb[0] + ts[0], ts[0] + 2), ts[1] - 2)
    return src[ys][xs]


def paint(design, base, header):
    """The design painted over the cloth of `base` (the Estonian emoji glyph)."""
    refs = _Refs(header, base)
    cols = _cols(base)
    xa = min(cols)
    if max(cols) - xa + 1 != FW:
        sys.exit(f"regional_flags.py: the base cloth is {max(cols) - xa + 1} px wide, the designs {FW}")
    px = [row[:] for row in base]
    for x in cols:
        top, bot = cf._cloth(base, x)
        h = bot - top - 1
        for y in range(top + 1, bot):
            j = round((y - top - 1) * (FH - 1) / max(1, h - 1))
            px[y][x] = _sample(refs, design(x - xa, j), x, y)
    return px

def mask(art, ci, cj, ink, halo='auto', scale=2):
    """A pixel-art emblem centred on (ci, cj): '#' = ink, '+' = halo colour.
    halo='auto' puts a 1 px outline of the contrasting colour around the ink."""
    rows = art.strip('\n').split('\n')
    rows = [''.join(c * scale for c in r) for r in rows for _ in range(scale)]
    h, w = len(rows), max(len(r) for r in rows)
    i0, j0 = ci - w // 2, cj - h // 2
    def at(r, c):
        return 0 <= r < h and 0 <= c < len(rows[r]) and rows[r][c]
    auto = 'W' if ink in 'KBRGD' else 'K'
    def f(i, j):
        r, c = j - j0, i - i0
        ch = at(r, c)
        if ch == '#': return ink
        if ch == '+': return halo if halo != 'auto' else auto
        if halo == 'auto' and any(at(r + dr, c + dc) == '#' for dr in (-1, 0, 1) for dc in (-1, 0, 1)):
            return auto
        return None
    return f

def over(base, *layers):
    def d(i, j):
        for l in reversed(layers):
            v = l(i, j)
            if v: return v
        return base(i, j)
    return d

def hstripes(*cs):
    return lambda i, j: cs[min(len(cs) - 1, j * len(cs) // FH)]

def field(c): return lambda i, j: c

# Emblems: pixel art at the target size, '#' ink and '+' outline.
DRAGON = """
......##.......
.....####...#..
..#.######.##..
.####.#########
##############.
.#############.
..###########..
..##.##.#.##...
..#..#..#..#...
"""
HEAD = """
...+++++...
..+#####+..
.+#######+.
+++++++++++
+#########+
+##.###.##+
+#########+
+####.####+
.+#######+.
..+#####+..
...++#++...
"""
EAGLE = """
#.....###.....#
##...#####...##
###..#####..###
#####.###.#####
.#############.
..###########..
....#######....
.....#####.....
....##.#.##....
...##.....##...
"""
TRISK = """
......###......
.....#####.....
......###......
.......#.......
..##..###..##..
.###.#####.###.
###..#####..###
##....###....##
#.............#
"""
ROOSTER = """
....##.........
...###.........
..#####........
.######...###..
..####...####..
...####.#####..
...##########..
....########...
.....######....
......#..#.....
......#..#.....
.....##..##....
"""
GRIFFIN = """
...##.........
..####....##..
.#####...###..
..####..####..
...##########.
...#########..
..#########...
..##.######...
.##...##..##..
.#....#....#..
"""
TAMGA = """
#.....#
##...##
.#...#.
.#####.
...#...
...#...
.#####.
"""
INUKSUK = """
...###...
...###...
#########
...###...
..#####..
..##.##..
..##.##..
"""
STAR = """
..#..
#####
.###.
#.#.#
"""
KORU = """
..#####...
.#.....#..
#..###..#.
#.#...#.#.
#.#.#.#.#.
#.#..#..#.
#..#...#..
.#..###...
..#.......
...####...
"""
FLECHE = """
...#...
..###..
...#...
..###..
.#####.
...#...
..###..
.#####.
...#...
"""

def disc(ci, cj, r, c, ring=None):
    def f(i, j):
        d = math.hypot(i - ci, (j - cj) * 1.0)
        if d <= r: return c
        if ring and d <= r + 1.2: return ring
        return None
    return f

D = {}
D['senyera'] = lambda i, j: 'YD'[(j * 9 // FH) % 2]
D['ikurrina'] = over(field('D'),
    lambda i, j: 'G' if min(abs(j - i * FH / FW), abs(j - (FH - 1 - i * FH / FW))) <= 2 else None,
    lambda i, j: 'W' if abs(i - FW // 2) <= 2 or abs(j - FH // 2) <= 2 else None)
D['galicia'] = lambda i, j: 'B' if abs(j - i * FH / FW) <= 4 else 'W'
D['asturias'] = over(field('B'),
    lambda i, j: 'Y' if (FW//2-3 <= i <= FW//2+3 and 3 <= j <= 31) or (8 <= j <= 13 and 14 <= i <= 36) else None)
D['wales'] = over(hstripes('W', 'G'), mask(DRAGON, FW // 2, FH // 2, 'D', 'auto'))
D['scotland'] = over(field('B'),
    lambda i, j: 'W' if min(abs(j - i * FH / FW), abs(j - (FH - 1 - i * FH / FW))) <= 2 else None)
D['st-piran'] = lambda i, j: 'W' if abs(i - 20) <= 3 or abs(j - FH // 2) <= 3 else 'K'
def gwenn(i, j):
    s = j * 9 // FH
    if i < 21 and j < 16:
        return 'K' if (i % 7 == 3 and j % 6 in (2, 3)) or (i % 7 in (2, 4) and j % 6 == 3) else 'W'
    return 'K' if s % 2 == 0 else 'W'
D['gwenn-ha-du'] = gwenn
def occitan(i, j):
    ci, cj = FW // 2, FH // 2
    di, dj = abs(i - ci), abs(j - cj)
    if di <= 2 and dj <= 12 or dj <= 2 and di <= 12: return 'Y'
    for (a, b) in ((0, 14), (14, 0)):
        for t in (-3, 0, 3):
            if (a and abs(di - a) <= 1 and abs(j - cj - t) <= 1) or (b and abs(dj - b) <= 1 and abs(i - ci - t) <= 1):
                return 'Y'
    return 'D'
D['occitan'] = occitan
D['corsica'] = over(field('W'), mask(HEAD, FW // 2, FH // 2, 'K', 'W'))
D['friuli'] = over(field('B'), mask(EAGLE, FW // 2, FH // 2, 'Y'))
D['trinacria'] = over(lambda i, j: 'R' if i / FW + j / FH < 1 else 'Y', mask(TRISK, FW // 2, FH // 2, 'K'))
def sardinia(i, j):
    ci, cj = FW // 2, FH // 2
    if abs(i - ci) <= 2 or abs(j - cj) <= 2: return 'R'
    for qi in (ci // 2, ci + ci // 2 + 1):
        for qj in (cj // 2, cj + cj // 2 + 1):
            if abs(i - qi) <= 3 and abs(j - qj) <= 4: return 'W' if abs(j - qj + 1) == 0 and abs(i - qi) <= 3 else 'K'
    return 'W'
D['sardinia'] = sardinia
def friesland(i, j):
    t = (j - i * FH / FW * 0.5) / FH * 7 + 3
    s = int(math.floor(t)) % 2
    if s == 1 and (i % 10 in (4, 5, 6)) and (int(t * 4) % 4 == 2): return 'R'
    return 'B' if s == 0 else 'W'
D['friesland'] = friesland
D['wallonia'] = over(field('Y'), mask(ROOSTER, FW // 2, FH // 2, 'D'))
def graubunden(i, j):
    t = FW // 3
    if i < t: return 'K' if i < t // 2 else 'W'
    if i < 2 * t:
        return 'K' if abs(i - (t + t // 2)) <= 4 and 9 <= j <= 25 and (j < 15 or abs(i - (t + t // 2)) <= 2) else 'W'
    q = (i - 2 * t >= (FW - 2 * t) // 2) ^ (j >= FH // 2)
    if abs(i - (2 * t + (FW - 2 * t) // 2)) <= 1 or abs(j - FH // 2) <= 1: return 'Y'
    return 'B' if q else 'Y'
D['graubunden'] = graubunden
D['sorbian'] = hstripes('B', 'R', 'W')
D['kashubian'] = over(field('Y'), mask(GRIFFIN, FW // 2, FH // 2, 'K'))
D['silesian'] = hstripes('Y', 'B')
D['tatarstan'] = lambda i, j: 'G' if j < 15 else ('W' if j < 19 else 'R')
D['bashkortostan'] = over(hstripes('B', 'W', 'G'), disc(FW // 2, FH // 2, 5, 'Y', 'K'))
D['chuvashia'] = over(lambda i, j: 'Y' if j < 28 else 'B',
    mask("""
.#.......#.
.#...#...#.
.##.###.##.
..#######..
...#####...
....###....
#.#######.#
###########
""", FW // 2, 13, 'D'))
def sami(i, j):
    ci, cj = 21, FH // 2
    d = math.hypot(i - ci, j - cj)
    if 10 <= d <= 11.5: return 'K'
    if 9 <= d < 10 or 11.5 < d <= 12.5: return 'W'
    if 19 <= i <= 21: return 'G'
    if 22 <= i <= 24: return 'Y'
    return 'R' if i < 19 else 'B'
D['sami'] = sami
def hawaii(i, j):
    if i < 22 and j < 17:
        if abs(i - 11) <= 1 or abs(j - 8) <= 1: return 'R'
        if abs(i - 11) <= 3 or abs(j - 8) <= 3: return 'W'
        if min(abs(j - i * 17 / 22), abs(j - (16 - i * 17 / 22))) <= 1.5: return 'W'
        return 'B'
    return 'WRB'[(j * 8 // FH) % 3]
D['hawaii'] = hawaii
def navajo(i, j):
    if 12 <= i <= 38 and 8 <= j <= 26:
        if i in (12, 38) or j in (8, 26): return 'K'
        d = math.hypot(i - 25, (j - 26) * 1.3)
        if 9 <= d <= 11: return 'D'
        return 'W'
    return 'Y'
D['navajo'] = navajo
D['nunavut'] = over(lambda i, j: 'Y' if i < FW // 2 else 'W',
    mask(INUKSUK, FW // 2, FH // 2 + 2, 'D'), mask(STAR, 41, 6, 'B', scale=1))
WIPH = 'ROYWGBK'
D['wiphala'] = lambda i, j: WIPH[((i * 7 // FW) - (j * 7 // FH)) % 7]
D['tino-rangatiratanga'] = over(lambda i, j: 'K' if j < 15 else ('W' if j < 19 else 'R'),
    mask(KORU, 13, FH // 2, 'W', 'K'))
def kurd(i, j):
    d = math.hypot(i - FW // 2, j - FH // 2)
    if d <= 4: return 'Y'
    if d <= 5.2: return 'K'
    a = (math.degrees(math.atan2(j - FH // 2, i - FW // 2)) + 360) % 360
    if 5.2 < d <= 9 and int(a / 17) % 2 == 0: return 'K'
    return None
D['kurdistan'] = over(hstripes('R', 'W', 'G'), kurd)
D['crimean-tatar'] = over(field('B'), mask(TAMGA, 11, 10, 'W'))
D['north-ossetia'] = hstripes('W', 'R', 'Y')
D['komi'] = hstripes('B', 'G', 'W')
# The emblems of the next five are red or have blue gaps. On the keyboard they are solid black:
# the dots of the red and blue patterns would break up lines this thin.
MARI_BAND = """
...######...
..##....##..
.##..##..##.
##..####..##
.##..##..##.
..##....##..
...######...
.....##.....
"""
BEAR = """
...##...##....
...########...
..##.####.##..
..##########..
..###....###..
...########...
.############.
####.####.####
###..####..###
.....####.....
....######....
...###..###...
..####..####..
..............
##############
##############
.############.
...########...
.....####.....
"""
LOTUS = """
.......#.......
......###......
.#....###....#.
.##...###...##.
.###.#####.###.
..##.#####.##..
#.###.###.###.#
##.##.###.##.##
###.##.#.##.###
.###.#.#.#.###.
..####...####..
....#######....
"""
SOLAR_CROSS = """
....#....#....
....##..##....
....######....
.....####.....
###..####..###
.############.
..##########..
..##########..
.############.
###..####..###
.....####.....
....######....
....##..##....
....#....#....
"""
SOLAR_SIGN = """
.....#####.........
....##...##........
....#.....#........
....##.............
.....##............
......##...........
......#####........
.....#######.......
....###...###...##.
....##.....#######.
....##.....##..####
....###...###....##
.....#######.....##
....#######.....##.
...##...........#..
..##...............
..##....#..........
...##..##..........
....####...........
"""
# The star and the crescent of the Mi'kmaq Grand Council flag, between the arms of its cross
FIVE_STAR = """
.....###.....
.....###.....
....#####....
#############
.###########.
..#########..
...#######...
...#######...
..#########..
..####.####..
.###.....###.
.##.......##.
"""
CRESCENT = """
.....#####.
...#####...
..####.....
.####......
.####......
.####......
.####......
.####......
.####......
..####.....
...#####...
.....#####.
"""


def emblem(ink):
    """{id: design} of the five, with the emblem in `ink`, or in its own colours (None)."""
    red, blue = ink or 'D', ink or 'B'
    band = [r.ljust(12, '.') for r in MARI_BAND.strip('\n').split('\n')]
    return {
        'mari-el': over(field('W'), lambda i, j: red if 1 <= i <= 12 and band[j % 8][i - 1] == '#' else None,
                        mask(BEAR, 32, FH // 2, red, '', scale=1)),
        'kalmykia': over(field('Y'), disc(FW // 2, FH // 2, 12, blue), mask(LOTUS, FW // 2, FH // 2, 'W', '', scale=1)),
        'udmurtia': over(lambda i, j: 'KWD'[i * 3 // FW], mask(SOLAR_CROSS, FW // 2 + 1, FH // 2, red, '', scale=1)),
        'ingushetia': over(lambda i, j: 'G' if j < FH // 6 or j >= FH - FH // 6 else 'W',
                           mask(SOLAR_SIGN, FW // 2, FH // 2, red, '', scale=1)),
        # The cross is wide enough for the dots of the red pattern
        'mikmaq': over(field('W'), lambda i, j: 'D' if 16 <= i <= 22 or 14 <= j <= 20 else None,
                       mask(FIVE_STAR, 7, 7, red, '', scale=1), mask(CRESCENT, 7, 27, red, '', scale=1)),
    }
D |= emblem('K')

# The flags of language set 14. Gagauzia (law of 1995): blue 60 %, white 20 %, red 20 %, and
# three upright yellow stars, two of them one above the other near the hoist.
STAR_9 = """
....#....
...###...
...###...
#########
.#######.
..#####..
..#####..
.###.###.
.##...##.
"""

# Two shields with a standing bear. The Rusyns of Serbia and Croatia (National Council, 2007):
# red, blue and white, on the shield blue and gold bars and a red bear. Samogitia: a white
# swallowtail, on the red shield a black bear with a white collar.
BEAR_7 = """
..##...
.####..
####.#.
.######
..#####
#######
.######
#..####
.######
..#####
..#####
.######
.######
.##..##
.##..##
###.###
"""
BEAR_13 = """
....##.......
...#####.....
..#######....
########.....
..#######....
##..+++++....
####.######..
..#########..
....#######..
###.########.
.###########.
....########.
....########.
....########.
...#########.
...##########
..#####.#####
..####...####
...###....###
...###....###
..####..####.
.####..#####.
"""


def shield(i0, j0, w, h, inside, edge):
    """A shield with a round foot; `inside` gets the position in it."""
    def f(i, j):
        r, c = j - j0, i - i0
        cut = max(0, r - (h - 5)) ** 2 // 4             # rows at the foot are narrower
        if not (0 <= r < h and cut <= c < w - cut):
            return None
        last = r == h - 1 or not max(0, r + 1 - (h - 5)) ** 2 // 4 <= c < w - max(0, r + 1 - (h - 5)) ** 2 // 4
        return edge(r) if r == 0 or last or c in (cut, w - cut - 1) else inside(c, r)
    return f


def shields(gold, star, black, red, collar):
    """{id: design} of the four. The keyboard has no colours: gold and the bear on
    red are white there, the other bear and the star of Esperanto black."""
    return {
        'gagauzia': over(lambda i, j: 'B' if j < 20 else ('W' if j < 27 else 'R'),
                         *(mask(STAR_9, i, j, gold, '', scale=1) for i, j in ((9, 5), (9, 14), (19, 9)))),
        'pannonian-rusyns': over(hstripes('R', 'B', 'W'),
                                 shield(16, 5, 19, 25, lambda c, r: ('B' + gold)[(r - 1) // 3 % 2] if c < 9 else 'W',
                                        lambda r: red if gold == 'Y' or r > 18 else 'W'),
                                 mask(BEAR_7, 29, 16, red, '', scale=1)),
        'samogitia': over(lambda i, j: 'W' if i < 28 + abs(j - FH // 2) * 23 // (FH // 2) else 'K',
                          shield(4, 3, 19, 29, lambda c, r: 'R' if gold == 'Y' else 'K', lambda r: 'K'), mask(BEAR_13, 14, 16, black, collar, scale=1)),
        # The flag of 1905: green, a white square of half the height with an upright green star.
        # Not in lang/regional_flags.yaml: the language has no country, so its key always has it.
        'esperanto': over(field('G'), lambda i, j: 'W' if i < 17 and j < 17 else None,
                          mask(FIVE_STAR, 8, 8, star, '', scale=1)),
    }


D |= shields('W', 'K', 'W', 'K', 'K')

# The flag of Mon State (8 June 2018), language set 15: red, a standing golden hamsa that looks to
# the hoist, with a raised tail of flames.
HAMSA = """
.......................#...
......................##...
.....................###...
....................####.#.
.......#...........#######.
.....###..........########.
....####..........#######..
...######.........########.
########..........##.######
...######.........##.#####.
.....####.........###.####.
.....####........####.#####
....#####........####.#####
...#######......####.#####.
..##########..######.####..
..####.############.#####..
..####..##########.#####...
..#####..########.####.....
...#####...#####.####......
....#####......#######.....
.....##########..######....
.......########....#####...
.........##.##........###..
.........##.##.............
.......####.####...........
"""


def hamsa(gold):
    return {'mon': over(field('R'), mask(HAMSA, FW // 2, FH // 2, gold, 'K' if gold == 'W' else '', scale=1))}


D |= hamsa('W')

# The flag of Shan State (12 February 1947), language set 16: yellow, green, red, a large white moon.
D['shan'] = over(hstripes('Y', 'G', 'R'), disc(FW // 2, FH // 2, 9, 'W', 'K'))

# ICONS: every drawn flag as a colour design, for the host's icons (PolyKybdHost draws
# its icons from a copy of this file). yi and amazigh are drawn for the keyboard by
# custom_flags.py, so they are not in D, which custom_flags.py registers as glyphs.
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
"""
ICONS = dict(D) | emblem(None) | shields('Y', 'G', 'K', 'D', 'W') | hamsa('Y')
ICONS['amazigh'] = over(hstripes('B', 'G', 'Y'), mask(YAZ, FW // 2, FH // 2, 'R', '', scale=1))


def menorah(i, j):
    """A seven-branch menorah in blue: three arcs, the stem and a two-step base."""
    cx, top, step = FW // 2, 9, 4
    arm = top + step
    for d in (3 * step, 2 * step, step):
        if j <= arm and abs(i - cx) == d and j >= top:
            return 'B'
        if j > arm and abs(math.hypot((i - cx) / d, (j - arm) / (d * 0.55)) - 1) < 0.5 / d * 2:
            return 'B'
    if i == cx and top <= j <= top + 14:
        return 'B'
    if (j == top + 14 and abs(i - cx) <= 2) or (j == top + 15 and abs(i - cx) <= 4):
        return 'B'
    return None

ICONS['yi'] = over(lambda i, j: 'B' if 3 <= j <= 6 or 27 <= j <= 30 else 'W', menorah)

# The ancient languages belong to no state of today: a white sign on a black flag, the first
# letter of the language's own name (Ugaritic, Old Persian, Gothic) or of the script (runes),
# and for Ogham its name, because one letter is only a few strokes. The letters of the twelve
# scripts of language set 19 have their reason beside them. The flags are PolyKybd's
# own design, no historical ones. The signs are the Noto Sans font of the script in 1 bit
# (Ugaritic, runes and Gothic 38 px, Old Persian 31 px, Ogham 30 px); custom_flags.py draws
# them on the waving cloth.
SIGNS = {
    # U+1039C, of ugrt
    'ugaritic': """
..#......#..#......#.#.......#..
..########..########..########..
...#######...######....######...
...######....######....######...
...######....######....######...
....#####.....#####....######...
....#####.....#####.....####....
....#####.....####......####....
....####......####......####....
....####......####......####....
.....###.......###......####....
.....###.......###.......###....
.....###.......###.......###....
.....###.......###.......##.....
.....###.......###.......##.....
.....###.......##........##.....
##....#.........#........##.....
#######.........#.........#.....
#############...#.........#.....
#########################.#.....
################################
###############.................
######..........................
#...............................
""",
    # U+103B1, of Parsa
    'old-persian': """
###.......................
#########.................
##########################
##################........
########..................
###.......................
.......#..................
.......#####..............
.......################...
.......##################.
.......#########..........
.......###................
.......#..................
###.......................
#########.................
##########################
##################........
########..................
###.........#.......#.....
......######..######......
.......#####...#####......
........###.....###.......
........###.....###.......
........###.....###.......
.........##......#........
.........#.......#........
.........#.......#........
""",
    # U+16A0, the first rune
    'futhark': """
###......####.....###
###......####.....###
###......####.....###
###......####....####
###.....####.....####
###.....####.....####
###....####......####
###..#####......####.
#########.......####.
########.......####..
#####.........#####..
###..........#####...
###.........#####....
###.......######.....
###.....#######......
#############........
###########..........
########.............
###..................
###..................
###..................
###..................
###..................
###..................
###..................
###..................
###..................
""",
    # U+10332, of gutisk
    'gothic': """
###############
###############
###############
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
###............
""",
    # U+1691 U+168C U+1690 U+168B, ogam
    'ogham': """
...................###..##................###.
...................##..###................##..
...................##..##.................##..
...................##..##.................##..
..................###..##................###..
..................##..###................##...
..................##..##.................##...
..................##..##.................##...
.................###..##................###...
.................##..###................##....
....#...##.......##..##........#........##....
...###.####......##..##.......###.......##....
##############################################
...###.####.....##..###.......###......##.....
....#...##......##..##.........#.......##.....
................##..##.................##.....
...............###..##................###.....
...............##..###................##......
...............##..##.................##......
...............##..##.................##......
..............###..##................###......
..............##..###................##.......
..............##..##.................##.......
.............###..##................###.......
""",
    # U+0466, the first letter of its word for language
    'church-slavonic': """
..........###..........
.........#####.........
.........#####.........
........###.###........
........###.###........
........###.###........
.......###..####.......
.......###...###.......
......####...####......
......###.....###......
......###.....###......
.....#############.....
.....#############.....
....###...###...###....
....###...###...###....
....###...###...###....
...###....###....###...
...###....###....###...
..###.....###....####..
..###.....###.....###..
..###.....###.....###..
.###......###......###.
.###......###......###.
####......###......####
###.......###.......###
""",
    # U+2C03, the letter glagoli, as in the name of the script
    'glagolitic': """
###############............
###############............
##############.............
###........###.............
###........###.............
###.......###..............
###.......###..............
###......###...............
###......###...............
.###.....###...............
.####...###................
..#####.###...############.
..#########...#############
....#######################
.....############.......###
.......##########.......###
......###.....###.......###
......###.....###.......###
......###.....###.......###
.....###......###.......###
.....###......###.......###
....###.......###.......###
....###.......#############
....###.......#############
...###........#############
""",
    # U+03E2, shai. The first letter of the name of the language looks like a cross
    'coptic': """
......##...............##......
.....####.....###.....#####....
....####......###......#####...
...####.......###.......####...
..####........###........####..
..###.........###.........####.
.####.........###.........####.
.###..........###..........###.
.###..........###..........####
####..........###..........####
###...........###...........###
###...........###...........###
###...........###...........###
###...........###...........###
###...........###...........###
###...........###...........###
####..........###..........####
.###..........###..........####
.###.........#####.........###.
.####........#####........####.
..####.......##.###.......####.
..#####....####.####....######.
...###########...############..
.....########.....#######.###..
.......####........####..###...
........................####...
.......................####....
......................####.....
..............###########......
..............##########.......
..............#######..........
""",
    # U+0639, of Osmanli
    'ottoman': """
.....######........
...########........
..#########........
..####.............
.####..............
.###...............
.###...............
.###...............
.####.......##.....
..#####..#####.....
...############....
....########.......
....#####..........
...####............
..####.............
..###..............
.###...............
.###...............
###................
###................
###................
###................
###................
####...............
.###...............
.#####.............
..######........###
...################
....###############
.......#########...
""",
    # U+10B00, of Avesta
    'avestan': """
............####...........###.
............####...........####
............####...........####
............####...........####
............####...........####
............####...........####
............####...........####
............####...........####
............#####..........####
............#####..........####
...........#######........#####
.........#####.####.....######.
#############...#############..
############.....###########...
##########........########.....
""",
    # U+10C45, of Turuk
    'old-turkic': """
###..............
###..............
###..............
###..............
###..............
###..............
###..............
###..............
###..............
###..............
###..........#...
###........#####.
###......######..
###....########..
###...#########..
###.######.####..
########...###...
######.....###...
#####......###...
###........###...
###........###...
###........###...
###........####..
###.........###..
###.........###..
###.........####.
###..........####
""",
    # U+10C98, of magyar
    'old-hungarian': """
...........####
.........######
.......########
......#####.###
....######..###
..######....###
.#####......###
####........###
####........###
#####.......###
..#####.....###
...#####....###
.....#####..###
......#####.###
........#######
......#####.###
.....#####..###
...#####....###
..#####.....###
#####.......###
####........###
#####.......###
.######.....###
..######....###
....######..###
......#########
.......########
.........######
...........####
""",
    # U+10313, of Rasna, the name of the Etruscans
    'old-italic': """
#####............
#######..........
#########........
###########......
####..######.....
####....######...
####......#####..
####.......####..
####........####.
####.........###.
####.........####
####.........####
####........####.
####........####.
####.......####..
####.....#####...
####....#####....
####..######.....
##########.......
#########........
######...........
####.............
####.............
####.............
####.............
####.............
####.............
""",
    # U+10BE, of Khutsuri, the name of the script
    'khutsuri': """
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
###............###
##################
##################
##################
###...............
###...............
###...............
###...............
###...............
###...............
###...............
#################.
#################.
#################.
""",
    # U+A84F, of Mongol
    'phags-pa': """
######################......###
######################......###
######################......###
...................###......###
...................###......###
...................###......###
...................###......###
......#####........###......###
...############...####......###
..###################.......###
.####################.......###
.####.........#######.......###
####.............#####......###
####.............#######....###
###.............#########...###
###.............###..#####..###
####...........####...#####.###
####.........#####.....########
.#####.....######........######
.###############.........######
...############...........#####
....#########..............####
""",
    # U+11626, of Modi
    'modi': """
##########################
##########################
##########################
...####...........####....
....###...........###.....
....###...........###.....
....###...........###.....
....###..........###......
....###..........###......
....###..........###......
....####.........###......
....####.........###......
....####........####......
....####........###.......
....####........###.......
....####....########......
....###..#############....
....###################...
....#######.....###.####..
....#####.......###..####.
....####........####..###.
....###..........###..###.
...####..........########.
...###............######..
...###.............####...
""",
    # U+1058D, of shqip
    'vithkuqi': """
.......#########......
.......#########......
......................
......................
......................
..####........#####...
#######......#######..
.#.####.....###...###.
....###....###.....##.
....###....###......##
....###....###......##
....###....###......##
....###....###......##
....###....####.....##
....###.....####....##
....###......###....##
....###.......#.....##
....###............##.
....###............##.
....###............##.
....###...........##..
....###...........##..
....###..........###..
....###.........###...
.....###.......###....
.....####.....###.....
......##########......
.......#######........
""",
}
for _fid, _art in SIGNS.items():
    ICONS[_fid] = over(field('K'), mask(_art, FW // 2, FH // 2, 'W', '', scale=1))


def drawer(fid):
    """A custom_flags.py drawing function for regional flag `fid`."""
    design = D[fid]
    return lambda base, header: paint(design, base, header)


if __name__ == "__main__":
    if len(sys.argv) >= 5 and sys.argv[1] == "png":
        cf.png(sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]) if len(sys.argv) > 5 else 6)
    else:
        sys.exit(__doc__)
