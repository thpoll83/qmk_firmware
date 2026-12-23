"""Which AltGr characters a keycap shows, per language and OS.

An OS layout can type a character with AltGr on every key, and most of them are of no use
to a writer of the language: xkb gives nearly every European layout the same 45 characters.
Each layout gets one of three classes per OS:

  common  AltGr types at least 3 letters of the language that no other layer types and no
          dead key makes. Every AltGr character is shown.
  signs   AltGr is the only way to type a sign people use: @ [ ] { } \\ | ~ # and the like, or
          the currency sign of the country. Shown are
            - what AltGr types on the Windows layout of the language. National keyboards have
              these characters printed on their keys. US-International is left out: no
              keyboard has its AltGr characters printed;
            - ASCII signs that no key types without AltGr;
            - the currency sign, quotation marks and letters of the language (cldr_writing.yaml);
            - Latin letters that a Latin layout has on AltGr only (Akan q x);
            - € ° § – …
  rare    everything else. Only the digit and symbol keys show their AltGr character, and a
          letter key only a letter of the language, or of a-z, that no other layer types.

altgr_use.yaml decides a class by hand, with the reason. What AltGr types comes from
shift_altgr.typed_levels(), the reference layouts of os_layouts.yaml.

At rest the hint is the AltGr character, while Shift is held the Shift+AltGr character. A key
with nothing on AltGr but a character on Shift+AltGr shows that one while Shift is held.

Some hints are for orientation and stay where AltGr types nothing: Latin letters and digits,
the digits of the script, and the `keep` languages. Run as a program it prints the class of
every layout. lang/scripts/gen_altgr_hints.py writes the cells.
"""
import os
import string
import sys
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "scripts")]
import check_legends_os as legends  # noqa: E402

SYSTEMS = ("windows", "linux", "macos")
CLASSES = ("common", "rare", "signs", "keep")
US_INTERNATIONAL = "00020409"
MIN_LETTERS = 3
ASCII_SIGNS = set(string.punctuation)
EVERYDAY = set("€°§–…")
ACCENTS = {"´": "\u0301", "`": "\u0300", "^": "\u0302", "¨": "\u0308", "~": "\u0303", "ˇ": "\u030C",
           "¸": "\u0327", "˛": "\u0328", "˘": "\u0306", "˙": "\u0307", "˝": "\u030B", "¯": "\u0304"}


def is_letter_key(row):
    return len(row) == 4 and row[3].isalpha()


class Use:
    """The classes and the characters of every layout. Reads the tables once."""

    def __init__(self):
        import shift_altgr
        self.typed = shift_altgr.typed_levels()
        self.contract = legends.load("os_layouts.yaml")["languages"]
        self.writing, self.decided = legends.load("cldr_writing.yaml"), legends.load("altgr_use.yaml")
        self.tabs, self.names = legends.tables(), legends.names_to_cp()
        self.over = legends.load("os_legends.yaml")

    def drawn(self, tag, os_name):
        return legends.drawn(tag, os_name, self.tabs[tag], self.tabs["en-US"], self.over, self.names)

    def _plain(self, tag, os_name):
        """(characters typed without AltGr, accents of the dead keys among them)"""
        plain = set()
        for v in self.drawn(tag, os_name).values():
            for c in (v["base"], v["shift"]):
                plain |= {c, legends.norm(c)} if c else set()
        # ^ ` ~ are dead keys only where the layout has another accent: not on a US layout.
        real = any(a in plain for a in ACCENTS if a not in "^`~")
        return plain, {ACCENTS[a] for a in ACCENTS if real and a in plain}

    def letters(self, tag, chars, plain, accents):
        """The letters of the language in `chars` that nothing without AltGr types."""
        out = set()
        for c in chars & set((self.writing[tag].get("letters") or "").split()):
            parts = unicodedata.normalize("NFD", c)
            if c not in plain and not (len(parts) == 2 and parts[0] in plain and parts[1] in accents):
                out.add(c)
        return out

    def classify(self, tag, os_name):
        """(class, reason), or (None, reason) for a layout that types nothing with AltGr."""
        own = self.decided.get(tag) or {}
        pairs = self.typed.get(tag, {}).get(os_name) or {}
        chars = {a for row, (a, _) in pairs.items() if a and row not in ("KC_NONUS_HASH", "KC_NONUS_BACKSLASH")}
        if os_name in own or "all" in own:
            word, why = own.get(os_name) or own["all"]
            return (word, why) if word == "keep" or pairs else (None, "AltGr types nothing, or no reference")
        if not chars:
            return None, "AltGr types nothing, or no reference"
        plain, accents = self._plain(tag, os_name)
        need = self.letters(tag, chars, plain, accents)
        if len(need) >= MIN_LETTERS:
            return "common", "letters only on AltGr: " + " ".join(sorted(need))
        signs = {c for c in chars if c in ASCII_SIGNS and c not in plain}
        signs |= {c for c in chars if c in (self.writing[tag].get("currency") or "") and c not in plain}
        if signs:
            return "signs", "signs only on AltGr: " + " ".join(sorted(signs))
        return "rare", "no letter and no everyday sign that only AltGr types"

    @staticmethod
    def _latin(plain):
        """a-z without a key of their own. A layout of another script with a Latin layer has none."""
        missing = set(string.ascii_lowercase) - plain
        return missing if len(missing) < 13 else set()

    def _everyday(self, tag, os_name):
        plain, _ = self._plain(tag, os_name)
        writing = self.writing[tag]
        out = {c for c in ASCII_SIGNS if c not in plain} | EVERYDAY | set(writing.get("quotes") or "")
        out |= self._latin(plain) | set(writing.get("currency") or "") | {c for c in (writing.get("letters") or "").split() if c not in plain}
        if (self.contract[tag].get("windows") or {}).get("klid") != US_INTERNATIONAL:
            out |= {a for a, _ in (self.typed.get(tag, {}).get("windows") or {}).values() if a}
        return out

    def wanted(self, tag, os_name):
        """{row: (character at rest, character while Shift is held)}, "" for no hint; only the
        keys that show something. None when the rule does not apply (`keep`, or no reference)."""
        word = self.classify(tag, os_name)[0]
        pairs = dict(self.typed.get(tag, {}).get(os_name) or {})
        for row, v in self.drawn(tag, os_name).items():
            # The Hindi 1 key shows १ and types it with AltGr only: a hint would repeat it.
            shown = {legends.norm(c) for c in (v["base"], v["shift"]) if c}
            if row in pairs:
                pairs[row] = tuple("" if legends.norm(c) in shown else c for c in pairs[row])
        if word in (None, "keep") or not pairs:
            return None if word == "keep" or not self.known(tag, os_name) else {}
        if word == "common":
            return {row: p for row, p in pairs.items() if any(p)}
        out = {}
        plain, accents = self._plain(tag, os_name)
        everyday = self._everyday(tag, os_name) if word == "signs" else \
            self._latin(plain) | self.letters(tag, {a for a, _ in pairs.values()}, plain, accents)
        for row, (altgr, both) in pairs.items():
            if word == "rare" and not is_letter_key(row):
                out[row] = (altgr, both)
            elif (altgr or both) in everyday:
                out[row] = (altgr, both)
        return out

    def known(self, tag, os_name):
        """The rows whose AltGr characters are known, also those that type nothing."""
        import shift_altgr
        return shift_altgr.known_rows(tag, os_name)


def main():
    use = Use()
    for tag in use.tabs:
        for os_name in SYSTEMS:
            word, why = use.classify(tag, os_name)
            print(f"{tag} {os_name}: {word or '-'}; {why}")


if __name__ == "__main__":
    main()
