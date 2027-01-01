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

// A mod-tap's TAP keycode, or `kc` unchanged. ⚠️ render_key() and to_static_text() must
// both unwrap, or a mod-tap key draws no letter.
static inline uint16_t poly_mt_tap(uint16_t kc) {
    return IS_QK_MOD_TAP(kc) ? QK_MOD_TAP_GET_TAP_KEYCODE(kc) : kc;
}

// ---- layer-key notation ---------------------------------------------------
// Every layer key draws ICON_LAYER, and the mark after it gives the kind:
//   (none)          momentary: on that layer only while the key is held.
//   LAYER_ONESHOT   one-shot: the layer lasts one more keypress.
//   LAYER_SWITCH    switch: the board stays there.
// The mark goes after ICON_LAYER, never after the layer name (the icon ends at x=50
// of 72, so there is room whatever the name).
// ⚠️ The marks are resident IconsFont glyphs (plane-16 PUA, docs/display/font-pack.md),
// 16 px tall with ICON_LAYER's yOffset, so a core layer key never goes blank without a
// font pack.
#define LAYER_ONESHOT               ICON_LAYER_ONESHOT
#define LAYER_SWITCH                ICON_LAYER_SWITCH

// Legends for the two Intl-layer keys that do something other than their base-layer
// symbol: resident latin letters, so they render without a font pack.
#define INTL_LAYER_LEGEND   U"\x130\xF1\x21B\x142"   // Intl, spelled in accented latin
#define INTL_PICKER_LEGEND  U"\xC1\xBB\xC6"           // Á»Æ — Ctrl: pick another variation
// à»ñ: reassign which letter this key hosts (Á»Æ picks another form of the same
// letter).
// ⚠️ à, not a: kdisp_write_gfx_char baseline-aligns by
// `font->yAdvance - fonts[0]->yAdvance`, so glyphs from different fonts sit on
// different baselines ('a' is in _Base_, » and ñ in _SupAndExtA_). Keep every glyph of
// a multi-glyph legend in one font, or position it explicitly.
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
    // ⚠️ Keycodes are appended at the end so stored keycode values (dynamic keymap in
    // EEPROM) are not renumbered; this applies to every keycode added below.
    KC_DAUTO,
    // Doom easter-egg menu item (utilities layer, doom builds only): blank and inert
    // until typing IDDQD arms it (doom_mode.c); then it shows "IDDQD" on the master
    // half and starts the game. Never emits HID output.
    KC_IDDQD,
    // Latin-variation picker keys 11 and 12, and the two page arrows.
    // ⚠️ Appended, not grown from the cog block above, so KC_DAUTO/KC_IDDQD keep their
    // values. KC_LAT0..KC_LAT9 and KC_LAT10..KC_LAT11 are therefore not contiguous:
    // use latin_picker_slot() (latin_picker.c), never `keycode - KC_LAT0` or a
    // `KC_LAT0 ... KC_LAT11` case range.
    KC_LAT10,
    KC_LAT11,
    // Page through a letter's variations when it has more than the picker can show
    // at once. Both live on the OUTER LEFT of the picker row on both variants, so
    // the position is the same muscle memory on split72 (12 slots) and split42 (10).
    KC_LAT_PAGE_PREV,
    KC_LAT_PAGE_NEXT,
    // Reassign which letter a key hosts on the Intl layer (several keys can carry
    // variations of one letter). Held with Intl it opens remap mode: pick the key, then
    // the letter; Shift+it clears every assignment. See latin_remap_* (latin_picker.c).
    KC_LAT_REMAP,
    // Step the keycap legend size (enum poly_glyph_size, as HID cmd 34), clamped at each
    // end. The pair carries Unicode's INCREASE/DECREASE FONT SIZE symbols.
    KC_GLYPH_SIZE_DOWN,
    KC_GLYPH_SIZE_UP,
    // Emoji layer search mode (docs/features/emoji-search.md). KC_EMJ_MODE switches
    // between category tabs and keyword search; KC_EMJ_S_CLEAR clears the query;
    // KC_EMJ_S_BKSP and KC_EMJ_S_SPACE are Backspace and Space in the query. All are
    // blank and inert in tab mode.
    KC_EMJ_MODE,
    KC_EMJ_S_CLEAR,
    KC_EMJ_S_BKSP,
    KC_EMJ_S_SPACE,
    // The AI key (ai_mode.h): the number row and ESC show the host's agent cards
    // (cmd 45 / 46). Bound in no keymap; the user maps it with the host's layout
    // editor. Swallowed in process_record_user().
    KC_AI,
    // Free for new keycodes: the first 160 language keycodes of firmware before
    // protocol 47 (QK_USER_0 + n). Language keycodes are now KCL_ENUS (0xA000) + n. A new
    // keycode takes a value here with an explicit initialiser (KC_FREE_USER_FIRST + k);
    // the placeholder keeps LBL_TEXT and later keycodes at their values. board_init.c
    // moves old stored language keycodes once (KEYMAP_MIG_LANG_A000).
    KC_FREE_USER_FIRST = QK_USER_0,
    KC_FREE_USER_LAST = KC_FREE_USER_FIRST + 159,
        //Lables, no functionality:
    // Unmapped, but ⚠️ the entry stays: this block is append-only, and deleting it would
    // renumber every stored keycode after it.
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
    // Region tabs (KC_LANG_CAT_BASE + n), then page-relative slot keycodes resolved to
    // a LANG_* index at render/press time.
    KC_LANG_CAT_BASE,                              // region tabs: + n (n = 0 .. NUM_LANG_REGIONS-1)
    // Page navigation (follow sequentially after CAT_BASE + 12 slots, like emoji)
    KC_LANG_PAGE_PREV = KC_LANG_CAT_BASE + 12,
    KC_LANG_PAGE_NEXT,
    KC_LANG_PRESET,
    KC_LANG_CLEAR,
    KC_LANG_MRU_BASE,                              // + n  (n = 0 .. MRU_CAP-1)
    KC_LANG_SLOT_BASE = KC_LANG_MRU_BASE + 12,     // + n  (n = 0 .. LANG_SLOTS_PER_PAGE-1)
    KC_LANG_END = KC_LANG_SLOT_BASE + 58,          // headroom for all NUM_LANG slots

    // ── OS-semantic action keycodes ───────────────────────────────────────�
    // Each resolves at press time to the chord for the active OS
    // (get_local_state()->active_os), e.g. KC_OS_COPY is Ctrl+C or Cmd+C.
    // ⚠️ Append-only: the polymod_os_actions chord table (enum polymod_os_action, pinned
    // row by row by the _Static_asserts in poly_keymap.c) and the label switch in
    // keycode_helper.c follow this order.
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

    // OS status key: the legend shows the active OS and the auto/pin badge; pressing it
    // cycles auto -> Windows -> macOS -> Linux -> Android -> auto. Not in the action table.
    KC_OS_ICON,

    // OS selection keys (settings layer). The offset from KC_OS_SET_BASE is the poly_os
    // value; KC_OS_SET_AUTO is the POLY_OS_UNKNOWN (0) slot and means auto.
    // Append-only: the process_record range and the legend block follow this order.
    KC_OS_SET_BASE,
    KC_OS_SET_AUTO = KC_OS_SET_BASE,        // + POLY_OS_UNKNOWN (0) -> auto mode
    KC_OS_SET_WINDOWS,                       // + POLY_OS_WINDOWS (1)
    KC_OS_SET_MACOS,                         // + POLY_OS_MACOS   (2)
    KC_OS_SET_LINUX,                         // + POLY_OS_LINUX   (3)
    KC_OS_SET_ANDROID,                       // + POLY_OS_ANDROID (4)
    // No KC_OS_SET_IOS: iOS is folded into macOS. POLY_OS_IOS (slot 5) is reserved; a
    // stored 5 is migrated to macOS on load.
    KC_OS_SET_END,

    // Settings-layer key: replay the one-time startup ("Eden") animation on demand.
    // Appended at the very end (QK_USER range) so no existing keycode is renumbered.
    KC_EDEN,
    // Settings-layer cycle keys (wrap) for the idle style and glyph script (HID cmd 28 /
    // 30), so they can be changed without the host app.
    KC_IDLE_STYLE,
    KC_GLYPH_SCRIPT,
    // Reveals the advanced half of the settings layer (Boot, Restart, debug keys and
    // set-once settings), which stays blank and inert until this is tapped.
    // layer_state_set_user clears it on leaving the layer.
    KC_SETTINGS_MORE,
    // Record a macro on the keyboard: tap to open the slot picker, pick a slot to start,
    // tap again to stop and save.
    // ⚠️ Swallowed in process_record_user(), never left to post_process_record_user():
    // on an OSL() layer a release-edge action fires up to three times.
    KC_MACRO_REC,
    // Settings-layer cycle key (wrap) for the idle timeout (enum poly_idle_timeout,
    // HID cmd 40), beside KC_IDLE_STYLE.
    KC_IDLE_TIMEOUT,
    // Start the showroom demo (features/anim/demo_mode.h), a ~15 minute loop until Esc
    // is held for two seconds. Behind KC_SETTINGS_MORE: the demo swallows every key.
    KC_DEMO,
    // The key demo: the same loop, and the typed keys also reach the host as plain
    // keystrokes (a typing test). Behind More: a stray tap would type into the focused app.
    KC_DEMO_KEYS,
    // The input-method key (base/ime_key_plan.h): 한/영 on ko-KR, off/hiragana (Shift:
    // katakana) on ja-JP, a second Right Alt on the ANSI English layouts, else a plain
    // KC_NUBS, legend included. Swallowed in process_record_user().
    KC_IME,

    // Free from here to QK_USER_MAX (0x7FFF): the old second block of language
    // keycodes (KC_IME + 1 + k was language 160 + k), moved like the first.
};
// The old language keycode values, for the one-time keymap move only.
#define KCL_OLD_FIRST      0x7E40u   // language n, n < 160
#define KCL_OLD_COUNT      160u
#define KCL_OLD_TAIL_FIRST 0x7FA9u   // language 160 + k

// One keycode per language, KCL_ENUS + LANG index, in the upper part of QMK's Unicode
// Map range: unicode_map (uni.h) has at most UNICODE_MAP_MAX (0x2000) entries, so
// 0xA000..0xBFFF is never a UM keycode. process_unicodemap_poly skips this range.
// Append-only.
enum polykybd_lang_keycodes {
    /*[[[cog
        cog.out(", ".join("KCL_ENUS = 0xA000" if lang == "ENUS" else f"KCL_{lang}"
                          for lang in languages) + ",")
    ]]]*/
    KCL_ENUS = 0xA000, KCL_DEDE, KCL_FRFR, KCL_ESES, KCL_PTPT, KCL_ITIT, KCL_TRTR, KCL_KOKR, KCL_JAJP, KCL_ARSA, KCL_ELGR, KCL_UKUA, KCL_RURU, KCL_BEBY, KCL_KKKZ, KCL_BGBG, KCL_PLPL, KCL_RORO, KCL_ZHCN, KCL_NLNL, KCL_HEIL, KCL_SVSE, KCL_FIFI, KCL_NNNO, KCL_DADK, KCL_HUHU, KCL_CSCZ, KCL_HRHR, KCL_SKSK, KCL_LTLT, KCL_LVLV, KCL_ETEE, KCL_PTBR, KCL_SRRS, KCL_MKMK, KCL_FAIR, KCL_HIIN, KCL_MRIN, KCL_NENP, KCL_MNMN, KCL_URPK, KCL_ENGB, KCL_ESMX, KCL_DECH, KCL_FRBE, KCL_FRCA, KCL_THTH, KCL_BNIN, KCL_TEIN, KCL_TAIN, KCL_ZHTW, KCL_KAGE, KCL_HYAM, KCL_IDID, KCL_AZAZ, KCL_ISIS, KCL_VIVN, KCL_ZHHK, KCL_ENAU, KCL_ENNZ, KCL_MINZ, KCL_SMWS, KCL_FJFJ, KCL_TLPH, KCL_HWUS, KCL_ENZA, KCL_AFZA, KCL_AREG, KCL_SWKE, KCL_AMET, KCL_YONG, KCL_ENNG, KCL_ARMA, KCL_ARIQ, KCL_KUIQ, KCL_MSMY, KCL_UZUZ, KCL_ENCA, KCL_ESAR, KCL_ENPG, KCL_TYPF, KCL_ESCO, KCL_ESPE, KCL_ESVE, KCL_ESCL, KCL_ESEC, KCL_ESGT, KCL_ESDO, KCL_ESBO, KCL_ESPY, KCL_ESCR, KCL_ESSV, KCL_ESHN, KCL_ESPA, KCL_ESUY, KCL_ESNI, KCL_DEAT, KCL_NLBE, KCL_CAES, KCL_ENIE, KCL_BSBA, KCL_FRCH, KCL_SLSI, KCL_FOFO, KCL_ARAE, KCL_ARSY, KCL_ARJO, KCL_ARLB, KCL_ARYE, KCL_ARKW, KCL_AROM, KCL_ARPS, KCL_ARQA, KCL_ARBH, KCL_ARDZ, KCL_ARSD, KCL_ARTN, KCL_ARLY, KCL_FRCD, KCL_FRCI, KCL_FRCM, KCL_FRSN, KCL_FRMG, KCL_ENGH, KCL_ENUG, KCL_ENZM, KCL_SWTZ, KCL_PTAO, KCL_PTMZ, KCL_BNBD, KCL_ENIN, KCL_ENPK, KCL_ENPH, KCL_ENSG, KCL_ENLK, KCL_KYKG, KCL_TGTJ, KCL_ENGU, KCL_ENSB, KCL_ENVU, KCL_ENFM, KCL_FRNC, KCL_TOTO, KCL_EUES, KCL_GLES, KCL_RMCH, KCL_CYGB, KCL_GAIE, KCL_MTMT, KCL_LBLU, KCL_SENO, KCL_GNPY, KCL_QUPE, KCL_AYBO, KCL_NVUS, KCL_NHMX, KCL_PSAF, KCL_IUCA, KCL_CRCA, KCL_CKUS, KCL_JAUS, KCL_SQAL, KCL_BRFR, KCL_ROMD, KCL_NBNO, KCL_TKTM, KCL_TTRU, KCL_BARU, KCL_KUTR, KCL_HANG, KCL_IGNG, KCL_ZUZA, KCL_XHZA, KCL_SOSO, KCL_WOSN, KCL_RWRW, KCL_JVID, KCL_SUID, KCL_GUIN, KCL_PAIN, KCL_ASIN, KCL_TIER, KCL_TIET, KCL_SDPK, KCL_UGCN, KCL_KSIN, KCL_YIIL, KCL_KNIN, KCL_MLIN, KCL_ORIN, KCL_SILK, KCL_KMKH, KCL_LOLA, KCL_MYMM, KCL_BOCN, KCL_DZBT, KCL_DVMV, KCL_ZGMA, KCL_NQGN, KCL_KLGL, KCL_GDGB, KCL_SESE, KCL_SEFI, KCL_AKGH, KCL_EEGH, KCL_FFGH, KCL_KIKE, KCL_TNBW, KCL_BMML, KCL_KBDZ, KCL_OMET, KCL_MGMG, KCL_NYMW, KCL_SNZW, KCL_RNBI, KCL_STLS, KCL_LGUG, KCL_LNCD, KCL_TPPG, KCL_BIVU, KCL_CHGU, KCL_MHMH, KCL_RRCK, KCL_CGME, KCL_OCFR, KCL_DSDE, KCL_CBPL, KCL_SZPL, KCL_ATES, KCL_FUIT, KCL_SXIT, KCL_CTUA, KCL_CVRU, KCL_OSRU, KCL_FYNL, KCL_COFR, KCL_SCIT, KCL_WABE, KCL_KWGB, KCL_GVIM, KCL_PZPL, KCL_RLRS, KCL_TFTR, KCL_BPBG, KCL_GPGR, KCL_ILCA, KCL_UTSY, KCL_OPIR, KCL_FKSE, KCL_GTUA, KCL_OGIE, KCL_MNCN, KCL_JWID, KCL_FFGN, KCL_UCUZ, KCL_SYSY, KCL_OLIN, KCL_FAAF, KCL_YKRU, KCL_ACAZ, KCL_OZUS, KCL_MMIN, KCL_MJMY, KCL_BCBA, KCL_NSZA, KCL_LJSE, KCL_AJSE, KCL_NJFI, KCL_TJFI, KCL_SAIN, KCL_KQIN, KCL_BXIN, KCL_DGIN, KCL_MQIN, KCL_KVRU, KCL_MARU, KCL_XLRU, KCL_UMRU, KCL_IHRU, KCL_ABGE, KCL_AZIR, KCL_HTHT, KCL_CWUS, KCL_CIUS, KCL_MUUS, KCL_APUS, KCL_NPUS, KCL_LSUS, KCL_MCCA, KCL_PQCA, KCL_JHIN, KCL_JKIN, KCL_SDIN, KCL_MBIN, KCL_GZMD, KCL_RYRS, KCL_ZMLT, KCL_EOXW, KCL_PJSE, KCL_UJSE, KCL_DJRU, KCL_UZAF, KCL_MWMM, KCL_RHMM, KCL_HNMM, KCL_LZCN, KCL_TDCN, KCL_TUCN, KCL_SBIN, KCL_HMUS, KCL_WNIN, KCL_LJNO, KCL_BUID, KCL_RJID, KCL_FBPH, KCL_MDIQ, KCL_OYSO, KCL_MZCN, KCL_XBCN, KCL_OICN, KCL_MEME, KCL_NTCA, KCL_NKCA, KCL_KTCA, KCL_SPCA, KCL_CDUS, KCL_AXUS, KCL_OHUS, KCL_WXMX, KCL_LDIT, KCL_OVSE, KCL_CTRO, KCL_FXTW, KCL_XSTW, KCL_CXRU, KCL_BLBY, KCL_PEID, KCL_GCIE, KCL_CURU, KCL_CLBG, KCL_CPEG, KCL_OTTR, KCL_AEIR, KCL_OKMN, KCL_RVHU, KCL_ECIT, KCL_GKGE, KCL_PGCN, KCL_MVIN, KCL_VQAL, KCL_FRTG, KCL_TZDZ, KCL_GHGH, KCL_VNGH, KCL_RFMA, KCL_MXCM, KCL_AGCM,
    //[[[end]]]
    KCL_END
};
// Pin the values a stored keymap carries, so a new language that lands in the
// frozen block by mistake is a build error instead of a silent repoint.
static_assert((int)LBL_TEXT == (int)QK_USER_0 + 160, "the free block before LBL_TEXT moved it");
static_assert((int)KC_FREE_USER_FIRST == (int)KCL_OLD_FIRST, "the free block is the old first language block");
static_assert((int)KC_IME == 0x7FA8, "KC_IME moved: stored keymaps and the docs use 0x7FA8");
static_assert((int)KC_DAUTO <= (int)QK_KB_31, "Too many custom QK key codes");
// ⚠️ Anchor the range guards on the last keyboard-range keycode, and re-anchor them
// whenever something is appended to the QK_KB_0 block.
static_assert((int)KC_AI <= (int)QK_KB_MAX, "Too many custom QK key codes");
static_assert((int)KC_AI < (int)KC_FREE_USER_FIRST, "Overlap detected");
static_assert((int)KC_AI == 0x7E2A, "KC_AI moved: the host binds it as 0x7E2A");
static_assert((int)KC_EDEN == 0x7FA0, "KC_EDEN moved: the rig's tutorial test presses it as 0x7FA0");
static_assert((int)KC_SETTINGS_MORE == 0x7FA3, "KC_SETTINGS_MORE moved: the rig's tutorial test presses it as 0x7FA3");
static_assert((int)KC_LANG_END <= 0x7FFF, "Emoji/Lang keycodes exceed QK_USER_MAX");
static_assert((int)KC_OS_SET_END <= 0x7FFF, "OS action keycodes exceed QK_USER_MAX");
// ⚠️ Same rule for the QK_USER_0 block: anchor on its last member and re-anchor when
// something is appended.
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
// User language keys: key n shows the n-th user slot that holds a new language (not
// an override); with more than LANG_USER_KEYS of them, the last key pages (lang_layer.c).
// They take keycodes of the slot range that the region pages never reach
// (LANG_SLOTS_PER_PAGE, checked in lang_layer.c): keys 0..2 the last three (their
// keycodes before v51, which stored keymaps keep), keys 3..5 the three below.
#define LANG_USER_KEYS        6
#define LANG_USER_KEY_OFFSET  55     // keys 0..2
#define LANG_USER_KEY_OFFSET2 52     // keys 3..5
#define LUSER(n)       ((uint16_t)((uint16_t)KC_LANG_SLOT_BASE + \
                                   (uint16_t)((n) < 3 ? (uint16_t)(LANG_USER_KEY_OFFSET + (n)) : (uint16_t)(LANG_USER_KEY_OFFSET2 + (n) - 3))))
static_assert(LANG_USER_KEY_OFFSET + 3 <= (int)KC_LANG_END - (int)KC_LANG_SLOT_BASE,
              "the user language keys must stay inside the slot keycode range");
static_assert(LANG_USER_KEY_OFFSET2 + 3 <= LANG_USER_KEY_OFFSET, "user keys 3..5 sit below keys 0..2");

const uint32_t* keycode_to_static_text(uint16_t keycode, led_t state, uint8_t state_flags);

// The input-method family (enum ime_family) of a language index: Korean, Japanese,
// Right Alt (ANSI English) or none. One function for legend, display and action.
uint8_t poly_ime_family(poly_lang_t lang);
