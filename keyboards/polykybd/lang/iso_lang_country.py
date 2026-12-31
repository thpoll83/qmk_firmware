"""FROZEN single source of truth: ISO 639-1 language + ISO 3166-1 alpha-2
country code <-> 1-byte index tables for the PolyKybd GET_LANG_LIST payload.

The keyboard's language list is transmitted as one (lang_idx, country_idx) byte
pair per language instead of the 4 ASCII chars (cmd GET_LANG_LIST_PACKED). Each
index is the position of the code in the tuples below.

Generated once from the `iso-codes` package (json), then FROZEN. The index of a
code is APPEND-ONLY: never reorder, never delete; new ISO codes get appended at
the next free index. The host decoder and the firmware encoder must agree on
these exact indices, so this file is the shared source both are generated from.

The language list is full (256 codes). Since protocol v59 the firmware has no packed list
(cmd 53 sends the codes as text), so a new language is NOT added here. The host reads it for
firmware v2..v45, and the emoji search dictionaries store an index of it.

Initial assignment (2026-06-10): alphabetical, for determinism only.
ISO 639-1: 184 codes (idx 0..183); private langs start at 184.
ISO 3166-1 alpha-2: 249 codes (idx 0..248).
"""

_LANG = (
    "aa ab ae af ak am an ar as av ay az ba be bg bh bi bm bn bo br bs ca ce ch co cr cs cu cv cy da de dv dz ee el en eo es et eu fa ff fi fj fo fr fy ga gd gl gn gu gv ha he hi ho hr ht hu hy hz ia id ie ig ii ik io is it iu ja jv ka kg ki kj kk kl km kn ko kr ks ku kv kw ky la lb lg li ln lo lt lu lv mg mh mi mk ml mn mr ms mt my na nb nd ne ng nl nn no nr nv ny oc oj om or os pa pi pl ps pt qu rm rn ro ru rw sa sc sd se sg si sk sl sm sn so sq sr ss st su sv sw ta te tg th ti tk tl tn to tr ts tt tw ty ug uk ur uz ve vi vo wa wo xh yi yo za zh zu"
).split()

# Private-use language pseudo-codes with no ISO 639-1 entry, appended above the
# standard block. hw = Hawaiian (ISO 639-2/3 'haw' cannot fit the 2-char field).
# nh = Nahuatl (ISO 639-3 'nah'), ck = Cherokee (ISO 639-2/3 'chr') — both stored
# verbatim in the 2-char lang field. zg = Standard Moroccan Tamazight in Tifinagh
# (ISO 639-3 'zgh'), nq = N'Ko (ISO 639-3 'nqo'). kb = Kabyle (ISO 639-2/3 'kab'),
# tp = Tok Pisin (ISO 639-2/3 'tpi'), rr = Cook Islands Maori (ISO 639-2/3 'rar').
# qa, qb, qc = the user language slots 0, 1, 2 (protocol v48): the fixed codes "qaZZ",
# "qbZZ", "qcZZ" a slot with a new language has on cmd 7, 9 and 27 (ISO 639 keeps
# qaa..qtz for local use). Its real tag is read with cmd 53 op 3.
# cg = Montenegrin ('cnr'), ds = Lower Sorbian ('dsb'), cb = Kashubian ('csb'),
# sz = Silesian ('szl'), at = Asturian ('ast'), fu = Friulian ('fur'),
# sx = Sicilian ('scn'), ct = Crimean Tatar ('crh').
# pz = Polish ('pol') on the Polish (214) QWERTZ layout; pl-PL is Polish (Programmers).
# rl = Serbian in Latin script, tf = Turkish F, bp = Bulgarian phonetic, gp = Greek
# polytonic: second layouts of Serbian, Turkish, Bulgarian and Greek.
# il = Inuktitut in Latin script; iu-CA shows the syllables.
# ut = Ugaritic ('uga'), op = Old Persian ('peo'): the two cuneiform alphabets.
# fk = runes (Futhark, 'gem'), gt = Gothic ('got'), og = Ogham (Old Irish, 'sga').
# jw = Javanese in Javanese script; jv-ID is the Latin script.
# uc = Uzbek, ac = Azerbaijani and bc = Bosnian in Cyrillic script, mj = Malay in Arabic script
# (Jawi): uz-UZ, az-AZ, bs-BA and ms-MY are the Latin script.
# sy = Syriac ('syr'), ol = Santali in Ol Chiki script ('sat'), yk = Sakha ('sah'), oz = Osage
# ('osa'), mm = Manipuri in Meetei Mayek script ('mni'), ns = Sesotho sa Leboa ('nso').
# lj = Lule Sami ('smj'), aj = Southern Sami ('sma'), nj = Inari Sami ('smn'), tj = Skolt Sami
# ('sms'). kq = Konkani ('kok'), bx = Bodo ('brx'), dg = Dogri ('doi'), mq = Maithili ('mai').
# ma = Mari ('chm'), xl = Kalmyk ('xal'), um = Udmurt ('udm'), ih = Ingush ('inh').
# cw = Choctaw ('cho'), ci = Chickasaw ('cic'), mu = Mvskoke ('mus'), ap = Western Apache ('apw'),
# np = Nez Perce ('nez'), ls = Lushootseed ('lut'), mc = Mi'kmaw ('mic'), pq = Wolastoqey ('pqm').
# jh = Santali ('sat') and jk = Kashmiri in Devanagari script, mb = Manipuri ('mni') in Bengali
# script. gz = Gagauz ('gag'), ry = Pannonian Rusyn ('rsk'), zm = Samogitian ('sgs').
# pj = Pite Sami ('sje'), uj = Ume Sami ('sju'), dj = Kildin Sami ('sjd'), mw = Mon ('mnw'),
# rh = Rohingya ('rhg').
PRIVATE_LANGS = ["hw", "nh", "ck", "zg", "nq", "kb", "tp", "rr", "qa", "qb", "qc",
                 "cg", "ds", "cb", "sz", "at", "fu", "sx", "ct", "pz", "rl", "tf", "bp", "gp",
                 "il", "ut", "op", "fk", "gt", "og", "jw", "uc", "sy", "ol", "yk", "ac", "oz", "mm", "mj",
                 "bc", "ns", "lj", "aj", "nj", "tj", "kq", "bx", "dg", "mq",
                 "ma", "xl", "um", "ih", "cw", "ci", "mu", "ap", "np", "ls", "mc", "pq",
                 "jh", "jk", "mb", "gz", "ry", "zm",
                 "pj", "uj", "dj", "mw", "rh"]

_COUNTRY = (
    "AD AE AF AG AI AL AM AO AQ AR AS AT AU AW AX AZ BA BB BD BE BF BG BH BI BJ BL BM BN BO BQ BR BS BT BV BW BY BZ CA CC CD CF CG CH CI CK CL CM CN CO CR CU CV CW CX CY CZ DE DJ DK DM DO DZ EC EE EG EH ER ES ET FI FJ FK FM FO FR GA GB GD GE GF GG GH GI GL GM GN GP GQ GR GS GT GU GW GY HK HM HN HR HT HU ID IE IL IM IN IO IQ IR IS IT JE JM JO JP KE KG KH KI KM KN KP KR KW KY KZ LA LB LC LI LK LR LS LT LU LV LY MA MC MD ME MF MG MH MK ML MM MN MO MP MQ MR MS MT MU MV MW MX MY MZ NA NC NE NF NG NI NL NO NP NR NU NZ OM PA PE PF PG PH PK PL PM PN PR PS PT PW PY QA RE RO RS RU RW SA SB SC SD SE SG SH SI SJ SK SL SM SN SO SR SS ST SV SX SY SZ TC TD TF TG TH TJ TK TL TM TN TO TR TT TV TW TZ UA UG UM US UY UZ VA VC VE VG VI VN VU WF WS YE YT ZA ZM ZW"
).split()

# Private-use country codes, appended above the ISO 3166 block. ZZ = the user language
# slots with a new language (ISO 3166 keeps ZZ for user assignment). XW = the world, for a
# language of no country (Esperanto): its real code is 001, which has three characters. ISO
# 3166 keeps XA to XZ for user assignment too.
PRIVATE_COUNTRIES = ["ZZ", "XW"]

LANG_CODES = _LANG + PRIVATE_LANGS
COUNTRY_CODES = _COUNTRY + PRIVATE_COUNTRIES

_LANG_IDX = {c: i for i, c in enumerate(LANG_CODES)}
_COUNTRY_IDX = {c: i for i, c in enumerate(COUNTRY_CODES)}

assert len(LANG_CODES) <= 256 and len(COUNTRY_CODES) <= 256, "index must fit one byte"


def encode_pair(code: str) -> bytes:
    """4-char 'llCC' (lang lower + country UPPER) -> 2 bytes (lang_idx, country_idx)."""
    return bytes((_LANG_IDX[code[:2]], _COUNTRY_IDX[code[2:]]))


def decode_pair(lang_idx: int, country_idx: int) -> str:
    """Inverse of encode_pair: 2 indices -> 4-char 'llCC' code."""
    return LANG_CODES[lang_idx] + COUNTRY_CODES[country_idx]


def encode_packed(codes) -> bytes:
    """Encode a list of 4-char codes as: 1 count byte + 2 index bytes per code."""
    out = bytearray([len(codes)])
    for code in codes:
        out += encode_pair(code)
    return bytes(out)


def decode_packed(buf, on_skip=None) -> list:
    """Inverse of encode_packed. buf[0] = count, then count*(lang,country) pairs.

    An index pair that falls outside the known tables — e.g. a language a firmware
    newer than this frozen table reports — is skipped instead of aborting the whole
    list, so one unknown code never costs you every other language. When given,
    on_skip(position, lang_idx, country_idx) is called for each skipped pair so the
    caller can log it.
    """
    count = buf[0]
    out = []
    for i in range(count):
        li, ci = buf[1 + 2 * i], buf[2 + 2 * i]
        if 0 <= li < len(LANG_CODES) and 0 <= ci < len(COUNTRY_CODES):
            out.append(LANG_CODES[li] + COUNTRY_CODES[ci])
        elif on_skip is not None:
            on_skip(i, li, ci)
    return out
