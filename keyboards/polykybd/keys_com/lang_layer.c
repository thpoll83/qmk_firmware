// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "lang_layer.h"
#include "keycode_helper.h"
#include "mru.h"
#include "lang/lang_lut.h"
#include "lang/named_glyphs.h"
#include "base/update.h"
#include "lib/drivers/disp_array.h"
#include "user_lang.h"

// ── Region grouping ───────────────────────────────────────────────────────────
//
// Languages are grouped into continent regions, mirroring the PolyHost "Select
// language" menu (services/lang_regions.py: LANG_REGION + LANG_REGION_ORDER).
// REGION_LANGS lists the LANG_* enum indices region by region in display order;
// REGION_OFFSET[r]..REGION_OFFSET[r+1] is region r's slice. Keep both in sync
// with the host whenever the language list or the region mapping changes.
//
// Region order: 0 Americas · 1 Europe · 2 Middle East & Caucasus · 3 Africa ·
//               4 Asia · 5 Oceania
// Within a region: alphabetical by country code; same-country entries keep
// enum (= GET_LANG_LIST) order — matching the host's stable sort.

static const uint16_t REGION_OFFSET[NUM_LANG_REGIONS + 1] = {
    0, 30, 103, 124, 173, 222, 241,
};

static const uint16_t REGION_LANGS[NUM_LANG] = {
    // Americas (30): es-AR es-BO ay-BO pt-BR fr-CA en-CA iu-CA cr-CA es-CL es-CO es-CR es-DO
    //                es-EC kl-GL es-GT es-HN es-MX nh-MX es-NI es-PA es-PE qu-PE es-PY gn-PY
    //                es-SV en-US nv-US ck-US es-UY es-VE
     78,  88, 153,  32,  45,  77, 157, 158,  84,  81,  90,  87,  85, 199,  86,  92,
     42, 155,  95,  93,  82, 152,  89, 151,  91,   0, 154, 159,  94,  83,
    // Europe (73): sq-AL de-AT bs-BA fr-BE nl-BE wa-BE bg-BG be-BY de-CH fr-CH rm-CH cs-CZ
    //              de-DE ds-DE da-DK et-EE es-ES ca-ES eu-ES gl-ES at-ES fi-FI se-FI fo-FO
    //              fr-FR br-FR oc-FR co-FR en-GB cy-GB gd-GB kw-GB el-GR hr-HR hu-HU en-IE
    //              ga-IE gv-IM is-IS it-IT fu-IT sx-IT sc-IT lt-LT lb-LU lv-LV ro-MD cg-ME
    //              mk-MK mt-MT nl-NL fy-NL nn-NO se-NO nb-NO pl-PL cb-PL sz-PL pz-PL pt-PT
    //              ro-RO sr-RS ru-RU tt-RU ba-RU cv-RU os-RU sv-SE se-SE sl-SI sk-SK uk-UA
    //              ct-UA
    161,  96, 100,  44,  97, 237,  15,  13,  43, 101, 145,  26,   1, 225,  24,  31,
      3,  98, 143, 144, 228,  22, 202, 103,   2, 162, 224, 235,  41, 146, 200, 238,
     10,  27,  25,  99, 147, 239,  55,   5, 229, 230, 236,  29, 149,  30, 163, 223,
     34, 148,  19, 234,  23, 150, 164,  16, 226, 227, 240,   4,  17,  33,  12, 166,
    167, 232, 233,  21, 201, 102,  28,  11, 231,
    // Middle East & Caucasus (21): ar-AE hy-AM az-AZ ar-BH ka-GE he-IL yi-IL ar-IQ ku-IQ fa-IR
    //                              ar-JO ar-KW ar-LB ar-OM ar-PS ar-QA ar-SA ar-SY tr-TR ku-TR
    //                              ar-YE
    104,  52,  54, 113,  51,  20, 186,  73,  74,  35, 106, 109, 107, 110, 111, 112,
      9, 105,   6, 168, 108,
    // Africa (49): pt-AO rn-BI tn-BW fr-CD ln-CD fr-CI fr-CM ar-DZ kb-DZ ar-EG ti-ER am-ET
    //              ti-ET om-ET en-GH ak-GH ee-GH ff-GH nq-GN sw-KE ki-KE st-LS ar-LY ar-MA
    //              zg-MA fr-MG mg-MG bm-ML ny-MW pt-MZ yo-NG en-NG ha-NG ig-NG rw-RW ar-SD
    //              fr-SN wo-SN so-SO ar-TN sw-TZ en-UG lg-UG en-ZA af-ZA zu-ZA xh-ZA en-ZM
    //              sn-ZW
    127, 214, 207, 118, 217, 119, 120, 114, 209,  67, 181,  69, 182, 210, 123, 203,
    204, 205, 198,  68, 206, 215, 117,  72, 197, 122, 211, 208, 212, 128,  70,  71,
    169, 170, 175, 115, 121, 174, 173, 116, 126, 124, 216,  65,  66, 171, 172, 125,
    213,
    // Asia (49): ps-AF bn-BD dz-BT zh-CN ug-CN bo-CN zh-HK id-ID jv-ID su-ID hi-IN mr-IN bn-IN
    //            te-IN ta-IN en-IN gu-IN pa-IN as-IN ks-IN kn-IN ml-IN or-IN ja-JP ja-US ky-KG
    //            km-KH ko-KR kk-KZ lo-LA en-LK si-LK my-MM mn-MN dv-MV ms-MY ne-NP tl-PH en-PH
    //            ur-PK en-PK sd-PK en-SG th-TH tg-TJ tk-TM zh-TW uz-UZ vi-VN
    156, 129, 195,  18, 184, 194,  57,  53, 176, 177,  36,  37,  47,  48,  49, 130,
    178, 179, 180, 185, 187, 188, 189,   8, 160, 135, 191,   7,  14, 192, 134, 190,
    193,  39, 196,  75,  38,  63, 132,  40, 131, 183, 133,  46, 136, 165,  50,  76,
     56,
    // Oceania (19): en-AU rr-CK fj-FJ en-FM en-GU ch-GU mh-MH fr-NC en-NZ mi-NZ ty-PF en-PG
    //               tp-PG en-SB to-TO hw-US en-VU bi-VU sm-WS
     58, 222,  62, 140, 137, 220, 221, 141,  59,  60,  80,  79, 218, 138, 142,  64,
    139, 219,  61,
};

static const uint32_t *const REGION_LABELS[NUM_LANG_REGIONS] = {
    U"America",
    U"Europe",
    U"Mid East",
    U"Africa",
    U"Asia",
    U"Oceania",
};

_Static_assert(LANG_SLOTS_PER_PAGE <= LANG_USER_KEY_OFFSET,
               "the region pages must not reach the user language keys");
_Static_assert(LANG_USER_KEYS >= ULANG_SLOTS, "one user language key per slot");

static uint8_t s_region = 0;
static uint8_t s_page   = 0;

void lang_init(void) {
    s_region = 0;
    s_page   = 0;
}

uint8_t lang_active_region(void) { return s_region; }
uint8_t lang_active_page(void)   { return s_page; }

uint16_t lang_region_count(uint8_t region) {
    if (region >= NUM_LANG_REGIONS) return 0;
    return (uint16_t)(REGION_OFFSET[region + 1] - REGION_OFFSET[region]);
}

uint8_t lang_region_page_count(uint8_t region) {
    const uint16_t count = lang_region_count(region);
    if (count == 0) return 1;
    return (uint8_t)((count + LANG_SLOTS_PER_PAGE - 1) / LANG_SLOTS_PER_PAGE);
}

void lang_select_region(uint8_t region) {
    if (region < NUM_LANG_REGIONS && region != s_region) {
        s_region = region;
        s_page   = 0;
        request_disp_refresh();
    }
}

void lang_page_next(void) {
    uint8_t pages = lang_region_page_count(s_region);
    s_page = (uint8_t)((s_page + 1) % pages);          // wrap to page 0 past the last
}

void lang_page_prev(void) {
    uint8_t pages = lang_region_page_count(s_region);
    s_page = (uint8_t)((s_page + pages - 1) % pages);  // wrap to the last before 0
}

uint8_t lang_pack_state(void) {
    return (uint8_t)(((s_region & 0x0F) << 4) | (s_page & 0x0F));
}

void lang_apply_sync(uint8_t packed) {
    uint8_t region = (uint8_t)(packed >> 4);
    uint8_t page   = (uint8_t)(packed & 0x0F);
    if (region >= NUM_LANG_REGIONS) region = 0;
    if (region != s_region || page != s_page) {
        s_region = region;
        s_page   = page;
        request_disp_refresh();
    }
}

const uint32_t* lang_region_label(uint8_t region) {
    if (region >= NUM_LANG_REGIONS) return (const uint32_t *)U"";
    return REGION_LABELS[region];
}

int16_t lang_index_for_keycode(uint16_t keycode) {
    if (keycode >= KC_LANG_MRU_BASE && keycode < KC_LANG_MRU_BASE + MRU_CAP) {
        const poly_lang_t lang = mru_lang_get((uint8_t)(keycode - KC_LANG_MRU_BASE));
        // A recent user slot that has since been cleared shows as an empty recent.
        if (lang == MRU_LANG_EMPTY || (user_lang_is_slot(lang) && !user_lang_filled(lang))) return -1;
        return (int16_t)lang;
    }
    if (keycode >= LUSER(0) && keycode < LUSER(LANG_USER_KEYS)) {
        // Key n is slot n, when it holds a language that is not an override; blank and
        // inert otherwise. A fixed slot, not "the n-th filled one", and on the master
        // only once the other half has the same copy: while a slot uploads or its copy
        // is pending, the half that draws the key can show another language than the one
        // the master would select.
        const poly_lang_t lang = (poly_lang_t)(USER_LANG_FIRST + (keycode - LUSER(0)));
        return (lang < USER_LANG_END && user_lang_filled(lang) && user_lang_base(lang) == LANG_NONE &&
                user_lang_halves_agree(lang))
                   ? (int16_t)lang : -1;
    }
    if (keycode >= KC_LANG_SLOT_BASE && keycode < KC_LANG_SLOT_BASE + LANG_SLOTS_PER_PAGE) {
        uint8_t  slot  = (uint8_t)(keycode - KC_LANG_SLOT_BASE);
        uint16_t local = (uint16_t)s_page * LANG_SLOTS_PER_PAGE + slot;     // index within region
        uint16_t vi    = REGION_OFFSET[s_region] + local;
        return (local < lang_region_count(s_region)) ? (int16_t)REGION_LANGS[vi] : -1;
    }
    return -1;
}

const uint32_t* lang_display_text(uint16_t keycode) {
    // Page arrows with "page/pages" — blank when the active region fits on a single page.
    if (keycode == KC_LANG_PAGE_PREV) {
        return kdisp_page_key_legend(ICON_LEFT[0], s_page, lang_region_page_count(s_region));
    }
    if (keycode == KC_LANG_PAGE_NEXT) {
        return kdisp_page_key_legend(ICON_RIGHT[0], s_page, lang_region_page_count(s_region));
    }
    return NULL;
}

void lang_draw_tab_indicator(uint16_t keycode) {
    if (keycode < KC_LANG_CAT_BASE || keycode >= KC_LANG_PAGE_PREV) return;
    if ((uint8_t)(keycode - KC_LANG_CAT_BASE) != s_region) return;
    kdisp_draw_tab_frame();
}

void lang_draw_tab_bottom(uint16_t keycode) {
    if (keycode < KC_LANG_CAT_BASE || keycode >= KC_LANG_PAGE_PREV) return;
    if ((uint8_t)(keycode - KC_LANG_CAT_BASE) == s_region) return;
    kdisp_draw_tab_underline();
}
