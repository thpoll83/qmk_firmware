#!/usr/bin/env python3
"""Write lang/cldr_writing.yaml: the letters, quotation marks and currency sign of every
built-in language, from CLDR. lang/altgr_use.py decides with them which AltGr characters a
keycap shows.

    npm pack cldr-misc-full cldr-core     # unpack both into one directory
    python3 gen_cldr_writing.py --cldr <dir>

letters: the CLDR alphabet (exemplarCharacters) without a-z; left out for Chinese, Japanese
and Korean, whose characters no key types with AltGr. A language CLDR does not have
gets no entry: altgr_use.py then has only the signs of ASCII and what altgr_use.yaml says.
"""
import argparse
import json
import os
import string
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE]
import check_legends_os as legends  # noqa: E402
from gen_altgr_levels import parse_exemplars, q  # noqa: E402

# Currency signs in everyday use. CLDR has the code of each country; the signs in its number
# data are often the code itself.
SIGNS = {"EUR": "€", "GBP": "£", "INR": "₹", "RUB": "₽", "UAH": "₴", "TRY": "₺", "ILS": "₪", "VND": "₫",
         "NGN": "₦", "KZT": "₸", "GEL": "₾", "AMD": "֏", "AZN": "₼", "PYG": "₲", "GHS": "₵", "CRC": "₡",
         "PHP": "₱", "BDT": "৳", "KHR": "៛", "LAK": "₭", "MNT": "₮", "IRR": "﷼"}
# Ancient languages: the country in the tag is where they were written, its money is not theirs
ANCIENT = ("ut-SY", "op-IR", "fk-SE", "gt-UA", "og-IE", "cu-RU", "cl-BG", "cp-EG", "ot-TR", "ae-IR", "ok-MN",
           "rv-HU", "ec-IT", "gk-GE", "pg-CN", "mv-IN", "vq-AL")
# Without a CLDR locale of its own the language has no entry: jv, mn, mni, sat, cu, hu, ka, mr and sq are
# in another script
OWN_SCRIPT = ("Mong", "Java", "Adlm", "Mtei", "Deva", "Glag", "Hung", "Geok", "Modi", "Vith")


def tags():
    """{built-in name: language tag} of lang_sets.json: haw-US for hw-US."""
    out = {}
    for s in legends.load("lang_sets.json")["sets"]:
        for code, tag in zip(s["add"], s.get("tags") or s["add"]):
            out[code] = tag if "-" in tag else f"{tag[:2]}-{tag[2:]}"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--cldr", required=True, help="directory with the unpacked cldr-misc-full and cldr-core")
    ap.add_argument("--out", default=os.path.join(legends.LANG, "cldr_writing.yaml"))
    a = ap.parse_args()
    files = {}
    for folder, _, names in os.walk(a.cldr):
        for n in names:
            if n in ("characters.json", "delimiters.json", "currencyData.json"):
                files[os.path.basename(folder), n] = os.path.join(folder, n)

    def read(key):
        with open(files[key], encoding="utf-8") as f:
            return json.load(f)

    money = read(("supplemental", "currencyData.json"))["supplemental"]["currencyData"]["region"]
    names, lines = tags(), [
        "# The letters (without a-z), quotation marks and currency sign of every built-in language.",
        "# Source: CLDR. Written by lang/scripts/gen_cldr_writing.py; do not edit by hand."]
    for code in legends.tables():
        tag = names.get(code.replace("-", ""), code).split("-")
        # ku-IQ is Sorani, which CLDR has as ckb
        lang, country = "ckb" if code == "ku-IQ" else tag[0], tag[-1]
        locs = [f"{lang}-{country}", lang]
        if len(tag) == 3 and len(tag[1]) == 4 and tag[1].istitle():
            # CLDR has az, id, be and cv, but not in this script
            other = tag[1] in OWN_SCRIPT or tuple(tag[:2]) in (
                ("az", "Arab"), ("id", "Arab"), ("be", "Latn"), ("cv", "Latn"))
            locs = [f"{lang}-{tag[1]}-{country}", f"{lang}-{tag[1]}"] + ([] if other else locs)
        loc = next((x for x in locs if (x, "characters.json") in files), None)
        entry = {}
        if loc:
            chars = read((loc, "characters.json"))["main"][loc]["characters"]
            letters = sorted(parse_exemplars(chars["exemplarCharacters"]) - set(string.ascii_lowercase))
            marks = read((loc, "delimiters.json"))["main"][loc]["delimiters"]
            entry = {"letters": "" if lang in ("zh", "ja", "ko") else " ".join(letters), "quotes": "".join(dict.fromkeys("".join(marks.values())))}
        now = [k for x in money.get(country, []) for k, v in x.items()
               if "_to" not in v and v.get("_tender") != "false" and k in SIGNS and code not in ANCIENT]
        entry["currency"] = "".join(SIGNS[k] for k in now)
        lines.append(f"{code}: {{" + ", ".join(f"{k}: {q(v)}" for k, v in entry.items() if v) + "}")
    with open(a.out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"wrote {a.out}")


if __name__ == "__main__":
    main()
