"""Which AltGr characters a keycap shows, per language and OS.

An OS layout can type a character with AltGr on every key, and most of them are of no use
to a writer of the language: xkb gives nearly every European layout the same 45 characters.
A keycap shows one only when it is used (maintainer's rule, 2026-12-23):

  - a character that the national Windows layout types with AltGr. That is what is printed on
    real keyboards;
  - an ASCII sign (@ [ ] { } \\ | ~ #) or a digit (altgr_digits.py) that no key types without
    AltGr, and a digit of another script that AltGr types on a number key;
  - a letter of the language (cldr_writing.yaml), or of a-z, that no key types without AltGr;
  - the quotation marks of the language, the currency sign of the country, and €;
  - on the digit and symbol keys also £ ¢ ¥ § ° • ™ – — … ± × ÷.

Not used are the other characters of xkb and macOS: ð ŋ ħ ← ⅜ ¹ ∞ ≠ and accents alone.

US-International counts as no national layout: no keyboard has its AltGr characters printed.
A character that AltGr types on two keys is shown once: on the key of the Windows layout, else
on a digit or symbol key. A character the key shows already is not repeated as its hint.

At rest the hint is the AltGr character, while Shift is held the Shift+AltGr character. A key
without an AltGr hint but with a used character on Shift+AltGr shows that one while Shift is
held, and at rest with every other line dark when it is an everyday character (at_rest();
maintainer's rule, 2026-12-25).

altgr_use.yaml has the decisions the data does not give, with the reason. What AltGr types
comes from shift_altgr.typed_levels(), the reference layouts of os_layouts.yaml. A hint that
AltGr does not type stays only in the `keep` languages and with a reason in
legend_os_accept.yaml.

Run as a program it prints the characters per layout and OS. lang/scripts/gen_altgr_hints.py
writes the cells.
"""
import collections
import os
import string
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "scripts")]
import check_legends_os as legends  # noqa: E402

SYSTEMS = ("windows", "linux", "macos")
# US-International, and Setswana and Sesotho sa Leboa, copies of it with š
US_INTERNATIONAL = ("00020409", "00000432", "0000046c")
ASCII_SIGNS = set(string.punctuation)
EVERYDAY = set("£¢¥§°•™–—…±×÷")      # on the digit and symbol keys only


def is_letter_key(row):
    return len(row) == 4 and row[3].isalpha()


class Use:
    """The used AltGr characters of every layout. Reads the tables once."""

    def __init__(self):
        import shift_altgr
        self.layouts = shift_altgr.Layouts()
        self.typed = shift_altgr.typed_levels(self.layouts)
        self.contract = self.layouts.contract
        self.writing, self.decided = legends.load("cldr_writing.yaml"), legends.load("altgr_use.yaml")
        self.tabs, self.names, self.over = self.layouts.tabs, self.layouts.names, self.layouts.overrides
        self.usage = legends.load("altgr_usage.yaml")

    def decision(self, tag):
        return self.decided.get(tag) or self.decided.get(tag[:2]) or {}

    def keep(self, tag, os_name):
        keep = self.decision(tag).get("keep")
        return keep is True or os_name in (keep or ())

    def drawn(self, tag, os_name):
        return self.layouts.drawn(tag, os_name)

    def plain(self, tag, os_name):
        """The characters that keys show without AltGr."""
        out = set()
        for v in self.drawn(tag, os_name).values():
            for c in (v["base"], v["shift"]):
                if c:
                    out |= {c, legends.norm(c)}
        return out

    def national(self, tag):
        """{row: AltGr character} of the national Windows layout, {} without one."""
        windows = self.contract[tag].get("windows") or {}
        if windows.get("klid") in US_INTERNATIONAL or windows.get("same_as"):
            return {}
        return {row: a for row, (a, _) in (self.typed.get(tag, {}).get("windows") or {}).items() if a}

    def used(self, tag, os_name):
        """The characters worth a hint, whether AltGr types them there or not."""
        plain, writing, own = self.plain(tag, os_name), self.writing[tag], self.decision(tag)
        printed = set(self.national(tag).values())
        out = ASCII_SIGNS | set((writing.get("letters") or "").split()) | set(own.get("also", "").split())
        out |= set(writing.get("currency") or "") | set(writing.get("quotes") or "") | {"€"} | printed
        out |= set(string.digits)
        # The digits of another script on the number keys (Arabic on Linux)
        out |= {a for row, (a, _) in (self.typed.get(tag, {}).get(os_name) or {}).items()
                if not is_letter_key(row) and len(a) == 1 and unicodedata.category(a) == "Nd"}
        missing = set(string.ascii_lowercase) - plain
        if len(missing) < 13:       # a layout of another script has no a-z at all
            out |= missing
        if own.get("letters") == "all":
            for pair in (self.typed.get(tag, {}).get(os_name) or {}).values():
                out |= {c for c in pair if c and unicodedata.category(c[0]) in ("Ll", "Lo", "Mn", "Mc")}
        again = set(own.get("again", "").split())
        return {c for c in out | again if c not in plain or c in printed | again}

    def wanted(self, tag, os_name):
        """{row: (character at rest, character while Shift is held)}, "" for no hint; only the
        keys that show something. None for a `keep` language, {} without a reference."""
        if self.keep(tag, os_name):
            return None
        used, national = self.used(tag, os_name), self.national(tag)
        drawn, out, where = self.drawn(tag, os_name), {}, collections.defaultdict(list)
        for row, pair in (self.typed.get(tag, {}).get(os_name) or {}).items():
            v = drawn.get(row) or {"base": None, "shift": None}
            shown = {legends.norm(c) for c in (v["base"], v["shift"]) if c}
            altgr, both = ("" if legends.norm(c) in shown else c for c in pair)
            if row == "KC_" + both and altgr not in used and altgr not in EVERYDAY:
                altgr = ""                      # Persian on Linux: ` with AltGr+1, 1 with Shift
            char = altgr or both
            if char and char in string.digits and row != "KC_" + char:
                continue                        # Kurdish on macOS types 9 with Option+8
            if char in used or (char in EVERYDAY and not is_letter_key(row)):
                out[row] = (altgr, both)
                where[char].append(row)
        for char, rows in where.items():
            rows.sort(key=lambda r: (national.get(r) != char, not out[r][0], is_letter_key(r)))
            for row in rows[1:]:
                del out[row]
        return out

    def at_rest(self, tag, os_name):
        """The rows without an AltGr hint whose Shift+AltGr character shows at rest too.
        Rare characters are left out: letters that altgr_usage.yaml calls rare (ॐ, the
        Sanskrit vowels) and signs that are only printed (¦)."""
        writing, own, per_os = self.writing[tag], self.decision(tag), self.usage.get(tag) or {}
        usual = set(string.ascii_letters + string.digits) | ASCII_SIGNS | EVERYDAY | {"€"}
        usual |= set(writing.get("currency") or "") | set(writing.get("quotes") or "")
        usual |= set(own.get("also", "").split())
        if (per_os.get(os_name) or per_os.get("all") or ["no"])[0] in ("daily", "often", "sometimes"):
            usual |= set((writing.get("letters") or "").split())
        return {row for row, (altgr, both) in (self.wanted(tag, os_name) or {}).items()
                if not altgr and both in usual}


def main():
    use = Use()
    for tag in use.tabs:
        for os_name in SYSTEMS:
            wanted = use.wanted(tag, os_name)
            text = "decided by hand" if wanted is None else " ".join(
                f"{row[3:]}:{a or '⇧' + both}" for row, (a, both) in wanted.items())
            print(f"{tag} {os_name}: {text or '-'}")


if __name__ == "__main__":
    main()
