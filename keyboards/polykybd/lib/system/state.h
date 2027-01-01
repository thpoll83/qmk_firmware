// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once
#include "features/anim/tutorial.h"   // TUTORIAL_SYNC_BYTES

#include <stdint.h>
#include "quantum.h"
#include "keys_com/mru.h"
#include "keys_com/layers.h"
// Idle-timeout presets and encoding; pure, so host-testable.
#include "base/idle_timeout.h"
#include "base/turn_off.h"
#include "base/tap_terms.h"
#include "base/mines_plan.h"   // mines_board_t (poly_sync_t.mines)
#include "base/idle_style.h"
#include "base/lang_num.h"     // poly_lang_t

// Idle (anti-burn-in) style: poly_eeconf_t.idle_style, HID cmd 28. Enum and behaviour
// in base/idle_style.h (unit-tested).
// ⚠️ On split42 EDEN does nothing (the animation is split72-only and every other idle
// painter stands down for it): the legends freeze. Do not give split42 an EDEN default.

// Default idle style: EDEN where the animation exists, else PULSE. Gated on the same
// macro as features/anim/startup_anim.c.
#if defined(KEYBOARD_polykybd_split72)
#    define POLY_DEFAULT_IDLE_STYLE IDLE_STYLE_EDEN
#else
#    define POLY_DEFAULT_IDLE_STYLE IDLE_STYLE_PULSE
#endif

// Glyph-script override (HID cmd 30): another script's glyphs on the letter/digit
// keys. ⚠️ Append-only: stored and on the wire.
enum poly_glyph_script {
    GLYPH_STD      = 0,   // normal language legends (no override)
    GLYPH_TENGWAR  = 1,   // Tengwar (Alcarin, CSUR mapping) — "fantasy" font-pack bundle
    // In the "fantasy" bundle: letters (and native digits) map to a PUA block
    // (glyph_script_codepoint() in poly_keymap.c).
    GLYPH_RUNES    = 2,   // Elder Futhark runes (Noto Sans Runic, transliteration)
    GLYPH_AUREBESH = 3,   // Aurebesh (Unifont CSUR) — letters only
    GLYPH_SGA      = 4,   // Standard Galactic Alphabet (CC0) — cipher, has digits
    GLYPH_CIRTH    = 5,   // Cirth / Angerthas (Unifont CSUR) — letters only
    GLYPH_IBMVGA   = 6,   // IBM VGA / CP437 (VileR PxPlus) — Latin restyle
    GLYPH_C64      = 7,   // Commodore 64 screen ROM font (PetMe64) — Latin restyle
    GLYPH_AMIGA    = 8,   // Amiga Topaz (Homecomputer Fonts) — Latin restyle
    GLYPH_APL      = 9,   // APL (Unifont) — Dyalog/IBM keyboard symbol per key
    GLYPH_BRAILLE  = 10,  // Braille (Unifont) — Grade-1 letters + digits
    GLYPH_C64KEYS  = 11,  // C64 keycap lettering (szabadkai, CC0) — Latin restyle
    GLYPH_SCRIPT_COUNT
};

// Main-legend size (HID cmd 34); previews and chrome are not affected. The larger
// faces are latin only, in the `latinbig` bundle (glyph_size_remap() in
// keys_com/render_key.c); without it, GLYPH_SIZE_S is used.
// ⚠️ Append-only: stored and on the wire.
enum poly_glyph_size {
    GLYPH_SIZE_S = 0,   // 27 px em / cap height 20 — the original, and the default
    GLYPH_SIZE_M = 1,   // 33 px em / cap height 24
    GLYPH_SIZE_L = 2,   // 39 px em / cap height 27
    GLYPH_SIZE_COUNT
};

// Glyph-script placement (HID cmd 30, second byte). TOP_LEFT puts the ink at (1,1),
// clear of an overlay icon on the right. Closed range: cmd 30 refuses unknown values.
enum poly_glyph_place {
    GLYPH_PLACE_CENTRE   = 0,
    GLYPH_PLACE_TOP_LEFT = 1,
    GLYPH_PLACE_COUNT
};

// Host OS, separate from unicode_mode (cmd 20): drives the modifier legends, the OS
// icon and the per-OS action keys. ⚠️ Append-only: stored and on the wire (cmd 29).
#include "keys_com/poly_os.h"   // enum poly_os, POLY_OS_VALUE_MASK / _AUTO_FLAG

typedef struct _poly_layer_t {
    uint32_t      crc32;
    layer_state_t layer;
    layer_state_t def_layer;
    led_t         led_state;
    uint8_t       mods;
    // Intl picker page. Synced: the slave draws its own picker slots.
    uint8_t       picker_page;
    // enum poly_latin_remap; synced like picker_page.
    uint8_t       remap_mode;
    // The PICKKEY target, so either half can invert it.
    uint8_t       remap_target;
} poly_layer_t;

// Intl letter-remap: a two-step gesture that changes which letter a key hosts (the
// picker changes the form of the letter it already hosts).
enum poly_latin_remap {
    LATIN_REMAP_OFF     = 0,   // not remapping
    LATIN_REMAP_PICKKEY = 1,   // non-letters blanked; waiting for the target key
    LATIN_REMAP_PICKLTR = 2,   // target chosen (drawn inverted); waiting for the letter
};

// The physical-presence prompt shown (poly_sync_t.fw_confirm). The answer must come
// off the matrix; the kinds differ only in the caption.
enum poly_confirm_kind {
    POLY_CONFIRM_NONE     = 0,
    POLY_CONFIRM_FW_IMAGE = 1,  // FW-2: an unsigned firmware image at COMMIT
    POLY_CONFIRM_DOOM_PACK = 2, // FW-9: an unsigned .plyx engine pack at a deliberate game entry
};

// poly_sync_t.typing_flags. TYPING_LATIN: the language is Korean or Chinese, the keyboard types it
// and KC_IME switched to Latin letters, so the keycaps show en-US (poly_legend_lang()).
// TYPING_MAKES_TEXT: the keyboard makes the Korean, Japanese or Chinese text itself, so KC_IME is its
// switch and stands in for no other key. TYPING_AFTER_DIGIT: the keys . , and : type these Latin
// signs now, not the Chinese ones (chinese_sign_in_number()).
#define TYPING_LATIN       0x01u
#define TYPING_MAKES_TEXT  0x02u
#define TYPING_AFTER_DIGIT 0x04u

typedef struct _poly_sync_t {
    uint32_t crc32;
    // FW-9: image_crc of the unsigned DOOM pack the master accepted this boot (0 =
    // none), so the slave can load it too. RAM only.
    // ⚠️ A CRC, not a bool: the slave honours it only for its own pack's CRC (its pack
    // can differ from the master's).
    // ⚠️ 4-byte members go directly after crc32: the split CRC covers every byte from
    // offset 4, so the struct must stay padding-free.
    uint32_t doom_pack_auth_crc;
    // The master's MIDI settings, midi_cfg_pack() (midi_legend.h); 0 without MIDI.
    // Packed by hand: midi_config_t's bitfield layout is the compiler's choice.
    uint32_t midi_cfg;
    // Emoji search (emoji_layer.h): the query as BMP codepoints, and {flags (bit 0
    // search mode), result page, query length, reserved}. The slave searches itself.
    uint16_t emj_query[16];
    // The active language (poly_lang_t, base/lang_num.h): 16 bits since protocol v49.
    // A 2-byte member, so it sits with emj_query; the byte the 8-bit lang had below
    // is user_lang_page since v51, so the later uint16_t ai_slot stays 2-byte aligned.
    poly_lang_t lang;
    // The user languages the language layer's user keys list (bit i = index i), set by
    // the master (lang_user_mask()): both halves list the same ones while a user language
    // is copied to the other half. Two bytes, so the alignment below does not change.
    uint16_t user_lang_mask;
    uint8_t  emj_search[4];
    // The page of the language layer's user keys (lang_layer.c), with more user
    // languages than keys. Was lang_reserved (unused) before v51.
    uint8_t  user_lang_page;
    uint8_t  contrast;
    uint8_t  flags;
    uint8_t  overlay_flags;
    uint8_t  unicode_mode;
    // Emoji layer state — synced so both halves show the same category/page.
    uint8_t  emj_category;
    uint8_t  emj_page;
    // Language layer page — synced so both halves show the same page of languages.
    uint8_t  lang_page;
    // Idle style; each half moves its own legends (no shared offset).
    uint8_t  idle_style;
    // enum poly_idle_timeout, only for the slave's KC_IDLE_TIMEOUT legend (the
    // countdown runs on the master).
    uint8_t  idle_timeout;
    // enum poly_os from get_active_os(), refreshed every housekeeping pass.
    uint8_t  active_os;
    // enum poly_glyph_script.
    uint8_t  glyph_script;
    // enum poly_glyph_size.
    uint8_t  glyph_size;
    // enum poly_glyph_place.
    uint8_t  glyph_place;
    // Doom game mode on the master (0/1): the slave becomes a control pad
    // (doom_key_is_control).
    uint8_t  doom_ctl;
    // Doom weapon pad (while doom_ctl): bit N-1 = slot N owned; ready = slot in hand
    // (0 = none).
    uint8_t  doom_wpn_owned;
    uint8_t  doom_wpn_ready;
    // Doom RGB cue (while doom_ctl; doom_rgb_task): bits 0-3 red level (health),
    // bits 4-5 fire pulse counter (yellow; 1..3, 0 = idle), bits 6-7 world-sound pulse
    // counter (blue, not while firing). Rendered by doom_rgb_indicators().
    uint8_t  doom_rgb;
    // Eden replay nonce: any change triggers one replay on the slave.
    uint8_t  anim_nonce;
    // enum poly_confirm_kind (0 = none): both halves show A/ACCEPT (left) or R/REJECT
    // (right) on the home-row middle key. The prompts share everything but the caption.
    uint8_t  fw_confirm;
    // KC_SETTINGS_MORE revealed (0/1); cleared on leaving _SL. Not stored.
    uint8_t  settings_more;
    // Macro recording: enum poly_rec_state and the slot (POLY_MACRO_NONE). Not stored.
    uint8_t  rec_state;
    uint8_t  rec_slot;
    // First-run tutorial: {active, phase, current slot, ripple seq, ripple origin}.
    // The master owns the steps. Ripple seq is a nonce, timed from receipt. See
    // features/anim/tutorial.h (TUTORIAL_SYNC_BYTES) and docs/features/tutorial.md.
    uint8_t  tut[6];
    // Showroom demo: {flags (DEMO_SYNC_ACTIVE), playlist segment}
    // (features/anim/demo_mode.h). The slave times segments from receipt. Not stored.
    uint8_t  demo[2];
    // "Mines" board (mines_mode.h): bitmasks to fit RPC_M2S_BUFFER_SIZE; a multiple of
    // 4 bytes (no padding). Not stored.
    mines_board_t mines;
    // AI mode (ai_mode.h, cmd 45 / 46): ai_mode from the AI key; from cmd 45 op 1 the
    // state per number key 1..9,0 (enum ai_state), the card pool slots (1..9,0, '-',
    // '+'; AI_SLOT_NONE = none) and AI_FLAG_*. RAM only; the host re-sends on connect.
    // ⚠️ Field order keeps the struct padding-free (asserted below).
    uint8_t  ai_mode;
    uint16_t ai_slot[12];
    uint8_t  ai_state[10];
    uint8_t  ai_flags;
    // Key attention (features/anim/key_attention.h, cmd 47): a new attn_seq starts it;
    // attn_slot TUT_SLOT_NONE cancels. RAM only.
    uint8_t  attn_seq;
    uint8_t  attn_slot;
    uint8_t  attn_count;     // ripples, 0 = until cancelled
    uint8_t  attn_period;    // 100 ms units
    uint8_t  attn_reserved;
    // Cmd 45 op 1 page bytes (base/ai_events.h): page (0-based), page count (0 = older
    // host), finished-elsewhere counter. RAM only.
    uint8_t  ai_page;
    uint8_t  ai_pages;
    uint8_t  ai_done_seq;
    // TYPING_*, from the master. Was ai_pad (unused) before v58. The last member: the
    // struct is a multiple of 4 without padding.
    uint8_t  typing_flags;
} poly_sync_t;
// The split CRC runs over every byte from offset 4: no padding inside or at the end.
_Static_assert(sizeof(poly_sync_t) == offsetof(poly_sync_t, typing_flags) + 1u,
               "poly_sync_t has tail padding");
_Static_assert(offsetof(poly_sync_t, ai_slot) == offsetof(poly_sync_t, ai_mode) + 1u &&
               offsetof(poly_sync_t, user_lang_mask) == offsetof(poly_sync_t, lang) + 2u &&
               offsetof(poly_sync_t, emj_search) == offsetof(poly_sync_t, user_lang_mask) + 2u,
               "poly_sync_t: no padding around the 2-byte members");

// ⚠️ An oversized payload is dropped without a log line (see latin_sync_t).
static_assert(sizeof(poly_sync_t) <= RPC_M2S_BUFFER_SIZE,
              "poly_sync_t exceeds RPC_M2S_BUFFER_SIZE — the split sync would be silently rejected");
static_assert(sizeof(((poly_sync_t *)0)->tut) == TUTORIAL_SYNC_BYTES,
              "poly_sync_t.tut does not match TUTORIAL_SYNC_BYTES");

typedef struct _poly_last_t {
    uint32_t crc32;
    uint16_t latin_kc;
} poly_last_t;

// Intl variation packing (6-bit fields); no QMK dependency, so host-testable.
#include "base/latin_bits.h"

typedef struct _latin_sync_t {
    uint32_t crc32;
    uint8_t  ex[LATIN_PICK_BYTES];
    uint8_t  assign[LATIN_ASSIGN_BYTES];
} latin_sync_t;

// ⚠️ One RPC (USER_SYNC_LATIN_EX_DATA): transaction_rpc_exec() refuses an oversized
// payload before sending, and the bulk call sites discard the ack, so the slave would
// silently miss the change.
static_assert(sizeof(latin_sync_t) <= RPC_M2S_BUFFER_SIZE,
              "latin_sync_t no longer fits one split RPC -- raise RPC_M2S_BUFFER_SIZE");


typedef struct _poly_eeconf_t {
    // The active language in its byte form (lang_to_byte, base/lang_num.h): 0..251,
    // 252..254 for a user slot, 0xFF for a language without one. Kept for a firmware
    // before v49 after a downgrade; v49 reads lang16_lo/lang16_hi when tail4_fmt says so.
    uint8_t lang;
    uint8_t brightness;
    uint8_t idle_style;   // enum poly_idle_style (carved out of the former uint16_t unused)
    uint8_t auto_brightness;  // host-auto state: bit7 = mode engaged, bit6 = host value known, bits0-5 = last auto value
    uint8_t latin_ex[26];
    // MRU recents, stored on suspend (and the host save) when dirty. Emoji: packed
    // 14-bit category|offset codes; languages: LANG_* bytes.
    uint8_t  mru_emoji[MRU_EMOJI_PACKED];
    uint8_t  mru_lang[MRU_CAP];
    // pack_os_state(): bit7 = manual pin (0 = auto), bit6 = known, bits0-5 = poly_os.
    uint8_t  os_state;
    // enum poly_glyph_script. ⚠️ Fields are only appended, so offsets never move.
    uint8_t  glyph_script;
    // First-boot intro marker: anything but the "played" value means not played.
    uint8_t  boot_flags;
    // Intl variation picks, 6 bits per case (base/latin_bits.h).
    // ⚠️ LATIN_PICK_BASE_BYTES, not LATIN_PICK_BYTES: growing it would move the
    // format byte below. Extra targets go in latin_ex_ext.
    uint8_t  latin_ex_wide[LATIN_PICK_BASE_BYTES];
    // Format version for latin_ex_wide (all-zero is a valid state, so not a guess).
    // Unrecognised: the legacy nibble pairs in latin_ex[].
    //   LATIN_PICK_MIGRATED    6-bit fields, CASE-BLOCKED  (case*26 + letter)
    //   LATIN_PICK_INTERLEAVED 6-bit fields, CASE-INTERLEAVED (slot*2 + case)
    uint8_t  latin_pick_migrated;
    // The base letter each target key hosts; LATIN_ASSIGN_NONE is all bits set.
    // ⚠️ eeconfig_init_user() must set it to 0xFF: zero means "every key hosts A".
    uint8_t  latin_assign[LATIN_ASSIGN_BASE_BYTES];
    // Punctuation targets (slots 26..37). latin_ext_fmt != LATIN_EXT_OK: never written.
    uint8_t  latin_ex_ext[LATIN_PICK_EXT_BYTES];
    uint8_t  latin_assign_ext[LATIN_ASSIGN_EXT_BYTES];
    uint8_t  latin_ext_fmt;
    // enum poly_glyph_size. No sentinel: an unwritten byte reads 0 (wear levelling),
    // which is GLYPH_SIZE_S. load_user_eeconf() bounds-checks it.
    uint8_t  glyph_size;
    // The keymap storage format (KEYMAP_STORAGE_*): the keymap is stored by layer
    // index, so a layer change shifts every layer above it. 0 = older build or fresh.
    uint8_t  keymap_layers_fmt;
    // IDLE_STYLE_FMT_OK once idle_style was written by a build that knows the board
    // default. PULSE (0) and "never chosen" are the same byte otherwise, so
    // load_user_eeconf() uses POLY_DEFAULT_IDLE_STYLE until save_user_settings()
    // stamps this.
    uint8_t  idle_style_fmt;
    // enum poly_idle_timeout (cmd 40), biased by one so 0 = never chosen
    // (base/idle_timeout.h).
    uint8_t  idle_timeout;
    // enum poly_glyph_place. Unwritten reads 0 = GLYPH_PLACE_CENTRE.
    uint8_t  glyph_place;
    // Tapping and Flow Tap terms (cmd 44): ms / 10, biased by one (a Flow Tap 0 is a
    // real choice). base/tap_terms.h.
    uint8_t  tapping_term;
    uint8_t  flow_tap_term;
    // EMJ_SEARCH_MODE_ON: the emoji layer opens in search mode
    // (docs/features/emoji-search.md). Unwritten reads 0 = tab mode.
    uint8_t  emj_search_mode;
    // ⚠️ TAIL_FMT_OK when tapping_term up to here were written by a build that knows
    // them: on an old board these offsets may hold old keymap bytes. The load
    // (poly_keymap.c) zeroes them and calls stamp_tail_fmt(). Offset 162 held a keycode
    // high byte (<= 0x7F), so it cannot read 0xA5 by accident.
    uint8_t  tail_fmt;
    // Auto Shift (cmd 44): bit 7 on, bits 0..6 timeout / 10; 0 = never chosen
    // (base/tap_terms.h).
    uint8_t  auto_shift;
    // ⚠️ TAIL2_FMT_OK when auto_shift was written by a build that knows it (tail_fmt
    // does not cover it). Offset 164 held a keycode high byte, so it cannot read 0xB6
    // by accident. stamp_tail2_fmt() writes both bytes.
    uint8_t  tail2_fmt;
    // Unused; written 0 by stamp_keymap_mig(). Old boards may hold anything here.
    uint8_t  keymap_mig_pad;
    // The newest stored-keymap migration applied (KEYMAP_MIG_*); it rewrites only keys
    // still on the old default. Offset 166 held a keycode high byte (<= 0x7F), so a
    // marker above 0x7F cannot appear by accident.
    uint8_t  keymap_mig;
    // enum poly_turn_off (cmd 40), biased by one (base/turn_off.h). Old boards may
    // hold keymap bytes here: see tail3_fmt.
    uint8_t  turn_off;
    // ⚠️ TAIL3_FMT_OK when turn_off was written by a build that knows it. Offset 168
    // held a keycode high byte, so it cannot read 0xD4 by accident.
    uint8_t  tail3_fmt;
    // Older firmware wrote a language count, a marker 0xE6 and checks here; v48 left
    // them unused. Since v49 they hold the active language as 16 bits
    // (lang16_lo | lang16_hi << 8), valid when tail4_fmt is TAIL4_FMT_LANG16.
    uint8_t  lang16_lo;
    uint8_t  tail4_fmt;
    uint8_t  lang16_hi;
    uint8_t  lang_reserved_ee;   // unused
    // Regional flags (cmd 54, v50): bit n set = show the regional flag with bit n in
    // lang/regional_flags.yaml. Little-endian 64-bit mask; 0 = national flags only,
    // which is also the "never chosen" value. Old boards may hold keymap bytes here:
    // see tail5_fmt.
    uint8_t  regional_mask[8];
    uint8_t  regional_pad;       // unused, zeroed by stamp_tail5_fmt()
    // ⚠️ TAIL5_FMT_OK when regional_mask was written by a build that knows it. Offset
    // 182 held a keycode high byte, so it cannot read 0xE9 by accident.
    uint8_t  tail5_fmt;
    // The language recents as 16-bit numbers (v51): mru_lang[] holds the low bytes of
    // lang+1, mru_lang_hi[] the high bytes (keys_com/mru.c). Valid when tail6_fmt is
    // TAIL6_FMT_OK; otherwise mru_lang[] is the byte form of a board before v51.
    // CRC-8 of mru_lang[] and mru_lang_hi[] (mru_lang_check()). save_user_mru_if_dirty()
    // writes tail6_fmt = TAIL6_FMT_WRITING alone, the CRC, both arrays, then
    // tail6_fmt = TAIL6_FMT_OK alone. A power loss inside the first marker write can
    // still leave 0x00 (the EEPROM emulation writes one byte as several flash words). The CRC catches
    // firmware before v51 rewriting mru_lang[] after a finished v51 save.
    uint8_t  mru_lang_check;
    uint8_t  tail6_fmt;
    uint8_t  mru_lang_hi[MRU_CAP];
} poly_eeconf_t;

#define EMJ_SEARCH_MODE_ON  0x01   // poly_eeconf_t.emj_search_mode: search mode chosen
#define TAIL_FMT_OK         0xA5   // poly_eeconf_t.tail_fmt: the tail bytes are real
#define TAIL2_FMT_OK        0xB6   // poly_eeconf_t.tail2_fmt: auto_shift is real
#define TAIL3_FMT_OK        0xD4   // poly_eeconf_t.tail3_fmt: turn_off is real
// ⚠️ 0xE6 was an older marker: do not reuse it.
// poly_eeconf_t.tail4_fmt since v49: lang16_lo | lang16_hi << 8 is the active language.
#define TAIL4_FMT_LANG16    0xE7
#define TAIL5_FMT_OK        0xE9   // poly_eeconf_t.tail5_fmt: regional_mask is real
#define TAIL6_FMT_OK        0xEB   // poly_eeconf_t.tail6_fmt: mru_lang_hi is real
#define TAIL6_FMT_WRITING   0xEC   // ...a save of both arrays started and did not finish
// poly_eeconf_t.keymap_mig, ordered: every migration <= the marker has run; below the
// first value means none. A new migration takes the next value.
// KEYMAP_MIG_AI_KEY: the stored layouts have the AI key where the split72 defaults
// replaced Hyper with it.
#define KEYMAP_MIG_AI_KEY   0xC7
// KEYMAP_MIG_FN_MIDI: the stored Fn layer has TO(_ML) above the right Shift, where
// the split72 default added it (it was transparent before).
#define KEYMAP_MIG_FN_MIDI  0xC8
// KEYMAP_MIG_LANG_A000: the stored language keycodes use KCL_ENUS (0xA000) + LANG
// index (protocol 47); before, they were QK_USER_0 + n and a tail after KC_IME.
#define KEYMAP_MIG_LANG_A000 0xC9
_Static_assert(offsetof(poly_eeconf_t, keymap_mig) == 166, "keymap_mig must stay at user offset 166 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, keymap_mig) == offsetof(poly_eeconf_t, keymap_mig_pad) + 1,
               "stamp_keymap_mig() writes keymap_mig_pad..keymap_mig as one 2-byte block");
_Static_assert(offsetof(poly_eeconf_t, tail3_fmt) == 168, "tail3_fmt must stay at user offset 168 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, tail3_fmt) == offsetof(poly_eeconf_t, turn_off) + 1,
               "stamp_tail3_fmt() writes turn_off..tail3_fmt as one 2-byte block");
_Static_assert(offsetof(poly_eeconf_t, tail6_fmt) == 184, "tail6_fmt must stay at user offset 184 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, tail6_fmt) == offsetof(poly_eeconf_t, mru_lang_check) + 1,
               "tail6_fmt follows mru_lang_check");

// CRC-8 (polynomial 0x07) of the language recents: the low bytes, then the high bytes.
static inline uint8_t mru_lang_check(const uint8_t lo[MRU_CAP], const uint8_t hi[MRU_CAP]) {
    uint8_t crc = 0;
    for (uint8_t i = 0; i < 2u * MRU_CAP; i++) {
        crc ^= (i < MRU_CAP) ? lo[i] : hi[i - MRU_CAP];
        for (uint8_t b = 0; b < 8; b++) crc = (uint8_t)((crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x07u) : (uint8_t)(crc << 1));
    }
    return crc;
}

// The language recents to load (mru_load()): *lo and *hi.
// - No v51 marker: mru_lang[] is the byte form of a board before v51; *hi is NULL.
// - Marker and check byte match: the 16-bit list.
// - TAIL6_FMT_WRITING (a save that did not finish), or the marker with a CRC that
//   differs (firmware before v51 rewrote mru_lang[] after an upgrade): neither array can
//   be trusted with the other, so the language recents start empty (all zero = empty).
static inline void eeconf_mru_lang(const poly_eeconf_t* ee, const uint8_t** lo, const uint8_t** hi) {
    static const uint8_t k_empty[MRU_CAP] = {0};
    if (ee->tail6_fmt != TAIL6_FMT_OK && ee->tail6_fmt != TAIL6_FMT_WRITING) {
        *lo = ee->mru_lang;
        *hi = NULL;
    } else if (ee->tail6_fmt == TAIL6_FMT_OK && ee->mru_lang_check == mru_lang_check(ee->mru_lang, ee->mru_lang_hi)) {
        *lo = ee->mru_lang;
        *hi = ee->mru_lang_hi;
    } else {
        *lo = k_empty;
        *hi = k_empty;
    }
}
_Static_assert(offsetof(poly_eeconf_t, tail5_fmt) == 182, "tail5_fmt must stay at user offset 182 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, tail5_fmt) == offsetof(poly_eeconf_t, regional_mask) + 9,
               "stamp_tail5_fmt() writes regional_mask..tail5_fmt as one 10-byte block");
_Static_assert(offsetof(poly_eeconf_t, lang16_lo) == 169 && offsetof(poly_eeconf_t, tail4_fmt) == 170 &&
               offsetof(poly_eeconf_t, lang16_hi) == 171,
               "the v41..v47 bytes stay at user offsets 169..172");
_Static_assert(offsetof(poly_eeconf_t, tail2_fmt) == 164, "tail2_fmt must stay at user offset 164 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, tail2_fmt) == offsetof(poly_eeconf_t, auto_shift) + 1,
               "stamp_tail2_fmt() writes auto_shift..tail2_fmt as one 2-byte block");
_Static_assert(offsetof(poly_eeconf_t, tail_fmt) == 162, "tail_fmt must stay at user offset 162 (an even, high-byte offset of the old keymap)");
_Static_assert(offsetof(poly_eeconf_t, tail_fmt) == offsetof(poly_eeconf_t, tapping_term) + 3,
               "stamp_tail_fmt() writes tapping_term..tail_fmt as one 4-byte block");

#define BOOT_INTRO_DONE     0x5A   // sentinel written after the startup animation has played
#define IDLE_STYLE_FMT_OK   0x3C   // poly_eeconf_t.idle_style holds a real choice (see above)
// Format versions for latin_ex_wide + latin_assign, oldest first. Anything
// unrecognised means the legacy one-byte-per-letter nibble pairs in latin_ex[].
#define LATIN_PICK_MIGRATED    0xA5 // 6-bit fields, case-BLOCKED; no assignment map
#define LATIN_PICK_INTERLEAVED 0xC3 // ...case-INTERLEAVED; assignment map UNTRUSTWORTHY
#define LATIN_PICK_ASSIGN_OK   0xD7 // ...and the assignment map is real (letters only)
#define LATIN_EXT_OK           0x6B // latin_*_ext hold the punctuation targets
// Stored-keymap format versions, oldest first. A new value whenever a stored byte's
// meaning changes (layers added/removed/reordered, the region moving), not for layer
// contents. A mismatch with KEYMAP_STORAGE_CURRENT discards the keymap once.
#define KEYMAP_LAYERS_FL_MERGED  0x71 // single _FL; _NL/_UL/_SL shifted down one
#define KEYMAP_STORAGE_RECLAIMED 0x72 // ...and the encoder map + macro buffer moved down
                                      // to the 8-layer offset (config.h). The keymap
                                      // itself did not move, but the ENCODER map did, so
                                      // a board flashed over 0x71 would read two layers'
                                      // worth of keycodes as its encoder assignments.
#define KEYMAP_STORAGE_MIDI_LAYER 0x73 // ...and _ML inserted as stored layer 8: _SL and up
                                       // moved one index, and the encoder map and macro
                                       // buffer moved one layer (160 B split72) down
#define KEYMAP_STORAGE_CURRENT   KEYMAP_STORAGE_MIDI_LAYER
// ⚠️ 0xC3 is retired on purpose: boards may have a zeroed assignment map stored under
// it. It now means "picks are fine, discard the map".


static_assert(sizeof(poly_eeconf_t) == EECONFIG_USER_DATA_SIZE, "Mismatch in keyboard EECONFIG stored data");
// Must fit before the dynamic keymap (DYNAMIC_KEYMAP_EEPROM_ADDR, config.h). Raising
// POLY_EECONFIG_USER_RESERVED moves the keymap (a one-time reset).
static_assert(EECONFIG_USER_DATA_SIZE <= POLY_EECONFIG_USER_RESERVED, "poly_eeconf_t exceeds POLY_EECONFIG_USER_RESERVED — bump the reservation (one-time reset)");

// The dynamic-keymap counts follow the layer enum (stored by index, so a stale count
// serves the wrong layers):
//   * DYNAMIC_KEYMAP_LAYER_COUNT must cover every compiled layer (QMK's own rule).
//   * The write cap IS the first read-only layer: _SL and everything above it is
//     served from flash by poly_keycode_at(), so the host must not be told it can
//     write there. Anything that moves _SL moves the cap with it.
static_assert(_EMJ + 1 <= DYNAMIC_KEYMAP_LAYER_COUNT,
              "DYNAMIC_KEYMAP_LAYER_COUNT is below the number of compiled layers");
static_assert(_SL == DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT,
              "DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT must equal _SL — the first flash-served layer");

void reset_all_states_and_layers(void);

const poly_layer_t* get_local_layer(void);
poly_layer_t* access_local_layer(void);
void copy_local_layer(const poly_layer_t *value);
const poly_layer_t* get_global_layer(void);
void copy_global_layer(const poly_layer_t *value);

const poly_sync_t* get_local_state(void);
poly_sync_t* access_local_state(void);
void copy_local_state(const poly_sync_t* value);
const poly_sync_t* get_global_state(void);
void copy_global_state(const poly_sync_t* value);

const poly_last_t* get_local_last_latin(void);
poly_last_t* access_local_last_latin(void);
void set_local_last_latin_keycode(uint16_t keycode);
uint16_t get_local_last_latin_keycode(void);
void copy_local_last_latin(const poly_last_t* value);

const poly_last_t* get_global_last_latin(void);
poly_last_t* access_global_last_latin(void);
void copy_global_last_latin(const poly_last_t* value);

const latin_sync_t* get_global_latin_table(void);
latin_sync_t* access_global_latin_table(void);
void copy_global_latin_table(const latin_sync_t* value);


// Writes only lang+brightness (4 bytes) to EEPROM. Use when only settings changed, not the latin table.
void save_user_settings(void);

// Writes only the 26-byte latin extension table to EEPROM. Use when only latin mappings changed.
void save_user_latin(void);

// Only when dirty. Each half stores its own copy (suspend, host save).
void save_user_mru_if_dirty(void);

// Loads the persisted MRU lists from EEPROM into the RAM lists (mru_load()).
void load_user_mru(void);

// Saves both settings and latin table (convenience wrapper around the two above).
void stamp_keymap_layers_fmt(void);
// Zeroes tapping_term, flow_tap_term and emj_search_mode and writes TAIL_FMT_OK.
void stamp_tail_fmt(void);
// Zeroes auto_shift and writes TAIL2_FMT_OK.
void stamp_tail2_fmt(void);
// Zeroes turn_off and writes TAIL3_FMT_OK.
void stamp_tail3_fmt(void);
// Zeroes regional_mask and regional_pad and writes TAIL5_FMT_OK.
void stamp_tail5_fmt(void);
void stamp_keymap_mig(uint8_t marker);
void save_user_eeconf(void);

// Loads user keyboard configuration from EEPROM with brightness validation against maximum.
poly_eeconf_t load_user_eeconf(void);
// The active language in an EEPROM image (16-bit since v49, else the byte form).
poly_lang_t eeconf_lang(const poly_eeconf_t* ee);

// Tail-byte writers (state_store.c). Only save_all_dirty() calls them.
void save_user_os(void);
void save_user_glyph_script(void);
void save_user_glyph_size(void);
void save_user_glyph_place(void);
void save_user_emj_search_mode(void);
void save_user_boot_flags(void);

// Increments brightness by BRIGHT_STEP with clamping to FULL_BRIGHT (deferred EEPROM write).
void inc_brightness(void);

// Decrements brightness by BRIGHT_STEP with clamping to MIN_BRIGHT (deferred EEPROM write).
void dec_brightness(void);

// A deliberate level, stored later. Not for transient changes (suspend, idle fade).
void set_user_brightness(uint8_t value);

// Not dirty (boot load, slave adopting the master's contrast).
void note_user_brightness(uint8_t value);

// The stored user brightness, unflushed changes included. Restore paths use
// get_active_brightness().
uint8_t get_user_brightness(void);

// Host-driven (daylight/auto) brightness mode (RAM-only, never persisted).
bool get_brightness_auto_mode(void);
void set_brightness_auto_mode(bool on);
void toggle_brightness_auto_mode(void);

// Host daylight value: applied in auto mode only; the user brightness is unchanged.
void set_auto_brightness_value(uint8_t value);

// poly_eeconf_t.auto_brightness: bit7 = engaged, bit6 = host value known, bits0-5 =
// last auto value. load_auto_brightness() at boot.
uint8_t pack_auto_brightness(void);
void load_auto_brightness(uint8_t packed);

// In effect now; every restore path uses this.
uint8_t get_active_brightness(void);

// Marks settings (lang + brightness) as needing an EEPROM write at the next flush.
void mark_settings_dirty(void);

// --- "something changed on the board" ---
// A counter in the GET_ID reply (['G'][u16]); a change makes the host re-read its
// open view. See docs/protocol/protocol-history.md, "Telling the host something
// changed ON THE BOARD".
// ⚠️ Touch it from the setter, only for state a host view shows. Not from the EEPROM
// dirty flags: the LTR-559 marks brightness dirty about twice a second.
void     poly_state_touch(void);
uint16_t poly_state_generation(void);

// The active idle (anti-burn-in) display style — see enum poly_idle_style.
uint8_t get_idle_style(void);

// Cmd 28. Out-of-range values are ignored.
void set_idle_style(uint8_t style);

// Records the idle style without marking settings dirty (boot-time EEPROM load).
void note_idle_style(uint8_t style);

// For logs; "?" for an unknown value, never NULL.
const char* idle_style_name(uint8_t style);

// ---- Idle TIMEOUT (enum poly_idle_timeout) — see the enum comment above. ----

// The active idle timeout PRESET (an enum value, not milliseconds).
uint8_t get_idle_timeout(void);

// The idle timeout in ms, for the fade, the HID "start idle" and the doom screensaver.
uint32_t get_idle_timeout_ms(void);

// Cmd 40. Out-of-range values are ignored.
void set_idle_timeout(uint8_t value);

// Records the idle timeout without marking settings dirty (boot-time EEPROM load).
void note_idle_timeout(uint8_t value);

// ---- Regional flags (HID cmd 54 v50, lang/regional_flags.yaml) ----

// Bit n set: the languages of the regional flag with bit n show it.
uint64_t get_regional_mask(void);

// Cmd 54 and the relayed report on the slave. Marks the settings dirty and redraws
// when the mask changes; returns whether it changed.
bool set_regional_mask(uint64_t mask);

// Records the mask without marking settings dirty (boot-time EEPROM load).
void note_regional_mask(uint64_t mask);

// ---- Display TURN-OFF (enum poly_turn_off, base/turn_off.h, HID cmd 40 v44) ----

// The active turn-off PRESET (an enum value, not milliseconds).
uint8_t get_turn_off(void);

// The preset's duration in milliseconds, as chosen (the cmd 40 reply reports it).
uint32_t get_turn_off_ms(void);

// Turn-off deadline in ms since the last activity: the preset, moved past the idle
// fade when needed (turn_off_deadline_ms()).
uint32_t get_turn_off_deadline_ms(void);

// Cmd 40. Out-of-range values are ignored.
void set_turn_off(uint8_t value);

// Records the turn-off preset without marking settings dirty (boot-time EEPROM load).
void note_turn_off(uint8_t value);

// ---- Tap-hold timing (HID cmd 44, base/tap_terms.h) ----

// In ms; returned by the QMK term callbacks in keys_com/tap_hold.c.
uint16_t get_poly_tapping_term(void);
uint16_t get_poly_flow_tap_term(void);

// Out-of-range values are ignored.
void set_poly_tapping_term(uint16_t ms);
void set_poly_flow_tap_term(uint16_t ms);

// Auto Shift (cmd 44). The setters update QMK; note_poly_auto_shift() is the load
// path (not dirty).
bool     get_poly_auto_shift(void);
uint16_t get_poly_auto_shift_ms(void);
void     set_poly_auto_shift(bool on);
void     set_poly_auto_shift_ms(uint16_t ms);
void     note_poly_auto_shift(bool on, uint16_t ms);

// Record the terms without marking settings dirty (boot-time EEPROM load).
void note_poly_tap_terms(uint16_t tapping_ms, uint16_t flow_tap_ms);

// ---- Glyph-script override (enum poly_glyph_script) — see enum comment above. ----

// The active glyph-script override (GLYPH_STD = normal language legends).
uint8_t get_glyph_script(void);

// Cmd 30. 0xFF is ignored (state.c).
void set_glyph_script(uint8_t script);

// Boot load, not dirty; an erased 0xFF falls back to GLYPH_STD.
void note_glyph_script(uint8_t script);

// ---- Keycap legend size (enum poly_glyph_size) — see the enum comment above. ----

// The active legend size (GLYPH_SIZE_S = the original 27 px face).
uint8_t get_glyph_size(void);

// Cmd 34 and the size keys. Closed range: out-of-range values are ignored.
void set_glyph_size(uint8_t size);

// Boot load, not dirty; out of range falls back to GLYPH_SIZE_S.
void note_glyph_size(uint8_t size);

// ---- Glyph-script placement (enum poly_glyph_place, HID cmd 30 v26). ----

// The active placement of glyph-script letters and digits (GLYPH_PLACE_CENTRE default).
uint8_t get_glyph_place(void);

// Out-of-range values are ignored.
void set_glyph_place(uint8_t place);

// Boot load, not dirty; out of range falls back to GLYPH_PLACE_CENTRE.
void note_glyph_place(uint8_t place);

// true = search, false = category tabs. note_: boot load, not dirty.
bool get_emj_search_mode(void);
void set_emj_search_mode(bool on);
void note_emj_search_mode(uint8_t stored);

// One tier (delta +1/-1), wrapping at the ends: the layer has one size key.
void step_glyph_size(int8_t delta);

// For logs; "?" for an unknown value, never NULL.
const char* glyph_size_name(uint8_t size);

// ---- First-boot startup animation marker (poly_eeconf_t.boot_flags) ----
// Records the boot_flags byte at EEPROM load (no dirty flag).
void note_boot_flags(uint8_t flags);
// True until BOOT_INTRO_DONE has been persisted — i.e. the intro hasn't played.
bool boot_intro_pending(void);

// The user's language for GET_LANG, not a tutorial preview (the host would switch
// the OS layout to it). keys_com/tutorial_board.c.
poly_lang_t poly_reported_lang(void);
// To store: poly_reported_lang(), except on the slave during the tutorial (the stored
// one). keys_com/tutorial_board.c.
poly_lang_t poly_persisted_lang(void);
// SET_LANG. During a preview also recorded as the real language, or a choice equal
// to the preview is lost when the lesson ends. keys_com/tutorial_board.c.
void poly_set_host_lang(poly_lang_t lang);
// Persist BOOT_INTRO_DONE (one-time tail-byte write) so the intro won't replay.
void mark_boot_intro_done(void);
// Written at once; intro and tutorial replay next boot. Master only.
void rearm_boot_intro(void);

// The raw boot_flags byte, for the persistence half (save_user_boot_flags).
uint8_t get_boot_flags(void);

// ---- Active host-OS (enum poly_os) — see the poly_os comment in this header. ----

// Pin, else last resolved OS, else POLY_OS_UNKNOWN. Master; the slave reads
// poly_sync_t.active_os.
uint8_t get_active_os(void);

// Auto mode (the default) accepts detection and host pushes; a pin ignores both.
bool get_os_auto_mode(void);

// Engage/leave auto mode without changing the pin/resolved value (deferred flush).
void set_os_auto_mode(bool on);

// Manual pin, stored; the only way to select Android.
void set_user_os(uint8_t os);

// Cmd 29: auto mode only; detection yields for the rest of the session.
void set_host_os(uint8_t os);

// QMK os_detection: auto mode only, until the host pushes one.
void set_detected_os(uint8_t os);

// poly_eeconf_t.os_state; load_os_state() at boot.
uint8_t pack_os_state(void);
void load_os_state(uint8_t packed);

// Queues a default-layer EEPROM write — safe from a sync handler. Written at the next flush.
void defer_default_layer_save(layer_state_t def_layer);

// Marks the latin extension table as needing an EEPROM write (deferred to the next flush).
void mark_latin_dirty(void);

// Only at flush points (suspend, host shutdown, store key).
void save_all_dirty(void);

// Requests a deferred flush-all — safe from a sync handler (sets a flag only).
void request_eeprom_save(void);

// Performs the flush-all if one was requested. Call from housekeeping_task_user().
void save_all_if_requested(void);

