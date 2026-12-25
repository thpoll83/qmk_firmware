"""The digits the keyboard types itself: AltGr and a number key, where the OS layout has no 1 to 0.

Some OS layouts type no ASCII digit on any main key (Thai on Windows, Bengali on Linux). There
the keyboard sends the keypad digit for AltGr and the number key, and the keycap shows the
digit as the AltGr hint (maintainer's decision, 2026-12-25). Every Windows layout and every
Linux layout of os_typed.yaml types 1 to 0 on the keypad.

The rule for one layout:

  - a digit counts as missing when no level of any main key types it;
  - a number key takes its own missing digit when AltGr types nothing there;
  - a character that AltGr types on such a key moves to Shift+AltGr (the rupee sign on 4). At
    most MOVED_MAX keys may lose their AltGr character this way: a layout that uses more of
    the number row with AltGr keeps it, and the Num layer types the digits.

macOS is left out: Persian, the one layout there that fits the rule, types its own digits on
the keypad too.

Nothing here is edited by hand. cog writes the table altgr_digits[] of lang_lut.c from
entries(); keys_com/user_lang_type.c types the digit. The legends are cells like all others.
typed() gives the checks and the other generators the layouts as they type with the keyboard.
"""
MOVED_MAX = 3
SYSTEMS = ("windows", "linux")
DIGITS = "1234567890"               # bit 0 of a mask is the key 1, bit 9 the key 0


def _quad(layout, digit):
    return (list(layout["keys"].get("KC_" + digit) or []) + [None] * 4)[:4]


def of_layout(layout):
    """{digit: the character that moves to Shift+AltGr, or None}; {} when the keyboard adds nothing."""
    seen = {c for quad in layout["keys"].values() for c in quad if c}
    for c in (layout.get("caps") or {}).values():
        seen |= set(c if isinstance(c, list) else [c])
    out = {}
    for digit in DIGITS:
        if digit in seen:
            continue
        base, shift, altgr, both = _quad(layout, digit)
        out[digit] = altgr if altgr and altgr not in (base, shift) else None
        if out[digit] and both and both not in (base, shift, altgr):
            return {}               # both levels are in use: the character has nowhere to go
    return out if sum(1 for c in out.values() if c) <= MOVED_MAX else {}


def typed(layouts):
    """os_typed.yaml with these digits on AltGr and the moved characters on Shift+AltGr."""
    out = dict(layouts)
    for os_name in SYSTEMS:
        out[os_name] = dict(layouts[os_name])
        for name, layout in layouts[os_name].items():
            keys = dict(layout["keys"])
            for digit, moved in of_layout(layout).items():
                base, shift, _, both = _quad(layout, digit)
                keys["KC_" + digit] = [base, shift, digit, moved or both]
            out[os_name][name] = {**layout, "keys": keys}
    return out


def entries(contract, layouts):
    """[(language tag, OS, mask of the digits, mask of the moved characters)]. `contract` is
    `languages` of os_layouts.yaml, `layouts` is os_typed.yaml."""
    out = []
    for tag, per_os in contract.items():
        for os_name in SYSTEMS:
            ref = per_os.get(os_name) or {}
            layout = layouts[os_name].get(ref.get("klid") or ref.get("xkb"))
            if not layout or ref.get("none") or ref.get("not_compared"):
                continue
            mine = of_layout(layout)
            if mine:
                out.append((tag, os_name, sum(1 << DIGITS.index(d) for d in mine),
                            sum(1 << DIGITS.index(d) for d, c in mine.items() if c)))
    return out
