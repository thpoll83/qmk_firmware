"""The language sets in lang_sets.json: which built-in languages a LANG_SET_VERSION means.

The keyboard reports its set version and a CRC32 of its code list (HID cmd 53, protocol
v46). A host with the same set in its copy of lang_sets.json uses that list and does not
read it from the keyboard. Copied byte-identical to PolyKybdHost/polyhost/res/lang_sets.json.

Rules, checked by `check()` when cog regenerates lib/hid/hid_com.c:
- The sets are numbered 1, 2, 3, ... and each adds at least one code.
- Set N is the codes of sets 1..N concatenated; nothing is edited or reordered.
- The concatenation of all sets is exactly the key_lut column order.
- Each set pins "count" and "crc32" of its codes (sets 1..N). They are written once, when
  the set is added, so an edit to a published set fails here instead of changing what
  its version means.
"""
import json
import os
import zlib

PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "lang_sets.json")


def load(path=PATH):
    """[(version, [code, ...]), ...] as stored, each list holding only that set's additions."""
    return [(v, add) for v, add, _count, _crc in load_pinned(path)]


def load_pinned(path=PATH):
    """[(version, [code, ...], pinned count, pinned crc32), ...] as stored."""
    with open(path, encoding="utf-8") as fh:
        data = json.load(fh)
    return [(s["version"], list(s["add"]), s.get("count"), s.get("crc32")) for s in data["sets"]]


def codes_of(sets, version):
    """Every code of set `version`: the additions of sets 1..version, in order."""
    out = []
    for v, add in sets:
        if v > version:
            break
        out.extend(add)
    return out


def crc32(codes):
    """CRC-32 (zlib) over the codes as ASCII, back to back ("enUSdeDE...")."""
    return zlib.crc32("".join(codes).encode("ascii")) & 0xFFFFFFFF


def check(languages, path=PATH):
    """(version, crc32) of the newest set, after checking it equals `languages`.

    Raises ValueError naming what to fix when the firmware's list and the sets differ.
    """
    sets = load(path)
    for i, (v, add) in enumerate(sets, start=1):
        if v != i:
            raise ValueError(f"lang_sets.json: set {i} is numbered {v}; number the sets 1, 2, 3, ...")
        if not add:
            raise ValueError(f"lang_sets.json: set {v} adds no language")
        for code in add:
            if len(code) != 4 or not code.isascii():
                raise ValueError(f"lang_sets.json: {code!r} in set {v} is not a 4-character code")
    if not sets:
        raise ValueError("lang_sets.json has no set")
    for v, _add, count, pinned in load_pinned(path):
        codes = codes_of(sets, v)
        if count != len(codes) or not isinstance(pinned, str) or int(pinned, 16) != crc32(codes):
            raise ValueError(
                f"lang_sets.json: set {v} no longer matches its pinned count and crc32 "
                f"({count}, {pinned}; now {len(codes)}, 0x{crc32(codes):08x}). A published set "
                "never changes: add new languages in a new set.")
    version = sets[-1][0]
    known = codes_of(sets, version)
    if len(set(known)) != len(known):
        raise ValueError("lang_sets.json lists a code twice")
    languages = list(languages)
    if known != languages[:len(known)]:
        for i, (a, b) in enumerate(zip(known, languages)):
            if a != b:
                raise ValueError(
                    f"lang_sets.json: position {i} is {a}, the firmware has {b}. "
                    "Sets are append-only: add new languages at the end of key_lut and in a new set.")
        raise ValueError("lang_sets.json lists more languages than the firmware has")
    if len(known) != len(languages):
        new = ", ".join(languages[len(known):])
        raise ValueError(
            f"lang_sets.json: the firmware has languages that no set lists ({new}). "
            f"Add set {version + 1} with them to lang/lang_sets.json, pinned to "
            f"\"count\": {len(languages)}, \"crc32\": \"0x{crc32(languages):08x}\", and copy the "
            "file to PolyKybdHost/polyhost/res/lang_sets.json.")
    return version, crc32(known)
