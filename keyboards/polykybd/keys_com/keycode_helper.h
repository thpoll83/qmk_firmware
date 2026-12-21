// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "polykybd.h"
#include "quantum/quantum.h"
#include "quantum/quantum_keycodes.h"
#include "keymap_german.h"

#include "base/com.h"
#include "base/lang_num.h"   // poly_lang_t
#include "lang/named_glyphs.h"

#include "led.h"
#include "keys_com/layers.h"

// A mod-tap's TAP keycode, or `kc` unchanged. ⚠️ Every legend producer must unwrap
// the same way: render_key() and to_static_text() are a pair, and a mod-tap that one
// unwrapped and the other did not drew no letter at all (field, 2026-08-18).
static inline uint16_t poly_mt_tap(uint16_t kc) {
    return IS_QK_MOD_TAP(kc) ? QK_MOD_TAP_GET_TAP_KEYCODE(kc) : kc;
}

// Legends for the two Intl-layer keys that do something other than what their
// base-layer symbol says. Both are plain RESIDENT latin, so they render with no
// font pack flashed and cost no glyph: this layer is *about* latin letters, so
// the letters are the icon. An earlier version drew a rounded-rect tile around
// them as a custom IconsFont glyph — dropped, along with the glyph, once the
// frame turned out to add nothing the letters were not already saying.
// ---- layer-key notation ---------------------------------------------------
// Every layer key draws ICON_LAYER; the MARK AFTER IT says what kind of layer key it
// is. Three cases, and only two of them need a mark:
//
//   (none)          MOMENTARY — you are on that layer only while you hold the key.
//   LAYER_ONESHOT   one-shot — the layer survives exactly one more keypress.
//   LAYER_SWITCH    switch — the board STAYS there until something takes it back.
//
// ⚠️ Momentary is UNMARKED because it is the common case and the least surprising one:
// let go and you are back. The two marks sit on the behaviours that outlive the finger,
// which is what a new owner actually needs warning about. The `!` used to mean the
// opposite (it marked momentary, on ONE of the two momentary keys), so a board with an
// older firmware reads a mark it no longer has.
//
// ⚠️ The mark goes AFTER ICON_LAYER, never after the layer's NAME. On the second line
// the icon ends at x=50 of 72, so a mark there is free no matter how long the name is —
// "Base" plus a mark after the word measured 5px from the edge, and after the icon it
// costs nothing at all. It also reads better: the mark modifies the LAYER, not the word.
// ⚠️ ICON glyphs, not the ASCII characters they replaced. Both are 16 px tall with
// ICON_LAYER's exact yOffset, because they sit directly beside it and a mark 4 px taller
// than the icon reads as a mistake rather than as a style — the text face's '!' is h=20
// against the icon's h=16.
//
// ⚠️ They are RESIDENT (IconsFont, plane-16 PUA, see docs/display/font-pack.md), not pack glyphs.
// U+26A1 ⚡ does exist in the symbol bundle at h=29 — half-size would land near 15,
// close enough — but a core layer key must not go blank on a keyboard whose font pack
// was never flashed.
#define LAYER_ONESHOT               ICON_LAYER_ONESHOT
#define LAYER_SWITCH                ICON_LAYER_SWITCH

#define INTL_LAYER_LEGEND   U"\x130\xF1\x21B\x142"   // Intl, spelled in accented latin
#define INTL_PICKER_LEGEND  U"\xC1\xBB\xC6"           // Á»Æ — Ctrl: pick another variation
// à»ñ — reassign which LETTER this key hosts (vs Á»Æ, which picks another form of
// the SAME letter). Same "»" = "becomes" idiom, lower case and a different letter
// on the right, so the pair reads as one family without looking identical.
// ⚠️ à, NOT a: kdisp_write_gfx_char baseline-aligns every glyph by
// `font->yAdvance - fonts[0]->yAdvance`, so glyphs from DIFFERENT fonts land on
// different baselines. Plain 'a' is in _Base_ (yAdvance 37 => -3px) while » and ñ
// are in _SupAndExtA_ (44 => +4px), which sat the 'a' SEVEN pixels high. Á»Æ above
// is even only because all three of its glyphs are Latin-1, i.e. one font. Keep
// every glyph in a multi-glyph legend inside one font, or position it explicitly.
#define INTL_REMAP_LEGEND   U"\xE0\xBB\xF1"

/*[[[cog
import cog
import os
from textwrap import wrap
import os, sys
sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(cog.inFile)), "../lang")))
import lang_table  # the YAML in lang/lut/, read like the old lang_lut.xlsx
wb = lang_table.load_workbook()
sheet = wb['key_lut']

languages = []
lang_index = 0
lang_key = sheet["B1"].value
while lang_key:
    lang_key = lang_key.replace("-", "").upper()
    languages.append(lang_key)
    if lang_index==0:
        cog.outl(f"#define INIT_LANG LANG_{lang_key}")
    lang_index = lang_index + 1
    lang_key = sheet.cell(row = 1, column = 2 + lang_index*4).value
]]]*/
#define INIT_LANG LANG_ENUS
//[[[end]]]

enum my_keycodes {
    KC_LANG = QK_KB_0,
    KC_DMIN,
    KC_DMAX,
    KC_DDIM,
    KC_DBRI,
    KC_DHLF,
    KC_D1Q,
    KC_D3Q,
    KC_BASE,
    KC_L0,
    KC_L1,
    KC_L2,
    KC_L3,
    KC_L4,
    KC_DEADKEY,
    KC_TOGMODS,
    KC_TOGTEXT,
    KC_RGB_TOG,
    KC_STORE_EE,   // flush all user state to EEPROM now (both halves)
    /*[[[cog
      # Join rather than emitting "KC_LAT{i}, " per item: cog.out() writes verbatim,
      # so a per-item separator also lands after the LAST item and the generated line
      # ends in a trailing space. qmk format-text strips trailing whitespace, so the
      # committed line and the cog output then disagree forever and every `cog -r`
      # dirties this file.
      cog.out(", ".join(f"KC_LAT{idx}" for idx in range(10)) + ",")
    ]]]*/
    KC_LAT0, KC_LAT1, KC_LAT2, KC_LAT3, KC_LAT4, KC_LAT5, KC_LAT6, KC_LAT7, KC_LAT8, KC_LAT9,
    //[[[end]]]
    // Toggle host-driven (daylight/auto) display brightness vs. manual control.
    // Appended at the end of the QK_KB_0 range so existing keycode values (incl.
    // KC_LAT*) and the QK_USER_0-based KCL_* range below are NOT renumbered.
    KC_DAUTO,
    // Doom easter-egg menu item (utilities layer, doom builds only): renders
    // blank and is inert until typing IDDQD arms it (doom_mode.c) — then it
    // shows "IDDQD" on the master half and pressing it starts the game.
    // Never emits HID output; a dead blank key in normal builds. Appended
    // for the same no-renumbering reason as KC_DAUTO.
    KC_IDDQD,
    // Latin-variation picker, keys 11 and 12, plus the two page arrows.
    //
    // ⚠️ These are APPENDED here rather than grown out of the cog block above
    // (`range(10)` -> `range(12)`), for the same no-renumbering reason as KC_DAUTO
    // and KC_IDDQD: widening that range would push KC_DAUTO/KC_IDDQD up by two, and
    // those values are what a host-remapped key stores in the dynamic-keymap EEPROM.
    // The cost is that KC_LAT0..KC_LAT9 and KC_LAT10..KC_LAT11 are NOT contiguous —
    // use latin_picker_slot() (latin_picker.c) instead of `keycode - KC_LAT0`, and do
    // not write `KC_LAT0 ... KC_LAT11` as a case range.
    KC_LAT10,
    KC_LAT11,
    // Page through a letter's variations when it has more than the picker can show
    // at once. Both live on the OUTER LEFT of the picker row on both variants, so
    // the position is the same muscle memory on split72 (12 slots) and split42 (10).
    KC_LAT_PAGE_PREV,
    KC_LAT_PAGE_NEXT,
    // Reassign which LETTER a key hosts on the Intl layer, so several keys can carry
    // variations of the same letter (French wants e, è, é and ê at once). Held with
    // Intl it opens remap mode: pick the key, then pick the letter; Shift+it clears
    // every assignment. See latin_remap_* in poly_keymap.c.
    KC_LAT_REMAP,
    // Step the keycap legend SIZE (enum poly_glyph_size: small <-> medium <-> large),
    // the same setting the host drives over HID cmd 34 — on keys, so the keyboard can
    // be made readable without the host app. Two keys rather than one cycling key:
    // the pair carries Unicode's own INCREASE/DECREASE FONT SIZE symbols, which say
    // what they do with no text, and stepping CLAMPS at each end so a size is reached
    // by pressing in one direction rather than by counting wraps. Appended at the tail
    // for the same no-renumbering reason as KC_DAUTO/KC_IDDQD/KC_LAT*.
    KC_GLYPH_SIZE_DOWN,
    KC_GLYPH_SIZE_UP,
    // Emoji layer search mode (docs/features/emoji-search.md). KC_EMJ_MODE switches the
    // layer between category tabs and keyword search; KC_EMJ_S_CLEAR clears the
    // query; KC_EMJ_S_BKSP and KC_EMJ_S_SPACE are Backspace and Space in the query.
    // All three are blank and inert in tab mode. Appended for the same
    // no-renumbering reason as KC_DAUTO.
    KC_EMJ_MODE,
    KC_EMJ_S_CLEAR,
    KC_EMJ_S_BKSP,
    KC_EMJ_S_SPACE,
    // The AI key (ai_mode.h): turns the number row and ESC into the agent cards of
    // the host's agent registry (cmd 45 / 46). Bound in no keymap; the user puts it
    // on a key with the host's layout editor. Handled and SWALLOWED in
    // process_record_user(). Appended for the same no-renumbering reason as KC_DAUTO.
    KC_AI,
    // FREE for new keycodes: the first 160 language keycodes of firmware before
    // protocol 47 (QK_USER_0 + n). Every language keycode is now KCL_ENUS (0xA000) + n,
    // in its own enum below. A new keycode takes a value here with an explicit
    // initialiser (KC_FREE_USER_FIRST + k); the placeholder keeps LBL_TEXT and every
    // keycode after it at their values. board_init.c moves old stored language
    // keycodes to the new values once (KEYMAP_MIG_LANG_A000), before anything reads a
    // keymap; the firmware no longer reads the old values.
    KC_FREE_USER_FIRST = QK_USER_0,
    KC_FREE_USER_LAST = KC_FREE_USER_FIRST + 159,
        //Lables, no functionality:
    // ⚠️ UNMAPPED since the Mods/Cmds keys started naming their own state — the
    // "Text:" label key that explained the two switches beside them has no job left.
    // The entry STAYS: this block is append-only, and deleting one renumbers every
    // keycode after it, which would silently repoint any dynamic keymap already
    // stored in a keyboard's EEPROM.
    LBL_TEXT,

    // ── Emoji category layer keycodes ────────────────────────────────────────
    // Category tab keys: KC_EMJ_CAT_BASE + n  (n = 0 .. EMJ_NUM_CATEGORIES-1)
    KC_EMJ_CAT_BASE,
    // Page navigation (follow sequentially after CAT_BASE + 12 slots)
    KC_EMJ_PAGE_PREV = KC_EMJ_CAT_BASE + 12,
    KC_EMJ_PAGE_NEXT,
    // Top-row MRU controls: "Preset" loads the built-in recents, "Clear" empties them.
    KC_EMJ_PRESET,
    KC_EMJ_CLEAR,
    // MRU slot keys: KC_EMJ_MRU_BASE + n  (n = 0 .. MRU_CAP-1)
    KC_EMJ_MRU_BASE,
    // Emoji slot keys: KC_EMJ_SLOT_BASE + n  (n = 0 .. EMJ_SLOTS_PER_PAGE-1)
    KC_EMJ_SLOT_BASE = KC_EMJ_MRU_BASE + 12,
    // Sentinel — must stay <= QK_USER_MAX (0x7FFF)
    KC_EMJ_END = KC_EMJ_SLOT_BASE + 50,

    // ── Language selection layer keycodes (region tabs + paged slots) ─────────
    // The _LL layer mirrors the emoji layer: a top row of continent region tabs
    // (KC_LANG_CAT_BASE + n), then generic page-relative slot keycodes (resolved
    // to a LANG_* index at render/press time) so the same physical keys can page
    // through every language in the active region.
    KC_LANG_CAT_BASE,                              // region tabs: + n (n = 0 .. NUM_LANG_REGIONS-1)
    // Page navigation (follow sequentially after CAT_BASE + 12 slots, like emoji)
    KC_LANG_PAGE_PREV = KC_LANG_CAT_BASE + 12,
    KC_LANG_PAGE_NEXT,
    KC_LANG_PRESET,
    KC_LANG_CLEAR,
    KC_LANG_MRU_BASE,                              // + n  (n = 0 .. MRU_CAP-1)
    KC_LANG_SLOT_BASE = KC_LANG_MRU_BASE + 12,     // + n  (n = 0 .. LANG_SLOTS_PER_PAGE-1)
    KC_LANG_END = KC_LANG_SLOT_BASE + 58,          // headroom for all NUM_LANG slots

    // ── OS-semantic action keycodes ──────────────────────────────────────────
    // Each resolves at PRESS time to the correct key chord for the *active* OS
    // (get_local_state()->active_os) via the [action][os] table in os_actions.c —
    // e.g. KC_OS_COPY emits Ctrl+C on Windows/Linux but Cmd+C on macOS, KC_OS_LOCK
    // emits Win+L / Ctrl+Cmd+Q / Super+L. Drop them into keymaps[] like any keycode;
    // they give the "full palette on every OS" without per-OS layers. Append-only —
    // the polymod_os_actions chord table (its enum polymod_os_action, pinned
    // row-by-row by the _Static_asserts in poly_keymap.c) and the label switch
    // in keycode_helper.c track this order.
    KC_OS_ACTION_BASE,
    KC_OS_COPY = KC_OS_ACTION_BASE,
    KC_OS_CUT,
    KC_OS_PASTE,
    KC_OS_UNDO,
    KC_OS_REDO,
    KC_OS_SELALL,
    KC_OS_FIND,
    KC_OS_LOCK,
    KC_OS_SCRSHOT,        // region screenshot
    KC_OS_SEARCH,         // launcher / spotlight
    KC_OS_APP_SWITCH,     // application switcher
    KC_OS_WIN_SWITCH,     // window switcher
    KC_OS_EMOJI,          // emoji picker
    KC_OS_WORD_LEFT,      // move cursor one word left
    KC_OS_WORD_RIGHT,     // move cursor one word right
    KC_OS_LINE_HOME,      // move to start of line
    KC_OS_LINE_END,       // move to end of line
    KC_OS_ACTION_END,

    // OS status / control key: its legend shows the active OS + auto-or-pin badge
    // (the "see and verify the mode" key); pressing it cycles auto -> pin Windows
    // -> macOS -> Linux -> Android -> auto. (iOS is folded into macOS, and the
    // host-detected GNOME/KDE desktops are not separately cyclable.) Not part of
    // os_action_table.
    KC_OS_ICON,

    // OS selection keys (settings layer): one key per choice instead of the single
    // cycling KC_OS_ICON. KC_OS_SET_AUTO clears the manual pin (back to host/USB
    // detection); the rest pin a specific OS. The offset from KC_OS_SET_BASE is the
    // poly_os value, so KC_OS_SET_AUTO sits on the POLY_OS_UNKNOWN(0) slot and is
    // treated as "auto", while KC_OS_SET_WINDOWS == base + POLY_OS_WINDOWS, etc.
    // Append-only — the process_record range and the legend block track this order.
    KC_OS_SET_BASE,
    KC_OS_SET_AUTO = KC_OS_SET_BASE,        // + POLY_OS_UNKNOWN (0) -> auto mode
    KC_OS_SET_WINDOWS,                       // + POLY_OS_WINDOWS (1)
    KC_OS_SET_MACOS,                         // + POLY_OS_MACOS   (2)
    KC_OS_SET_LINUX,                         // + POLY_OS_LINUX   (3)
    KC_OS_SET_ANDROID,                       // + POLY_OS_ANDROID (4)
    // No KC_OS_SET_IOS: iOS is folded into macOS (identical keyboard operation), so
    // it is not separately user-selectable. POLY_OS_IOS (enum slot 5) is kept only as
    // a reserved tombstone — it is not a detection target (QMK OS_IOS maps to
    // POLY_OS_MACOS) and a persisted legacy 5 is migrated to macOS on load.
    KC_OS_SET_END,

    // Settings-layer key: replay the one-time startup ("Eden") animation on demand.
    // Appended at the very end (QK_USER range) so no existing keycode is renumbered.
    KC_EDEN,
    // Settings-layer cycle keys for the two display settings that were previously
    // reachable ONLY from the host (HID cmd 28 / 30), so a keyboard with no host app
    // could not change them at all. Both CYCLE (wrap) rather than clamp, unlike
    // KC_GLYPH_SIZE_UP/_DOWN: those carry a direction in their own glyph, while these
    // are one key each, and the sets are short enough to walk. Appended at the very
    // end for the same no-renumbering reason as KC_EDEN.
    KC_IDLE_STYLE,
    KC_GLYPH_SCRIPT,
    // Reveals the advanced half of the settings layer. Everything gated behind it
    // is either irreversible from the board (Boot, Restart), a debug affordance
    // (Dbg, WakeX), or a setting you set once and forget (idle style, glyph script,
    // the text-mode toggles) — so the layer opens with only the everyday keys and
    // the rest stay BLANK AND INERT until this is tapped. The reveal is per-visit:
    // layer_state_set_user clears it on the way out, so an accidental QK_BOOT needs
    // two deliberate presses every time, not one press ever.
    KC_SETTINGS_MORE,
    // Record a macro ON THE KEYBOARD, with no host app. Tap to open the slot picker,
    // pick a slot to start, tap again to stop and save. Appended at the very end for
    // the same no-renumbering reason as KC_EDEN.
    //
    // ⚠️ Handled and SWALLOWED in process_record_user(), never left to
    // post_process_record_user(): _UL is entered with OSL(), where a release-edge
    // action fires up to THREE times (process_action's do_release_oneshot), which for
    // a start/stop toggle is start, stop, start.
    KC_MACRO_REC,
    // Settings-layer cycle key for the idle TIMEOUT (enum poly_idle_timeout): how
    // long the keyboard waits before fading into the idle style. Sibling of
    // KC_IDLE_STYLE one slot over — that one picks WHICH animation, this one picks
    // WHEN. Same reasoning for existing at all: the setting was reachable only over
    // HID (cmd 40), so a keyboard with no host app could not change it. CYCLES with
    // wrap, like its two neighbours, because the set is six entries long and the key
    // shows the active value. Appended at the very end for the same no-renumbering
    // reason as KC_EDEN.
    KC_IDLE_TIMEOUT,
    // Settings-layer key: start the showroom DEMO MODE (features/anim/demo_mode.h) — a ~15
    // minute loop of typing, menus, language and script previews and the idle
    // animation, until Esc is held for two seconds. Behind KC_SETTINGS_MORE because
    // the demo swallows every key: a stray tap would leave a board that seems dead to
    // anyone who does not know the Esc hold. Appended at the very end for the same
    // no-renumbering reason as KC_EDEN.
    KC_DEMO,
    // Settings-layer key beside KC_DEMO: the KEY DEMO — the same loop, and the typed
    // keys also reach the host as plain keystrokes (no modifier ever), so it can fill
    // a notepad as a typing test. Gated behind More for the same reason as KC_DEMO,
    // and more so: a stray tap would start typing into whatever has focus. Appended
    // at the very end for the same no-renumbering reason as KC_EDEN.
    KC_DEMO_KEYS,
    // The INPUT-METHOD key (base/ime_key_plan.h): on ko-KR it is the 한/영 toggle,
    // on ja-JP it walks off/hiragana (Shift: katakana) with absolute keys, on the
    // ANSI English layouts (en-US and a short list) it is a second Right Alt, and
    // on every other language it is a plain KC_NUBS — legend included — which is
    // why it replaces KC_NUBS on the base layouts. The OS picks the actual stroke.
    // Handled and SWALLOWED in process_record_user(), like every key here that
    // sends something. Appended at the very end for the same no-renumbering
    // reason as KC_EDEN.
    KC_IME,

    // Free from here to QK_USER_MAX (0x7FFF): the old second block of language
    // keycodes (KC_IME + 1 + k was language 160 + k), moved like the first.
};
// The old language keycode values, for the one-time keymap move only.
#define KCL_OLD_FIRST      0x7E40u   // language n, n < 160
#define KCL_OLD_COUNT      160u
#define KCL_OLD_TAIL_FIRST 0x7FA9u   // language 160 + k

// One keycode per language, KCL_ENUS + LANG index, in the upper part of QMK's Unicode
// Map range: UM(n) is 0x8000 + n, and this keyboard's unicode_map (uni.h) is limited to
// UNICODE_MAP_MAX (0x2000) entries, so 0xA000..0xBFFF is never a UM keycode. 8192
// values, so the language number is the limit, not the keycode. process_unicodemap_poly
// skips this range. Generated from the same language list as enum lang_layer. A
// language is only ever appended.
enum polykybd_lang_keycodes {
    /*[[[cog
        cog.out(", ".join("KCL_ENUS = 0xA000" if lang == "ENUS" else f"KCL_{lang}"
                          for lang in languages) + ",")
    ]]]*/
    KCL_ENUS = 0xA000, KCL_DEDE, KCL_FRFR, KCL_ESES, KCL_PTPT, KCL_ITIT, KCL_TRTR, KCL_KOKR, KCL_JAJP, KCL_ARSA, KCL_ELGR, KCL_UKUA, KCL_RURU, KCL_BEBY, KCL_KKKZ, KCL_BGBG, KCL_PLPL, KCL_RORO, KCL_ZHCN, KCL_NLNL, KCL_HEIL, KCL_SVSE, KCL_FIFI, KCL_NNNO, KCL_DADK, KCL_HUHU, KCL_CSCZ, KCL_HRHR, KCL_SKSK, KCL_LTLT, KCL_LVLV, KCL_ETEE, KCL_PTBR, KCL_SRRS, KCL_MKMK, KCL_FAIR, KCL_HIIN, KCL_MRIN, KCL_NENP, KCL_MNMN, KCL_URPK, KCL_ENGB, KCL_ESMX, KCL_DECH, KCL_FRBE, KCL_FRCA, KCL_THTH, KCL_BNIN, KCL_TEIN, KCL_TAIN, KCL_ZHTW, KCL_KAGE, KCL_HYAM, KCL_IDID, KCL_AZAZ, KCL_ISIS, KCL_VIVN, KCL_ZHHK, KCL_ENAU, KCL_ENNZ, KCL_MINZ, KCL_SMWS, KCL_FJFJ, KCL_TLPH, KCL_HWUS, KCL_ENZA, KCL_AFZA, KCL_AREG, KCL_SWKE, KCL_AMET, KCL_YONG, KCL_ENNG, KCL_ARMA, KCL_ARIQ, KCL_KUIQ, KCL_MSMY, KCL_UZUZ, KCL_ENCA, KCL_ESAR, KCL_ENPG, KCL_TYPF, KCL_ESCO, KCL_ESPE, KCL_ESVE, KCL_ESCL, KCL_ESEC, KCL_ESGT, KCL_ESDO, KCL_ESBO, KCL_ESPY, KCL_ESCR, KCL_ESSV, KCL_ESHN, KCL_ESPA, KCL_ESUY, KCL_ESNI, KCL_DEAT, KCL_NLBE, KCL_CAES, KCL_ENIE, KCL_BSBA, KCL_FRCH, KCL_SLSI, KCL_FOFO, KCL_ARAE, KCL_ARSY, KCL_ARJO, KCL_ARLB, KCL_ARYE, KCL_ARKW, KCL_AROM, KCL_ARPS, KCL_ARQA, KCL_ARBH, KCL_ARDZ, KCL_ARSD, KCL_ARTN, KCL_ARLY, KCL_FRCD, KCL_FRCI, KCL_FRCM, KCL_FRSN, KCL_FRMG, KCL_ENGH, KCL_ENUG, KCL_ENZM, KCL_SWTZ, KCL_PTAO, KCL_PTMZ, KCL_BNBD, KCL_ENIN, KCL_ENPK, KCL_ENPH, KCL_ENSG, KCL_ENLK, KCL_KYKG, KCL_TGTJ, KCL_ENGU, KCL_ENSB, KCL_ENVU, KCL_ENFM, KCL_FRNC, KCL_TOTO, KCL_EUES, KCL_GLES, KCL_RMCH, KCL_CYGB, KCL_GAIE, KCL_MTMT, KCL_LBLU, KCL_SENO, KCL_GNPY, KCL_QUPE, KCL_AYBO, KCL_NVUS, KCL_NHMX, KCL_PSAF, KCL_IUCA, KCL_CRCA, KCL_CKUS, KCL_JAUS, KCL_SQAL, KCL_BRFR, KCL_ROMD, KCL_NBNO, KCL_TKTM, KCL_TTRU, KCL_BARU, KCL_KUTR, KCL_HANG, KCL_IGNG, KCL_ZUZA, KCL_XHZA, KCL_SOSO, KCL_WOSN, KCL_RWRW, KCL_JVID, KCL_SUID, KCL_GUIN, KCL_PAIN, KCL_ASIN, KCL_TIER, KCL_TIET, KCL_SDPK, KCL_UGCN, KCL_KSIN, KCL_YIIL, KCL_KNIN, KCL_MLIN, KCL_ORIN, KCL_SILK, KCL_KMKH, KCL_LOLA, KCL_MYMM, KCL_BOCN, KCL_DZBT, KCL_DVMV, KCL_ZGMA, KCL_NQGN, KCL_KLGL, KCL_GDGB, KCL_SESE, KCL_SEFI, KCL_AKGH, KCL_EEGH, KCL_FFGH, KCL_KIKE, KCL_TNBW, KCL_BMML, KCL_KBDZ, KCL_OMET, KCL_MGMG, KCL_NYMW, KCL_SNZW, KCL_RNBI, KCL_STLS, KCL_LGUG, KCL_LNCD, KCL_TPPG, KCL_BIVU, KCL_CHGU, KCL_MHMH, KCL_RRCK, KCL_CGME, KCL_OCFR, KCL_DSDE, KCL_CBPL, KCL_SZPL, KCL_ATES, KCL_FUIT, KCL_SXIT, KCL_CTUA, KCL_CVRU, KCL_OSRU, KCL_FYNL, KCL_COFR, KCL_SCIT, KCL_WABE, KCL_KWGB, KCL_GVIM, KCL_PZPL,
    //[[[end]]]
    KCL_END
};
// Pin the values a stored keymap carries, so a new language that lands in the
// frozen block by mistake is a build error instead of a silent repoint.
static_assert((int)LBL_TEXT == (int)QK_USER_0 + 160, "the free block before LBL_TEXT moved it");
static_assert((int)KC_FREE_USER_FIRST == (int)KCL_OLD_FIRST, "the free block is the old first language block");
static_assert((int)KC_IME == 0x7FA8, "KC_IME moved: stored keymaps and the docs use 0x7FA8");
static_assert((int)KC_DAUTO <= (int)QK_KB_31, "Too many custom QK key codes");
// ⚠️ Anchor the range guards on the LAST keyboard-range keycode, not on KC_DAUTO —
// it stopped being last the moment KC_IDDQD and the four latin-picker keycodes were
// appended after it, so the two asserts above silently stopped covering the tail
// they exist to bound.  Re-anchor these whenever something is appended to the
// QK_KB_0 block.
static_assert((int)KC_AI <= (int)QK_KB_MAX, "Too many custom QK key codes");
static_assert((int)KC_AI < (int)KC_FREE_USER_FIRST, "Overlap detected");
static_assert((int)KC_AI == 0x7E2A, "KC_AI moved: the host binds it as 0x7E2A");
static_assert((int)KC_EDEN == 0x7FA0, "KC_EDEN moved: the rig's tutorial test presses it as 0x7FA0");
static_assert((int)KC_SETTINGS_MORE == 0x7FA3, "KC_SETTINGS_MORE moved: the rig's tutorial test presses it as 0x7FA3");
static_assert((int)KC_LANG_END <= 0x7FFF, "Emoji/Lang keycodes exceed QK_USER_MAX");
static_assert((int)KC_OS_SET_END <= 0x7FFF, "OS action keycodes exceed QK_USER_MAX");
// ⚠️ Same re-anchoring rule as the QK_KB guards above, and the same way it goes
// stale: the two asserts directly above name KC_LANG_END / KC_OS_SET_END, but
// KC_EDEN, KC_IDLE_STYLE, KC_GLYPH_SCRIPT, KC_SETTINGS_MORE, KC_MACRO_REC,
// KC_IDLE_TIMEOUT, KC_DEMO, KC_DEMO_KEYS and KC_IME are appended AFTER them, so neither
// covers the tail of the QK_USER_0 block any more. Anchor on the LAST member and
// re-anchor whenever something is appended.
static_assert((int)KC_IME + 1 == (int)KCL_OLD_TAIL_FIRST, "the old language tail started right after KC_IME");
static_assert((int)KC_IME <= 0x7FFF, "QK_USER keycodes exceed QK_USER_MAX");
static_assert((int)KCL_ENUS == 0xA000, "language keycodes start at 0xA000");
static_assert((int)KCL_END - 1 < (int)QK_UNICODEMAP_PAIR, "language keycodes run into the UM pair keycodes");
// QK_UNICODE shares 0x8000..0xFFFF and would read these as code points.
#ifdef UNICODE_ENABLE
#    error "the language keycodes (0xA000 + enum lang) use the QK_UNICODE range"
#endif

// Convenience macros for the emoji category layer keymap entries.
#define KC_EMJ_CAT(n)  ((uint16_t)((uint16_t)KC_EMJ_CAT_BASE  + (uint16_t)(n)))
#define ESLOT(n)       ((uint16_t)((uint16_t)KC_EMJ_SLOT_BASE  + (uint16_t)(n)))
#define EMRU(n)        ((uint16_t)((uint16_t)KC_EMJ_MRU_BASE   + (uint16_t)(n)))
// Convenience macros for the language selection layer keymap entries.
#define LCAT(n)        ((uint16_t)((uint16_t)KC_LANG_CAT_BASE  + (uint16_t)(n)))
#define LSLOT(n)       ((uint16_t)((uint16_t)KC_LANG_SLOT_BASE + (uint16_t)(n)))
#define LMRU(n)        ((uint16_t)((uint16_t)KC_LANG_MRU_BASE  + (uint16_t)(n)))
// User language keys: key n shows user language slot n when it holds a language that
// is not an override (an override is reached through the built-in it replaces). They take the
// last three keycodes of the slot range, which the region pages never reach
// (LANG_SLOTS_PER_PAGE, checked in lang_layer.c), so no keycode after them moves.
#define LANG_USER_KEYS        3
#define LANG_USER_KEY_OFFSET  55
#define LUSER(n)       ((uint16_t)((uint16_t)KC_LANG_SLOT_BASE + LANG_USER_KEY_OFFSET + (uint16_t)(n)))
static_assert(LANG_USER_KEY_OFFSET + LANG_USER_KEYS <= (int)KC_LANG_END - (int)KC_LANG_SLOT_BASE,
              "the user language keys must stay inside the slot keycode range");

const uint32_t* keycode_to_static_text(uint16_t keycode, led_t state, uint8_t state_flags);

// The input-method family (enum ime_family, base/ime_key_plan.h) of a language
// index: Korean for ko-KR, Japanese for ja-JP, Right Alt for the ANSI English
// layouts, none otherwise. One function, so the
// legend, the display normalisation and the key action cannot disagree on it.
uint8_t poly_ime_family(poly_lang_t lang);
