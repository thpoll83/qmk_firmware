# User languages

16 keycap languages that the host defines at run time (HID cmd 51, protocol v41;
language tags and fixed numbers since v48; 16 instead of 3 since v51). The format is in `base/user_lang_store.h`,
the code in `keys_com/user_lang.c`, the language-number rules in `keys_com/user_lang.h`.
The DOOM monolith leaves them out.

User language i (0..15, the index of cmd 51) has the fixed language number 8176 + i
(protocol v51, `user_lang_number()` in `base/lang_num.h`). Adding built-in languages
never moves them, so the built-in languages end at 8175 at most (a static assert in
`keys_com/user_lang.h`).

The three user languages of v49 and v50 had the numbers 8189..8191, which are indices
13..15 since v51: their keycodes, the active language in the EEPROM and their sectors
stay valid. A header in those sectors names the old index 0..2, also when v51 writes
it, so firmware before v51 still reads them after a downgrade; `ulang_header_fields_ok()`
accepts that at 13..15. The byte form 252..254 (EEPROM
`lang` and the language recents before v51) means 8189..8191. A slot written by
firmware v41..v47 (header version 1) reads as empty; a version 2 slot (v48) still reads.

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
- No 4-character code of its own. On cmd 7 and 9 an override has its built-in's code,
  and a user language with a new language the fixed code of its index: "qaZZ" ..
  "qpZZ" (`ulang_slot_code`; ISO 639 keeps "qaa".."qtz" for local use, ISO 3166 keeps
  "ZZ"). cmd 53 op 0 and op 3 list user languages 0..2 only. A v51 host reads all of them
  with cmd 53 op 4 (code, tag and flags, four per report).

## New language or override

- **New language**: no built-in language may have the tag. The slot is appended to the
  language list with its fixed code. It shows the flag of a built-in from the same country, or the one the user chose
  (below). With none, the
  key shows an outline flag with the wave of the flag glyphs and the number 1..16
  (index + 1, one or two digits) in bold italic, and the tag beside it, also without a
  font pack. Both are generated
  by `dev/tools/gen_slot_flag.py` into `keys_com/slot_flag_art.h` (`--check` reports a
  stale header). It has no IME family and uses en-US legend offsets, except for the
  AltGr legend: en-US has no position for it, so the slot uses de-DE's. A slot that
  overrides a built-in does the same for each key group (letters, numbers, symbols) where
  the built-in has the AltGr offsets 0,0. For cr-CA that is numbers and symbols.
  It is on no region tab. The language layer lists it on the user language keys
  (`LUSER(n)`, `keys_com/lang_layer.c`). split72 has six: `LUSER(0..2)` in the left
  outer column below the page arrow, `LUSER(3..5)` in the right outer column below the
  page arrow. split42 has `LUSER(0)` and `LUSER(1)` in the left thumb row beside
  `KC_BASE` (`LANG_USER_KEYS_SHOWN` 2). Key n shows the n-th listed user language, in
  index order. With more listed than the keymap has user keys, the last user key pages
  (it shows the page arrow, like the region page keys) and the others show one page
  each: five on split72, one on split42. The page is synced as
  `poly_sync_t.user_lang_page`. A user language that is not listed (an override) is
  reached by cmd 9 or the cycle key.
  The master lists a user language when it holds a new language (not an override)
  and the other half's copy matched a CHECK (`user_lang_halves_agree()`), and sends the
  list as `poly_sync_t.user_lang_mask`; the slave lists exactly those. The master's
  keys use the list the slave acknowledged (the global state), not the new one, so a
  key never shows one language on one half and selects another before the list
  arrives. While the master's new list or user page is not acknowledged, and after any
  failed state sync until a send succeeds (the slave may have applied it and only the
  answer was lost), the user keys do nothing and the master sends the state again. A press also checks again that the listed language is still filled and
  matched; if not, the key does nothing. After a commit that replaces a user language, and for
  the first 4 s after boot, it is not listed.
  The keycodes of `LUSER(0..2)` are the last three of the slot range
  (`LANG_USER_KEY_OFFSET`, unchanged since v48); `LUSER(3..5)` are the three below
  them (`LANG_USER_KEY_OFFSET2`). The region pages use the first 38.
- **Chosen flag** (v53, begin flag bit 1 and a language number after the tag): the slot, a
  new language or an override, shows the flag of that built-in language, without its
  script badge. It is stored after the header in page 0 (`ulang_flag_t`), outside the
  header CRC, so firmware before v53 still reads the slot. The number is compared between
  the halves (`ulang_slot_crc`).
- **Own flag picture** (v54, flag number `0xFFFE`): a 56 x 40 picture, 1 bit per pixel, drawn
  left of the language code in place of any flag. It needs no font pack. It is stored with its
  CRC32 straight after the legends (offset 3712 of the sector, 284 bytes). A damaged picture is
  not drawn: the slot then shows the flag of the country.
- **Writing direction** (v56, begin flag bit 2 left to right, bit 3 right to left): the keycaps
  of a right-to-left language draw their brackets mirrored, as the text on the screen shows them.
  Without a choice the letters of the A to Z keys decide (`lang_is_rtl()`): more Hebrew, Arabic,
  Syriac, Thaana, N'Ko, Rohingya or Adlam letters than others mean right to left. Example: a layout with Arabic
  letters on Shift only counts as left to right, so its author chooses right to left. Both bits
  together are refused (`ULANG_ERR_CODE`). It is stored after the chosen flag in page 0
  (`ulang_dir_t`), outside the header CRC, so firmware before v56 still reads the slot. The
  halves compare it (`ulang_slot_crc`).
- **Override** (begin flag bit 0): a built-in language must have the tag. While the
  slot is filled it replaces that language: cmd 9 with the built-in's code selects the slot, the
  language layer's key for the built-in selects the slot, and the cycle key skips the
  built-in. It uses the built-in's flag, offsets and IME family. Clearing the slot
  brings the built-in back.
- Two slots never have the same tag.

## Storage and the other half

- One 4 KB sector per user language, index i at `FW_USER_LANG_OFFSET` + i * 4 KB
  (top of staging, below the combo store; 64 KB). Indices 13..15 are the three sectors
  of v49 and v50. The staged image ends below the
  output sectors (see *What the keys type*): `FW_UP_MAX_SIZE` is 0x1D3000 (1,868 KB)
  since v52, 0x1E3000 in v51, 0x1F0000 before. In a sector, page 0 is the header (with the tag, the "haw-US" text and the flag), pages 1..14 the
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
- RAM: 80 B per half on split72 (valid bits, counters, and the other half's 32-byte
  copy chunk). A write also uses a 256 B page on the main-loop stack while it runs.

## What the keys type

Since protocol v52 a user language can also define what its keys type. Without outputs a
key sends its physical key and the computer's layout decides, as before v52.

Each of the 216 cells (54 keys, 4 legends), and since v55 each of the 54 Shift + AltGr cells,
has one of four kinds:

| kind | the key press |
|---|---|
| none | sends the physical key |
| Unicode | types the characters of the legend, or up to three others |
| remap | sends another key, with Shift and/or AltGr |
| dead key | waits and adds its accent to the next letter: *Dead keys* |

- **Format and rule**: `base/user_lang_output.h` (pure, tested by
  `make test:polykybd_user_lang_output`). The host writes the section
  (PolyKybdHost `polyhost/services/user_lang_outputs.py`). Sending is in
  `keys_com/user_lang_type.c`, the last handler of `process_record_user()`, so every
  PolyKybd key keeps its meaning.
- **Storage**: one 4 KB sector per user language at `FW_USER_OUT_OFFSET` + i * 4 KB,
  directly below the user languages. Page 0 is the header, programmed last; the section
  starts in page 1. The header has the CRC of the legends, so outputs never apply to
  other legends. A begin or a clear of the legends erases the outputs. The other half
  gets a copy in the same way as the legends.
- **Typing mode** (cmd 51 op 10): 0 sends physical keys, 1 follows remaps only, 2
  follows remaps and Unicode. It is in RAM and 0 after a boot. The host sets it for the
  computer it runs on: 0 when the language is installed as a layout there (a remap would
  apply twice), 1 when the computer takes no Unicode input. Modes 3 and 4 also type the
  languages without outputs, the built-in ones included: *Typing from the legends*. A
  user language with outputs behaves the same in modes 2, 3 and 4.
- **Unicode input** uses the mode the host set with cmd 20 (IBus, WinCompose, macOS).
- **Shortcuts**: with Ctrl, GUI or left Alt a remap cell sends its remapped key and
  every other cell the physical key.
- **Shift + AltGr** has a cell in a section of version 2 (next section). In version 1 it
  sends the physical key.
- **Caps Lock**: a cell with a Caps output uses it. An empty Caps legend makes Caps Lock
  act as Shift. A Caps legend equal to the normal or the Shift legend uses that cell. The
  installed layouts follow the same rule (PolyKybdHost `services/xkb_layout.py`).
- ⚠️ **AltGr with WinCompose**: right Alt is WinCompose's compose key. In typing modes 2
  to 4 the keyboard keeps a held AltGr back and sends it with the first key that needs it.
  AltGr with the mouse is therefore not sent in these modes.
- The keyboard also keeps AltGr back for a built-in language whose digits it types itself, in
  the modes where the computer's layout types that language (0 to 2). In modes 3 and 4 it
  types the digit from the legend: `docs/lang/os-legends.md` → *Digits that the keyboard types*.
- A remap that needs the modifiers already held stays down with the key, so the computer
  repeats it. A remap that needs other modifiers is one tap. Unicode does not repeat.
- Auto Shift does not apply to a key with an output: it types on the press.

### Shift + AltGr

Since protocol v55 a section can have version 2, with a fifth level for Shift + AltGr. The
sector of the legends has no room for it, so its legends are in the section too:

| offset | version 1 | version 2 |
|---|---|---|
| 0 | magic, version, length | the same |
| 8 | the kinds of 216 cells (54 B) | the kinds of 270 cells (68 B), cell 216 + key for Shift + AltGr |
| 76 | | the 54 Shift + AltGr legends, 16 B each, as in the sector of the legends |
| 62 / 940 | the remaps, the overrides, the CRC32 | the same; bit 7 of the modifiers and of the count is bit 8 of the cell |

- **Drawing**: while Shift is held, the AltGr hint is the Shift + AltGr legend, and a key
  without one has no hint (`user_lang_both_cell()`). In version 1 the AltGr legend stays.
  This does not depend on the typing mode.
- **Size**: a section has at most 3840 bytes. Every cell with three characters that it does
  not show would need 3914, so the host refuses such a language.
- A section that only has legends is one without outputs: modes 3 and 4 then type the
  legends, Shift + AltGr included.

### Typing from the legends

In typing modes 3 and 4 the keyboard types what the keycap shows, for a computer without a
layout for the language. This works for every built-in language except Chinese, which needs
an input method, and for a user language without outputs. The rule is
`base/legend_typing.h` (pure, `make test:polykybd_legend_typing`). Korean, Japanese and Chinese
need one more step: *Korean syllables*, *Japanese kana*, *Chinese*.

- **Mode 3**: the computer's layout is US English. A legend that is one ASCII character is
  sent as its US key, which repeats while held and works in every program. Every other
  legend is typed as Unicode.
- **Mode 4**: the computer has another layout. Every legend is typed as Unicode.
- **Shortcuts** in mode 3 follow the keycap when its character has a US key without Shift:
  Ctrl+Z is on the German Z. Ctrl and `+` send Ctrl and `=`. Other shortcuts, and all in
  mode 4, send the physical key.
- **AltGr**: a legend of two characters (`[ {` on Romanian) shows AltGr and Shift + AltGr,
  and types them. When the second character is a combining mark, the two are one text and
  AltGr types both (vowel mark and shadda on the Arabic layouts of North Africa).
- **Shift + AltGr** types the character that the keycap shows with both held (Ę on the
  Polish E): `translate_keycode_altgr_hint()`, from `lang/shift_altgr.py`. A keycap that
  shows nothing sends the physical key. `lang/tests/typed_legends_test.py` compares every
  such character with the layouts of Windows, Linux and macOS.
- **Marks on a dotted circle** (Hindi, Thai, Tibetan and others) type the combining mark.
  `lang_mark_text()` has the table, generated from the glyph names (`DEVA_DC_093E`).
- **A dead key** waits for the next letter: *Dead keys*. Which keys are dead keys comes from
  the `DK_*` legends and, for Shift, AltGr and Shift + AltGr, from `lang/dead_levels.yaml`
  (`lang_dead_level()`). The Ethiopic vowels of Linux are there too.
- Some legends are drawn with other characters than the key types: `ZWNJ`, `ZWJ`, `ZWSP`,
  `,,` („), `´´` (“), `--` (—), `. . .` (…) and `⍽` (the no-break space). The list is in
  `ltype_text()`.
- An empty legend sends the physical key.

### Dead keys

In typing modes 2 to 4 the keyboard composes the accents itself, for a user language and for
a built-in one. The rule is `base/compose.h` (pure, `make test:polykybd_compose`).

| press | types |
|---|---|
| `´` `e` | `é` |
| `´` `¨` `u`, or `¨` `´` `u` | `ǘ` |
| `´` Space | `´` |
| `´` `´` | `´´`, as Windows does |
| `´` `b` (no such character) | `´b` |
| `´` Backspace, or `´` Esc | nothing: the accent is dropped |

- One or two dead keys can wait. A third one types the first two.
- A Greek polytonic dead key can have two accents: `῎` `α` types `ἄ`, and `῎` `ͺ` `α` types
  `ᾄ`.
- A dead key of Chickasaw and Western Apache can have two accents too: a line below or an ogonek,
  and an accent above.
- Vowels with a line below or an ogonek often have no character of their own. The keyboard types
  the letter and the combining marks: `_` `a` types `a̱`, `˛´` `a` types `ą́`. The same holds for
  the `ē` of Mvskoke with `^` or `˛`. Other letters type the accent and then the letter.
- The dead vowels of am-ET, ti-ER and ti-ET on Linux come before the consonant: `ኣ` `ለ` types
  `ላ`. Two vowels do not combine: `ኣ` `ኡ` `ለ` types `ኣሉ`.
- Shift, AltGr, layer and mouse keys leave the accent waiting. A shortcut, another language
  and another typing mode drop it. Every other key types the accent and then acts.
- The letter is the character that the key types. A key that sends a keycode (a remap, or a
  plain key) is looked up by its legend.
- An accent without a character of its own is typed as a no-break space with the combining
  mark.
- **The table** is the font-pack bundle `compose` (id 10): 781 pairs of accent and letter for
  29 accents, from the Unicode character database, and 273 pairs of vowel and consonant for
  the 11 Ethiopic vowels, the same as in the Compose file of Linux
  (`features/compose/compose_table.py`, loader `base/compose_table.c`). PolyKybdHost flashes it like a font bundle. Without it the
  keyboard types the accent and then the letter.
- In typing mode 1, and in mode 0, a dead key sends the physical key.

### Korean syllables

Since protocol v58 the keyboard types ko-KR in typing modes 3 and 4 without an input method
on the computer. It keeps the jamo of a syllable back until a key shows that the syllable is
complete, then types it as one character.

| press | typed so far | waits |
|---|---|---|
| `ㅎ` `ㅏ` `ㄴ` | | 한 |
| `ㄱ` | 한 | ㄱ |
| `ㅡ` `ㄹ` | 한 | 글 |
| Space | 한글 and the space | |

- **A final moves on**: after 한 the key `ㅏ` types 하, and 나 waits. Of a double final only
  the second consonant moves: 값 and `ㅣ` give 갑 and 시.
- **Two keys for one jamo**: `ㅗ` `ㅏ` is ㅘ and `ㄱ` `ㅅ` is the final ㄳ. ㄲ ㄸ ㅃ ㅆ ㅉ are Shift
  and the key, never two presses.
- **Backspace** takes back one key of the syllable that waits. When none waits, it goes to
  the computer.
- **Every other key** types the syllable and then acts: Space, Enter, Esc, an arrow, an
  emoji. Ctrl, Alt, AltGr and GUI type it when they go down, before the computer sees them.
  Shift, the layer keys and a layer key with Shift leave it waiting. A press that only wakes
  the board leaves it waiting.
- **A switch forgets it** (maintainer, 2026-12-31): another language, chosen with a key or set
  by the host, or a typing mode below 3. After `안녀` and a switch the computer has 안. The
  keys that open and page the language layer leave it waiting, and so does a change between
  the modes 3 and 4: the host sends that by itself just after a language change.
- **한/영 (`KC_IME`)** switches between Hangul and Latin letters in the keyboard and sends
  nothing to the computer. The keycaps then show the en-US legends (`poly_legend_lang()`,
  synced as `TYPING_LATIN`). The keyboard starts in Hangul after each power-on.
- **The status display** of the half with the USB cable shows the jamo that wait. They blink,
  530 ms on and 530 ms off, and each key starts with them on, so they stay on while keys
  come faster than that. On split72
  they replace the layout name (left half) or the RGB effect (right half), on split42 the
  layout name and brightness (left) or the language (right). `dev/tools/jamo_small.py` has
  the drawings.
- **The frame**, on split72 at the right end of the same row and on split42 below, has the
  jamo of the syllable that was typed last: ㅇㅏㄴ in the frame and ㄴㅕ waiting after `안녀`.
  It appears with the key that completes the syllable and stays until the next syllable is
  typed. A key that goes to the computer when nothing waits removes it, because the text
  before the cursor can be another one then. When both have no room, only the frame is left
  out: on split72 with 4 and 4 jamo or 5 and 3, on split42 with 5 in either (괞).
- A held jamo key or a held Backspace that takes back a jamo does not repeat.
- ⚠️ The keyboard does not see a click with another mouse. A syllable that waits is then
  typed at the new place, with the next key.
- A user language that overrides ko-KR and has no outputs behaves the same. One with outputs
  types its outputs.

The syllable rule is the module `modules/polykybd/polymod_hangul` (pure,
`make test:polymod_hangul`). `keys_com/user_lang_type.c` connects it to the keys;
`make test:polykybd_korean_typing` runs that file under QMK's event handling and checks the
order of what the computer receives.

### Japanese kana

Since protocol v61 the keyboard makes hiragana from Latin letters on ja-JP and ja-US in typing
modes 3 and 4. It makes no katakana. Kanji come from the host: *Kanji* below. The text waits in the keyboard until the
typist ends it.

| press | typed so far | waits |
|---|---|---|
| `k` | | k |
| `a` | | か |
| `n` `j` `i` | | かんじ |
| Enter | かんじ | |

- **Enter and Space** type the text and do nothing else. When nothing waits, they go to the
  computer.
- **ん** comes from `nn`, `n'`, `xn`, from `n` before a consonant, and from `n` at the end.
  こんにちは needs three: `konnnichiha`, as with other Japanese input methods.
- **Small っ** comes from a double consonant (`kitte`) and from `tch`. `ww` stays Latin.
- **Backspace** takes back one character of the text: きゃ becomes き. **Esc** drops the text.
- **Signs**: `-` `,` `.` `[` `]` `/` `~` `!` `?` type ー 、 。 「 」 ・ 〜 ！ ？. When nothing waits
  they are typed at once, and `-` stays `-`. Digits and capitals join a text that waits and are
  typed at once otherwise.
- **Every other key** types the text and then acts, as for Korean.
- **AltGr** and a key types the kana of the keycap directly.
- **At most 64 characters wait** (`KANA_MAX`, maintainer, 2026-12-31). The next one sends the
  first one.
- **`KC_IME`** switches between kana and Latin letters in the keyboard. The keycaps stay ja-JP.
  Its legend is 英数/かな, also on Windows and Linux, where the key is Caps Lock without this mode.
- **Sending**: one character of Unicode input takes tens of milliseconds. `user_lang_type_task()`
  sends one and then pauses for 10 ms and at least 3 passes of the main loop. Without the pause
  the debounce sees a key only once per character and misses short taps. A key for the computer
  sends the rest of the text first, without pauses.
- **A switch forgets the text that waits**, as for Korean. Text that Enter or Space ended is
  still sent.
- ⚠️ **Known limit: the text goes to the window that has the focus at that moment.** After
  Enter one character takes about 60 ms (calculated, not measured): 0.6 s for 10 kana, about
  4 s for 64. When the user clicks another window in that time, the rest is typed there. The
  keyboard does not know which window has the focus. This is not only for Japanese: every
  text that the keyboard types has it.
- **The status display** shows the end of the text in the same place as for Korean: 8 kana on
  both keyboards. The letters that are no kana yet blink. `lib/display/kana_small.h` has the
  glyphs.

The rule is the module `modules/polykybd/polymod_kana` (pure, `make test:polymod_kana`).
`make test:polykybd_kana_typing` checks what the computer receives.

### Kanji

The host app turns the waiting kana into kanji (cmd 55, protocol v62). The keyboard keeps the text,
draws the candidates on the keys 1 to 0 and types the answer. Example, with はしでたべる waiting:

| Press | The computer gets | Still waiting |
|---|---|---|
| Space | 橋で食べる, the host's first candidate | nothing |
| Intl + 2 | 箸で食べる, candidate 2 | nothing |
| Intl + 4 | 箸, a candidate for the first word only | でたべる, with new candidates |
| Enter | はしでたべる | nothing |

- **The keyboard stores no candidate texts.** It reports the request (`ime_convert_ask()`), and the
  host answers with the text and with the number of kana that it replaces. The host learns from the
  picks.
- **No host, no change.** When the host has not read for 1 s, or answers that it has nothing, Space
  types the kana. A request that stays open for 1 s is dropped the same way.
- **Keys during a Space conversion** join the text behind it, Space and Enter included. A key for
  the computer (an arrow, Ctrl) sends the kana at once and drops the request.
- **The candidate keys** are the ones with 1 to 0 on the default layer, also after a remap. While
  typing they show the digit and a small picture and type the digit. With Intl held they show the
  large picture and pick. The page arrows of the Intl layer turn the page when there is more than
  one. Intl with the variation-picker modifier still opens the variation picker.
- **The pictures** are in the overlay pool, in slots that the host takes from its cache. They go
  there with op 1 and not with cmd 41, which writes through the mapping of the active app.
- **What the host can read**: the unfinished text, only in the typing modes 3 and 4 with ja-JP.
- split42 has no Intl key on its base layer, so there only Space and the small pictures work.

`keys_com/ime_convert.c` has the request and the answer, `keys_com/ime_candidates.c` the command,
the relay to the other half and the drawing.

### Chinese

In typing modes 3 and 4 the keyboard types Chinese with the host app, by the same command. The
letters wait as they are, and the host turns them into Chinese characters.

| layout | letters that wait | Space | pick a candidate |
|---|---|---|---|
| zh-CN | Pinyin: a to z, and `'` between two syllables | candidate 1 | 1 to 0, or Intl + 1 to 0 |
| zh-TW | Zhuyin letters and tones | the first tone behind a letter, otherwise candidate 1 | Intl + 1 to 0 |
| zh-HK | Cangjie: the 26 letters 日 to 重 | candidate 1 | 1 to 0, or Intl + 1 to 0 |

Example on zh-CN: `n` `i` `h` `a` `o` wait, Space types 你好, `2` types candidate 2, Enter types the
letters nihao, Esc forgets them.

- **Without the host the keys go to the computer**, for the input method there. The keyboard types
  Chinese only while the host reports that it converts this language. When the host stops while
  letters wait, they stay, and the next Space or Enter types them as letters.
- **What a candidate does not cover waits again**, also after Space.
- **A sign, a capital letter or a Shift + digit** types candidate 1 and then itself.
- **zh-CN and zh-HK type Chinese signs**, also when nothing waits: `, . ? ! : ; ( ) \ < >` become
  ，。？！：；（）、《》. On zh-CN `[ ]` become 【】, which zh-HK has on Shift. The keycap shows the
  sign where it looks different (。、《》【】). Quotes, `$`, `^` and `_` stay as they are. In English
  (`KC_IME`) and without the host the keys type and show what they did before. The list is
  `chinese_sign()` in `base/chinese_typing.h`.
- **`.` `,` `:` stay Latin directly after a digit**: `1.5`, `1,000`, `12:30`. Any other key than
  Shift, a layer key or a digit ends that, so `1 .` gives `1 。`. A digit that picks a candidate does
  not count, a keypad digit does (with Num Lock). On the half with the USB cable the status display
  shows `1.5` in a frame meanwhile. The keycap changes from 。 to `.` when no other key follows
  for 300 ms (`AFTER_DIGIT_SETTLED_MS`, `TYPING_AFTER_DIGIT`), because the change redraws all keycaps.
- **The digits on zh-CN and zh-HK** pick also before the candidates are drawn. A digit without a
  candidate does nothing while letters wait.
- **At most 64 letters wait**, as for Japanese. A further letter does nothing.
- **`KC_IME`** switches to English and back. The keycaps then show en-US, as for Korean. Its legend is
  中/英 (`ICON_ZHONG_YING`) while the keyboard types Chinese, otherwise the key is what it was.
- **The status display** shows the end of the text. Letters that can still change blink: all of Pinyin
  and Cangjie, and a Zhuyin syllable without a tone.

The rule is `base/chinese_typing.h`. `make test:polykybd_chinese_typing` checks what the computer
receives.

## The host's upload

1. `begin` with the slot, the flags, the 9-byte tag and, from v53, the chosen flag, from
   v56 the writing direction as two of the flag bits. A tag that breaks the rules
   above is refused here (`ULANG_ERR_CODE`, `ULANG_ERR_NO_BASE`, `ULANG_ERR_TAKEN`, `ULANG_ERR_FLAG`),
   and the slot keeps what it had.
2. `data` chunks of up to 56 bytes, in order, covering all 3456 legend bytes, then with an own
   flag the 280 picture bytes and their CRC32.
3. `commit` with the CRC32 of the legend bytes. The keyboard checks the CRC and every
   legend, and answers with a `ULANG_ERR_*` reason when one fails. A refused commit
   leaves the slot empty.
4. `info` bit 3 turns on when the other half holds the same slot.

A repeated request is safe: a chunk sent again with the offset and length of the last
one taken is answered OK and changes nothing, and a commit sent again for a slot that
is stored with the same CRC is answered OK. A host (or the HIL rig's `RawHID.send()`)
that lost a reply can resend it.
