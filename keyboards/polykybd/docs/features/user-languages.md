# User language slots

Three keycap languages that the host defines at run time (HID cmd 51, protocol v41;
language tags and fixed numbers since v48). The format is in `base/user_lang_store.h`,
the code in `keys_com/user_lang.c`, the language-number rules in `keys_com/user_lang.h`.
The DOOM monolith leaves them out.

The slots have the fixed language numbers 8189, 8190 and 8191 (protocol v49,
`base/lang_num.h`; 252, 253 and 254 before). Adding built-in languages never moves
them, so the built-in languages end at 8188 at most (a static assert in
`keys_com/user_lang.h`). The EEPROM and the language recents keep the old numbers
252..254 as the byte form of a slot. A slot written by firmware v41..v47 (header
version 1) reads as empty; a version 2 slot (v48) still reads.

## What a slot holds

- The same 54 keys as a built-in language (A-Z, 1-0, the punctuation keys, the key
  left of Z) and four legends per key in the built-in order: normal, Shift, Caps,
  AltGr.
- Each legend is up to three codepoints (a letter and up to two combining marks).
  Codepoints below U+0020 are refused: in the built-in tables those are placement
  codes. There are no per-slot legend offsets.
- Empty legends work as in a built-in language. A key with an empty normal legend
  takes its normal legend from en-US, and the slot's Shift and Caps legends still
  apply (en-US fills the empty ones). A key with a normal legend and an empty Shift
  legend shows the normal legend with Shift held. An empty Caps legend means "Caps
  acts as Shift", except on a key with an empty normal legend where en-US has a Caps
  legend: that key shows the en-US one. An empty AltGr legend shows no AltGr preview.
- A 9-byte language tag, as in cmd 53: language (2 or 3 letters), an optional script,
  the country ("haw-US", "sr-Latn-RS"). The key and the status OLED show it as
  "haw-US", without the script.
- No 4-character code of its own. On cmd 7, 9 and 27 an override has its built-in's
  code, and a slot with a new language the fixed code of its slot: "qaZZ", "qbZZ",
  "qcZZ" (`ulang_slot_code`; "qa".."qc" and "ZZ" are private-use codes in
  `lang/iso_lang_country.py`). The host reads the tag with cmd 53 op 3, which lists
  the same slots as op 0 in the same order.

## New language or override

- **New language**: no built-in language may have the tag. The slot is appended to the
  cmd 27 list with its fixed code. It shows the flag of a built-in from the same country. With none, the
  key shows an outline flag with the wave of the flag glyphs and the slot number 1..3
  in bold italic, and the tag beside it, also without a font pack. Both are generated
  by `dev/tools/gen_slot_flag.py` into `keys_com/slot_flag_art.h` (`--check` reports a
  stale header). It has no IME family and uses en-US legend offsets.
  It is on no region tab. The language layer shows it on a user language key
  (`LUSER(n)`, `keys_com/lang_layer.c`): key n shows slot n when it holds a
  language that is not an override, and is blank and inert otherwise. The key is fixed
  to its slot on purpose: while a slot uploads, the halves disagree on it, and a count
  of filled slots would make a key show one language and select another. For the same
  reason the master treats the key as empty until the other half's copy of the slot
  matched a CHECK (`user_lang_halves_agree()`): after a commit that replaces a slot,
  and for the first 4 s after boot, the key does nothing. split72 has
  three, in the left outer column below the page arrow; split42 has two (slots 0 and
  1), in the left thumb row beside `KC_BASE`, so slot 2 is reached there by cmd 9
  or the cycle key.
  The keycodes are the last three of the slot range (`LANG_USER_KEY_OFFSET`), so no
  other keycode moved.
- **Override** (begin flag bit 0): a built-in language must have the tag. While the
  slot is filled it replaces that language: cmd 9 with the built-in's code selects the slot, the
  language layer's key for the built-in selects the slot, and the cycle key skips the
  built-in. It uses the built-in's flag, offsets and IME family. Clearing the slot
  brings the built-in back.
- Two slots never have the same tag.

## Storage and the other half

- One 4 KB sector per slot at `FW_USER_LANG_OFFSET` (top of staging, below the combo
  store): page 0 the header (with the tag, the "haw-US" text and the flag), pages 1..14 the
  legends. Everything is read in place from the memory-mapped flash, as for a built-in
  language. RAM holds one valid bit per slot.
- Begin checks the tag rules, erases the sector and programs the header without its
  magic and CRCs. Each chunk is programmed as it arrives, through a 256 B page on the
  stack that is 0xFF around the new bytes (NOR flash only clears bits). Commit checks
  the legends and programs the magic and the CRCs last. A write that stops early
  leaves no valid header, so the slot reads as empty. While a slot is being written the board shows the
  built-in it overrides, or en-US, and returns to the slot after the commit.
- The other half gets the sector from the master's housekeeping: BEGIN, 32-byte DATA
  messages (legend pages first, the header page last), then CHECK until it matches.
  The other half stores each message in its split handler and does the flash work in
  its housekeeping, refusing messages while that is pending. The master checks every
  slot 4 s after boot and then every 60 s, and copies a slot again when the other
  half differs.
- RAM: 56 B per half on split72 (valid bits, counters, and the other half's 32-byte
  copy chunk). A write also uses a 256 B page on the main-loop stack while it runs.

## The host's upload

1. `begin` with the slot, the flags and the 9-byte tag. A tag that breaks the rules
   above is refused here (`ULANG_ERR_CODE`, `ULANG_ERR_NO_BASE`, `ULANG_ERR_TAKEN`),
   and the slot keeps what it had.
2. `data` chunks of up to 56 bytes, in order, covering all 3456 legend bytes.
3. `commit` with the CRC32 of the legend bytes. The keyboard checks the CRC and every
   legend, and answers with a `ULANG_ERR_*` reason when one fails. A refused commit
   leaves the slot empty.
4. `info` bit 3 turns on when the other half holds the same slot.

A repeated request is safe: a chunk sent again with the offset and length of the last
one taken is answered OK and changes nothing, and a commit sent again for a slot that
is stored with the same CRC is answered OK. A host (or the HIL rig's `RawHID.send()`)
that lost a reply can resend it.
