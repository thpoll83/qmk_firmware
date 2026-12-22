# Regional flags and script badges

A language key on the language layer shows a flag. Some languages have a regional flag
as well (the Senyera for ca-ES, the Sámi flag for se-NO), and some languages of one
country would otherwise show the same flag (the 13 Indian languages). This page covers
both. The source is [`lang/regional_flags.yaml`](../../lang/regional_flags.yaml).

## What the keyboard draws

1. **A regional flag** while the host has set its bit in the regional mask (HID cmd 54,
   protocol v50). The mask is stored in EEPROM, so the keyboard keeps showing it
   without a host. A new or upgraded keyboard has the mask 0: no regional flags (script badges still show).
2. **Otherwise a script badge**, if the language has one: part of the flag and one letter of the language's own name (ह for Hindi, ગુ for
   Gujarati). zh-TW has a badge without a flag (ㄅ); its regional flag is the flag of
   Taiwan. `badge_crop` in `regional_flags.yaml` sets which glyph columns of each
   country's flag a badge shows: China columns 0..29, India 14..41 (the chakra) and
   Pakistan 20..47 (the crescent), without a cut edge. Another country shows columns
   0..24 with a cut edge. A badge is drawn only when every codepoint of the letter is in a font on
   the keyboard.
3. **Otherwise the national flag**: `LANG_FLAG_GLYPH`, changed by the `defaults:` of
   the YAML (fr-NC shows the flag of France, zg-MA the flag of Morocco).

The regional glyphs are in the flags bundle from version 9 (`LANG_FLAG_REGIONAL_VERSION`
in `keys_com/key_render_helpers.c`). With an older bundle every key shows its whole
national flag: no regional flags and no badges.

## Where the host shows a regional flag

The keyboard draws what the mask says; the host decides the mask. Without a known
location the host sends 0: no regional flags (script badges still show). With a known location it shows every
regional flag except those whose `block:` list names a place where the user is. The
host takes the location from the operating system's region, the time zone and, when
"Online location lookup" is on, an IP lookup (PolyKybdHost
`services/location_service.py`, shared with the daylight brightness). When any source
names a blocked country or subdivision, the flag is not shown.

| Flag | Languages | Not shown in |
|---|---|---|
| Amazigh | zg-MA, kb-DZ | Algeria |
| Kurdistan | ku-TR, ku-IQ | Turkey, Iran, Syria |
| Crimean Tatar | ct-UA | Russia, Crimea (UA-43), Sevastopol (UA-40) |
| North Ossetia | os-RU | Georgia |
| Taiwan | zh-TW | China, Hong Kong, Macao |

## Flags that are not shipped

Some flags are left out to comply with laws.

## Adding a regional flag

1. Draw it in [`fonts/regional_flags.py`](../../fonts/regional_flags.py): a function
   from flat cloth coordinates (51×34) to a colour letter, emblems as pixel art at the
   target size (`mask()`). Check it at 8× (`regional_flags.py png ID fonts/flag_fonts.h
   out.png 8`).
2. Add it to `lang/regional_flags.yaml` with the next free bit (bits are never reused)
   and the newest language set, or `glyph:` for an existing glyph. Add `block:` for every
   place where showing it is a legal or safety risk.
3. Run `fonts/gen-lang-fonts.sh` with the pinned `fontconvert`. Every glyph that was
   there before must stay byte-identical.
4. Reship the flags bundle (`reship-fontpack-bundle` skill), copy
   `fonts/generated/lang_flags.json` to the host, and add the flag's drawing to the
   host's tray icons.
