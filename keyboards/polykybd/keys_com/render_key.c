// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The keycap renderers: render_key(), the menu, macro-picker, macro, MRU and
// region-tab keys, and their helpers.
// ⚠️ render_key() runs only when to_static_text() returns NULL. to_static_text() stays
// in poly_keymap.c because PolyKybdHost parses it there (tools/lang_demo.py
// parse_to_static_text_map). Shared helpers: poly_keymap_internal.h.
// ⚠️ The font headers define their data, so they are included only in poly_keymap.c;
// this file uses extern declarations.
#include QMK_KEYBOARD_H

#include "poly_keymap.h"   // our own exports — declarations checked against the definitions below
#include "lib/drivers/disp_array.h"
#include "base/fontpack.h"                // g_all_fonts/g_all_font_count + loader
#include "lib/split_link/split_sync.h"
#include "lang/lang_lut.h"
#include "lang/lang_lut_ext.h"
#include "keycode_helper.h"
#include "lang_layer.h"
#include "latin_picker.h"
#include "poly_keymap_internal.h"

extern const GFXfont NotoSans_Regular_Nano_10px7b;

// C64 keycap script, letter keys only: the letter at 22 px on top, the key's two
// PETSCII graphics (14x14 framed cells) below, Commodore+key left and Shift+key right,
// drawn only. Glyph blocks in the fantasy bundle (fonts.yaml _C64KeyLtr_ /
// _C64Petscii_): letters a..z at LETTER_BASE; Commodore a..z then Shift a..z at
// PETSCII_BASE.
#define C64KEYS_LETTER_BASE  0xEAC0u
#define C64KEYS_PETSCII_BASE 0xEB00u
#define C64KEYS_LETTER_TOP   1    // 22 px capitals: y 1..22
#define C64KEYS_CELL_TOP     25   // 14 px cells: y 25..38, 2 px under the letter
#define C64KEYS_CELL_LEFT_CX  (SCREEN_WIDTH / 2 - 12)
#define C64KEYS_CELL_RIGHT_CX (SCREEN_WIDTH / 2 + 12)
// GLYPH_PLACE_TOP_LEFT: the same glyphs packed left (cells at x 1..14 and 17..30), so
// the right half is free for an overlay icon.
#define C64KEYS_TL_CELL_LEFT_CX   8
#define C64KEYS_TL_CELL_RIGHT_CX  24
#define C64KEYS_TL_LETTER_CX      16

// The AltGr hint is drawn half-scale unless its ink is this tall or shorter. See
// the comment at the use site for the measured gap above 8.
#define ALTGR_HALF_MIN_INK_H 8
// Longest AltGr cell the halving scratch holds (longest in the LUT: 9 codepoints); a
// longer one stays full size.
#define ALTGR_HALF_MAX_LEN   12

// The macro caption band has two faces, largest first: _Small_ 15px, then _Nano_ 10px.
// ⚠️ A label too wide for _Small_ drops to _Nano_ with its text intact; truncation is
// the last resort of the smallest face.
// ⚠️ extern, not #include: the font header defines the data, and a second include is
// a multiple-definition link error.
extern const GFXfont NotoSans_Regular_Small_15px7b;

// Language region tab: the continent name centred in the keycap. The active-tab frame
// and inactive bottom bar are drawn by lang_draw_tab_indicator/bottom.
// _Small_ 15px: the widest label ("Mid East", 60 px) fits the 66 px between the
// frame's rails; a wider one drops to _Nano_.
#define LANG_TAB_MAX_W  (SCREEN_WIDTH - 8)   // inside the rails, 1 px air each side

// Slide a hint's origin so its measured ink is on the panel; the main legend gets the
// same in legend_plan_main(), so all three elements share one panel-edge definition.
// `keep_top`: the cell has HINT_TOP (cell_keeps_top), so a too-tall legend keeps its top.
static inline void clamp_legend(int8_t* x, int8_t* y,
                                int8_t xmin, int8_t xmax, int8_t ymin, int8_t ymax,
                                bool keep_top) {
    if (keep_top) legend_plan_clamp_keep_top(&legend_plan_env, x, y, xmin, xmax, ymin, ymax);
    else          legend_plan_clamp(&legend_plan_env, x, y, xmin, xmax, ymin, ymax);
}

static void render_macro_key(uint8_t id);   // defined below, used from render_key()

// Draws `mark` centred in the `free_rows` a caption left above it, and reports
// whether it was drawn.
// ⚠️ An icon that overflows at native size is halved (2x2-OR), not dropped: a 40 px
// pack emoji does not fit the ~29 rows a caption leaves, and the host preview mirrors
// this placement.
static bool draw_macro_mark(const GFXfont* const* fonts, font_count_t count,
                            const uint32_t* mark, int8_t free_rows,
                            const GFXglyph* glyph, uint32_t cp) {
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox(fonts, count, mark, &xmin, &xmax, &ymin, &ymax);
    const int8_t h = (int8_t)(ymax - ymin + 1);
    if (h < free_rows) {
        kdisp_write_gfx_text(fonts, count,
                             (int8_t)(BUFFER_X + (SCREEN_WIDTH - (xmax - xmin + 1)) / 2 - xmin),
                             (int8_t)((free_rows - h) / 2 - ymin), mark);
        return true;
    }
    if (glyph == NULL) return false;   // text marks (the index) are never rescaled
    // ⚠️ kdisp_draw_glyph_half_at takes the ink's literal top-left, so position from the
    // halved glyph extents. Round up, or an odd-width glyph loses its last column.
    const int8_t hw = (int8_t)((pgm_read_byte(&glyph->width) + 1) / 2);
    const int8_t hh = (int8_t)((pgm_read_byte(&glyph->height) + 1) / 2);
    if (hh >= free_rows) return false;
    kdisp_draw_glyph_half_at(fonts, count,
                             (int8_t)(BUFFER_X + (SCREEN_WIDTH - hw) / 2),
                             (int8_t)((free_rows - hh) / 2), cp);
    return true;
}


// True if `s` is a single bare combining mark (ignoring positioning codes), e.g. a
// nukta AltGr hint; the held view composes it onto the base glyph.
// Held-view prefixes, removed here so the cell draws full size at the legend position:
//   \x10 (HINT_SMALL) at the start, with a \x1C (HINT_CUT) and the nudges after it:
//        a shrunk preview.
//   \x19 (HINT_HELD): held-only, no resting preview (cell_is_held_only); may be
//        followed by a \x10 prefix, so it is removed first.
//   \x1A (HINT_TOP), alone or after \x19: an over-size legend keeps its top.
// A \x10 later in a cell, and a ½ on the base cell, are drawn as they are.
static const uint32_t* skip_preview_prefix(const uint32_t* s) {
    if (s != NULL && s[0] == U'\x19') ++s;
    if (s != NULL && s[0] == U'\x1A') ++s;
    if (s == NULL || s[0] != U'\x10') return s;
    ++s;
    if (*s == U'\x1C') ++s;
    while (*s == U'\f' || *s == U'\b' || *s == U'\x05' || *s == U'\x06') ++s;
    return s;
}

// A stacked AltGr cell: AltGr glyph, \x18 back to the origin, nudges up, then the
// Shift+AltGr glyph. The held view drops the \x18 and its nudges, so the two stand
// side by side. Copies into `buf` (n code points with terminator); a cell that does
// not fit is drawn as stored.
static const uint32_t* unstack_held(const uint32_t* s, uint32_t* buf, size_t n) {
    if (s == NULL) return s;
    size_t len = 0;
    bool stacked = false;
    for (const uint32_t* p = s; *p; ++p, ++len) stacked |= (*p == U'\x18');
    if (!stacked || len >= n) return s;
    size_t i = 0;
    for (const uint32_t* p = s; *p; ++p) {
        if (*p == U'\x18') {
            while (p[1] == U'\f' || p[1] == U'\b' || p[1] == U'\x05' || p[1] == U'\x06') ++p;
            continue;
        }
        buf[i++] = *p;
    }
    buf[i] = 0;
    return buf;
}

static inline bool cell_is_held_only(const uint32_t* s) {
    return s != NULL && s[0] == U'\x19';
}

static inline bool cell_keeps_top(const uint32_t* s) {
    if (s != NULL && s[0] == U'\x19') ++s;
    return s != NULL && s[0] == U'\x1A';
}

static bool altgr_is_bare_combining(const uint32_t* s) {
    uint32_t cp = 0;
    for (; *s; ++s) {
        if (*s < 0x20) continue;          // skip preview-positioning control codes
        if (cp) return false;             // more than one visible glyph -> not a bare mark
        cp = *s;
    }
    return cp == 0x093C || cp == 0x09BC;  // Devanagari / Bengali nukta (extend as needed)
}

// Draws one glyph with its ink centred on column `cx` and its top on row `top`.
static void c64keys_glyph_at(uint32_t cp, int8_t cx, int8_t top, int8_t cy_radius) {
    const uint32_t s[2] = { cp, 0 };
    int8_t xmin, xmax, ymin, ymax;
    kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, s, &xmin, &xmax, &ymin, &ymax);
    const int8_t gx = (int8_t)(BUFFER_X + cx - (xmax - xmin + 1) / 2 - xmin);
    const int8_t gy = (int8_t)(top - ymin);
    kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, gx, gy, s, cy_radius);
}

// Returns false, drawing nothing, when any of the three glyphs is missing (a fantasy
// bundle from before these fonts): the caller then draws the plain large letter.
static bool render_c64_keycap(uint16_t keycode, uint8_t place) {
    if (keycode < KC_A || keycode > KC_Z) return false;
    const uint32_t i      = (uint32_t)(keycode - KC_A);
    const uint32_t letter = C64KEYS_LETTER_BASE + i;
    const uint32_t cbm    = C64KEYS_PETSCII_BASE + i;
    const uint32_t shift  = C64KEYS_PETSCII_BASE + 26u + i;
    if (kdisp_gfx_glyph(g_all_fonts, g_all_font_count, letter) == NULL ||
        kdisp_gfx_glyph(g_all_fonts, g_all_font_count, cbm) == NULL ||
        kdisp_gfx_glyph(g_all_fonts, g_all_font_count, shift) == NULL) {
        return false;
    }
    const bool tl = place == GLYPH_PLACE_TOP_LEFT;
    c64keys_glyph_at(letter, tl ? C64KEYS_TL_LETTER_CX : SCREEN_WIDTH / 2, C64KEYS_LETTER_TOP,
                     KDISP_CY_DEFAULT);
    // Courtyard 0 for the cells: they sit 2 px under the letter, and the default 3 px
    // courtyard would erase the letter's bottom row.
    c64keys_glyph_at(cbm,   tl ? C64KEYS_TL_CELL_LEFT_CX  : C64KEYS_CELL_LEFT_CX,  C64KEYS_CELL_TOP, 0);
    c64keys_glyph_at(shift, tl ? C64KEYS_TL_CELL_RIGHT_CX : C64KEYS_CELL_RIGHT_CX, C64KEYS_CELL_TOP, 0);
    return true;
}

static bool glyph_size_remap(uint8_t size, const uint32_t* text, uint32_t* out, uint8_t out_cap) {
    return legend_plan_remap(&legend_plan_env, size, text, out, out_cap);
}

static inline void draw_main_legend(const main_legend_t* p) {
    kdisp_write_gfx_text(g_all_fonts, g_all_font_count, p->x, p->y, p->text);
}

// The place of the Shift preview. Layouts hide the letter Shift preview because it
// repeats the capital, and translate_keycode_only_shift() already drops those
// (shift_preview_redundant). A remaining Shift legend (AZERTY M, Greek Q, Georgian)
// takes the symbol keys' preview position instead.
static void shift_preview_offsets(poly_lang_t lang, bool is_letter, int8_t h_set, int8_t v_set,
                                  int8_t* h_pv, int8_t* v_pv) {
    *v_pv = get_setting(v_set, lang, VAR_SHIFT);
    *h_pv = get_setting(h_set, lang, VAR_SHIFT);
    if (is_letter && (*v_pv == HIDE_KEY || *h_pv == HIDE_KEY)) {
        *v_pv = get_setting(SETTING_SYM_VOFFSET, lang, VAR_SHIFT);
        *h_pv = get_setting(SETTING_SYM_HOFFSET, lang, VAR_SHIFT);
    }
}

// Places a preview in the upper right, clear of the main legend. If they must still
// overlap, the flat main legend is lifted and the preview dropped, so they read
// diagonally.
static void place_shift_preview(main_legend_t* base, const uint32_t* preview, int8_t h_pv, int8_t v_pv,
                                bool keep_top, int8_t* x, int8_t* y,
                                int8_t* xmin, int8_t* xmax, int8_t* ymin, int8_t* ymax) {
    kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, preview, xmin, xmax, ymin, ymax);
    *x = 28 + h_pv;
    if (*x + *xmin < base->ink_max + 2)         // keep clear of the base
        *x = base->ink_max + 2 - *xmin;
    *y = (int8_t)(23 + v_pv);
    clamp_legend(x, y, *xmin, *xmax, *ymin, *ymax, keep_top);
    if (*x + *xmin <= base->ink_max) {          // forced to overlap -> stagger
        // Both moves are re-clamped: the panel edge takes priority.
        if (!base->big) {
            base->y -= 6;                       // lift the flat base
            clamp_legend(&base->x, &base->y, base->box_xmin, base->box_xmax,
                         base->box_ymin, base->box_ymax, false);
            base->ink_min = (int8_t)(base->x + base->box_xmin);
            base->ink_max = (int8_t)(base->x + base->box_xmax);
        }
        *y += 4;                                // drop the preview
        clamp_legend(x, y, *xmin, *xmax, *ymin, *ymax, keep_top);
    }
}

// Place an AltGr hint, at half size where the layout says so (`half`), and return the text
// to draw: `letter`, or its copy in `scratch` (ALTGR_HALF_MAX_LEN + 3). x/y get its origin,
// the box its ink. `base` is the legend beside it, NULL for none to keep clear of.
static const uint32_t* place_altgr_hint(const uint32_t* letter, int8_t half, int8_t h_off, int8_t v_off,
                                        const main_legend_t* base, uint32_t* scratch, int8_t* x, int8_t* y,
                                        int8_t* xmin, int8_t* xmax, int8_t* ymin, int8_t* ymax) {
    const bool keep_top = cell_keeps_top(letter);  // before ½ prepends \x10
    kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, letter, xmin, xmax, ymin, ymax);

    // The AltGr hint is drawn at half size where the layout says so:
    // `{letter|num|sym.altgrhalf}` in lang/lut/key_lut/, one cell per language
    // and category: 1 = the small font where it has the character, else cut to
    // half; 2 = always cut to half (HINT_CUT).
    // ⚠️ This is data, not a size test: glyph height does not separate the crowded
    // layouts. Change the cell, not a threshold here.
    // ⚠️ Glyphs up to 8 px ink (marks: nikud, diaeresis, shadda) stay full
    // size; halving destroys them. On the layouts that halve, no hint is 9 or
    // 10 px tall, except the degree sign of ps-AF (docs/display/legend-layout.md).
    if (half != 0 && *ymax - *ymin + 1 > ALTGR_HALF_MIN_INK_H && letter[0] != U'\x10') {
        uint8_t n = 0;
        while (n < ALTGR_HALF_MAX_LEN && letter[n] != 0) n++;
        if (letter[n] == 0) {        // fits the scratch; else stay full size
            uint8_t o = 0;
            scratch[o++] = U'\x10';                  // HINT_SMALL
            if (half == 2) scratch[o++] = U'\x1C';   // HINT_CUT
            for (uint8_t i = 0; i < n; ++i) scratch[o++] = letter[i];
            scratch[o] = 0;
            letter = scratch;
            kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, letter, xmin, xmax, ymin, ymax);
        }
    }
    *x = 28 + h_off;
    // A big legend fills the height, so separate the mark horizontally.
    if (base != NULL && base->big && *x + *xmin < base->ink_max + 2)
        *x = (int8_t)(base->ink_max + 2 - *xmin);
    *y = (int8_t)(23 + v_off);
    clamp_legend(x, y, *xmin, *xmax, *ymin, *ymax, keep_top);
    return letter;
}

// The Shift+AltGr character of a key, for its corner while AltGr is held alone. NULL when
// there is none, or when the legend shows it already.
static const uint32_t* altgr_corner(poly_lang_t lang, uint16_t keycode) {
    const uint32_t* both = translate_keycode_altgr_hint(lang, keycode, true);
    const uint32_t* held = translate_keycode_altgr_held(lang, keycode, false);
    if (both == NULL || held == NULL) return both;
    size_t i = 0;
    while (both[i] != 0 && both[i] == held[i]) i++;
    return both[i] == held[i] ? NULL : both;
}

static bool render_tap_key(uint16_t keycode, led_t state, uint8_t mods);

bool render_key(uint16_t keycode, led_t state, uint8_t mods) {
    // ⚠️ A mod-tap's legend is its tap keycode's legend. to_static_text() unwraps it
    // too; without the same unwrap here RSFT_T(KC_A) drew only the mod-tap badge.
    keycode = poly_mt_tap(keycode);
    // ⚠️ Static flag: off again after the key, or the texts of other keys get it.
    const bool lang_key = (keycode >= KC_A && keycode <= KC_SLASH) || keycode == KC_NONUS_HASH || keycode == KC_NONUS_BACKSLASH;
    kdisp_set_mirror_brackets(lang_key && lang_is_rtl(get_local_state()->lang));
    const bool drawn = render_tap_key(keycode, state, mods);
    kdisp_set_mirror_brackets(false);
    return drawn;
}

static bool render_tap_key(uint16_t keycode, led_t state, uint8_t mods) {
    const poly_layer_t* local_layer = get_local_layer();

    const bool shift = ((local_layer->mods & MOD_MASK_SHIFT) != 0);
    const bool add_lang = get_highest_layer(local_layer->layer)==_ADDLANG1;
    const bool picker_mod = ((local_layer->mods & LATIN_PICKER_MOD) != 0);
    const bool is_letter = keycode>=KC_A && keycode<=KC_Z;

    // Letter-remap mode: everything outside the set being chosen from blanks out.
    if(add_lang && local_layer->remap_mode != LATIN_REMAP_OFF) {
        const int8_t  slot   = latin_target_slot(keycode);
        const bool    picked = (local_layer->remap_mode == LATIN_REMAP_PICKLTR) &&
                               (slot >= 0) && ((uint8_t)slot == local_layer->remap_target);
        // PICKKEY picks the key to change: every target is live (letters and the twelve
        // punctuation keys). PICKLTR picks the letter: punctuation goes dark, except the
        // picked key, which stays visible (inverted).
        const bool selectable = (local_layer->remap_mode == LATIN_REMAP_PICKKEY) ? (slot >= 0)
                                                                                 : (is_letter || picked);
        if(!selectable) {
            return false;                   // blank — nothing else is pressable now
        }
        // ⚠️ Render the inversion, do not call kdisp_invert(): matrix_scan_kb toggles that
        // on every press. cy_radius 0, or the courtyard clear leaves a dark halo.
        if(picked) {
            kdisp_set_buffer(0xFF);
            kdisp_set_gfx_erase(true);
        }
        // PICKKEY: each target shows what it hosts now. PICKLTR: each letter shows itself.
        bool drawn;
        if(local_layer->remap_mode == LATIN_REMAP_PICKKEY) {
            const uint32_t* variation = latin_variation(keycode, shift || state.caps_lock);
            if(variation == NULL) {
                // An unmapped punctuation key draws its own symbol.
                variation = translate_keycode(get_local_state()->lang, keycode,
                                              shift, state.caps_lock);
            }
            drawn = (variation != NULL);
            if(drawn) {
                kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, 23, variation, 0);
            }
        } else if(is_letter) {
            const uint32_t letter[2] = { (uint32_t)('a' + (keycode - KC_A)), 0 };
            kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, 23, letter, 0);
            drawn = true;
        } else {
            // Only a picked punctuation target gets here; draw its own symbol.
            const uint32_t* sym = translate_keycode(get_local_state()->lang, keycode,
                                                    shift, state.caps_lock);
            drawn = (sym != NULL);
            if(drawn) {
                kdisp_write_gfx_text_cy(g_all_fonts, g_all_font_count, BUFFER_X, 23, sym, 0);
            }
        }
        if(picked) {
            kdisp_set_gfx_erase(false);     // static flag — leaving it on blanks every later key
            drawn = true;                   // the filled ground IS the render
        }
        return drawn;
    }

    // ⚠️ Gated on "hosts a row", not is_letter: a remapped punctuation key shows its host
    // letter's variation; an unmapped one falls through and keeps its own symbol.
    if(add_lang && latin_has_row(keycode)) {
        //display the previously selected latin variation of the letter
        const uint32_t* variation = latin_variation(keycode, shift || state.caps_lock);
        if(variation!=NULL) {
            // The variation IS this key's main legend on this layer (there is no
            // preview to share the cell with), so it follows the legend size too.
            uint32_t      scratch[GLYPH_SIZE_MAX_LEN + 1];
            main_legend_t plan;
            plan_main_legend(variation, BUFFER_X, 23, scratch, (uint8_t)(GLYPH_SIZE_MAX_LEN + 1), &plan);
            draw_main_legend(&plan);
            return true;
        }
        return false;
    }

    //variation selection on the picker row
    uint16_t local_last_latin_keycode = get_local_last_latin_keycode();
    const bool picker_open = add_lang && picker_mod && latin_has_row(local_last_latin_keycode);
    const int8_t picker_slot = latin_picker_slot(keycode);
    if(picker_slot >= 0) {
        if(picker_open) {
            //show the alternatives on the current page for the selected latin letter
            const uint8_t row = latin_picker_row(local_last_latin_keycode, shift || state.caps_lock);
            const int8_t  idx = latin_picker_index(row, local_layer->picker_page, picker_slot);
            if(idx >= 0) {
                kdisp_write_gfx_text(g_all_fonts, g_all_font_count, BUFFER_X, 23, latin_ex_map[row][idx]);
                return true;
            }
        }
        return false;
    }
    if(keycode==KC_LAT_PAGE_PREV || keycode==KC_LAT_PAGE_NEXT) {
        // Blank unless this letter pages (same legend as the language/emoji page keys).
        if(picker_open) {
            const uint8_t pages = latin_page_count(latin_picker_row(local_last_latin_keycode, shift || state.caps_lock));
            if(pages > 1) {
                // Same clamp as latin_picker_index(): the case may have changed since
                // the page was set, and the page shown must be the one the slots show.
                const uint8_t page = (local_layer->picker_page < pages) ? local_layer->picker_page
                                                                        : (uint8_t)(pages - 1);
                kdisp_write_gfx_text(g_all_fonts, g_all_font_count, BUFFER_X, 23,
                                     kdisp_page_key_legend(keycode==KC_LAT_PAGE_PREV ? ICON_LEFT[0] : ICON_RIGHT[0],
                                                           page, pages));
                return true;
            }
        }
        return false;
    }

    const poly_sync_t* local_state = get_local_state();

    // Glyph-script override on the normal language layer: a letter/digit's legend is
    // replaced by the selected script, centred. Falls through when the script has no
    // glyph for the key or its font-pack bundle is missing. Not while AltGr is held:
    // the AltGr output is a different character.
    if (local_state->glyph_script != GLYPH_STD && !add_lang && !(mods & MOD_RALT)) {
        const uint8_t place = local_state->glyph_place;
        if (local_state->glyph_script == GLYPH_C64KEYS && render_c64_keycap(keycode, place)) {
            return true;
        }
        uint32_t cp = glyph_script_codepoint(local_state->glyph_script, keycode);
        if (cp != 0 && kdisp_gfx_glyph(g_all_fonts, g_all_font_count, cp) != NULL) {
            const uint32_t s[2] = { cp, 0 };
            // Centre from the full pixel bbox, not the base font's y=23 baseline: the
            // script fonts are ~30 px tall and would clip off the top.
            int8_t xmin, xmax, ymin, ymax;
            kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, s, &xmin, &xmax, &ymin, &ymax);
            int8_t gx = (int8_t)(BUFFER_X + (SCREEN_WIDTH  - (xmax - xmin + 1)) / 2 - xmin);
            int8_t gy = (int8_t)(         (SCREEN_HEIGHT - (ymax - ymin + 1)) / 2 - ymin);
            if (place == GLYPH_PLACE_TOP_LEFT) {
                // cmd 30 v26: the ink's top-left corner at (1, 1), leaving the right of
                // the keycap free for an overlay icon and its 3 px courtyard.
                gx = (int8_t)(BUFFER_X + 1 - xmin);
                gy = (int8_t)(1 - ymin);
            }
            kdisp_write_gfx_text(g_all_fonts, g_all_font_count, gx, gy, s);
            return true;
        }
    }

    // Macro keys draw their own cell. Reached because to_static_text() has no case for
    // QK_MACRO_*.
    if (keycode >= QK_MACRO && keycode <= QK_MACRO_MAX) {
        // Shift reaches the second bank (poly_macro_banked_id). `shift` is the synced
        // modifier state (poly_layer_t), so the slave draws its keys too.
        const uint8_t id = poly_macro_banked_id((uint8_t)(keycode - QK_MACRO), shift);
        if (id != POLY_MACRO_NONE) {
            render_macro_key(id);
        }
        // A shifted slot with nothing behind it draws BLANK rather than "M16" -- the
        // keycap is the documentation for how far the second bank goes.
        return true;
    }

    if (mods & MOD_RALT) {
        const uint32_t* raw_altgr = translate_keycode_altgr_held(local_state->lang, keycode, shift);
        // A key without an AltGr cell has no place for one: its character takes the place
        // of the base legend.
        const bool no_cell = translate_keycode_only_altgr(local_state->lang, keycode) == NULL;
        const bool held_keep_top = cell_keeps_top(raw_altgr);
        // 24 code points with the terminator (maintainer's limit, 2026-12-19); the
        // longest cell in lang_lut.c is 22. A longer stacked cell is drawn as stored.
        uint32_t unstacked[24];
        const uint32_t* letter = unstack_held(skip_preview_prefix(raw_altgr), unstacked,
                                              sizeof unstacked / sizeof unstacked[0]);
        if (letter != NULL) {
            // Draw it where the resting view draws the hint (this key's category and
            // its VAR_ALTGR offsets), so holding AltGr enlarges the glyph in place. The
            // clamp below pulls back the cells that would leave the panel.
            int8_t v_set;
            int8_t h_set;
            int8_t held_v_set;   // {<cat>.heldvoffset} — the delta from the hint position
            int8_t held_h_set;   // {<cat>.heldhoffset}
            int8_t half_set;     // {<cat>.altgrhalf}, for the corner
            if(is_letter) {
                v_set      = SETTING_LETTER_VOFFSET;
                h_set      = SETTING_LETTER_HOFFSET;
                held_v_set = SETTING_LETTER_HELDVOFFSET;
                held_h_set = SETTING_LETTER_HELDHOFFSET;
                half_set   = SETTING_LETTER_ALTGRHALF;
            } else {
                const bool is_num = keycode>=KC_1 && keycode<=KC_0; // yes the first is 1 and the last is 0
                v_set      = is_num ? SETTING_NUM_VOFFSET      : SETTING_SYM_VOFFSET;
                h_set      = is_num ? SETTING_NUM_HOFFSET      : SETTING_SYM_HOFFSET;
                held_v_set = is_num ? SETTING_NUM_HELDVOFFSET  : SETTING_SYM_HELDVOFFSET;
                held_h_set = is_num ? SETTING_NUM_HELDHOFFSET  : SETTING_SYM_HELDHOFFSET;
                half_set   = is_num ? SETTING_NUM_ALTGRHALF    : SETTING_SYM_ALTGRHALF;
            }
            // HIDE on either axis falls through to the resting legend.
            int8_t v_off = get_setting(v_set, local_state->lang, no_cell ? VAR_SMALL : VAR_ALTGR);
            int8_t h_off = get_setting(h_set, local_state->lang, no_cell ? VAR_SMALL : VAR_ALTGR);
            if(v_off!=HIDE_KEY && h_off!=HIDE_KEY) {
                // A bare combining mark is invisible alone: compose it onto the base
                // consonant (क + ़ = क़) so the held view shows the real output.
                uint32_t composed[10];
                if (altgr_is_bare_combining(letter)) {
                    const uint32_t* base = translate_keycode(local_state->lang, keycode, false, false);
                    if (base != NULL) {
                        uint8_t ci = 0;
                        for (const uint32_t* p = base;   *p && ci < 8; ++p) composed[ci++] = *p;
                        for (const uint32_t* p = letter; *p && ci < 9; ++p) if (*p >= 0x20) composed[ci++] = *p;
                        composed[ci] = 0;
                        letter = composed;
                    }
                }
                // Clamp onto the panel, as the resting view's elements do: the offsets
                // were tuned for the NUM/SYM glyphs, not this AltGr cell.
                // {<cat>.heldhoffset} / {<cat>.heldvoffset}: per-layout, per-category
                // delta from the hint position (default 0), because the held view has
                // the panel to itself.
                // ⚠️ HIDE_KEY counts as 0 here, not -128.
                int8_t held_h = get_setting(held_h_set, local_state->lang, VAR_ALTGR);
                int8_t held_v = get_setting(held_v_set, local_state->lang, VAR_ALTGR);
                if (no_cell || held_h == HIDE_KEY) held_h = 0;
                if (no_cell || held_v == HIDE_KEY) held_v = 0;

                int8_t axmin, axmax, aymin, aymax;
                // ⚠️ Saturate (kdisp_sat8()), do not narrow: the sum of three int8_t
                // values can wrap to a negative x, and clamp_legend could not fix it.
                int8_t hx = kdisp_sat8((int16_t)(28+h_off+held_h));
                int8_t hy = kdisp_sat8((int16_t)(23+v_off+held_v));
                kdisp_gfx_text_bbox(g_all_fonts, g_all_font_count, letter,
                                    &axmin, &axmax, &aymin, &aymax);
                clamp_legend(&hx, &hy, axmin, axmax, aymin, aymax, held_keep_top);

                kdisp_write_gfx_text(g_all_fonts, g_all_font_count, hx, hy, letter);

                // The corner shows what Shift adds: the Shift+AltGr character, in the place
                // and at the size of the AltGr hint, as while Shift is held.
                v_off = get_setting(v_set, local_state->lang, VAR_ALTGR);
                h_off = get_setting(h_set, local_state->lang, VAR_ALTGR);
                const uint32_t* corner = (shift || state.caps_lock || v_off == HIDE_KEY || h_off == HIDE_KEY)
                                             ? NULL : altgr_corner(local_state->lang, keycode);
                if (corner != NULL) {
                    uint32_t scratch[ALTGR_HALF_MAX_LEN + 3];
                    int8_t   cx, cy;
                    corner = place_altgr_hint(corner, get_setting(half_set, local_state->lang, VAR_ALTGR), h_off, v_off,
                                              NULL, scratch, &cx, &cy, &axmin, &axmax, &aymin, &aymax);
                    kdisp_write_gfx_text(g_all_fonts, g_all_font_count, cx, cy, corner);
                }
                return true;
            }
        }
    }

    //translate to current language
    const uint32_t* letter = translate_keycode(local_state->lang, keycode, shift, state.caps_lock);
    // Shift held, or Caps Lock on a key with no caps cell: the legend is the Shift
    // cell, so drop its preview-only prefix (skip_preview_prefix).
    if (letter != NULL && (shift || state.caps_lock)
        && letter != translate_keycode(local_state->lang, keycode, false, false)) {
        letter = skip_preview_prefix(letter);
    }
    if (letter != NULL) {
        int8_t v_set;
        int8_t h_set;
        int8_t half_set;   // {<cat>.altgrhalf} — the per-layout half-size AltGr opt-in
        if(is_letter) {
            v_set    = SETTING_LETTER_VOFFSET;
            h_set    = SETTING_LETTER_HOFFSET;
            half_set = SETTING_LETTER_ALTGRHALF;
        } else {
            const bool is_num = keycode>=KC_1 && keycode<=KC_0; // yes the first is 1 and the last is 0
            if(is_num){
                v_set    = SETTING_NUM_VOFFSET;
                h_set    = SETTING_NUM_HOFFSET;
                half_set = SETTING_NUM_ALTGRHALF;
            } else {
                v_set    = SETTING_SYM_VOFFSET;
                h_set    = SETTING_SYM_HOFFSET;
                half_set = SETTING_SYM_ALTGRHALF;
            }
        }
        int8_t v_small = get_setting(v_set, local_state->lang, VAR_SMALL);
        int8_t h_small = get_setting(h_set, local_state->lang, VAR_SMALL);
        int8_t base_x = 28+h_small;
        int8_t base_v = v_small;

        // Plan the base legend first: at a bigger size it is a relocated glyph, and the
        // rest is laid out around its ink.
        uint32_t      base_scratch[GLYPH_SIZE_MAX_LEN + 1];
        main_legend_t base_plan;
        plan_main_legend(letter, base_x, (int8_t)(23+base_v), base_scratch,
                         (uint8_t)(GLYPH_SIZE_MAX_LEN + 1), &base_plan);

        // Resolve the shift preview before drawing, so a wide base + wide preview can be
        // laid out as a pair: the preview is placed clear of the base and clamped; if
        // they must still overlap, the flat base is lifted and the preview dropped so
        // they read diagonally. Only the unshifted preview view is affected.
        // ⚠️ The preview stays at the small size by design.
        const uint32_t* shift_letter = NULL;
        bool shift_keep_top = false;
        int8_t preview_x = 0, preview_y = 0;
        int8_t pmin = 0, pmax = 0, pymin = 0, pymax = 0;
        // AltGr held on a key where it types nothing: the hint shows the Shift+AltGr
        // character, and there is no Shift preview beside it.
        const uint32_t* corner = ((mods & MOD_RALT) && !shift && !state.caps_lock)
                                     ? altgr_corner(local_state->lang, keycode) : NULL;
        if(!shift && !state.caps_lock && corner == NULL) {
            int8_t v_pv, h_pv;
            shift_preview_offsets(local_state->lang, is_letter, h_set, v_set, &h_pv, &v_pv);
            if(v_pv!=HIDE_KEY && h_pv!=HIDE_KEY) {
                shift_letter = translate_keycode_only_shift(local_state->lang, keycode);
                if (cell_is_held_only(shift_letter)) shift_letter = NULL;  // no preview
                shift_keep_top = cell_keeps_top(shift_letter);
                if (shift_letter != NULL) {
                    place_shift_preview(&base_plan, shift_letter, h_pv, v_pv, shift_keep_top,
                                        &preview_x, &preview_y, &pmin, &pmax, &pymin, &pymax);
                }
            }
        }

        // Resolve the AltGr hint before drawing too; the two hints are laid out as a pair.
        const uint32_t* alt_letter = NULL;
        int8_t alt_x = 0, alt_y = 0, aymin = 0, aymax = 0;
        uint32_t alt_scratch[ALTGR_HALF_MAX_LEN + 3];   // HINT_SMALL, HINT_CUT, the cell, NUL
        // While Shift is held the hint shows the Shift+AltGr character. A held-only cell
        // (HINT_HELD) has no hint with Shift either.
        letter = translate_keycode_only_altgr(local_state->lang, keycode);
        letter = corner != NULL ? corner
                 : cell_is_held_only(letter) ? NULL : translate_keycode_altgr_hint(local_state->lang, keycode, shift);
        // No AltGr hint: the Shift+AltGr character, with every other line dark.
        const bool alt_dim = !shift && letter == NULL && (letter = translate_keycode_rest_hint(local_state->lang, keycode)) != NULL;
        const bool alt_keep_top = cell_keeps_top(letter);  // before ½ prepends \x10
        if (letter != NULL) {
            int8_t v_off = get_setting(v_set, local_state->lang, VAR_ALTGR);
            int8_t h_off = get_setting(h_set, local_state->lang, VAR_ALTGR);
            if(v_off!=HIDE_KEY && h_off!=HIDE_KEY) {
                int8_t amin, amax;
                alt_letter = place_altgr_hint(letter, get_setting(half_set, local_state->lang, VAR_ALTGR), h_off, v_off,
                                              &base_plan, alt_scratch, &alt_x, &alt_y, &amin, &amax, &aymin, &aymax);

                // Keep the two hints off each other. On tall scripts their vertical
                // offsets do not separate them, and the space depends on each key's
                // glyph widths. Pull the shift preview left into the gap between base
                // and AltGr, never past the base's 2 px margin and never right.
                if (shift_letter != NULL) {
                    const int8_t sy0 = (int8_t)(preview_y + pymin);
                    const int8_t sy1 = (int8_t)(preview_y + pymax);
                    const int8_t ay0 = (int8_t)(alt_y + aymin);
                    const int8_t ay1 = (int8_t)(alt_y + aymax);
                    if (preview_x + pmin <= alt_x + amax && alt_x + amin <= preview_x + pmax
                        && sy0 <= ay1 && ay0 <= sy1) {
                        int16_t want  = (int16_t)(alt_x + amin - 2 - pmax);
                        const int16_t floor_x = (int16_t)(base_plan.ink_max + 2 - pmin);
                        if (want < floor_x) want = floor_x;
                        if (want < preview_x) preview_x = (int8_t)want;
                        // The pull only moves left; re-clamp through the shared helper.
                        clamp_legend(&preview_x, &preview_y, pmin, pmax, pymin, pymax, shift_keep_top);
                        // No room on the left: a hint without a cell of its own, whose
                        // position nobody can tune, goes to the right of the preview.
                        if (alt_dim && alt_x + amin < preview_x + pmax + 2) {
                            alt_x = (int8_t)(preview_x + pmax + 2 - amin);
                            clamp_legend(&alt_x, &alt_y, amin, amax, aymin, aymax, alt_keep_top);
                            if (alt_x + amin <= preview_x + pmax) {   // none on the right either: below it
                                alt_y = (int8_t)(preview_y + pymax + 2 - aymin);
                                clamp_legend(&alt_x, &alt_y, amin, amax, aymin, aymax, alt_keep_top);
                            }
                        }
                    }
                }
            }
        }

        draw_main_legend(&base_plan);
        if (shift_letter != NULL)
            kdisp_write_gfx_text(g_all_fonts, g_all_font_count, preview_x, preview_y, shift_letter);
        if (alt_letter != NULL) {
            // The top line of the ink is lit, so that a line one pixel thick stays.
            if (alt_dim) kdisp_set_gfx_scanline(true, (uint8_t)(alt_y + aymin));
            kdisp_write_gfx_text(g_all_fonts, g_all_font_count, alt_x, alt_y, alt_letter);
            if (alt_dim) kdisp_set_gfx_scanline(false, 0);
        }
        return true;
    }
    return false;
}

// The slot picker: the board shows the macros, drawn by render_macro_key() with a
// frame around the armed one. ⚠️ Reuses render_macro_key() so the picker shows the
// same caption.
void render_macro_picker_key(uint8_t id, bool armed) {
    render_macro_key(id);
    if (armed) {
        kdisp_draw_round_rect(BUFFER_X, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 4);
    }
}

// Draw `text` centred in the cell at the largest face that fits, biggest first.
// Returns false when even the smallest face overflows. The two big tiers are in the
// `latinbig` pack bundle; without it glyph_size_remap() returns false and the ladder
// continues with the resident faces.
static bool draw_macro_caption_big(const uint32_t* text) {
    uint32_t scratch[POLY_MACRO_LABEL_LEN + 1];

    for (uint8_t tier = 0; tier < 4; tier++) {
        const GFXfont* const* fonts = NULL;
        font_count_t          count = 0;
        const uint32_t*       run   = text;

        switch (tier) {
            case 0:
            case 1:
                // GLYPH_SIZE_L then _M, the same helper the legend-size feature uses.
                if (!glyph_size_remap((uint8_t)(tier == 0 ? GLYPH_SIZE_L : GLYPH_SIZE_M),
                                      text, scratch,
                                      (uint8_t)(POLY_MACRO_LABEL_LEN + 1))) {
                    continue;
                }
                run   = scratch;
                fonts = g_all_fonts;
                count = g_all_font_count;
                break;
            case 2:
                // The resident latin face (~20 px caps). Always present.
                fonts = g_all_fonts;
                count = g_all_font_count;
                break;
            default:
                fonts = mid_fonts;
                count = 1;
                break;
        }

        int8_t xmin, xmax, ymin, ymax;
        kdisp_gfx_text_bbox(fonts, count, run, &xmin, &xmax, &ymin, &ymax);
        const int16_t w = (int16_t)(xmax - xmin + 1);
        const int16_t h = (int16_t)(ymax - ymin + 1);
        if (w > SCREEN_WIDTH || h > SCREEN_HEIGHT) continue;

        kdisp_write_gfx_text(fonts, count,
                             (int8_t)(BUFFER_X + (SCREEN_WIDTH - w) / 2 - xmin),
                             (int8_t)((SCREEN_HEIGHT - h) / 2 - ymin),
                             run);
        return true;
    }
    return false;
}

// A macro keycap: the index (or an icon) above, the label along the bottom edge. The
// label is truncated by measured width; the host editor measures the same way.
static void render_macro_key(uint8_t id) {
    poly_macro_look_t look;
    poly_macro_look_get(id, &look);
    const char *label = look.text;

    // Widen the caption to codepoints once -- both the big-text style and the captioned
    // styles below need it, and the display list wants uint32_t anyway.
    uint32_t text[POLY_MACRO_LABEL_LEN + 1];
    uint8_t  tlen = 0;
    for (; tlen < POLY_MACRO_LABEL_LEN && label[tlen] != '\0'; tlen++) {
        text[tlen] = (uint32_t)(uint8_t)label[tlen];
    }
    text[tlen] = 0;

    // Caption alone, filling the cell. Falls through to the captioned styles when the
    // caption is empty or even the smallest face overflows.
    if (look.style == POLY_MACRO_STYLE_TEXT && tlen > 0) {
        if (draw_macro_caption_big(text)) return;
    }

    // "M12" -- built by hand rather than snprintf, which is not worth linking for two
    // digits, and the display list wants uint32_t codepoints anyway.
    uint32_t index_text[4];
    uint8_t  n = 0;
    index_text[n++] = (uint32_t)'M';
    if (id >= 10) index_text[n++] = (uint32_t)('0' + id / 10);
    index_text[n++] = (uint32_t)('0' + id % 10);
    index_text[n]   = 0;

    // The mark above the caption: a chosen glyph, or the index. ⚠️ The icon is drawn
    // through its own single-font array: kdisp_write_gfx_char baseline-aligns to
    // fonts[0], which would shift a taller pack glyph down. A missing icon falls back
    // to the index.
    const GFXfont*       icon_font  = NULL;
    const GFXglyph*      icon_glyph = NULL;
    const GFXfont*       icon_arr[1];
    const GFXfont* const* mark_fonts = mid_fonts;
    uint8_t              mark_count  = 1;
    uint32_t             mark_text[2];
    const uint32_t*      mark = index_text;

    if ((look.style == POLY_MACRO_STYLE_ICON || look.style == POLY_MACRO_STYLE_ICON_ONLY)
        && look.icon != 0) {
        icon_glyph = kdisp_gfx_glyph_font(g_all_fonts, g_all_font_count, look.icon,
                                          &icon_font);
        if (icon_glyph != NULL) {
            icon_arr[0]  = icon_font;
            mark_fonts   = (const GFXfont* const*)icon_arr;
            mark_count   = 1;
            mark_text[0] = look.icon;
            mark_text[1] = 0;
            mark         = mark_text;
        }
    }

    // ICON_ONLY: the icon alone, centred. The caption stays stored. A missing icon falls
    // through to the captioned index.
    const bool icon_only = (look.style == POLY_MACRO_STYLE_ICON_ONLY && icon_glyph != NULL);

    if (label[0] == '\0' || icon_only) {
    // Centre the mark in the whole cell; the tallest pack glyph is SCREEN_HEIGHT.
        int8_t ixmin, ixmax, iymin, iymax;
        kdisp_gfx_text_bbox(mark_fonts, mark_count, mark, &ixmin, &ixmax, &iymin, &iymax);
        kdisp_write_gfx_text(mark_fonts, mark_count,
                             (int8_t)(BUFFER_X + (SCREEN_WIDTH - (ixmax - ixmin + 1)) / 2 - ixmin),
                             (int8_t)((SCREEN_HEIGHT - (iymax - iymin + 1)) / 2 - iymin),
                             mark);
        return;
    }

    // Caption face: the larger one when the whole label fits, else the smaller.
    int8_t lxmin = 0, lxmax = 0, lymin = 0, lymax = 0;
    const GFXfont* cap_arr[1] = { &NotoSans_Regular_Small_15px7b };
    kdisp_gfx_text_bbox(cap_arr, 1, text, &lxmin, &lxmax, &lymin, &lymax);
    if ((int16_t)(lxmax - lxmin + 1) > SCREEN_WIDTH) {
        cap_arr[0] = lang_label_fonts[0];
    }

    // Drop trailing characters until the caption fits (proportional face: measure).
    uint8_t len = tlen;
    while (len > 0) {
        kdisp_gfx_text_bbox(cap_arr, 1, text, &lxmin, &lxmax, &lymin, &lymax);
        if ((int16_t)(lxmax - lxmin + 1) <= SCREEN_WIDTH) break;
        text[--len] = 0;
    }
    if (len == 0) return;

    // Pin the caption's lowest lit pixel to the last row (descenders vary).
    const int8_t cap_base  = (int8_t)(SCREEN_HEIGHT - 1 - lymax);
    const int8_t free_rows = (int8_t)(cap_base + lymin);   // rows above the caption

    kdisp_write_gfx_text(cap_arr, 1,
                         (int8_t)(BUFFER_X + (SCREEN_WIDTH - (lxmax - lxmin + 1)) / 2 - lxmin),
                         cap_base, text);

    // The mark, centred in the rows left: native size, else halved, else the index.
    if (!draw_macro_mark(mark_fonts, mark_count, mark, free_rows, icon_glyph, look.icon)
        && icon_glyph != NULL) {
        draw_macro_mark(mid_fonts, 1, index_text, free_rows, NULL, 0);
    }
}

// The "Preset" / "Clear" MRU control keys beside the recents row: label next to the
// recents with an arrow pointing into the row (lang_label_fonts: key_render_helpers.c).
static void render_mru_ctrl_key(bool preset) {
    if (preset) {
        kdisp_write_gfx_text(lang_label_fonts, 1, BUFFER_X + 14, 18, U"Preset");
        kdisp_write_gfx_text(g_all_fonts, g_all_font_count, BUFFER_X + 44, 23, ICON_RIGHT);
    } else {
        // Mirror of "Preset": back-arrow points left into the recents row, label in
        // the small keycap-label font (not the full-size font, which overflowed).
        kdisp_write_gfx_text(g_all_fonts, g_all_font_count, BUFFER_X + 10, 23, ICON_LEFT);
        kdisp_write_gfx_text(lang_label_fonts, 1, BUFFER_X + 26, 18, U"Clear");
    }
}

static void render_lang_region_tab(uint16_t keycode) {
    static const GFXfont* const small[] = { &NotoSans_Regular_Small_15px7b };
    const uint32_t* label = lang_region_label((uint8_t)(keycode - KC_LANG_CAT_BASE));
    const GFXfont* const* f = small;
    int8_t lo = 0, hi = 0;
    kdisp_gfx_text_bounds(f, 1, label, &lo, &hi);
    int8_t baseline = 25;   // cap height 11 rows centred in rows 3..36 (frame/underline clear)
    if (hi - lo + 1 > LANG_TAB_MAX_W) {
        f        = lang_label_fonts;
        baseline = 22;
        kdisp_gfx_text_bounds(f, 1, label, &lo, &hi);
    }
    const int8_t w = (int8_t)(hi - lo + 1);
    const int8_t x = (int8_t)(BUFFER_X + (SCREEN_WIDTH - w) / 2 - lo);
    kdisp_write_gfx_text(f, 1, x, baseline, label);
}

// The language menu's bespoke keys: language slot or MRU recent (flag + code), MRU
// Preset/Clear, region tab. Draws into the cleared buffer and returns true, else false.
// ⚠️ One copy for update_displays() and the tutorial's focus ring, or the ring blanks
// the flags and tabs it crosses.
bool render_menu_key(uint16_t keycode, led_t state, poly_lang_t current_lang) {
    const int16_t lang_idx = lang_index_for_keycode(keycode);
    if (lang_idx >= 0) {
        draw_mru_top_bar(keycode);
        // poly_lang_code(): a KCL_ keycode's text for a built-in, the code of a user slot.
        (void)state;
        render_lang_flag_key((poly_lang_t)lang_idx, poly_lang_code((poly_lang_t)lang_idx), current_lang);
        return true;
    }
    if (keycode == KC_EMJ_PRESET || keycode == KC_LANG_PRESET || keycode == KC_EMJ_CLEAR ||
        keycode == KC_LANG_CLEAR) {
        render_mru_ctrl_key(keycode == KC_EMJ_PRESET || keycode == KC_LANG_PRESET);
        return true;
    }
    if (keycode >= KC_LANG_CAT_BASE && keycode < KC_LANG_PAGE_PREV) {
        lang_draw_tab_indicator(keycode);
        lang_draw_tab_bottom(keycode);
        render_lang_region_tab(keycode);
        return true;
    }
    return false;
}
