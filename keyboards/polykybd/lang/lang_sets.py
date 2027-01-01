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
- Each set lists the language tags of its codes in "tags" (protocol v47), in the same
  order: a BCP 47 subset, language (ISO 639, 2 or 3 letters), an optional script
  (ISO 15924, 4 letters) and the country (ISO 3166, 2 letters), e.g. "de-DE", "haw-US",
  "sr-Latn-RS". "tag_crc32" pins the CRC32 of the tags of sets 1..N as 9-byte records
  (tag_record()). A code's country is its tag's country; the language part differs only
  where the code holds a private 2-letter stand-in for a 3-letter ISO 639-3 language.
"""
import re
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


def load_tags(path=PATH):
    """[(version, [tag, ...], pinned tag_crc32), ...] as stored."""
    with open(path, encoding="utf-8") as fh:
        data = json.load(fh)
    return [(s["version"], list(s.get("tags") or []), s.get("tag_crc32")) for s in data["sets"]]


# The ISO 639-3 language of each private 2-letter stand-in in the 4-character codes. The
# stand-ins up to set 15 are also in the frozen iso_lang_country.py (PRIVATE_LANGS); a later
# one is only here. Take a pair that ISO 639-1 does not have and that is not "qa".."qp" (the
# user languages). A tag with a 3-letter language is accepted only
# for a code whose first two letters map to it here. Append when a pseudo-code is added.
PRIVATE_TAG_LANGS = {
    "hw": "haw", "nh": "nah", "ck": "chr", "zg": "zgh",
    "nq": "nqo", "kb": "kab", "tp": "tpi", "rr": "rar",
    "cg": "cnr", "ds": "dsb", "cb": "csb", "sz": "szl", "at": "ast", "fu": "fur",
    "sx": "scn", "ct": "crh", "pz": "pol", "ut": "uga", "op": "peo",
    "fk": "gem", "gt": "got", "og": "sga",
    "sy": "syr", "ol": "sat", "yk": "sah", "oz": "osa", "ns": "nso",
    "lj": "smj", "aj": "sma", "nj": "smn", "tj": "sms",
    "kq": "kok", "bx": "brx", "dg": "doi", "mq": "mai",
    "ma": "chm", "xl": "xal", "um": "udm", "ih": "inh",
    "cw": "cho", "ci": "cic", "mu": "mus", "ap": "apw",
    "np": "nez", "ls": "lut", "mc": "mic", "pq": "pqm",
    "gz": "gag", "ry": "rsk", "zm": "sgs",
    "pj": "sje", "uj": "sju", "dj": "sjd", "mw": "mnw", "rh": "rhg",
    "hn": "shn", "lz": "lis", "td": "tdd", "tu": "khb", "sb": "srb", "wn": "nnp",
    "bu": "bug", "rj": "rej", "md": "mid", "mz": "mnc", "xb": "sjo",
    "kt": "kut", "sp": "shs", "cd": "crd", "ax": "ats", "oh": "cst", "wx": "hch",
    "ld": "lld", "ov": "ovd", "fx": "fox", "xs": "xsy",
    "cp": "cop", "ot": "ota", "ok": "otk", "ec": "ett",
    "gh": "gaa", "vn": "avn", "rf": "rif", "mx": "bai", "ag": "mul",
}

# A second layout of a language that is already built in, whose tag keeps the language's
# own 2-letter code: private code -> (language, middle part). The middle part is the script
# code. Five are private, for another layout in the same script: no ISO 15924 script is called
# Fkey, Phon, Poly, Natt or Nvik.
PRIVATE_TAG_VARIANTS = {
    "rl": ("sr", "Latn"),   # Serbian in Latin script
    "tf": ("tr", "Fkey"),   # Turkish F
    "bp": ("bg", "Phon"),   # Bulgarian phonetic
    "gp": ("el", "Poly"),   # Greek polytonic
    "il": ("iu", "Latn"),   # Inuktitut in Latin script
    "jw": ("jv", "Java"),   # Javanese in Javanese script
    "uc": ("uz", "Cyrl"),   # Uzbek in Cyrillic script
    "ac": ("az", "Cyrl"),   # Azerbaijani in Cyrillic script
    "bc": ("bs", "Cyrl"),   # Bosnian in Cyrillic script
    "mj": ("ms", "Arab"),   # Malay in Arabic script (Jawi)
    "mm": ("mni", "Mtei"),  # Manipuri in Meetei Mayek script
    "mb": ("mni", "Beng"),  # Manipuri in Bengali script
    "jh": ("sat", "Deva"),  # Santali in Devanagari script
    "jk": ("ks", "Deva"),   # Kashmiri in Devanagari script
    "hm": ("hmn", "Hmng"),  # Hmong in Pahawh script; most Hmong is written in Latin letters
    "fb": ("fil", "Tglg"),  # Filipino in Baybayin
    "oy": ("so", "Osma"),   # Somali in Osmanya script
    "oi": ("xal", "Mong"),  # Oirat in the Todo script; xal-RU, Kalmyk, is the same language in Cyrillic
    "nt": ("iu", "Natt"),   # Inuktitut of the Netsilik (Nattilik), with letters of its own
    "nk": ("iu", "Nvik"),   # Inuktitut of Nunavik
    "me": ("cnr", "Cyrl"),  # Montenegrin in Cyrillic script
    "cx": ("cv", "Latn"),   # Chuvash in Latin script
    "bl": ("be", "Latn"),   # Belarusian in Latin script
    "pe": ("id", "Arab"),   # Indonesian in Arabic script (Pegon)
    "gc": ("ga", "Latg"),   # Irish in the Gaelic type
    "cl": ("cu", "Glag"),   # Church Slavonic in Glagolitic script
    "rv": ("hu", "Hung"),   # Hungarian in Old Hungarian script (rovás)
    "gk": ("ka", "Geok"),   # Georgian in the old letters (Khutsuri)
    "pg": ("lzh", "Phag"),  # Phags-pa script; CLDR gives it Literary Chinese
    "mv": ("mr", "Modi"),   # Marathi in Modi script
    "vq": ("sq", "Vith"),   # Albanian in Vithkuqi script
    "tz": ("tzm", "Latn"),  # Central Atlas Tamazight in Latin script, as Windows names it
}

# What the language key of such a layout shows instead of the tag without its middle
# part, which would be the label of the language's first layout ("sr-RS"). The ancient
# languages show no country: none of today is theirs. Esperanto shows 001, the code of the
# world; the tag itself has two letters for the country, so it has XW.
KEY_LABELS = {"rlRS": "srl-RS", "tfTR": "trf-TR", "bpBG": "bgp-BG", "gpGR": "elp-GR",
              "ilCA": "iul-CA", "utSY": "uga", "opIR": "peo",
              "fkSE": "gem", "gtUA": "got", "ogIE": "sga", "jwID": "jvj-ID",
              "ucUZ": "uzc-UZ", "acAZ": "azc-AZ", "bcBA": "bsc-BA", "mjMY": "msj-MY",
              "jhIN": "sad-IN", "jkIN": "ksd-IN", "mbIN": "mnb-IN", "eoXW": "eo-001",
              "oySO": "som-SO", "ntCA": "iut-CA", "nkCA": "iuk-CA", "meME": "cnc-ME",
              "cxRU": "cvl-RU", "blBY": "bel-BY", "peID": "idp-ID", "gcIE": "gac-IE",
              "cuRU": "chu", "clBG": "glag", "cpEG": "cop", "otTR": "ota", "aeIR": "ave",
              "okMN": "otk", "rvHU": "hung", "ecIT": "ett", "gkGE": "geok", "pgCN": "phag",
              "mvIN": "modi", "vqAL": "vith"}


def key_label(code, tag):
    """The language key's text: "de-DE", "haw-US", or the entry in KEY_LABELS."""
    m = TAG_RE.fullmatch(tag)
    return KEY_LABELS.get(code) or f"{m.group(1)}-{m.group(3)}"


TAG_RE = re.compile(r"([a-z]{2,3})(?:-([A-Z][a-z]{3}))?-([A-Z]{2})")   # used with fullmatch()
TAG_BYTES = 9


def tag_record(tag):
    """The 9-byte record of a tag: language (3 bytes), script (4), country (2), NUL-padded."""
    m = TAG_RE.fullmatch(tag)
    if not m:
        raise ValueError(f"{tag!r} is not a language tag (xx-YY, xxx-YY, xx-Ssss-YY)")
    lang, script, country = m.group(1), m.group(2) or "", m.group(3)
    return (lang.ljust(3, "\0") + script.ljust(4, "\0") + country).encode("ascii")


def tag_crc32(tags):
    """CRC-32 (zlib) over the tags as 9-byte records, back to back."""
    return zlib.crc32(b"".join(tag_record(t) for t in tags)) & 0xFFFFFFFF


def tags_of(path=PATH, version=None):
    """Every tag of set `version` (the newest when None), in code order."""
    out = []
    for v, tags, _crc in load_tags(path):
        if version is not None and v > version:
            break
        out.extend(tags)
    return out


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
    tag_sets = load_tags(path)
    for (v, add), (_tv, tags, pinned) in zip(sets, tag_sets):
        if len(tags) != len(add):
            raise ValueError(f"lang_sets.json: set {v} has {len(add)} codes and {len(tags)} tags")
        for code, tag in zip(add, tags):
            tag_record(tag)
            m = TAG_RE.fullmatch(tag)
            if m.group(3) != code[2:]:
                raise ValueError(f"lang_sets.json: tag {tag} of {code} names another country")
            variant = PRIVATE_TAG_VARIANTS.get(code[:2])
            if variant and m.group(1, 2) != variant:
                raise ValueError(f"lang_sets.json: tag {tag} of {code} is not {'-'.join(variant)}-{code[2:]}")
            if not variant and m.group(1) != PRIVATE_TAG_LANGS.get(code[:2], code[:2]):
                raise ValueError(f"lang_sets.json: tag {tag} of {code} names another language")
        all_tags = tags_of(path, v)
        if not isinstance(pinned, str) or int(pinned, 16) != tag_crc32(all_tags):
            raise ValueError(
                f"lang_sets.json: set {v} has tag_crc32 {pinned}, its tags give "
                f"0x{tag_crc32(all_tags):08x}. A published set never changes.")
    all_tags = tags_of(path)
    if len(set(all_tags)) != len(all_tags):
        raise ValueError("lang_sets.json lists a tag twice")
    return version, crc32(known)
