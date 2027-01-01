// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Keycap render helpers called by update_displays() and kdisp_idle() (poly_keymap.c):
// the legend-size planner binding, the overlay blit and its on-screen slot set, the
// language flag key, the FW-2 confirm key, the MRU bar, the keycode resolvers (with the
// split72 F-row alignment), the idle legend relocation and the centred legend draw.

#include QMK_KEYBOARD_H

#include <string.h>

#include "keys_com/poly_keymap.h"           // the exports defined here
#include "keys_com/poly_keymap_internal.h"  // shared helpers, legend_plan.h, state.h
#include "keys_com/keycode_helper.h"        // KC_IME, KC_*_MRU_BASE, poly_ime_family()
#include "keys_com/layers.h"                // _FL, _UL
#include "keys_com/mru.h"                   // MRU_CAP
#include "lib/split_link/side.h"            // is_left_side()
#include "lib/drivers/disp_array.h"         // kdisp_*, BUFFER_X, SCREEN_WIDTH
#include "lib/display/fill_overlay.h"       // adjust_overlay_idx_to_mod()
#include "base/overlay.h"                   // display_has_overlay(), get_overlay()
#include "base/fontpack.h"                  // g_all_fonts, fontpack_bundle_version()
#include "base/ime_key_plan.h"              // ime_key_stand_in()
#include "features/hints/os_hints.h"        // os_hint_for_keycode()
#include "lang/lang_lut.h"                  // translate_keycode(), LANG_*
#include "keys_com/user_lang.h"             // user language slots: flags, lang_resolve()
#include "keys_com/user_lang_type.h"        // user_lang_type_script()
#include "keys_com/regional_flags.h"        // regional flags and script badges (cmd 54)

// The resident label fonts, defined by the font headers that poly_keymap.c includes.
extern const GFXfont NotoSans_Regular_Nano_10px7b;
extern const GFXfont NotoSans_Regular_Mid_19px7b;

// ── Keycap legend SIZE (enum poly_glyph_size, HID cmd 34) ────────────────────
// The arithmetic is the pure planner in base/legend_plan.c (make test:polykybd_legend_plan);
// these wrappers bind it to the font set and this variant's window.
_Static_assert(LEGEND_PLAN_SIZE_COUNT == GLYPH_SIZE_COUNT,
               "legend_plan's size table no longer covers poly_glyph_size");
_Static_assert(LEGEND_PLAN_SIZE_S == GLYPH_SIZE_S && LEGEND_PLAN_SIZE_M == GLYPH_SIZE_M &&
               LEGEND_PLAN_SIZE_L == GLYPH_SIZE_L,
               "legend_plan's size indices drifted from poly_glyph_size");

// How far an idle legend with no slack may hang off the visible window
// (legend_plan_idle_travel). The scratch buffer extends there and only the window is
// sent, so the ink is clipped by the panel edge; asserted below.
#define IDLE_TRAVEL_OVERHANG_PX 3
_Static_assert(IDLE_TRAVEL_OVERHANG_PX <= BUFFER_SLACK_W, "idle travel would run off the west of the buffer");
_Static_assert(IDLE_TRAVEL_OVERHANG_PX <= BUFFER_SLACK_E, "idle travel would run off the east of the buffer");
_Static_assert(IDLE_TRAVEL_OVERHANG_PX <= BUFFER_SLACK_S, "idle travel would run off the south of the buffer");

static bool legend_has_glyph_cb(uint32_t cp, void* ctx) {
    (void)ctx;
    return kdisp_gfx_glyph(g_all_fonts, g_all_font_count, cp) != NULL;
}

static void legend_bbox_cb(const uint32_t* text, int8_t* xmin, int8_t* xmax, int8_t* ymin, int8_t* ymax, void* ctx) {
    (void)ctx;
    kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, text, xmin, xmax, ymin, ymax);
}

const legend_plan_env_t legend_plan_env = {
    .has_glyph = legend_has_glyph_cb,
    .bbox      = legend_bbox_cb,
    .ctx       = NULL,
    .win_x0    = BUFFER_X,
    .win_x1    = BUFFER_X + SCREEN_WIDTH - 1,
    .win_y1    = SCREEN_HEIGHT - 1,
};


void plan_main_legend(const uint32_t* text, int8_t small_x, int8_t small_y,
                             uint32_t* scratch, uint8_t scratch_cap, main_legend_t* out) {
    legend_plan_main(&legend_plan_env, get_local_state()->glyph_size, text, small_x, small_y,
                     scratch, scratch_cap, out);
}

// Returns builtin icon/symbol overlay text for keycode based on current modifiers and mod-tap states.
// The OS-aware table is the pure function in features/hints/os_hints.c; this wrapper
// supplies its inputs.
const uint32_t* keycode_to_disp_overlay(uint16_t keycode) {
    const uint32_t* hint = os_hint_for_keycode(keycode, get_local_layer()->mods, get_local_state()->active_os);
    // The hint icons are a font-pack font: without a pack show no hint (not '!'), so the
    // key keeps its legend. A leading control code (the mod-tap badge) uses resident glyphs.
    if (hint != NULL && hint[0] >= 0x20 && kdisp_gfx_glyph(g_all_fonts, g_all_font_count, hint[0]) == NULL) {
        return NULL;
    }
    return hint;
}

// Which of the 90 overlay keycode slots are on screen, rebuilt by every full
// update_displays() pass (in copy_overlay_to_buffer). It reflects layer visibility.
// fill_overlay.c's completion gate uses it to skip re-renders of hidden overlays.
// It changes only on a layer/mods change, which forces its own refresh, so an overlay
// burst reads the last full render's set safely.
static uint8_t s_displayed_slots[(90 + 7) / 8];

void clear_displayed_slots(void) {
    memset(s_displayed_slots, 0, sizeof(s_displayed_slots));
}

bool overlay_slot_displayed(uint16_t base_slot) {
    if (base_slot >= 90) {
        return false;
    }
    return (s_displayed_slots[base_slot >> 3] & (uint8_t)(1u << (base_slot & 7))) != 0;
}

// The keycode's overlay slot (0..89, before the modifier variant), or -1 for a keycode
// that has none. One mapping for copy_overlay_to_buffer() and overlay_present().
static int16_t overlay_key_slot(uint16_t keycode) {
    if(keycode>KC_RGUI || (keycode>KC_NUM_LOCK && keycode<KC_NUBS) || (keycode>KC_APP && keycode<KC_LEFT_CTRL)) {
        return -1;
    }
    uint16_t idx = (keycode>KC_APP) ? (keycode - KC_LEFT_CTRL + 82) : (keycode>KC_NUM_LOCK ? keycode - KC_NUBS + 80 : keycode - KC_A);
    return idx < 90 ? (int16_t)idx : -1;
}

// Whether copy_overlay_to_buffer() would draw an icon on this key. Draws nothing and
// records nothing, so a legend can be placed for the icon before it is drawn.
bool overlay_present(uint16_t keycode, uint8_t mods) {
    const int16_t slot = overlay_key_slot(keycode);
    return slot >= 0 && display_has_overlay(adjust_overlay_idx_to_mod((uint16_t)slot, mods));
}

static bool draw_display_overlay(uint16_t idx);

bool copy_overlay_to_buffer(uint16_t keycode, uint8_t mods) {
    const int16_t slot = overlay_key_slot(keycode);
    if(slot < 0) {
        return false;
    }
    uint16_t idx = (uint16_t)slot;
    // Record that this keycode-slot is on screen (LAYER visibility for the render gate).
    s_displayed_slots[idx >> 3] |= (uint8_t)(1u << (idx & 7));
    idx = adjust_overlay_idx_to_mod(idx, mods);
    // display_has_overlay_bits[] is from-indexed (see set_packed_overlay_mapping): check it
    // here on the display position, before resolving to the pool slot.
    if(!display_has_overlay(idx)) {
        return false;
    }
    return draw_display_overlay(idx);
}

_Static_assert(MATRIX_ROWS * MATRIX_COLS <= OVERLAY_MAP_KEY_CNT,
               "every matrix position needs a physical-key image entry (config.h)");

// v40: the display_to_pool[] index of a physical key's own image (config.h,
// OVERLAY_MAP_KEY_BASE), or -1 off the matrix.
static int32_t key_overlay_index(uint8_t row, uint8_t col) {
    if (row >= MATRIX_ROWS || col >= MATRIX_COLS) {
        return -1;
    }
    return (int32_t)OVERLAY_MAP_IDX_CNT + (int32_t)row * MATRIX_COLS + col;
}

bool key_overlay_present(uint8_t row, uint8_t col) {
    const int32_t idx = key_overlay_index(row, col);
    return idx >= 0 && display_has_overlay((uint16_t)idx);
}

// The image the host gave this physical key (matrix row and column, both halves'
// numbering), in every modifier state. The caller draws it only where the key's
// keycode has no image, so an app's own icon stays on top.
bool copy_key_overlay_to_buffer(uint8_t row, uint8_t col) {
    if (!key_overlay_present(row, col)) {
        return false;
    }
    return draw_display_overlay((uint16_t)key_overlay_index(row, col));
}

// Draws display position `idx` (a keycode position or, since v40, a physical key)
// over the legend already in the buffer. `idx` must have its usage bit set.
static bool draw_display_overlay(uint16_t idx) {
    const bool dim = display_is_dim(idx);
    const bool no_legend = display_is_no_legend(idx);
    idx = get_display_pool_slot(idx);

    // ⚠️ Overlay images are row-major MSB-first (host np.packbits over the 40x72 mask),
    // so the courtyard needs the row-major reader; the column reader scrambles the mask.
    // The courtyard comes from the full icon even when it is drawn dimmed.
    if (no_legend) {
        // v25 (a mapping `to` offset by OVERLAY_MAP_NO_LEGEND_OFFSET): the icon replaces the keycap, so
        // nothing of the legend drawn before this call may remain.
        kdisp_clear_rect(BUFFER_X, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    } else {
        kdisp_clear_rowmajor_courtyard(28, 0, get_overlay(idx), 72, 40, KDISP_CY_DEFAULT);
    }
    if (dim) {
        // v23: a browser's icon under a website's overlay (cmd 33 OVERLAY_MAP_W_DIM).
        kdisp_draw_bitmap_dimmed(28, 0, get_overlay(idx), 72, 40);
    } else {
        kdisp_draw_bitmap(28, 0, get_overlay(idx), 72, 40); //don't understnad why we start at offset 28... need to think about it
    }
    return true;
}

// ─── Language-layer flag rendering ──────────────────────────────────────────
// Each KCL_* key on _LL shows its country flag at full height on the left and the
// language code running up the right side; the selected language's code is dark text
// on a filled bar (kdisp_write_gfx_vtext). Flag glyphs are at
// FLAG_CP_BASE + LANG_FLAG_GLYPH[LANG_*] (fonts/gen-lang-fonts.sh).
#define FLAG_CP_BASE   0xE000u
#define FLAG_LEFT_X    (BUFFER_X - 2)    // flag glyph left (keeps the left border on-screen)
#define LABEL_COL_X    (BUFFER_X + 66)   // baseline column of the vertical label

// Draw one language key. The flags are in the font pack; without it the flag is
// omitted and the code label (resident font) identifies the language.
const GFXfont* const lang_label_fonts[] = { &NotoSans_Regular_Nano_10px7b };

// Mid (19px) utility font for the no-pack fallback code — between Small and Base,
// so a full "ll-CC" fits on one line (~52px) yet stays readable. Reuse this
// `mid_fonts` array for any misc utility-key text that wants a middle size.
const GFXfont* const mid_fonts[]        = { &NotoSans_Regular_Mid_19px7b };

// --- FW-2 unsigned-image confirmation prompt -------------------------------
// The prompt key on each half: the same local matrix position (home-row index finger),
// so no display fold applies. Left half = ACCEPT, right half = REJECT, by side, not by
// master role. FW_CONFIRM_ROW / FW_CONFIRM_COL: poly_keymap_internal.h.


// The REC key while the picker is open. Everything else on the board goes dark, so
// without this the one key that can back OUT of the picker is invisible -- the OLED
// says "REC = cancel", but the board is the dialog and the dialog should say it too.
void render_macro_rec_cancel_key(void) {
    const uint32_t *word = U"cancel";
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox(mid_fonts, 1, word, &xmin, &xmax, &ymin, &ymax);
    kdisp_write_gfx_text(mid_fonts, 1,
                         (int8_t)(BUFFER_X + (SCREEN_WIDTH - (xmax - xmin + 1)) / 2 - xmin),
                         (int8_t)((SCREEN_HEIGHT - (ymax - ymin + 1)) / 2 - ymin), word);
}

void render_fw_confirm_key(bool accept) {
    const uint32_t  letter    = accept ? (uint32_t)'A' : (uint32_t)'R';
    const uint32_t *caption   = accept ? U"ACCEPT" : U"REJECT";

    kdisp_set_buffer(0x00);

    int8_t cxmin, cxmax, cymin, cymax;
    kdisp_gfx_text_bbox(lang_label_fonts, 1, caption, &cxmin, &cxmax, &cymin, &cymax);
    // Pin the caption's lowest lit pixel to the last screen row.
    const int8_t cap_base = (int8_t)(SCREEN_HEIGHT - 1 - cymax);
    kdisp_write_gfx_text(lang_label_fonts, 1,
                         (int8_t)(BUFFER_X + (SCREEN_WIDTH - (cxmax - cxmin + 1)) / 2 - cxmin),
                         cap_base, caption);

    // The big letter, centred in what is left above the caption.
    const GFXfont  *lf = NULL;
    const GFXglyph *lg = kdisp_gfx_glyph_font(mid_fonts, 1, letter, &lf);
    if (lg == NULL) return;
    // _double_at takes the literal top-left of the INK (no baseline align, no
    // xOffset), so the glyph box is centred directly — nothing to compensate for.
    const int16_t lw = (int16_t)pgm_read_byte(&lg->width)  * 2;
    const int16_t lh = (int16_t)pgm_read_byte(&lg->height) * 2;
    const int8_t  free_rows = (int8_t)(cap_base + cymin);   // rows 0 .. caption top - 1
    kdisp_draw_glyph_double_at(mid_fonts, 1,
                               (int8_t)(BUFFER_X + (SCREEN_WIDTH - lw) / 2),
                               (int8_t)((free_rows - lh) / 2),
                               letter);
}




// One flag glyph per COUNTRY (fonts/gen-lang-fonts.sh): the six Indian languages,
// the four US ones and so on share theirs, so a language's glyph is looked up rather
// than being its enum index.
#include "fonts/generated/lang_flag_glyph.h"
#include "fonts/generated/fontpack_layout.h"
_Static_assert(sizeof(LANG_FLAG_GLYPH) / sizeof(LANG_FLAG_GLYPH[0]) == NUM_LANG,
               "lang_flag_glyph.h is stale: re-run fonts/gen-lang-fonts.sh");

// The flags bundle's slot index, from the generated layout table.
enum {
#define X(id, index, offset, size) LANG_FLAG_SLOT_##id = (index),
    FONTPACK_BUNDLE_LIST
#undef X
};
// The first flags bundle with one glyph per country. An older bundle has one glyph per
// language until the host re-flashes it; there the enum index is the glyph, except
// ja-US, which borrows ja-JP's (FLAG_ALIAS in gen-lang-fonts.sh).
#define LANG_FLAG_PER_COUNTRY_VERSION 6u
// The first flags bundle with the regional flags of lang/regional_flags.yaml. With an
// older bundle every language shows its national flag.
#define LANG_FLAG_REGIONAL_VERSION 9u

// A user slot shows its own picture, else the flag chosen for it, else that of the built-in it overrides or of a
// built-in from its country (user_lang.c); with none of them, render_lang_flag_key draws an outline flag.
#define LANG_FLAG_NONE 0xFFFFu

static uint16_t lang_flag_glyph(poly_lang_t idx) {
    if (user_lang_is_slot(idx)) {
        idx = user_lang_flag_lang(idx);
        if (idx == LANG_NONE) return LANG_FLAG_NONE;
    }
    if (idx >= NUM_LANG) {
        return 0;
    }
    const uint16_t version = fontpack_bundle_version(LANG_FLAG_SLOT_flags);
    if (version < LANG_FLAG_PER_COUNTRY_VERSION) {
        return idx == LANG_JAUS ? (uint16_t)LANG_JAJP : idx;
    }
    return version >= LANG_FLAG_REGIONAL_VERSION ? regional_flag_glyph(idx, LANG_FLAG_GLYPH[idx])
                                                 : LANG_FLAG_GLYPH[idx];
}

// The script badge a language key draws, or NULL: only with the flags bundle of the
// regional flags (an older bundle keeps the whole national flag, as before) and only
// when every codepoint of the letter is in a font (a missing one would draw '!').
static const lang_badge_t* lang_key_badge(poly_lang_t idx) {
    if (user_lang_is_slot(idx)) {
        // A chosen flag is a flag alone: the badge names the script of the built-in.
        if (user_lang_chosen_flag(user_lang_index(idx)) != LANG_NONE) return NULL;
        idx = user_lang_flag_lang(idx);
        if (idx == LANG_NONE) return NULL;
    }
    if (idx >= NUM_LANG ||
        fontpack_bundle_version(LANG_FLAG_SLOT_flags) < LANG_FLAG_REGIONAL_VERSION) {
        return NULL;
    }
    const lang_badge_t* b = regional_badge(idx);
    if (b == NULL) return NULL;
    for (uint8_t i = 0; i < LANG_BADGE_TEXT_MAX && b->text[i]; i++) {
        if (kdisp_gfx_glyph(g_all_fonts, g_all_font_count, b->text[i]) == NULL) return NULL;
    }
    return b;
}

// Key-relative x of the badge letter's centre, with and without the cut flag.
#define BADGE_CENTRE_X        43
#define BADGE_CENTRE_X_NOFLAG 30

// floor(v / 2), also for a negative v (C division truncates toward zero).
static int8_t half_floor(int16_t v) {
    return (int8_t)(v >= 0 ? v / 2 : -((1 - v) / 2));
}

// How far left a badge draws its flag glyph: glyph column flag_from lands where glyph
// column 2 (the cloth's left edge) lands on a whole flag. The columns before it fall
// into the hidden part of the buffer left of BUFFER_X.
static int8_t badge_shift(const lang_badge_t* b) {
    return (int8_t)(b->flag_from > 2 ? b->flag_from - 2 : 0);
}

// Clear the flag after column flag_to, draw the cut edge where there is one, then the
// letter centred in the space up to the label.
static void render_lang_badge(const lang_badge_t* b) {
    if (b->flag_to) {
        const int8_t edge_x = (int8_t)(FLAG_LEFT_X + b->flag_to - badge_shift(b));
        // Clear the rest of the flag glyph (57 columns from where it was drawn).
        kdisp_clear_rect((int8_t)(edge_x + 1), 0,
                         (int8_t)(FLAG_LEFT_X - badge_shift(b) + 57 - edge_x - 1), SCREEN_HEIGHT);
        if (b->edge_bottom) {
            // Glyph rows to screen rows: the 54-row glyph is centred on the 40-row keycap.
            const int8_t top = (int8_t)(b->edge_top - (54 - SCREEN_HEIGHT) / 2);
            const int8_t bot = (int8_t)(b->edge_bottom - (54 - SCREEN_HEIGHT) / 2);
            kdisp_fill_rect(edge_x, top, 1, (int8_t)(bot - top + 1));
        }
    }
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, b->text, &xmin, &xmax, &ymin, &ymax);
    const int8_t cx = b->flag_to ? BADGE_CENTRE_X : BADGE_CENTRE_X_NOFLAG;
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count,
                         (int8_t)(BUFFER_X + cx - half_floor(xmin + xmax)),
                         (int8_t)(SCREEN_HEIGHT / 2 - half_floor(ymin + ymax)), b->text);
}

// A user slot with no matching country flag draws an outline flag with the same wave
// as the flag glyphs, and its slot number (1..3) in bold italic. Both are generated
// by dev/tools/gen_slot_flag.py into slot_flag_art.h (about 300 bytes).
#include "slot_flag_art.h"

static void slot_flag_span(int8_t x, uint8_t a, uint8_t b) {
    const uint8_t lo = a < b ? a : b, hi = a < b ? b : a;
    kdisp_fill_rect(x, (int8_t)lo, 1, (int8_t)(hi - lo + 1));
}

#define SLOT_DIGIT_GAP 1u   // pixels between the two digits of 10..16

static void render_slot_flag(uint8_t slot) {
    const int8_t x0 = (int8_t)(BUFFER_X + SLOT_FLAG_X0);
    for (uint8_t i = 0; i < SLOT_FLAG_W; i++) {
        const uint8_t j = i ? (uint8_t)(i - 1) : 0;     // joined to the column before
        slot_flag_span((int8_t)(x0 + i), slot_flag_top[j], slot_flag_top[i]);
        slot_flag_span((int8_t)(x0 + i), slot_flag_bottom[j], slot_flag_bottom[i]);
    }
    slot_flag_span(x0, slot_flag_top[0], slot_flag_bottom[0]);
    slot_flag_span((int8_t)(x0 + SLOT_FLAG_W - 1), slot_flag_top[SLOT_FLAG_W - 1], slot_flag_bottom[SLOT_FLAG_W - 1]);
    // The number 1..16 (index + 1), one or two digits, centred as one block.
    const uint8_t number = (uint8_t)(slot + 1u);
    const slot_digit_t* ds[2];
    uint8_t n = 0;
    if (number >= 10u) ds[n++] = &slot_digits[(number / 10u) % 10u];
    ds[n++] = &slot_digits[number % 10u];
    uint8_t total = (uint8_t)(n - 1u) * SLOT_DIGIT_GAP;
    for (uint8_t i = 0; i < n; i++) total = (uint8_t)(total + ds[i]->w);
    int8_t dx = (int8_t)(x0 + (SLOT_FLAG_W - total) / 2);
    for (uint8_t i = 0; i < n; i++) {
        const slot_digit_t* d = ds[i];
        const int8_t dy = (int8_t)((SCREEN_HEIGHT - d->h) / 2);
        const uint8_t stride = (uint8_t)((d->w + 7u) / 8u);
        for (uint8_t y = 0; y < d->h; y++) {
            for (uint8_t x = 0; x < d->w; x++) {
                if (d->rows[y * stride + (x >> 3)] & (0x80u >> (x & 7u))) kdisp_fill_rect((int8_t)(dx + x), (int8_t)(dy + y), 1, 1);
            }
        }
        dx = (int8_t)(dx + d->w + SLOT_DIGIT_GAP);
    }
}

void render_lang_flag_key(poly_lang_t idx, const uint32_t* label, poly_lang_t current_lang) {
    const uint8_t* const picture = user_lang_is_slot(idx) ? user_lang_picture(user_lang_index(idx), NULL) : NULL;
    if (picture != NULL || (user_lang_is_slot(idx) && lang_flag_glyph(idx) == LANG_FLAG_NONE)) {
        if (picture != NULL) {
            kdisp_draw_bitmap(BUFFER_X, 0, picture, ULANG_PIC_W, ULANG_PIC_H);
        } else {
            render_slot_flag(user_lang_index(idx));
        }
        kdisp_write_gfx_vtext(&NotoSans_Regular_Nano_10px7b, LABEL_COL_X, label,
                              lang_resolve(idx) == current_lang);
        return;
    }
    const uint32_t flag_cp = FLAG_CP_BASE + lang_flag_glyph(idx);
    const GFXfont* flag_font = NULL;
    const GFXglyph* g = kdisp_gfx_glyph_font(g_all_fonts, g_all_font_count,
                                             flag_cp, &flag_font);
    if (g) {
        // The glyph is taller than the keycap: centre it vertically and compensate both
        // bearings so the content starts at FLAG_LEFT_X.
        // ⚠️ Draw through a single-font array, not g_all_fonts: kdisp_write_gfx_char
        // baseline-aligns to fonts[0] (IconsFont, yAdvance 40 vs 54), which shifts the
        // flag down by 14 px.
        const GFXfont* flag_only[1] = { flag_font };
        const int8_t fh  = (int8_t)pgm_read_byte(&g->height);
        const int8_t fyo = (int8_t)pgm_read_byte(&g->yOffset);
        const int8_t fxo = (int8_t)pgm_read_byte(&g->xOffset);
        const lang_badge_t* badge = lang_key_badge(idx);
        if (badge == NULL || badge->flag_to) {
            const int8_t shift = badge != NULL ? badge_shift(badge) : 0;
            kdisp_write_gfx_char(flag_only, 1, (int8_t)(FLAG_LEFT_X - fxo - shift),
                                 (int8_t)((SCREEN_HEIGHT - fh) / 2 - fyo),
                                 flag_cp, 1);   // flags: tight 1px courtyard
        }
        if (badge != NULL) {
            render_lang_badge(badge);
        }
        // Language code: vertical, up the right side; inverted bar when selected.
        kdisp_write_gfx_vtext(&NotoSans_Regular_Nano_10px7b, LABEL_COL_X, label,
                              lang_resolve(idx) == current_lang);
    } else {
        // No font pack: show "ll-CC" on one centred line in the 10px font and underline
        // the active language.
        int8_t lo = 0, hi = 0;
        kdisp_gfx_text_bounds(mid_fonts, 1, label, &lo, &hi);
        int8_t w    = (int8_t)(hi - lo);
        int8_t left = (int8_t)(BUFFER_X + (SCREEN_WIDTH - w) / 2);
        kdisp_write_gfx_text(mid_fonts, 1, (int8_t)(left - lo), 24, label);
        if (lang_resolve(idx) == current_lang) {
            kdisp_fill_rect(left, 28, w, 2);   // underline = active language
        }
    }
}



// MRU recents (emoji or language) get a full-width bar along the TOP edge —
// the mirror image of the category tabs' bottom bar — to set the row apart.
void draw_mru_top_bar(uint16_t keycode) {
    bool is_mru = (keycode >= KC_EMJ_MRU_BASE  && keycode < KC_EMJ_MRU_BASE  + MRU_CAP) ||
                  (keycode >= KC_LANG_MRU_BASE && keycode < KC_LANG_MRU_BASE + MRU_CAP);
    if (is_mru) kdisp_fill_rect(BUFFER_X, 0, SCREEN_WIDTH, 3);
}

#if defined(POLY_FL_ALIGN_FROW)
// ── Function-layer F-row alignment ───────────────────────────────────────────
// The F-row is derived from the base layout's number row, so F5 is on the key that
// types 5. Walk the base layer's top row across both halves: KC_1..KC_0 take F1..F10,
// the two slots after the last number take F11/F12, and the rest take the layer keys
// (OSL(_UL) at the far left, TO(_UL) for the other).
// ⚠️ All or nothing: _FL is host-remappable, and the editor reads
// dynamic_keymap_get_buffer(), which does not come through here. So align only while
// all 14 slots hold exactly what the firmware compiled; otherwise return the stored row.
#define FL_TOP_SLOTS 14

// The 14 top-row matrix positions in reading order: left half is row 0 cols 0..6,
// right half is row MATRIX_ROWS_PER_SIDE cols 1..7 (col 0 is not a key up there).
static bool fl_top_slot(uint8_t row, uint8_t col, uint8_t* slot) {
    if (row == 0 && col <= 6) {
        *slot = col;
        return true;
    }
    if (row == MATRIX_ROWS_PER_SIDE && col >= 1 && col <= 7) {
        *slot = (uint8_t)(6 + col);
        return true;
    }
    return false;
}

static void fl_slot_pos(uint8_t slot, uint8_t* row, uint8_t* col) {
    if (slot <= 6) {
        *row = 0;
        *col = slot;
    } else {
        *row = MATRIX_ROWS_PER_SIDE;
        *col = (uint8_t)(slot - 6);
    }
}

// What the F-row slot SHOULD hold for this base layout. Reads the base layer from the
// compiled keymap, never the dynamic one: the number row is the layout's identity, and
// a user who has remapped their digits has not thereby asked for a different F-row.
static uint16_t fl_aligned_keycode(uint8_t def_layer, uint8_t want) {
    uint8_t last_num = 0xFF;
    for (uint8_t i = 0; i < FL_TOP_SLOTS; i++) {
        uint8_t r, c;
        fl_slot_pos(i, &r, &c);
        const uint16_t base = keymaps[def_layer][r][c];
        if (base >= KC_1 && base <= KC_0) {
            // KC_1..KC_9 then KC_0 are contiguous, and so are KC_F1..KC_F10.
            if (i == want) return (uint16_t)(KC_F1 + (base - KC_1));
            last_num = i;
        }
    }
    // F11/F12 continue past the last digit (where a layout has "-" and "=").
    if (last_num != 0xFF) {
        if (want == last_num + 1) return KC_F11;
        if (want == last_num + 2) return KC_F12;
    }
    // Everything else is a layer key: the far-left slot sits over Esc and holds the
    // one-shot into _UL, the remaining leftover is the sticky TO(_UL).
    return (want == 0) ? OSL(_UL) : TO(_UL);
}

// Is the stored F-row still exactly what we compiled? Cached, because this runs on
// the render path (72 keycaps) as well as the key-event path, and each probe is 14
// dynamic-keymap reads. Invalidated by every write to the dynamic keymap.
static int8_t s_fl_row_pristine = -1;   // -1 unknown, 0 customised, 1 pristine

static bool fl_row_is_pristine(void) {
    if (s_fl_row_pristine < 0) {
        s_fl_row_pristine = 1;
        for (uint8_t i = 0; i < FL_TOP_SLOTS; i++) {
            uint8_t r, c;
            fl_slot_pos(i, &r, &c);
            if (keycode_at_keymap_location(_FL, r, c) != keymaps[_FL][r][c]) {
                s_fl_row_pristine = 0;
                break;
            }
        }
    }
    return s_fl_row_pristine == 1;
}
#endif // POLY_FL_ALIGN_FROW

// Drop the cached "is the F-row untouched?" answer. Called from the three *_poly
// dynamic-keymap wrappers in split_sync.c, so a remap shows on the next render.
// A no-op without an F-row to align.
void poly_fl_row_cache_invalidate(void) {
#if defined(POLY_FL_ALIGN_FROW)
    s_fl_row_pristine = -1;
#endif
}

// Layers below the host-write cap come from the dynamic keymap (EEPROM); layers at or
// above it come from flash. Used by the display and the key-event path.
uint16_t poly_keycode_at(uint8_t layer, uint8_t row, uint8_t col) {
    const uint16_t kc = (layer >= DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT)
                            ? keymaps[layer][row][col]      // static, compiled-in (flash)
                            : keycode_at_keymap_location(layer, row, col);
#if defined(POLY_FL_ALIGN_FROW)
    // Render path (display_keycode_at) and key-event path (keymap_key_to_keycode) both
    // resolve here, so legend and keycode agree. The base layout comes from the synced
    // snapshot, which both halves share.
    uint8_t slot;
    if (layer == _FL && fl_top_slot(row, col, &slot) && fl_row_is_pristine()) {
        return fl_aligned_keycode((uint8_t)get_local_layer()->def_layer, slot);
    }
#endif
    return kc;
}

// Override QMK's weak resolver so key events on the static function layers come from the
// compiled keymap too (no encoder/dip maps are enabled on this board).
uint16_t keymap_key_to_keycode(uint8_t layer, keypos_t key) {
    if (key.row >= MATRIX_ROWS || key.col >= MATRIX_COLS) return KC_NO;
    return poly_keycode_at(layer, key.row, key.col);
}

poly_lang_t poly_legend_lang(void) {
    const poly_sync_t* st = get_local_state();
    return (st->typing_flags & TYPING_LATIN) != 0 ? LANG_ENUS : st->lang;
}

const uint32_t* poly_sign_legend(const uint32_t* legend) {
    const uint8_t flags   = get_local_state()->typing_flags;
    const bool    chinese = (flags & (TYPING_MAKES_TEXT | TYPING_LATIN)) == TYPING_MAKES_TEXT;
    return chinese ? chinese_sign_legend(user_lang_type_script(), legend, (flags & TYPING_AFTER_DIGIT) != 0) : legend;
}

// The keycode whose legend a physical key shows: active layer stack plus def_layer,
// with a one-level transparent fallback. Used by the awake render and the idle
// relocation, so a moved legend matches the awake one.
uint16_t display_keycode_at(const poly_layer_t* lyr, uint8_t row, uint8_t col) {
    layer_state_t eff = lyr->layer | ((layer_state_t)1 << lyr->def_layer);
    uint8_t layer = get_highest_layer(eff);
    uint16_t kc = poly_keycode_at(layer, row, col);
    if (kc == KC_TRNS) {
        kc = poly_keycode_at(get_highest_layer(eff & ~((layer_state_t)1 << layer)), row, col);
    }
    // A KC_IME that stands in for a plain key draws as that key (legend, overlay slot,
    // macOS swap). Display only: ime_key_stroke() sends ime_key_stand_in()'s key.
    if (kc == KC_IME) {
        const poly_sync_t* st = get_local_state();
        const uint8_t stand_in = ime_key_stand_in(poly_ime_family(st->lang),
                                                  st->active_os & POLY_OS_VALUE_MASK);
        if (stand_in && (st->typing_flags & TYPING_MAKES_TEXT) == 0) {
            kc = stand_in;
        }
    }
    return kc;
}

// What a physical position holds on _UL, whatever layer is active. The macro slot
// picker cannot use the live stack: QMK clears the one-shot layer when
// process_record_user() returns false on a press, so the tap that opens the picker
// drops OSL(_UL). Render and key-event path both use this.
uint16_t macro_picker_keycode_at(uint8_t row, uint8_t col) {
    // ⚠️ Bounds-checked: an encoder event has row KEYLOC_ENCODER_CW/CCW (253/252), which
    // would index far out of the keymap.
    if (row >= MATRIX_ROWS || col >= MATRIX_COLS) return KC_NO;
    return poly_keycode_at(_UL, row, col);
}

// Deterministic pseudo-random offset in [lo, hi] from a seed (rolling counter, so each
// move lands somewhere new) and an axis salt. No PRNG state.
static int8_t jitter_axis(uint32_t epoch, uint32_t salt, int8_t lo, int8_t hi) {
    uint32_t h = (epoch + salt) * 2654435761u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    uint8_t range = (uint8_t)(hi - lo + 1);
    return (int8_t)(lo + (int8_t)(h % range));
}

// Roll an idle jitter offset within the legend's own slack, from its bbox at (ox, oy).
// A legend with no slack in an axis borrows up to IDLE_TRAVEL_OVERHANG_PX of travel
// off the bottom/left/right edges (legend_plan_idle_travel()).
static void roll_idle_offset(const uint32_t* text, int8_t ox, int8_t oy, uint32_t seed,
                             int8_t* dx, int8_t* dy) {
    // ⚠️ The absolute box, not the relative one: the display list moves as a unit, and
    // the relative box misses art placed by MOVE and composite ops (font_lookup.h).
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox_abs(g_all_fonts, g_all_font_count, ox, oy, text, &xmin, &xmax, &ymin, &ymax);
    int8_t xlo, xhi, ylo, yhi;
    legend_plan_idle_travel(&legend_plan_env, xmin, xmax, ymin, ymax, IDLE_TRAVEL_OVERHANG_PX,
                            &xlo, &xhi, &ylo, &yhi);
    *dx = (xhi < xlo) ? 0 : jitter_axis(seed, 0x0000u, xlo, xhi);
    *dy = (yhi < ylo) ? 0 : jitter_axis(seed, 0x1000u, ylo, yhi);
}

// Idle relocation: redraws only the resting legend (no previews, overlay or chrome) at
// a random spot within its slack (roll_idle_offset, seeded by `seed`), into the
// selected display's buffer; kdisp_idle() selects the key with the panel off. Returns
// false without touching the buffer when the key has no plain-text legend (flag,
// emoji, tab, MRU control), so that frame stays in place.
bool render_idle_key(uint16_t keycode, led_t state, uint32_t seed) {
    uint32_t unimap[2] = {0, 0};
    const uint32_t* text = to_static_text(keycode, state);
    bool mirror = false;   // a language legend: brackets as the text shows them
    if (text == NULL) {
        // letter / symbol legends come from the language table (unshifted, no AltGr)
        text   = poly_sign_legend(translate_keycode(poly_legend_lang(), keycode, false, state.caps_lock));
        mirror = lang_is_rtl(poly_legend_lang());
    }
    if (text == NULL && (keycode & QK_UNICODEMAP_PAIR) == QK_UNICODEMAP_PAIR) {
        uint16_t chr = state.caps_lock ? QK_UNICODEMAP_PAIR_GET_SHIFTED_INDEX(keycode)
                                       : QK_UNICODEMAP_PAIR_GET_UNSHIFTED_INDEX(keycode);
        unimap[0] = unicode_map[chr];
        text = unimap;
    }
    if (text == NULL || text[0] == 0) {
        return false;   // no text legend — keep the key's current frame
    }
    // Plan at the active legend size, as the awake render does, or a medium/large
    // legend shrinks until wake. roll_idle_offset() must measure the same text it moves.
    uint32_t      scratch[GLYPH_SIZE_MAX_LEN + 1];
    main_legend_t plan;
    kdisp_set_mirror_brackets(mirror);
    plan_main_legend(text, BUFFER_X, 23, scratch, (uint8_t)(GLYPH_SIZE_MAX_LEN + 1), &plan);
    int8_t dx, dy;
    roll_idle_offset(plan.text, plan.x, plan.y, seed, &dx, &dy);
    kdisp_set_buffer(0x00);
    kdisp_set_draw_offset(dx, dy);
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count, plan.x, plan.y, plan.text);
    kdisp_set_draw_offset(0, 0);
    kdisp_set_mirror_brackets(false);
    // The draw may land up to IDLE_TRAVEL_OVERHANG_PX px outside the 72x40 window
    // (roll_idle_offset); that ink is inside the scratch buffer and this send ignores it.
    kdisp_send_window();
    return true;
}

// How often the Eden idle legend relocates to a fresh spot (anti-burn-in "ghosting").
#define EDEN_LEGEND_DRIFT_MS 7000u

// Eden screensaver: draw a key's resting legend lit into the comet field, moving it to
// a new spot within its slack every EDEN_LEGEND_DRIFT_MS. Called per panel from
// sa_render_idle_key() and startup_anim_tick() (startup_anim.c) after the comets are
// drawn and before the send; it neither clears nor sends. `disp_idx` is the display index; inverted to
// (r,c) for the keycode. Returns false for keys without a plain-text legend.
bool eden_idle_erase_legend(uint8_t disp_idx) {
    if (disp_idx >= MATRIX_ROWS_PER_SIDE * MATRIX_COLS) return false;
    // disp_idx == the anim geom index == display row*8 + col. Invert to the matrix
    // (row,col), undoing the right-half display fold (mirrors the host sim's disp_mp).
    uint8_t mr, mc;
    if (!display_index_to_matrix(!is_left_side(), disp_idx, &mr, &mc)) return false;   // phantom col — no OLED behind it
    const poly_layer_t* local_layer = get_local_layer();
    uint16_t keycode = display_keycode_at(local_layer, mr, mc);
    if (keycode == KC_NO || keycode == KC_TRNS) return false;

    led_t state = local_layer->led_state;
    uint32_t unimap[2] = {0, 0};
    const uint32_t* text = to_static_text(keycode, state);
    bool mirror = false;   // as in render_idle_key()
    if (text == NULL) {
        text   = poly_sign_legend(translate_keycode(poly_legend_lang(), keycode, false, state.caps_lock));
        mirror = lang_is_rtl(poly_legend_lang());
    }
    if (text == NULL && (keycode & QK_UNICODEMAP_PAIR) == QK_UNICODEMAP_PAIR) {
        uint16_t chr = state.caps_lock ? QK_UNICODEMAP_PAIR_GET_SHIFTED_INDEX(keycode)
                                       : QK_UNICODEMAP_PAIR_GET_UNSHIFTED_INDEX(keycode);
        unimap[0] = unicode_map[chr];
        text = unimap;
    }
    if (text == NULL || text[0] == 0) {
        return false;   // no text legend — leave the plain comet field on this key
    }
    // Draw the legend with every other row lit, at an offset from roll_idle_offset()
    // that changes every EDEN_LEGEND_DRIFT_MS, with a per-key phase. Same glyph-size
    // plan as render_idle_key().
    uint32_t      scratch[GLYPH_SIZE_MAX_LEN + 1];
    main_legend_t plan;
    kdisp_set_mirror_brackets(mirror);
    plan_main_legend(text, BUFFER_X, 23, scratch, (uint8_t)(GLYPH_SIZE_MAX_LEN + 1), &plan);
    uint32_t epoch = timer_read32() / EDEN_LEGEND_DRIFT_MS;
    uint32_t seed  = epoch * 2654435761u + disp_idx;
    int8_t dx, dy;
    roll_idle_offset(plan.text, plan.x, plan.y, seed, &dx, &dy);
    // ⚠️ Roll the scanline phase too: scanline_skip_row() uses absolute buffer y, so a
    // fixed phase lights only the even panel rows forever (burn-in). A third salt
    // flips it on the same `epoch` as the jump, so the flip is not seen.
    uint8_t sl_phase = (uint8_t)jitter_axis(seed, 0x2000u, 0, 1);
    kdisp_set_gfx_scanline(true, sl_phase);
    kdisp_set_draw_offset(dx, dy);
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count, plan.x, plan.y, plan.text);
    kdisp_set_draw_offset(0, 0);
    kdisp_set_gfx_scanline(false, 0);
    kdisp_set_mirror_brackets(false);
    return true;
}

// Draw a legend centred horizontally in the visible window, baseline at y (used for
// the bottom row). Leading spaces are skipped: the space glyph has a 1x1 ink box that
// would widen the measure.
// cy_radius: pass 0 on a filled ground (the inverted picker Ctrl), where the courtyard
// clear would leave a dark halo.
void draw_legend_cx_cy(const uint32_t* text, int8_t y, int8_t cy_radius) {
    // ⚠️ A legend with a MOVE (\x0E) is laid out against the whole cell and drawn
    // unshifted; centring would move only the relative glyphs. The scan skips each op's
    // arguments, which can also be 0x0E.
    for (const uint32_t* p = text; *p; ++p) {
        uint8_t args = 0;
        switch (*p) {
            case U'\x0E':
                kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, y, text, cy_radius);
                return;
            case U'\x0F': case U'\x11': args = 1; break;   // HALF / THIN glyph
            case U'\x12': case U'\x15': args = 2; break;   // FRAME (w,h) / ROT (step,glyph)
            case U'\x13': args = 3; break;                  // BADGE (w,h,style)
            default: break;
        }
        for (; args > 0 && p[1]; --args) ++p;
    }
    while (*text == U' ') text++;          // drop manual leading padding (skews bbox)
    int8_t lo = 0, hi = 0;
    kdisp_gfx_text_bounds(g_all_fonts, g_all_font_count, text, &lo, &hi);
    const int8_t w    = (int8_t)(hi - lo + 1);
    const int8_t left = (int8_t)(BUFFER_X + (SCREEN_WIDTH - w) / 2 - lo);
    kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, left, y, text, cy_radius);
}

void draw_legend_cx(const uint32_t* text, int8_t y) {
    draw_legend_cx_cy(text, y, KDISP_CY_DEFAULT);
}
