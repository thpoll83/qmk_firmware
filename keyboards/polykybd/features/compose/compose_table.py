#!/usr/bin/env python3
# Copyright 2026 Thomas Pollak
# SPDX-License-Identifier: GPL-2.0-or-later
"""The composition table for dead keys: build, dump and look up.

A dead key arms a combining mark, and the next key gets it: ´ then e types é. The pairs
come from the Unicode character database (Python's unicodedata): every letter that is one
letter plus one combining mark. The dead vowels of the Ethiopic layout of Linux have no
combining mark: ETHIOPIC has their pairs. One table serves every language. It is the data-only
font-pack bundle `compose` (id 10, an 8 KB slot), read by base/compose_table.c.

    python3 compose_table.py build --revision 1 -o compose.plyc
    python3 compose_table.py dump compose.plyc
    python3 compose_table.py vectors          # mark, letter, character as hex: the tests

PolyKybdHost ships the built file (polyhost/res/fontpack/compose.plyc). Raise the revision
when its content changes, or the host does not flash it.

Bundle layout (little-endian)::

    PlyF header, 32 B   magic "PlyF", abi 3, flags 1 (data), content_version = revision,
                        font_count 0, font_table_off 32, total_size, crc32 over everything
                        after the header, load_addr 0
    table header, 12 B  "Cmps", format u16, mark count u16, pair count u16, 0 u16
    marks               u16[3] each: the combining mark or vowel, its first pair, its pair count
    pairs               u16[2] each: letter, character; sorted by letter within a mark
"""
import argparse
import struct
import sys
import unicodedata
import zlib
from pathlib import Path

PLYF_HEADER_FMT = "<4sHHIIIIII"
PLYF_HEADER_SIZE = 32
PLYF_ABI = 3                    # EMOJI_DICT_ABI_VERSION: bundles without glyph records
FLAG_DATA = 1
FORMAT = 1
SLOT_SIZE = 8 * 1024
# Latin, IPA, Greek and Cyrillic, then the additional Latin and Greek letters.
RANGES = ((0x00C0, 0x0530), (0x1E00, 0x2000))


# The dead vowels of xkb `et` (base/compose.h, compose_vowels[]): the vowel's letter, the step
# from a consonant's letter to the syllable, and the consonants. The Unicode block has the
# syllables of a consonant in the order of the vowels. These are the pairs that the Compose
# file of libX11 for am_ET has.
CONSONANTS = "ሀለሐመሠረሰሸቀቐበቨተቸኀነኘአከኸወዐዘዠየደዸጀገጘጠጨጰጸፀፈፐ"
WITH_W = "ቀቐከኸገ"               # these have a w before every vowel, the others only before a
ETHIOPIC = [(vowel, step, CONSONANTS) for step, vowel in enumerate("ኡኢኣኤእኦ", 1)] + [
    ("ኳ", 7, "ለሐመሠረሰሸበቨተቸነኘአዘዠደዸጀጠጨጰጸፈፐ"), ("ኳ", 11, "ቀቐኀከኸገ"),
    ("ኰ", 8, WITH_W), ("ኲ", 10, WITH_W), ("ኴ", 12, WITH_W), ("ኵ", 13, WITH_W)]


def pairs():
    """{mark: {letter: character}} of the canonical compositions in RANGES and of ETHIOPIC."""
    out = {}
    for lo, hi in RANGES:
        for cp in range(lo, hi):
            parts = unicodedata.decomposition(chr(cp)).split()
            if len(parts) != 2 or parts[0].startswith("<"):
                continue
            letter, mark = (int(p, 16) for p in parts)
            if not 0x300 <= mark <= 0x36F or unicodedata.normalize("NFC", chr(letter) + chr(mark)) != chr(cp):
                continue
            out.setdefault(mark, {})[letter] = cp
    for vowel, step, consonants in ETHIOPIC:
        out.setdefault(ord(vowel), {}).update((ord(c), ord(c) + step) for c in consonants)
    return out


def build(revision):
    marks, body, n = b"", b"", 0
    table = pairs()
    for mark in sorted(table):
        row = sorted(table[mark].items())
        marks += struct.pack("<HHH", mark, n, len(row))
        body += b"".join(struct.pack("<HH", *p) for p in row)
        n += len(row)
    data = struct.pack("<4sHHHH", b"Cmps", FORMAT, len(table), n, 0) + marks + body
    total = PLYF_HEADER_SIZE + len(data)
    if total > SLOT_SIZE:
        raise ValueError(f"{total} B do not fit the {SLOT_SIZE} B slot")
    return struct.pack(PLYF_HEADER_FMT, b"PlyF", PLYF_ABI, FLAG_DATA, revision, 0, PLYF_HEADER_SIZE,
                       total, zlib.crc32(data) & 0xFFFFFFFF, 0) + data


def parse(blob):
    """(revision, {mark: {letter: character}}) of a built bundle."""
    magic, abi, flags, revision, fonts, _, total, crc, _ = struct.unpack_from(PLYF_HEADER_FMT, blob)
    data = blob[PLYF_HEADER_SIZE:]
    if (magic, abi, flags, fonts, total, crc) != (b"PlyF", PLYF_ABI, FLAG_DATA, 0, len(blob), zlib.crc32(data) & 0xFFFFFFFF):
        raise ValueError("not a compose bundle")
    tag, fmt, nmark, npair, _ = struct.unpack_from("<4sHHHH", data)
    if tag != b"Cmps" or fmt != FORMAT:
        raise ValueError("not a compose bundle of this format")
    all_pairs = list(struct.iter_unpack("<HH", data[12 + 6 * nmark:]))
    if len(all_pairs) != npair:
        raise ValueError("the pair count is wrong")
    return revision, {m: dict(all_pairs[first:first + n]) for m, first, n in struct.iter_unpack("<HHH", data[12:12 + 6 * nmark])}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build")
    b.add_argument("--revision", type=int, default=1)
    b.add_argument("-o", "--out", type=Path, required=True)
    sub.add_parser("dump").add_argument("file", type=Path)
    sub.add_parser("vectors")
    a = ap.parse_args()
    if a.cmd == "build":
        blob = build(a.revision)
        a.out.write_bytes(blob)
        print(f"{a.out}: {len(blob)} B, revision {a.revision}, Unicode {unicodedata.unidata_version}")
    elif a.cmd == "dump":
        revision, table = parse(a.file.read_bytes())
        print(f"revision {revision}, {len(table)} marks, {sum(map(len, table.values()))} pairs")
        for mark, row in table.items():
            print(f"  U+{mark:04X} {unicodedata.name(chr(mark)):40} {len(row):4}  {' '.join(chr(c) for c in list(row.values())[:12])}")
    else:
        for mark, row in pairs().items():
            for letter, cp in row.items():
                print(f"{mark:x} {letter:x} {cp:x}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
