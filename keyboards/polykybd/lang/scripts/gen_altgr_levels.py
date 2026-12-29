#!/usr/bin/env python3
"""Write lang/altgr_levels.yaml: what AltGr and Shift+AltGr type on each key, per OS.

The language tables have one AltGr cell per key. Many OS layouts type a second
character with Shift+AltGr (Option+Shift on macOS). This file lists both
characters for every key that has a Shift+AltGr character, so the keycap tuner
(PolyKybdHost/tools/gen_keycap_tuner.py) can offer a choice per OS: show the AltGr
character, the Shift+AltGr character, or both side by side. The firmware does not
read this file. The tuner's export writes the chosen AltGr cell: the language
table for Windows, lang/os_legends.yaml for Linux and macOS.

Sources, the same layouts the host selects and the OS audit used
(docs/lang/os-legends.md):
  windows  CLDR release-42 keyboards/windows/<locale>-t-k0-windows.xml
  linux    xkb through libxkbcommon, the layout the host picks
           (polyhost/input/xkb_variants.py, res/forced_country_match_linux.txt)
  macos    <name>.json files written by dump_macos_layout.py on a Mac, for the
           Apple layout in MAC below

    python3 gen_altgr_levels.py --cldr <cldr>/keyboards --mac-dump <dir> \\
        --host ../../../../../PolyKybdHost

Runs on Linux (libxkbcommon). An OS whose source is missing is left out.

The dump gives no line for a macOS key whose Option and Shift+Option characters are the
same, or that types nothing with Shift+Option. CLDR has these keys:

    python3 gen_altgr_levels.py --fill-macos --cldr <cldr>/keyboards

adds them to the file as it is. A CLDR layout is used when its name is the Apple name and
it agrees with 85 % of the keys the file has; for an Apple layout nobody dumped it gives
all keys.
"""
import argparse, ctypes, html, json, os, re, sys, unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
LANG_DIR = os.path.dirname(HERE)
LEVELS = ("base", "shift", "altgr", "shift+altgr")

# ISO key position -> keycode row of the language tables.
ISO_KC = {f"D{i:02}": f"KC_{c}" for i, c in enumerate("QWERTYUIOP", 1)}
ISO_KC.update({f"C{i:02}": f"KC_{c}" for i, c in enumerate("ASDFGHJKL", 1)})
ISO_KC.update({f"B{i:02}": f"KC_{c}" for i, c in enumerate("ZXCVBNM", 1)})
ISO_KC.update({f"E{i:02}": f"KC_{d}" for i, d in enumerate("1234567890", 1)})
ISO_KC.update({"E00": "KC_GRAVE", "E11": "KC_MINUS", "E12": "KC_EQUAL", "D11": "KC_LBRC",
               "D12": "KC_RBRC", "BKSL": "KC_BACKSLASH", "C10": "KC_SEMICOLON",
               "C11": "KC_QUOTE", "B08": "KC_COMMA", "B09": "KC_DOT", "B10": "KC_SLASH",
               "B00": "KC_NONUS_BACKSLASH"})
# The key beside Enter is BKSL on ANSI and C12 on ISO; the sources name it either
# way. The language tables have a row for each, with the same legends.
TWIN = {"KC_BACKSLASH": "KC_NONUS_HASH"}

# Dead keys: the spacing accent the key shows.
DEAD = {"acute": "´", "grave": "`", "circumflex": "^", "tilde": "~", "diaeresis": "¨",
        "cedilla": "¸", "ogonek": "˛", "caron": "ˇ", "breve": "˘", "abovedot": "˙",
        "doubleacute": "˝", "macron": "¯", "abovering": "˚",
        "iota": "ͺ", "abovecomma": "᾿", "abovereversedcomma": "῾"}
# The dead vowels of xkb et: dead_a, then ለ, types ላ. The key shows the letter that the vowel
# makes of አ, and with Shift, for the vowels after a w, the one that it makes of ከ (ኳ).
ETHIOPIC_DEAD = {"u": "ኡ", "i": "ኢ", "a": "ኣ", "e": "ኤ", "SCHWA": "እ", "capital_schwa": "እ",
                 "o": "ኦ", "U": "ኵ", "I": "ኲ", "A": "ኳ", "E": "ኴ", "O": "ኰ"}
DEAD |= ETHIOPIC_DEAD


def nfc(s):
    return unicodedata.normalize("NFC", s) if s else s


# ── Linux: xkb through libxkbcommon ──────────────────────────────────────────
EVDEV = {"E00": 49, "E11": 20, "E12": 21, "D11": 34, "D12": 35, "BKSL": 51,
         "C10": 47, "C11": 48, "B08": 59, "B09": 60, "B10": 61, "B00": 94}
EVDEV.update({f"E{i:02}": 9 + i for i in range(1, 11)})
EVDEV.update({f"D{i:02}": 23 + i for i in range(1, 11)})
EVDEV.update({f"C{i:02}": 37 + i for i in range(1, 10)})
EVDEV.update({f"B{i:02}": 51 + i for i in range(1, 8)})
SPACE = {"A03": 65}         # only Xkb.layout() reads it: a few layouts type a sign with it


class Layout(dict):
    """{iso: {level: text}}, plus `dead`: the characters the layout's dead keys type
    (the dead key, then a base key). A letter in `dead` is on another layer."""
    dead = frozenset()


COMPOSE = "/usr/share/X11/locale/en_US.UTF-8/Compose"


def compose_dead(names):
    """The results of every two-key Compose sequence <dead_x> <key> for the dead
    keysyms in `names`: what those dead keys type on Linux."""
    out = set()
    if not names or not os.path.exists(COMPOSE):
        return out
    rx = re.compile(r'^<(dead_\w+)>\s+<\w+>\s*:\s*"([^"]+)"')
    with open(COMPOSE, encoding="utf-8") as f:
        for line in f:
            m = rx.match(line)
            if m and m.group(1) in names:
                out.add(nfc(m.group(2)))
    return out


class Xkb:
    class Names(ctypes.Structure):
        _fields_ = [(n, ctypes.c_char_p) for n in ("rules", "model", "layout", "variant", "options")]

    def __init__(self):
        X = self.X = ctypes.cdll.LoadLibrary("libxkbcommon.so.0")
        X.xkb_context_new.restype = ctypes.c_void_p
        X.xkb_keymap_new_from_names.restype = ctypes.c_void_p
        X.xkb_keymap_new_from_names.argtypes = [ctypes.c_void_p, ctypes.POINTER(self.Names), ctypes.c_int]
        X.xkb_state_new.restype = ctypes.c_void_p
        X.xkb_state_new.argtypes = [ctypes.c_void_p]
        X.xkb_state_unref.argtypes = [ctypes.c_void_p]
        X.xkb_keymap_mod_get_index.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        X.xkb_keymap_mod_get_index.restype = ctypes.c_uint32
        X.xkb_state_update_mask.argtypes = [ctypes.c_void_p] + [ctypes.c_uint32] * 6
        X.xkb_state_key_get_one_sym.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        X.xkb_state_key_get_one_sym.restype = ctypes.c_uint32
        X.xkb_keysym_to_utf32.argtypes = [ctypes.c_uint32]
        X.xkb_keysym_to_utf32.restype = ctypes.c_uint32
        X.xkb_keysym_get_name.argtypes = [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_size_t]
        self.ctx = X.xkb_context_new(0)

    def text(self, sym):
        if not sym:
            return None
        cp = self.X.xkb_keysym_to_utf32(sym)
        if cp:
            return nfc(chr(cp))
        buf = ctypes.create_string_buffer(64)
        self.X.xkb_keysym_get_name(sym, buf, 64)
        name = buf.value.decode()
        return DEAD.get(name[5:]) if name.startswith("dead_") else None

    def caps(self, lay, variant):
        """{iso: text} of the keys while Caps Lock is on, or None without the layout."""
        X = self.X
        names = self.Names(b"evdev", b"pc105", lay.encode(), (variant or "").encode(), b"")
        km = X.xkb_keymap_new_from_names(self.ctx, ctypes.byref(names), 0)
        if not km:
            return None
        st = X.xkb_state_new(km)
        X.xkb_state_update_mask(st, 0, 0, 1 << X.xkb_keymap_mod_get_index(km, b"Lock"), 0, 0, 0)
        out = {iso: self.text(X.xkb_state_key_get_one_sym(st, code)) for iso, code in EVDEV.items()}
        X.xkb_state_unref(st)
        return out

    def layout(self, lay, variant):
        X = self.X
        names = self.Names(b"evdev", b"pc105", lay.encode(), (variant or "").encode(), b"")
        km = X.xkb_keymap_new_from_names(self.ctx, ctypes.byref(names), 0)
        if not km:
            return None
        shift = 1 << X.xkb_keymap_mod_get_index(km, b"Shift")
        l3 = 1 << X.xkb_keymap_mod_get_index(km, b"Mod5")
        out, dead = Layout(), set()
        buf = ctypes.create_string_buffer(64)
        for lvl, mask in zip(LEVELS, (0, shift, l3, shift | l3)):
            st = X.xkb_state_new(km)
            X.xkb_state_update_mask(st, mask, 0, 0, 0, 0, 0)
            for iso, code in (EVDEV | SPACE).items():
                sym = X.xkb_state_key_get_one_sym(st, code)
                out.setdefault(iso, {})[lvl] = self.text(sym)
                if sym:
                    X.xkb_keysym_get_name(sym, buf, 64)
                    if buf.value.startswith(b"dead_"):
                        dead.add(buf.value.decode())
            X.xkb_state_unref(st)
        out.dead = frozenset(compose_dead(dead))
        return out


def linux_picker(host):
    sys.path.insert(0, host)
    from polyhost.input.xkb_variants import XKB_VARIANTS
    layouts, sec = set(), None
    for line in open("/usr/share/X11/xkb/rules/evdev.lst"):
        if line.startswith("!"):
            sec = line.split()[1]
        elif sec == "layout" and line.strip():
            layouts.add(line.split()[0])
    forced = {}
    for line in open(os.path.join(host, "polyhost/res/forced_country_match_linux.txt")):
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            a, b = line.split("=", 1)
            forced.setdefault(a.strip(), []).extend(x.strip() for x in b.split(","))

    def pick(tag):
        lang, country = tag.split("-")
        if tag in XKB_VARIANTS:
            return XKB_VARIANTS[tag]
        for c in [country.lower()] + forced.get(country.lower(), []) + [lang]:
            if c in layouts:
                return (c, "")
        return None
    return pick


# ── Windows: CLDR release-42 ──────────────────────────────────────────────────
CLDR_LEVEL = {frozenset(): "base", frozenset({"shift"}): "shift",
              frozenset({"altR"}): "altgr", frozenset({"ctrl", "alt"}): "altgr",
              frozenset({"altR", "shift"}): "shift+altgr",
              frozenset({"ctrl", "alt", "shift"}): "shift+altgr"}
CLDR_ALIAS = {"nn": "nb", "es-MX": "es-419", "es-AR": "es-419", "es-CO": "es-419",
              "es-PE": "es-419", "es-VE": "es-419", "es-CL": "es-419", "pt-BR": "pt"}
# Languages whose Windows layout is a variant file of their locale (the name without
# ".xml"). Windows installs Arabic (102) AZERTY for the three Maghreb cultures
# (learn.microsoft.com, "Default input locales for Windows language packs").
CLDR_FILE = {t: "ar-t-k0-windows-azerty" for t in ("ar-DZ", "ar-MA", "ar-TN")}
CLDR_FILE.update({"rl-RS": "sr-Latn-t-k0-windows", "tf-TR": "tr-t-k0-windows-legacy",
                  "bp-BG": "bg-t-k0-windows-qwerty-legacy", "gp-GR": "el-POLYTON-t-k0-windows"})


# The key maps of the CLDR macOS files: the modifiers that must be held
CLDR_MAC_LEVEL = {"base": [set()], "shift": [{"shift"}], "altgr": [{"opt"}, {"optL"}],
                  "shift+altgr": [{"opt", "shift"}, {"optL", "shiftL"}]}


def cldr_level(mods):
    if mods is None:
        return "base"
    for alt in mods.split():
        req = frozenset(t for t in alt.split("+") if not t.endswith("?"))
        if req in CLDR_LEVEL:
            return CLDR_LEVEL[req]
    return None


def cldr_layout(root, tag):
    lang, country = tag.split("-")
    names = [f"{c}-t-k0-windows" for c in (CLDR_ALIAS.get(tag), tag, CLDR_ALIAS.get(lang), lang) if c]
    for name in [CLDR_FILE[tag]] if tag in CLDR_FILE else names:
        p = os.path.join(root, "windows", f"{name}.xml")
        if os.path.exists(p):
            break
    else:
        return None, None
    src = open(p, encoding="utf-8").read()
    out = Layout()
    out.dead = frozenset(nfc(html.unescape(t)) for t in re.findall(r'<transform from="[^"]*" to="([^"]*)"', src))
    for m in re.finditer(r'<keyMap(?:\s+modifiers="([^"]*)")?\s*>(.*?)</keyMap>', src, re.S):
        lvl = cldr_level(m.group(1))
        if not lvl:
            continue
        for k in re.finditer(r'<map iso="(\w+)" to="([^"]*)"', m.group(2)):
            iso = "BKSL" if k.group(1) == "C12" else k.group(1)
            to = re.sub(r"\\u\{([0-9A-Fa-f]+)\}", lambda x: chr(int(x.group(1), 16)),
                        html.unescape(k.group(2)))
            out.setdefault(iso, {}).setdefault(lvl, nfc(to))
    return name, out


# ── macOS: dump_macos_layout.py output ────────────────────────────────────────
MAC = {
 "en-US":"US","de-DE":"German","fr-FR":"French","es-ES":"Spanish-ISO","pt-PT":"Portuguese","it-IT":"Italian",
 "tr-TR":"Turkish-QWERTY-PC","ar-SA":"Arabic","el-GR":"Greek","uk-UA":"Ukrainian-PC","ru-RU":"RussianWin",
 "be-BY":"Byelorussian","kk-KZ":"Kazakh","bg-BG":"Bulgarian","pl-PL":"PolishPro","ro-RO":"Romanian-Standard",
 "nl-NL":"Dutch","he-IL":"Hebrew","sv-SE":"Swedish","fi-FI":"Finnish","nn-NO":"Norwegian","nb-NO":"Norwegian",
 "da-DK":"Danish","hu-HU":"Hungarian","cs-CZ":"Czech","hr-HR":"Croatian-PC","sk-SK":"Slovak","lt-LT":"Lithuanian",
 "lv-LV":"Latvian","et-EE":"Estonian","pt-BR":"Brazilian-ABNT2","sr-RS":"Serbian","mk-MK":"Macedonian",
 "fa-IR":"Persian","hi-IN":"Devanagari","mr-IN":"Marathi","ne-NP":"Nepali","mn-MN":"Mongolian-Cyrillic",
 "ur-PK":"Urdu","en-GB":"British-PC","es-MX":"LatinAmerican","de-CH":"SwissGerman","fr-BE":"Belgian",
 "fr-CA":"CanadianFrench-PC","th-TH":"Thai","bn-IN":"Bangla","te-IN":"Telugu","ta-IN":"Tamil99",
 "ka-GE":"Georgian-QWERTY","hy-AM":"Armenian-HMQWERTY","az-AZ":"Azeri","is-IS":"Icelandic","vi-VN":"Vietnamese",
 "en-AU":"Australian","en-NZ":"NewZealand","mi-NZ":"Maori","sm-WS":"Samoan","hw-US":"Hawaiian",
 "ar-EG":"Arabic","am-ET":"Geez-QWERTY","yo-NG":"Yoruba","ha-NG":"Hausa","ig-NG":"Igbo","ar-MA":"Arabic-AZERTY",
 "ar-IQ":"Arabic","ku-IQ":"Kurdish-Sorani","ku-TR":"Kurdish-Kurmanji","uz-UZ":"US","en-CA":"Canadian",
 "de-AT":"Austrian","nl-BE":"Belgian","ca-ES":"Spanish-ISO","en-IE":"Irish","bs-BA":"Croatian-PC",
 "fr-CH":"SwissFrench","sl-SI":"Slovenian","fo-FO":"Faroese","ky-KG":"Kyrgyz-Cyrillic","tg-TJ":"Tajik-Cyrillic",
 "to-TO":"Tongan","eu-ES":"Spanish-ISO","gl-ES":"Spanish-ISO","rm-CH":"SwissGerman","cy-GB":"Welsh",
 "ga-IE":"Irish","mt-MT":"Maltese","lb-LU":"SwissFrench","se-NO":"NorthernSami","ps-AF":"AfghanPashto",
 "iu-CA":"Inuktitut-Nunavut","ck-US":"Cherokee-Nation","sq-AL":"Albanian","br-FR":"French","ro-MD":"Romanian-Standard",
 "tk-TM":"Turkmen","tt-RU":"RussianWin","ba-RU":"RussianWin","wo-SN":"French","nv-US":"Navajo",
 "bn-BD":"Bangla","en-IN":"ABC-India","ja-JP":"US","ja-US":"US","ko-KR":"2SetHangul","zh-CN":"US","zh-TW":"US","zh-HK":"US",
}
for t in ("es-AR es-CO es-PE es-VE es-CL es-EC es-GT es-DO es-BO es-PY es-CR es-SV es-HN es-PA es-UY es-NI gn-PY qu-PE ay-BO nh-MX").split():
    MAC.setdefault(t, "LatinAmerican")
for t in "ar-AE ar-SY ar-JO ar-LB ar-YE ar-KW ar-OM ar-PS ar-QA ar-BH ar-SD ar-LY".split():
    MAC.setdefault(t, "Arabic")
for t in "ar-DZ ar-TN".split():
    MAC.setdefault(t, "Arabic-AZERTY")
MAC.update({"rl-RS": "Serbian-Latin", "tf-TR": "Turkish-Standard", "bp-BG": "Bulgarian-Phonetic",
            "gp-GR": "GreekPolytonic"})
for t in "fr-CD fr-CI fr-CM fr-SN fr-MG fr-NC ty-PF".split():
    MAC.setdefault(t, "French")
for t in ("id-ID fj-FJ tl-PH en-ZA af-ZA sw-KE en-NG ms-MY en-PG en-GH en-UG en-ZM sw-TZ en-PK en-PH en-SG en-LK "
          "en-GU en-SB en-VU en-FM cr-CA zu-ZA xh-ZA so-SO rw-RW jv-ID su-ID").split():
    MAC.setdefault(t, "US")
for t in "pt-AO pt-MZ".split():
    MAC.setdefault(t, "Portuguese")



def mac_layout(dump_dir, tag):
    name = MAC.get(tag)
    p = name and os.path.join(dump_dir, name + ".json")
    if not p or not os.path.exists(p):
        return None, None
    out = Layout()
    dump = json.load(open(p, encoding="utf-8"))
    out.dead = frozenset(nfc(v) for d in dump.get("dead_keys", []) for v in d["results"].values() if v)
    for k in dump["keys"]:
        iso = "BKSL" if k["iso"] == "C12" else k["iso"]
        lv = {}
        for lvl, field in zip(LEVELS, ("base", "shift", "option", "shift+option")):
            v = k.get(field)
            if v and v.startswith("DEAD:"):
                v = v[5:] or None          # the accent the dead key shows
            lv[lvl] = nfc(v) if v else None
        out[iso] = lv
    return name, out


def cldr_mac(root, source):
    """{iso: {level: text}} of every CLDR macOS layout with the Apple name `source`."""
    plain = lambda n: re.sub(r"[^a-z0-9]", "", n.lower())
    want = {"Arabic-AZERTY": "arabicnorthafrica"}.get(source, plain(source))
    out = []
    for name in sorted(os.listdir(os.path.join(root, "osx"))):
        if not name.endswith(".xml") or name.startswith("_"):
            continue
        src = open(os.path.join(root, "osx", name), encoding="utf-8").read()
        if want not in {plain(n) for n in re.findall(r'<name value="([^"]+)"', src)[:1]}:
            continue
        lay = Layout()
        for lvl, held in CLDR_MAC_LEVEL.items():
            for m in re.finditer(r'<keyMap(?:\s+modifiers="([^"]*)")?\s*>(.*?)</keyMap>', src, re.S):
                keys = [{t for t in alt.split("+") if t and not t.endswith("?")}
                        for alt in (m.group(1) or "").split()] or [set()]
                if any(k in held for k in keys):
                    for iso, to in re.findall(r'<map iso="(\w+)" to="([^"]*)"', m.group(2)):
                        to = re.sub(r"\\u\{([0-9A-Fa-f]+)\}", lambda x: chr(int(x.group(1), 16)), html.unescape(to))
                        lay.setdefault("BKSL" if iso == "C12" else iso, {})[lvl] = nfc(to)
                    break
        out.append((name, lay))
    return out


def fill_macos(cldr, path, table, cache):
    """Add the macOS keys that the dump has no line for (see the module text)."""
    import yaml
    text = open(path, encoding="utf-8").read()
    have = yaml.safe_load(text)
    contract = yaml.safe_load(open(os.path.join(LANG_DIR, "os_layouts.yaml"), encoding="utf-8"))["languages"]
    lines, n = text.rstrip("\n").split("\n"), 0
    for tag, entry in contract.items():
        source = (entry.get("macos") or {}).get("source")
        old = {k: v for k, v in ((have.get(tag) or {}).get("macos") or {}).items() if k.startswith("KC_")}
        best = None
        for name, lay in cldr_mac(cldr, source) if source else ():
            keys = {}
            for iso, kc in ISO_KC.items():
                a, s = printable(lay.get(iso, {}).get("altgr")), printable(lay.get(iso, {}).get("shift+altgr"))
                typed = [printable(lay.get(iso, {}).get(lv)) for lv in ("base", "shift")]
                a, s = None if a in typed else a, None if s in typed else s
                if a or s:
                    for k in (kc, TWIN.get(kc)):
                        if k:
                            keys[k] = {"altgr": a or "", "shift_altgr": s or ""}
            same = sum(keys.get(k, {}).get("altgr") == v["altgr"] for k, v in old.items())
            if same >= 0.85 * len(old) and (best is None or same > best[0]):
                best = (same, name, keys, lay)
        if not best:
            continue
        _, name, keys, lay = best
        new = [f"    {k}: {{altgr: {q(v['altgr'])}, shift_altgr: {q(v['shift_altgr'])}}}"
               for k, v in keys.items() if k not in old]
        if not new:
            continue
        n += len(new)
        # the lines of this language, up to the next one
        at = next((i for i, ln in enumerate(lines) if ln == f"{tag}:"), None)
        if at is None:
            lines += ["", f"{tag}:"]
            at = len(lines) - 1
        end = next((i for i in range(at + 1, len(lines)) if lines[i] and not lines[i].startswith(" ")), len(lines))
        while not lines[end - 1].strip():
            end -= 1
        if old:                      # macOS is the last block of a language
            new.insert(0, f"    # the same with Shift, or nothing with Shift: CLDR 42 {name[:-4]}")
        else:
            alphabet = exemplars(cache, tag)
            text, need, caps = note(tag, "macos", lay, {k: v for k, v in keys.items() if v["shift_altgr"]}, alphabet)
            use = usage(table, tag, "macos", need, caps, unrated=alphabet is None)
            if use is None:
                sys.exit(f"altgr_usage.yaml has no answer for {tag} macos (nothing was written)")
            new[:0] = [f"  macos:  # Apple {source}, CLDR 42 {name[:-4]}", f"    usage: {q(use[0])}",
                       f"    note: {q('Everyday use: ' + use[0] + '. ' + use[1] + ' ' + text)}"]
        lines[end:end] = new
    write_text(path, "\n".join(lines) + "\n")
    print(f"{path}: {n} macOS keys added")


def write_text(path, text):
    with open(path + ".tmp", "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(path + ".tmp", path)   # an interrupted run leaves the old file


def printable(s):
    """A level's text, or None for nothing drawable (control chars, space)."""
    if not s or not s.strip():
        return None
    if any(unicodedata.category(ch) in ("Cc", "Cf") for ch in s):
        return None
    return s


def choices(lay):
    """{keycode: {altgr, shift_altgr}} for keys with a Shift+AltGr character that
    differs from the AltGr one. A level that repeats the base or Shift character is
    no AltGr character: xkb reports level 1 or 2 for keys without level 3 or 4."""
    out = {}
    for iso, kc in ISO_KC.items():
        lv = lay.get(iso)
        if not lv:
            continue
        a, s = printable(lv.get("altgr")), printable(lv.get("shift+altgr"))
        if a in (lv.get("base"), lv.get("shift")):
            a = None
        if s in (lv.get("base"), lv.get("shift")):
            s = None
        if not s or s == a:
            continue
        for k in (kc, TWIN.get(kc)):
            if k:
                out[k] = {"altgr": a or "", "shift_altgr": s}
    return out


# PolyKybd's private codes (iso_lang_country.PRIVATE_LANGS) -> the CLDR locale
CLDR_LOCALE = {"hw": "haw", "ck": "chr", "zg": "zgh", "nq": "nqo", "nh": "nhe"}


UNAVAILABLE = "unavailable"   # exemplars(): the download failed, nothing is known


def exemplars(cache, tag):
    """The lower-case letters of the language's main CLDR alphabet (cldr-json
    characters.json, exemplarCharacters); None when CLDR has none (HTTP 404); or
    UNAVAILABLE when the download failed. Downloads into `cache` once; a failed
    download is not cached, so the next run tries again."""
    import urllib.error
    import urllib.request
    lang, country = tag.split("-")
    lang = CLDR_LOCALE.get(lang, lang)
    for loc in (f"{lang}-{country}", lang):
        path = os.path.join(cache, loc + ".json")
        if not os.path.exists(path):
            url = ("https://raw.githubusercontent.com/unicode-org/cldr-json/main/cldr-json/"
                   f"cldr-misc-full/main/{loc}/characters.json")
            try:
                with urllib.request.urlopen(url, timeout=20) as r:
                    data = r.read()
                json.loads(data)
            except urllib.error.HTTPError as e:
                if e.code != 404:
                    return UNAVAILABLE
                data = b"{}"              # CLDR has no such locale: cache the absence
            except (OSError, ValueError):
                return UNAVAILABLE        # network or a broken reply: try again next run
            with open(path, "wb") as f:
                f.write(data)
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
        main = (d.get("main") or {}).get(loc)
        if main:
            return parse_exemplars(main["characters"]["exemplarCharacters"])
    return None


def parse_exemplars(s):
    """CLDR UnicodeSet text '[a b {ch} c-f]' -> set of lower-case strings."""
    s = s.strip()[1:-1]
    out, i, toks = set(), 0, []
    while i < len(s):
        ch = s[i]
        if ch == "{":
            j = s.index("}", i)
            toks.append(s[i + 1:j]); i = j + 1
        elif ch == "\\" and i + 1 < len(s):
            if s[i + 1] == "u":
                toks.append(chr(int(s[i + 2:i + 6], 16))); i += 6
            else:
                toks.append(s[i + 1]); i += 2
        elif ch.isspace():
            i += 1
        else:
            toks.append(ch); i += 1
    k = 0
    while k < len(toks):
        if k + 2 < len(toks) and toks[k + 1] == "-" and len(toks[k]) == 1 and len(toks[k + 2]) == 1:
            out.update(chr(c) for c in range(ord(toks[k]), ord(toks[k + 2]) + 1)); k += 3
        else:
            out.add(toks[k]); k += 1
    return {nfc(t).lower() for t in out}


def note(tag, os_name, lay, keys, alphabet):
    """(line, need, caps): what Shift+AltGr types on this layout, sorted by the
    language's alphabet. need: a letter of the alphabet that no other layer or dead
    key types; caps: a capital of a base-layer letter, or a letter a dead key also
    types. The everyday-use answer for these comes from altgr_usage.yaml."""
    dead = set(getattr(lay, "dead", ()))
    others, plain = set(dead), set()
    for lv in lay.values():
        plain.update(lv[l] for l in ("base", "shift") if lv.get(l))
        for lvl in ("base", "shift", "altgr"):
            if lv.get(lvl):
                others.add(lv[lvl])
    seen, need, caps, foreign, sym = set(), [], [], [], []
    by_dead = False             # a letter of the language that a dead key also types
    n = 0                       # key positions; KC_NONUS_HASH repeats KC_BACKSLASH
    for kc, v in keys.items():
        c = v["shift_altgr"]
        if kc == "KC_NONUS_HASH":
            continue
        n += 1
        if c in seen:            # one character on two keys is counted once below
            continue
        seen.add(c)
        low = c.lower()
        # exact case: Ą is needed even though ą is on the AltGr layer
        rated = alphabet is not None and alphabet is not UNAVAILABLE
        if rated and low in alphabet and c in dead:
            by_dead = True
        if rated and low in alphabet and c not in others:
            # the capital of a base-layer letter (ẞ for ß) is a rare need
            (caps if c != low and low in plain else need).append(c)
        elif all(unicodedata.category(ch)[0] in "LM" for ch in c):
            foreign.append(c)
        else:
            sym.append(c)
    show = lambda cs: " ".join(cs[:6]) + (" …" if len(cs) > 6 else "")
    parts = []
    if need:
        parts.append(f"{len(need)} letter(s) of the {tag} alphabet found on no other layer ({show(need)})")
    if caps:
        parts.append(f"{len(caps)} capital(s) of base letters ({show(caps)})")
    if foreign:
        parts.append(f"{len(foreign)} other letter(s) or mark(s) ({show(foreign)})")
    if sym:
        parts.append(f"{len(sym)} symbol(s) ({show(sym)})")
    # the everyday-use answer (altgr_usage.yaml) goes in front of this line; only a
    # missing alphabet is said here, because it is why `need` is empty
    verdict = ""
    if alphabet is UNAVAILABLE:
        verdict = " The CLDR alphabet could not be downloaded, so the letters are not sorted."
    elif alphabet is None:
        verdict = " CLDR has no alphabet for this language, so the letters are not sorted."
    return f"Shift+AltGr on {n} key(s): " + "; ".join(parts) + "." + verdict, bool(need), bool(caps or by_dead)


USAGE_LEVELS = ("daily", "often", "sometimes", "rarely", "no")


def load_usage(path):
    """altgr_usage.yaml: {lang: {windows|linux|macos|all: [level, sentence]}}."""
    import yaml
    with open(path, encoding="utf-8") as f:
        data = yaml.safe_load(f) or {}
    for tag, per_os in data.items():
        for os_name, v in per_os.items():
            if os_name not in ("windows", "linux", "macos", "all") or len(v) != 2 \
                    or v[0] not in USAGE_LEVELS:
                sys.exit(f"{path}: {tag}.{os_name}: want [{'|'.join(USAGE_LEVELS)}, sentence]")
    return data


def usage(table, tag, os_name, need, caps, unrated=False):
    """The everyday-use answer [level, sentence] for one layout on one OS. An
    `all` answer is about the language's letters, so it applies only where
    Shift+AltGr types some (need, or caps: a capital or a dead-key letter), or
    where CLDR has no alphabet to tell (unrated). Both need a person's answer."""
    per_os = table.get(tag, {})
    if os_name in per_os:
        return per_os[os_name]
    if "all" in per_os and (need or caps or unrated):
        return per_os["all"]
    if need or unrated:
        return None              # main() stops: a person must judge these letters
    if caps:
        return ["rarely", "Only capitals of base-layer letters, or letters a dead key also types."]
    return ["no", "Only symbols and letters of other languages."]


def langs():
    """Layout codes in table order, from lang/lut/key_lut/NNN-<code>.yaml."""
    names = sorted(f for f in os.listdir(os.path.join(LANG_DIR, "lut", "key_lut"))
                   if re.match(r"\d+-.*\.yaml$", f))
    out = []
    for f in names:
        code = f.split("-", 1)[1][:-5]
        lang, country = code.split("-")
        out.append(f"{lang}-{country.upper()}")
    return out


def q(s):
    return json.dumps(s, ensure_ascii=False)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--cldr", help="CLDR release-42 keyboards/ directory (windows/ inside)")
    ap.add_argument("--mac-dump", help="directory of dump_macos_layout.py <name>.json files")
    ap.add_argument("--host", default=os.path.join(LANG_DIR, *[".."] * 4, "PolyKybdHost"),
                    help="PolyKybdHost checkout (the Linux layout choice)")
    ap.add_argument("--exemplars", default=os.path.join(os.path.expanduser("~"), ".cache", "cldr-exemplars"),
                    help="download cache for the CLDR alphabets (cldr-json characters.json)")
    ap.add_argument("--out", default=os.path.join(LANG_DIR, "altgr_levels.yaml"))
    ap.add_argument("--fill-macos", action="store_true",
                    help="only add the macOS keys the dump has no line for, from --cldr")
    a = ap.parse_args()

    # A source given on the command line must exist: a mistyped path would otherwise
    # write a file without that OS and look like success.
    if a.cldr is not None and (not a.cldr or not os.path.isdir(os.path.join(a.cldr, "windows"))):
        sys.exit(f"--cldr: {a.cldr!r} has no windows/ directory")
    if a.mac_dump is not None and (not a.mac_dump or not os.path.isdir(a.mac_dump)):
        sys.exit(f"--mac-dump: {a.mac_dump!r} is not a directory")
    os.makedirs(a.exemplars, exist_ok=True)
    if a.fill_macos:
        if not a.cldr or not os.path.isdir(os.path.join(a.cldr, "osx")):
            sys.exit("--fill-macos needs --cldr with an osx/ directory")
        return fill_macos(a.cldr, a.out, load_usage(os.path.join(LANG_DIR, "altgr_usage.yaml")), a.exemplars)
    xkb = pick = None
    host = os.path.abspath(a.host)
    if not os.path.isfile(os.path.join(host, "polyhost", "input", "xkb_variants.py")):
        print(f"linux: skipped (no PolyKybdHost checkout at {host})", file=sys.stderr)
    else:
        try:
            xkb = Xkb()
        except OSError as e:
            print(f"linux: skipped ({e})", file=sys.stderr)
        else:
            pick = linux_picker(host)

    table = load_usage(os.path.join(LANG_DIR, "altgr_usage.yaml"))
    missing = []
    lines = [
        "# What AltGr and Shift+AltGr type on each key, per OS: the choices the keycap",
        "# tuner offers for a key's AltGr legend. Only keys with a Shift+AltGr character",
        "# are listed; on macOS also the other keys, from CLDR (--fill-macos). Each OS has",
        "# `usage`, how often everyday writing needs Shift+AltGr, and a note with the reason",
        "# (lang/altgr_usage.yaml) and the characters sorted by the language's CLDR alphabet.",
        "# The firmware does not read this file. Generated by",
        "# lang/scripts/gen_altgr_levels.py; do not edit by hand.",
    ]
    n = 0
    for tag in langs():
        per_os = {}
        if a.cldr:
            src, lay = cldr_layout(a.cldr, tag)
            if lay:
                per_os["windows"] = (src, choices(lay), lay)
        if pick:
            p = pick(tag)
            lay = p and xkb.layout(*p)
            if lay:
                per_os["linux"] = (f"xkb {p[0]}({p[1]})" if p[1] else f"xkb {p[0]}", choices(lay), lay)
        if a.mac_dump:
            src, lay = mac_layout(a.mac_dump, tag)
            if lay:
                per_os["macos"] = (f"Apple {src}", choices(lay), lay)
        per_os = {k: v for k, v in per_os.items() if v[1]}
        if not per_os:
            continue
        alphabet = exemplars(a.exemplars, tag)
        if alphabet is UNAVAILABLE:
            # no rating can be derived; writing one would turn "unknown" into "no"
            sys.exit(f"{tag}: the CLDR alphabet could not be downloaded; run again "
                     "(nothing was written)")
        lines.append("")
        lines.append(f"{tag}:")
        for os_name in ("windows", "linux", "macos"):
            if os_name not in per_os:
                continue
            src, keys, lay = per_os[os_name]
            lines.append(f"  {os_name}:  # {src}")
            text, need, caps = note(tag, os_name, lay, keys, alphabet)
            use = usage(table, tag, os_name, need, caps, unrated=alphabet is None)
            if use is None:
                missing.append(f"{tag} {os_name}")
                use = ["rarely", "NOT JUDGED"]
            lines.append(f"    usage: {q(use[0])}")
            lines.append(f"    note: {q('Everyday use: ' + use[0] + '. ' + use[1] + ' ' + text)}")
            for kc, v in keys.items():
                lines.append(f"    {kc}: {{altgr: {q(v['altgr'])}, shift_altgr: {q(v['shift_altgr'])}}}")
                n += 1
    if missing:
        sys.exit("altgr_usage.yaml has no answer for these layouts, whose Shift+AltGr "
                 "types letters of the language: " + ", ".join(missing))
    write_text(a.out, "\n".join(lines) + "\n")
    print(f"wrote {a.out}: {n} keys")


if __name__ == "__main__":
    main()
