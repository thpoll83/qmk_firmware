// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#include "keycode_helper.h"
#include "lib/system/state.h"

// The active OS (synced into poly_sync_t.active_os), used to pick OS-aware legends.
static inline uint8_t kc_active_os(void) {
    return get_local_state()->active_os & POLY_OS_VALUE_MASK;
}
// macOS uses the Command(⌘)/Option(⌥) glyphs; the others use ❖/⎇.
static inline bool kc_os_is_apple(void) {
    return kc_active_os() == POLY_OS_MACOS;
}
// GUI/Super key icon per active OS — a distinct resident glyph each:
// Windows 4-pane, Linux 🐧, Android head, ❖ when nothing is detected. macOS is
// handled by the Apple modifier swap below (the GUI key shows ⌥), so it never
// reaches this; kept here as a safe fallback (⌘) if the swap is ever bypassed.
static inline const uint32_t* kc_os_gui_icon(void) {
    switch (kc_active_os()) {
        case POLY_OS_WINDOWS: return ICON_OS_WINDOWS;
        case POLY_OS_MACOS:   return TECHNICAL_COMMAND;
        case POLY_OS_LINUX:       return ICON_OS_LINUX;    // generic / unknown DE → penguin
        case POLY_OS_LINUX_GNOME: return ICON_OS_GNOME;    // GNOME foot
        case POLY_OS_LINUX_KDE:   return ICON_OS_KDE;      // KDE/Plasma logo
        case POLY_OS_LINUX_XFCE:  return ICON_OS_XFCE;     // the X with the mouse
        case POLY_OS_LINUX_CINNAMON: return ICON_OS_CINNAMON; // ring around two peaks
        case POLY_OS_LINUX_COSMIC:   return ICON_OS_COSMIC;   // the logo in one color, with permission
        case POLY_OS_LINUX_MATE:     return ICON_OS_MATE;     // triangle in two rings
        case POLY_OS_ANDROID: return ICON_OS_ANDROID;
        default:              return DINGBAT_BLACK_DIA_X;
    }
}

// Legends for the two cycle keys. Both name the ACTIVE value rather than the key's
// function, so the keycap answers "what is this set to" without being pressed — the
// same reasoning as the OS-selector keys further down. An out-of-range value falls
// back to "?" rather than indexing past the array: the glyph-script index is
// deliberately OPEN-ENDED on the wire (a keyboard can be told about a script whose
// font it does not carry), so this genuinely can be asked about an unknown value.
// The IDDQD entry is only ever reached by a board that is ALREADY on that style —
// the cycle key skips it (see KC_IDLE_STYLE in poly_keymap.c), so naming it here
// cannot give the easter egg away to anyone who has not turned it on.
//
// Both are TWO LINES at half scale: the setting's name on top, the active value
// under it. The value alone ("Std") does not say what it is a value OF, which is
// the whole reason these keys carry a legend at all.
//
// They are drawn in the standalone 19px UI face (MID_TWO_LINE), not half-scale:
// half of the 27px keycap face is ~10px caps, which was reported as too small to
// read at a glance. The mid face is ~14px, the only size between "half the keycap
// face" and "the keycap face", and the one this board already uses for the
// status-OLED top row.
#define SETTING_LBL(label, value) MID_TWO_LINE(label, value)

// The four RGB effect presets spell the effect out instead of abbreviating it to
// four characters ("Plan"/"Brth"/"Swrl"/"Rnbw"), at HALF scale.
//
// ⚠️ NOT the 19px mid face the settings labels use: measured, "Rainbow" is 78px
// there against a 72px keycap and loses its last letters. Half of the 27px keycap
// face is 11px caps and fits all four -- 58px worst case, 7px of margin each side.
//
// The effect name sits under a "Preset:" label, so the keycap says what the key
// selects and not just what it is called -- the same label-over-value shape the
// settings keys use, one size down.
//
// There is no centring op, so each line carries a MEASURED run of \x06 (+2px
// right). The counts come from the rendered ink box (PolyKybdHost
// tools/oled_preview.py), not from counting characters -- the face is
// proportional, so "Solid" and "Cycle" need different runs despite both being
// five letters.
//
// ⚠️ The nudge run is its OWN string literal, and has to be: \x06 followed by a hex
// digit is swallowed into one escape, which the 'B' of "Breath" would do.
// RIGHT_*PX live in named_glyphs.h beside HINT_SMALL -- see the note there for
// why an object-like macro used by a legend cannot live in this file.
#define RGB_PRESET(right, word)  \
    UP_12PX HINT_SMALL RIGHT_12PX U"Preset:" \
    U"\r\v" DOWN_8PX HINT_BASE HINT_MID right U##word

// The four RGB VALUE keys name their channel with an icon over the spelled-out
// word, instead of the abbreviation the four-character face forced ("Sat+").
//
// `top` carries the icon and the sign; the sign is the SAME full-size base-font
// glyph on all four keys, so the row reads as one control family. That is why the
// two oversized PACK icons go through HINT_MOVE + HINT_HALF (see RGB_POS_* in
// named_glyphs.h) rather than HINT_SMALL: HINT_SMALL latches for the REST of the
// run, so it would halve the sign too and give the row two different plus signs.
//
// Both legends push their lines to the panel edges — line 1's ink starts at y1
// and the word's descender lands on row 39 — so the two are as far apart as a
// 40px keycap allows.
//
// ⚠️ `\v` is doing something no other op can here: it is the only one that changes
// the cursor's PARITY. Every nudge moves 2px, so from an ODD line-1 baseline (19,
// as high as a full-size '+' can sit) an EVEN line-2 baseline is otherwise
// unreachable. `\v` steps to the next 15px multiple, i.e. 19 -> 34 exactly.
//
// ⚠️ HINT_BASE before HINT_MID is not redundant on the presets: HINT_SMALL is
// still latched from the label, and HINT_SMALL + HINT_MID is HALF the mid face,
// not the mid face. Without the reset the second line comes out SMALLER than the
// first, which is the opposite of the intent.
//
// ⚠️ "Sat", not "Saturation": at the mid face "Saturation" measures 97px against a
// 72px keycap. Even half the keycap face only just fits it (71px of 72), so the
// full word is exactly as large as it can ever be drawn -- growing the legend and
// keeping the word were mutually exclusive.
#define RGB_VALUE(top, down, right, word)  \
    top U"\r\v" down HINT_BASE HINT_MID right U##word

static const uint32_t* idle_style_legend(void) {
    static const uint32_t* const names[] = { SETTING_LBL("IDLE:", "Pulse"),
                                             SETTING_LBL("IDLE:", "Jittr"),
                                             SETTING_LBL("IDLE:", "IDDQD"),
                                             SETTING_LBL("IDLE:", "Eden") };
    // The SYNCED value, not get_idle_style(): that global is set from the master's
    // EEPROM and its key presses, and on the slave it never changes after boot, so a
    // key on the slave half showed a stale style. Same for the two legends below.
    const uint8_t v = get_local_state()->idle_style;
    return (v < ARRAY_SIZE(names)) ? names[v] : SETTING_LBL("IDLE:", "?");
}

// Same shape, for the idle TIMEOUT — except the label is "IDLE" plus a half-scale
// clock face rather than a word, because two neighbours both reading "IDLE:" over a
// short value would be a coin flip to tell apart at a glance.
//
// ⚠️ The clock is drawn by HINT_HALF (\x0F), which composites the NEXT glyph at
// half scale at the literal cursor and does NOT advance — so it needs its own
// HINT_MOVE, exactly like the mod-tap badges. Full size it is 39x39, taller than
// this whole two-line legend; halved it is 20x20 and sits in the label line's right
// margin. HINT_POS_IDLECLK carries the measured position and why y cannot be 0.
//
// ⚠️ ICON_CLOCK_2 lives in the EMOJI FONT PACK (_EmjClocks_), not the resident set,
// so a keyboard with no pack flashed draws this keycap without its clock. The word
// "IDLE" and the value carry the meaning on their own for exactly that reason —
// don't let the glyph become the only thing that says what the key is.
//
// The durations are spelled from the ACTIVE value like the two legends around it, so
// the row reads "which animation" / "after how long" without pressing anything. An
// out-of-range value cannot normally happen (the range is closed, unlike the glyph
// script) but falls back to "?" for the same reason the others do — a legend must
// never index past its table.
#define IDLE_TIMEOUT_LBL(value) \
    SETTING_LBL("IDLE", value) HINT_MOVE(HINT_POS_IDLECLK) HINT_HALF ICON_CLOCK_2

static const uint32_t* idle_timeout_legend(void) {
    static const uint32_t* const names[] = { IDLE_TIMEOUT_LBL("15s"),
                                             IDLE_TIMEOUT_LBL("30s"),
                                             IDLE_TIMEOUT_LBL("45s"),
                                             IDLE_TIMEOUT_LBL("1min"),
                                             IDLE_TIMEOUT_LBL("2min"),
                                             IDLE_TIMEOUT_LBL("5min") };
    const uint8_t v = get_local_state()->idle_timeout;
    return (v < ARRAY_SIZE(names)) ? names[v] : IDLE_TIMEOUT_LBL("?");
}

static const uint32_t* glyph_script_legend(void) {
    static const uint32_t* const names[] = { SETTING_LBL("SCRIPT:", "Std"),
                                             SETTING_LBL("SCRIPT:", "Teng"),
                                             SETTING_LBL("SCRIPT:", "Rune"),
                                             SETTING_LBL("SCRIPT:", "Aureb"),
                                             SETTING_LBL("SCRIPT:", "SGA"),
                                             SETTING_LBL("SCRIPT:", "Cirth"),
                                             SETTING_LBL("SCRIPT:", "VGA"),
                                             SETTING_LBL("SCRIPT:", "C64"),
                                             SETTING_LBL("SCRIPT:", "Amiga"),
                                             SETTING_LBL("SCRIPT:", "APL"),
                                             SETTING_LBL("SCRIPT:", "Brail"),
                                             SETTING_LBL("SCRIPT:", "C64K") };   // C64 keycap lettering
    _Static_assert(ARRAY_SIZE(names) == GLYPH_SCRIPT_COUNT, "a glyph script has no settings-key label");
    const uint8_t v = get_local_state()->glyph_script;
    return (v < ARRAY_SIZE(names)) ? names[v] : SETTING_LBL("SCRIPT:", "?");
}

// TD(0)..TD(15): runtime tap dances (cmd 48). Numbered from 1, as the host shows them.
// The legend names the slot, not its actions: the slave draws half the keys and does
// not need the records for it.
static const uint32_t* const s_tap_dance_legends[] = {
    HINT_SMALL U"    Tap\r\v   dance 1",
    HINT_SMALL U"    Tap\r\v   dance 2",
    HINT_SMALL U"    Tap\r\v   dance 3",
    HINT_SMALL U"    Tap\r\v   dance 4",
    HINT_SMALL U"    Tap\r\v   dance 5",
    HINT_SMALL U"    Tap\r\v   dance 6",
    HINT_SMALL U"    Tap\r\v   dance 7",
    HINT_SMALL U"    Tap\r\v   dance 8",
    HINT_SMALL U"    Tap\r\v   dance 9",
    HINT_SMALL U"    Tap\r\v  dance 10",
    HINT_SMALL U"    Tap\r\v  dance 11",
    HINT_SMALL U"    Tap\r\v  dance 12",
    HINT_SMALL U"    Tap\r\v  dance 13",
    HINT_SMALL U"    Tap\r\v  dance 14",
    HINT_SMALL U"    Tap\r\v  dance 15",
    HINT_SMALL U"    Tap\r\v  dance 16",
};

const uint32_t* keycode_to_static_text(uint16_t keycode, led_t state, uint8_t state_flags) {
    if (IS_QK_TAP_DANCE(keycode)) {
        const uint16_t i = keycode - QK_TAP_DANCE;
        return i < ARRAY_SIZE(s_tap_dance_legends) ? s_tap_dance_legends[i] : NULL;
    }
    switch (keycode) {
        case SC_LCPO:                       return U"(   " CURRENCY_SIGN;
        case SC_RCPC:                       return U")   " CURRENCY_SIGN;
        case SC_LSPO:                       return U"(   " ICON_SHIFT;
        case SC_RSPC:                       return U")   " ICON_SHIFT;
        case SC_LAPO:                       return U"(    <\r     ~";
        case SC_RAPC:                       return U")    <\r     ~";
        case SC_SENT:                       return ARROWS_RETURN U"  " ICON_SHIFT;
        case TO(_EMJ):                      return U" " PRIVATE_EMOJI_1F600 U"\v" ICON_LAYER LAYER_SWITCH;
        // "WakeX" did not fit — measured, it clipped 101 pixels off the 72px panel,
        // which is exactly how it was reported. The name was also opaque: what this
        // toggles is whether the FIRST press after the displays go dark is swallowed
        // (wake only) or passed through to the host, so it now says "Wake only".
        //
        // ⚠️ That needs HINT_SMALL, and HINT_SMALL latches for the REST of the string —
        // including the switch, which came out a 17px blob. So the SWITCH goes FIRST,
        // on the top line, and the small label below it. That inverts the text-then-
        // switch order of Dbg/Mods/Cmds beside it, deliberately: this is the one key on
        // the row whose label needs two words, and a legible state indicator beats a
        // consistent one. Measured: inks x0..69 y9..39, zero clipped.
        // The word on top, the switch under it. HINT_SMALL latches for the REST of
        // the string (icons included), so the switch has to come first if it is to
        // stay full size -- hence the two lines are ordered word-then-switch here
        // and switch-then-word nowhere.
        case KC_DEADKEY:                    return (state_flags & DEAD_KEY_ON_WAKEUP) == 0
                                                       ? U"Wake\r\v" ICON_SWITCH_OFF
                                                       : U"Wake\r\v" ICON_SWITCH_ON;
        // No on/off switch: the reveal is momentary chrome, not a setting anyone
        // needs to read back — pressing it makes the extra keys appear, which is
        // the whole of the feedback. It leaves the layer with the rest of the
        // state, so there is nothing to report when the board is not on _SL.
        case KC_SETTINGS_MORE:              return U"More";
        // ⚠️ This one had NO case at all, so to_static_text() returned NULL,
        // translate_keycode() had no row for a QK_KB-range keycode, and the keycap
        // rendered EMPTY. Same seam as the render_key()/to_static_text() pairing
        // note in CLAUDE.md — a key with no legend is indistinguishable from a bug.
        // ⚠️ Do NOT add KC_IDDQD or KC_L0..KC_L4 here. They are not missing: this
        // function is consulted FIRST by to_static_text(), which carries its own,
        // better cases for them further down — KC_IDDQD is deliberately BLANK until
        // typing IDDQD arms the doom easter egg (doom_mode.c), and KC_L0..KC_L4 draw
        // a lit/unlit toggle showing which layout is active. A case here shadows
        // both, which gives the easter egg away and loses the active-layout mark.
        // ⚠️ EVERY two-line TEXT legend on the board is HINT_SMALL, and it has to be:
        // `\v` advances a fixed 15px while the base face inks ~20px above the baseline,
        // so two full-size text lines physically cannot fit a 40px panel. At full size
        // all 19 of them overlapped by ~5 rows and five also ran off the right edge
        // (Line/join lost 55 pixels, the four `pin` cells 9 each). There is no placement
        // that rescues it — a 2px gap would need the second baseline at y45, past the
        // panel — so the face is the only variable left.
        //
        // The leading spaces are RE-TUNED, not inherited: a space advances half as far
        // at half scale, so the old counts collapsed the centring they existed to
        // provide. Each pair was measured (line 2 centred under line 1, block centred in
        // the 72px window, zero clipped pixels); re-measure rather than eyeball if you
        // change a word.
        //
        // The word-over-SWITCH and word-over-ICON_LAYER legends are deliberately NOT in
        // this set and stay full size — a 15px switch and a 16px layer icon both clear
        // the 15px advance (measured: 2-3px gaps, nothing clipped).
        case KC_STORE_EE:                   return HINT_SMALL U"    Store\r\v      EE";
        // Caps Word and Auto Shift (cmd 44 v30). Static legends, without an on/off
        // mark: the state is the master's alone and the slave draws half the keys.
        case CW_TOGG:                       return HINT_SMALL U"    Caps\r\v     Word";
        case AS_TOGG:                       return U"Auto\r\v " ICON_SHIFT;
        case AS_ON:                         return U"Auto\r\v" ICON_SHIFT ICON_SWITCH_ON;
        case AS_OFF:                        return U"Auto\r\v" ICON_SHIFT ICON_SWITCH_OFF;
        case AS_UP:                         return U"Auto\r\v" ICON_SHIFT HINT_SMALL U" +10";
        case AS_DOWN:                       return U"Auto\r\v" ICON_SHIFT HINT_SMALL U" -10";
        case AS_RPT:                        return U"Auto\r\v" ICON_SHIFT HINT_SMALL U" ms";
        // The two host-only settings that now have a key each. Both show the
        // ACTIVE value, so the keycap answers "what is it set to" without a press.
        case KC_IDLE_STYLE:                 return idle_style_legend();
        case KC_IDLE_TIMEOUT:               return idle_timeout_legend();
        case KC_GLYPH_SCRIPT:               return glyph_script_legend();
        // ⚠️ This legend used to be DEAD: update_displays() carried a bespoke
        // `else if (keycode == KC_EDEN)` branch that drew its own hardcoded strings
        // through mid_fonts and never consulted this string at all. That branch also
        // sat AFTER the `text != NULL` test, so it bypassed the KC_SETTINGS_MORE gate
        // and the key stayed visible while every other advanced key hid. Both are gone
        // — the branch is deleted and this is the real legend, drawn like any other.
        case KC_EDEN:                       return MID_TWO_LINE("RESET", "Eden");
        case KC_DEMO:                       return MID_TWO_LINE("Demo", "Mode");
        case KC_DEMO_KEYS:                  return MID_TWO_LINE("Key", "Demo");
        // The AI key (ai_mode.h): one 72x40 IconsFont glyph (resident, no pack
        // needed), generated by dev/tools/ai_key_icon.py. render_key() is reached only
        // when this returns NULL, so this one glyph is the whole legend on both halves.
        case KC_AI:                         return ICON_AI_KEY;
        // ⚠️ KC_GLYPH_SIZE_UP is handled in to_static_text() (poly_keymap.c), NOT here.
        // Its legend depends on the current tier AND on whether Shift is held, and the
        // SYNCED mods live in poly_layer_t — this function only receives led_t, so the
        // slave half would draw the master's tier with its own (always-clear) mods.
        // KC_GLYPH_SIZE_DOWN keeps a plain legend: the keycode still exists and still
        // steps down, it is simply not mapped any more (one key + Shift replaced the
        // pair), so this case only matters to a custom keymap that maps it.
        case KC_GLYPH_SIZE_DOWN:            return U"  " ICON_FONT_SMALLER;
        // These two name the STATE they select rather than wearing an on/off switch.
        // A switch under "Mods" answers "is it on?", which was never the question —
        // both keys choose between two renderings, so the keycap says which one is
        // showing. That also retires the separate "Text:" label key that used to sit
        // beside them explaining what the switches meant.
        case KC_TOGMODS:                    return (state_flags & MODS_AS_TEXT) == 0 ? MID_TWO_WORD("Mods", "Icon")
                                                                                     : MID_TWO_WORD("Mods", "Text");
        case KC_TOGTEXT:                    return (state_flags & MORE_TEXT) == 0 ? MID_TWO_WORD("Cmds", "Icon")
                                                                                  : MID_TWO_WORD("Cmds", "Text");
        case QK_LEAD:                       return U"Lead";
        case KC_HYPR:                       return (state_flags & MORE_TEXT) != 0 ? U"Hypr" : U" " PRIVATE_HYPER;
        case KC_MEH:                        return (state_flags & MORE_TEXT) != 0 ? U"Meh" : U" " PRIVATE_MEH;
        case KC_EXEC:                       return U"Exec";
        case KC_NUM_LOCK:                   return !state.num_lock ? U"Nm" ICON_NUMLOCK_OFF : U"Nm" ICON_NUMLOCK_ON;
        case KC_KP_SLASH:                   return U"/";
        case KC_KP_ASTERISK:                return U"*";
        case KC_KP_MINUS:                   return U"-";
        case KC_KP_7:                       return !state.num_lock ? ARROWS_LEFTSTOP : U"7";
        case KC_KP_8:                       return !state.num_lock ? U"   " ICON_UP : U"8";
        case KC_KP_9:                       return !state.num_lock ? ARROWS_UPSTOP : U"9";
        case KC_KP_PLUS:                    return U"+";
        case KC_KP_4:                       return !state.num_lock ? U"  " ICON_LEFT : U"4";
        case KC_KP_5:                       return !state.num_lock ? U"" : U"5";
        case KC_KP_6:                       return !state.num_lock ? U"  " ICON_RIGHT : U"6";
        case KC_KP_EQUAL:                   return U"=";
        case KC_KP_1:                       return !state.num_lock ? ARROWS_RIGHTSTOP : U"1";
        case KC_KP_2:                       return !state.num_lock ? U"   " ICON_DOWN : U"2";
        case KC_KP_3:                       return !state.num_lock ? ARROWS_DOWNSTOP : U"3";
        case KC_CALCULATOR:                 return U"   " PRIVATE_CALC;
        case KC_KP_0:                       return !state.num_lock ? U"Ins" : U"0";
        case KC_KP_DOT:                     return !state.num_lock ? U"Del" : U".";
        case KC_KP_ENTER:                   return U"Enter";
        case QK_BOOTLOADER:                 return U"Boot";
        case QK_DEBUG_TOGGLE:               return ((state_flags & DBG_ON) == 0) ? U"Dbg\r\v" ICON_SWITCH_OFF : U"Dbg\r\v" ICON_SWITCH_ON;
        case RM_PREV:                       return U" " ICON_LEFT PRIVATE_LIGHT;
        case KC_RGB_TOG:                    return (state_flags & RGB_ON) == 0 ? U"RGB\r\v" ICON_SWITCH_OFF : U"RGB\r\v" ICON_SWITCH_ON;
        case RM_NEXT:                       return PRIVATE_LIGHT ICON_RIGHT;
        case RM_HUEU:                       return RGB_VALUE(UP_4PX RIGHT_20PX UP_2PX DEGREE DOWN_2PX U"+", U"", RIGHT_16PX, "Hue");
        case RM_HUED:                       return RGB_VALUE(UP_4PX RIGHT_24PX DEGREE U"-", U"", RIGHT_16PX, "Hue");
        case RM_SATU:                       return RGB_VALUE(HINT_MOVE(RGB_POS_SAT_ICON) HINT_HALF ICON_RGB_SAT HINT_MOVE(RGB_POS_SAT_PLUS) U"+", DOWN_2PX, RIGHT_20PX, "Sat");
        case RM_SATD:                       return RGB_VALUE(HINT_MOVE(RGB_POS_SATM_ICO) HINT_HALF ICON_RGB_SAT HINT_MOVE(RGB_POS_SAT_MINS) U"-", DOWN_4PX, RIGHT_20PX, "Sat");
        case RM_VALU:                       return RGB_VALUE(HINT_MOVE(RGB_POS_VAL_ICON) HINT_HALF ICON_RGB_VAL HINT_MOVE(RGB_POS_VAL_PLUS) U"+", U"", RIGHT_6PX, "Bright");
        case RM_VALD:                       return RGB_VALUE(HINT_MOVE(RGB_POS_VALM_ICO) HINT_HALF ICON_RGB_VAL HINT_MOVE(RGB_POS_VAL_MINS) U"-", DOWN_2PX, RIGHT_6PX, "Bright");
        case RM_SPDU:                       return RGB_VALUE(UP_4PX RIGHT_20PX UP_10PX ICON_RGB_SPD DOWN_10PX U"+", U"", RIGHT_8PX, "Speed");
        case RM_SPDD:                       return RGB_VALUE(UP_4PX RIGHT_24PX UP_8PX ICON_RGB_SPD DOWN_8PX U"-", U"", RIGHT_8PX, "Speed");
        case RGB_MODE_PLAIN:                return RGB_PRESET(RIGHT_12PX, "Solid");
        case RGB_MODE_BREATHE:              return RGB_PRESET(RIGHT_4PX,  "Breath");
        case RGB_MODE_SWIRL:                return RGB_PRESET(RIGHT_12PX, "Cycle");
        case RGB_MODE_RAINBOW:              return RGB_PRESET(U"",         "Rainbw");
        case KC_MEDIA_NEXT_TRACK:           return ICON_RIGHT ICON_RIGHT;
        case KC_MEDIA_PLAY_PAUSE:           return U"  " ICON_RIGHT;
        case KC_MEDIA_STOP:                 return ICON_MEDIA_STOP;
        case KC_MEDIA_PREV_TRACK:           return ICON_LEFT ICON_LEFT;
        case MS_ACL0:                       return U">>";
        case MS_ACL1:                       return U">>>";
        case MS_ACL2:                       return U">>>>";
        case MS_BTN1:                       return U"  " ICON_LMB;
        case MS_BTN2:                       return U"  " ICON_RMB;
        case MS_BTN3:                       return U"  " ICON_MMB;
        case MS_UP:                         return U"  " ICON_UP;
        case MS_DOWN:                       return U"  " ICON_DOWN;
        case MS_LEFT:                       return U"  " ICON_LEFT;
        case MS_RGHT:                       return U"  " ICON_RIGHT;
        // No leading pad: ICON_MUTE is two glyphs 56px wide and already centred by
        // the speaker's own xOffset — the U"  " its neighbours carry would push the
        // cancellation X off the panel.
        case KC_AUDIO_MUTE:                 return ICON_MUTE;
        case KC_AUDIO_VOL_DOWN:             return U"  " PRIVATE_VOL_DOWN;
        case KC_AUDIO_VOL_UP:               return U"  " PRIVATE_VOL_UP;
        // macOS has no Print Screen, Scroll Lock or Pause. It reads the three keys as
        // F13, F14 and F15: F13 has no default action (screenshots are Cmd+Shift+3/4/5,
        // see features/hints/os_hints.c), F14 lowers and F15 raises the display
        // brightness. The legend shows that, with the same suns as KC_DDIM/KC_DBRI.
        case KC_PRINT_SCREEN:               return kc_os_is_apple() ? U" F13" : U"  " PRIVATE_IMAGE;
        // "Scr" plus a badge that goes solid while the lock is engaged — the same
        // shape as the Caps Lock and Num Lock keys above, which is why it reads at a
        // glance. Drawn rather than baked: the resident icon band has no free slots.
        case KC_SCROLL_LOCK:                return kc_os_is_apple() ? ICON_BRIGHT_DOWN : (state.scroll_lock ? ICON_SCRLOCK_ON : ICON_SCRLOCK_OFF);
        case KC_PAUSE:                      return kc_os_is_apple() ? ICON_BRIGHT_UP : ICON_PAUSE_TEXT;
        case KC_INSERT:                     return U"Ins";
        case KC_HOME:                       return ARROWS_LEFTSTOP;
        case KC_END:                        return U"   " ARROWS_RIGHTSTOP;
        case KC_PAGE_UP:                    return U"  " ARROWS_UPSTOP;
        case KC_PAGE_DOWN:                  return U"  " ARROWS_DOWNSTOP;
        case KC_DELETE:                     return (state_flags & MORE_TEXT) != 0 ? U"Del" : TECHNICAL_ERASERIGHT;
        case KC_MYCM:                       return U"  " PRIVATE_PC;
        case TO(_SL):                       return PRIVATE_SETTINGS U"\v" ICON_LAYER LAYER_SWITCH;
        case MO(_FL):                       return U"Fn\r\v\t" ICON_LAYER;
        case TO(_NL):                       return U"Nm\r\v\t" ICON_LAYER LAYER_SWITCH;
        case MO(_NL):                       return U"Nm\r\v\t" ICON_LAYER;
        case TO(_BL):
        case KC_BASE:                       return U"Base\r\v\t" ICON_LAYER LAYER_SWITCH;
        case OSL(_UL):                      return U"Util\r\v\t" ICON_LAYER LAYER_ONESHOT;
        case MO(_UL):                       return U"Util\r\v\t" ICON_LAYER;
        case TO(_UL):                       return U"Util\r\v\t" ICON_LAYER LAYER_SWITCH;
        case TO(_ML):                       return U"MIDI\r\v\t" ICON_LAYER LAYER_SWITCH;
        case MO(_ADDLANG1):                 return (state_flags & MORE_TEXT) != 0 ? U"Intl" : INTL_LAYER_LEGEND;
        case KC_LAT_REMAP:                  return (state_flags & MORE_TEXT) != 0 ? U"Map" : INTL_REMAP_LEGEND;
        case KC_F1:                         return U" F1";
        case KC_F2:                         return U" F2";
        case KC_F3:                         return U" F3";
        case KC_F4:                         return U" F4";
        case KC_F5:                         return U" F5";
        case KC_F6:                         return U" F6";
        case KC_F7:                         return U" F7";
        case KC_F8:                         return U" F8";
        case KC_F9:                         return U" F9";
        case KC_F10:                        return U" F10";
        case KC_F11:                        return U" F11";
        case KC_F12:                        return U" F12";
        case KC_F13:                        return U" F13";
        case KC_F14:                        return U" F14";
        case KC_F15:                        return U" F15";
        case KC_F16:                        return U" F16";
        case KC_F17:                        return U" F17";
        case KC_F18:                        return U" F18";
        case KC_F19:                        return U" F19";
        case KC_F20:                        return U" F20";
        case KC_F21:                        return U" F21";
        case KC_F22:                        return U" F22";
        case KC_F23:                        return U" F23";
        case KC_F24:                        return U" F24";
        // MODS_AS_TEXT (the text/icon mode setting) picks the word or the symbol for
        // every modifier, on every OS.
        case KC_LEFT_CTRL:
        case KC_RIGHT_CTRL:                 return (state_flags & MODS_AS_TEXT) != 0 ? U"Ctrl" : (kc_os_is_apple() ? ICON_MAC_CONTROL : TECHNICAL_CONTROL);
        // OS-aware modifier legends. On macOS the GUI and Alt keys are SWAPPED
        // (both legend and keycode — see process_record) so the physical row matches
        // a Mac's Ctrl–Option–Command order: the GUI key becomes Option ⌥ and the
        // Alt key becomes Command ⌘. Other OSes keep ⎇ Alt and the per-OS GUI icon.
        // All glyphs are resident (Technical2/GuiKey/IconsFont) — render with no pack.
        case KC_LEFT_ALT:                   return (state_flags & MODS_AS_TEXT) != 0 ? (kc_os_is_apple() ? U"Cmd"  : U"Alt")  : (kc_os_is_apple() ? TECHNICAL_COMMAND : TECHNICAL_ALTERNATIVE);
        case KC_RIGHT_ALT:                  return (state_flags & MODS_AS_TEXT) != 0 ? (kc_os_is_apple() ? U"Cmd"  : U"RAlt") : (kc_os_is_apple() ? TECHNICAL_COMMAND : TECHNICAL_ALTERNATIVE);
        case KC_LGUI:
        case KC_RGUI:                       return (state_flags & MODS_AS_TEXT) != 0 ? (kc_os_is_apple() ? U"Opt"  : U"GUI")  : (kc_os_is_apple() ? TECHNICAL_OPTION  : kc_os_gui_icon());
        case KC_LEFT:                       return U"  " ICON_LEFT;
        case KC_RIGHT:                      return U"  " ICON_RIGHT;
        case KC_UP:                         return U"  " ICON_UP;
        case KC_DOWN:                       return U"  " ICON_DOWN;
        case KC_CAPS_LOCK:                  return state.caps_lock ? U"Cap" ICON_CAPSLOCK_ON : U"Cap" ICON_CAPSLOCK_OFF;
        case KC_LSFT:
        case KC_RSFT:                       return (state_flags & MODS_AS_TEXT) != 0 ? U"Shft" : U" " ICON_SHIFT;
        case KC_NO:                         return U"";
        // The eight brightness keys read as ONE family: every legend is a sun whose
        // rays grow with the level, so the keycaps say the same thing the status
        // OLED's sun already says. Each is a single resident IconsFont glyph, which
        // also keeps every glyph of a legend in one font (see the baseline-align
        // rule in CLAUDE.md) — the old set mixed an arrow, five moon phases and a
        // text+toggle composite and shared no visual language at all.
        //
        // ⚠️ The five presets were MOON PHASES, and the mapping ran BACKWARDS from
        // the obvious reading: PRIVATE_DISP_BRIGHT was U+1F311 🌑 NEW MOON, i.e. the
        // all-black disc, because it depicted the unlit screen rather than the
        // brightness. Nothing else on the board used that convention.
        // ⚠️ No leading pad space here, unlike the ICON_LEFT/_RIGHT legends above:
        // each of these carries its own xOffset measured from BUFFER_X, so a space
        // would advance the cursor and shift the whole cell right.
        case KC_DMIN:                       return ICON_BRIGHT_0;
        case KC_D1Q:                        return ICON_BRIGHT_1;
        case KC_DHLF:                       return ICON_BRIGHT_2;
        case KC_D3Q:                        return ICON_BRIGHT_3;
        case KC_DMAX:                       return ICON_BRIGHT_4;
        // Relative steps: no staircase (they name no level), so the sun's own size
        // carries the direction and a +/- states it.
        case KC_DDIM:                       return ICON_BRIGHT_DOWN;
        case KC_DBRI:                       return ICON_BRIGHT_UP;
        // Auto-brightness (host daylight / LTR-559 sensor). State-reflecting like the
        // other toggles on these layers — a bare "Auto" said neither what was
        // automatic nor whether it was currently on. ⚠️ It spells the MODE out rather
        // than wearing ICON_SWITCH_ON/OFF: a toggle beside a sun reads as "the light
        // is on/off", which is the one thing this key does not control.
        case KC_DAUTO:                      return get_brightness_auto_mode() ? ICON_BRIGHT_AUTO : ICON_BRIGHT_MAN;
        case KC_LANG:                       return (state_flags & MORE_TEXT) != 0 ? U"Lang" : PRIVATE_WORLD;
        case SH_TOGG:                       return U"SwpH";
        case QK_MAKE:                       return U"Make";
        case EE_CLR:                        return U"ClrEE";
        case QK_REBOOT:                     return U" " ARROWS_CIRCLE;
        case KC_LNG1:                       return U"Han/Y";
        case KC_APP:                        return (state_flags & MORE_TEXT) != 0 ? U" Ctx" : ICON_CONTEXT_MENU;
        case DE_GRV:                        return U"`"; //neo layout
        case KC_CUT:                        return U"Cut";
        case KC_COPY:                       return U"Copy";
        case KC_PASTE:                      return U"Paste";
        case KC_UNDO:                       return U"Undo";
        case KC_AGAIN:                      return U"Redo";
        case KC_FIND:                       return U"Find";
        case KC_SELECT:                     return HINT_SMALL U"    Word\r\v      sel";
        case KC_EXSEL:                      return HINT_SMALL U"    Line\r\v     sel";
        case KC_OPER:                       return HINT_SMALL U"    Line\r\v     join";
        case KC_CRSEL:                      return HINT_SMALL U"    Line\r\v     del";

        // OS-semantic action keys (KC_OS_*): plain labels for now; an OS-aware
        // legend (⌘ vs ⌃) follows with the modifier-legend swap.
        case KC_OS_COPY:                    return U"Copy";
        case KC_OS_CUT:                     return U"Cut";
        case KC_OS_PASTE:                   return U"Paste";
        case KC_OS_UNDO:                    return U"Undo";
        case KC_OS_REDO:                    return U"Redo";
        case KC_OS_SELALL:                  return U"SelAll";
        case KC_OS_FIND:                    return U"Find";
        case KC_OS_LOCK:                    return U"Lock";
        case KC_OS_SCRSHOT:                 return U"Snip";
        case KC_OS_SEARCH:                  return U"Srch";
        case KC_OS_APP_SWITCH:              return HINT_SMALL U"    App\r\v     sw";
        case KC_OS_WIN_SWITCH:              return HINT_SMALL U"    Win\r\v     sw";
        case KC_OS_EMOJI:                   return U"Emoji";
        case KC_OS_WORD_LEFT:               return U"Word" ICON_LEFT;
        case KC_OS_WORD_RIGHT:              return U"Word" ICON_RIGHT;
        case KC_OS_LINE_HOME:               return U"Line" ICON_LEFT;
        case KC_OS_LINE_END:                return U"Line" ICON_RIGHT;
        // OS status / control: top line = active OS, bottom = auto vs manual pin.
        case KC_OS_ICON: {
            const bool autom = (get_local_state()->active_os & POLY_OS_AUTO_FLAG) != 0;
            switch (get_local_state()->active_os & POLY_OS_VALUE_MASK) {
                case POLY_OS_WINDOWS: return autom ? HINT_SMALL U"    Win\r\v    auto" : HINT_SMALL U"    Win\r\v    pin";
                case POLY_OS_MACOS:   return autom ? HINT_SMALL U"    Mac\r\v    auto" : HINT_SMALL U"    Mac\r\v     pin";
                case POLY_OS_LINUX:   return autom ? HINT_SMALL U"    Lnx\r\v    auto" : HINT_SMALL U"    Lnx\r\v    pin";
                case POLY_OS_LINUX_GNOME: return HINT_SMALL U"    Gnm\r\v    auto";   // DE is host-detected (auto-only)
                case POLY_OS_LINUX_KDE:   return HINT_SMALL U"    Kde\r\v    auto";
                case POLY_OS_LINUX_XFCE:     return HINT_SMALL U"    Xfc\r\v    auto";
                case POLY_OS_LINUX_CINNAMON: return HINT_SMALL U"    Cin\r\v    auto";
                case POLY_OS_LINUX_COSMIC:   return HINT_SMALL U"    Cos\r\v    auto";
                case POLY_OS_LINUX_MATE:     return HINT_SMALL U"    Mat\r\v    auto";
                case POLY_OS_ANDROID: return autom ? HINT_SMALL U"    And\r\v    auto" : HINT_SMALL U"    And\r\v    pin";
                default:              return autom ? HINT_SMALL U"    OS?\r\v    auto" : HINT_SMALL U"    OS?\r\v    pin";
            }
        }
        // OS selection keys: name on top, a toggle glyph below marking the active
        // choice (radio-style — exactly one is ON). AUTO is ON in auto mode; each
        // pin key is ON when that OS is the active pinned one.
        case KC_OS_SET_AUTO ... KC_OS_SET_END - 1: {
            const uint8_t sel   = (uint8_t)(keycode - KC_OS_SET_BASE);
            const bool    autom = (get_local_state()->active_os & POLY_OS_AUTO_FLAG) != 0;
            const uint8_t cur   = get_local_state()->active_os & POLY_OS_VALUE_MASK;
            const bool    on    = (sel == POLY_OS_UNKNOWN) ? autom : (!autom && sel == cur);
            switch (sel) {
                case POLY_OS_UNKNOWN: return on ? U"Auto\r\v" ICON_SWITCH_ON : U"Auto\r\v" ICON_SWITCH_OFF;
                case POLY_OS_WINDOWS: return on ? U"Win\r\v"  ICON_SWITCH_ON : U"Win\r\v"  ICON_SWITCH_OFF;
                case POLY_OS_MACOS:   return on ? U"Mac\r\v"  ICON_SWITCH_ON : U"Mac\r\v"  ICON_SWITCH_OFF;
                case POLY_OS_LINUX:   return on ? U"Lnx\r\v"  ICON_SWITCH_ON : U"Lnx\r\v"  ICON_SWITCH_OFF;
                case POLY_OS_ANDROID: return on ? U"And\r\v"  ICON_SWITCH_ON : U"And\r\v"  ICON_SWITCH_OFF;
                default:              return U"";   // reserved iOS slot + host-only DEs aren't pinnable
            }
        }

        //The following entries will over-rule language specific entries in the follow language lookup table,
        //however with this we can control them by flags and so far those where not language specific anyway.
        case KC_ENTER:                      return (state_flags & MORE_TEXT) != 0 ? U"Enter" : ARROWS_RETURN;
        // In text mode Esc is a word in the 19px mid face: at full size the word reaches
        // x 40 and an app's ESC mark (copy_overlay_to_buffer, 3px courtyard) cut 14-24px
        // out of the "c"; in the mid face it ends at x 29 and none of the marks touch it.
        case KC_ESCAPE:                     return (state_flags & MORE_TEXT) != 0 ? HINT_MID U"Esc" : TECHNICAL_ESCAPE;
        case KC_BACKSPACE:                  return (state_flags & MORE_TEXT) != 0 ? U"Bksp" : TECHNICAL_ERASELEFT;
        case KC_TAB:                        return (state_flags & MORE_TEXT) != 0 ? U"Tab" : ARROWS_TAB;
        case KC_SPACE:                      return (state_flags & MORE_TEXT) != 0 ? U"Space" : ICON_SPACE;

        default: return NULL;
    }
}
