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
#include "quantum.h"   // is_keyboard_master
#include "split_util.h"   // is_transport_connected
#include "lib/system/state.h"   // get_global_state

// ── Region grouping ─────────────────────────────────────────�
// Languages are grouped by continent like the PolyHost "Select language" menu
// (services/lang_regions.py: LANG_REGION + LANG_REGION_ORDER). REGION_LANGS lists LANG_*
// indices region by region; REGION_OFFSET[r]..REGION_OFFSET[r+1] is region r. ⚠️ Keep
// both in sync with the host.
// Region order: 0 Americas · 1 Europe · 2 Middle East & Caucasus · 3 Africa ·
//               4 Asia · 5 Oceania
// Within a region: by country code; same-country entries keep enum order (the host's
// stable sort).

static const uint16_t REGION_OFFSET[NUM_LANG_REGIONS + 1] = {
    0, 50, 160, 192, 252, 338, 357,
};

static const uint16_t REGION_LANGS[NUM_LANG] = {
    // Americas (50): es-AR es-BO ay-BO pt-BR fr-CA en-CA iu-CA cr-CA il-CA mc-CA pq-CA nt-CA
    //                nk-CA kt-CA sp-CA es-CL es-CO es-CR es-DO es-EC kl-GL es-GT es-HN ht-HT
    //                es-MX nh-MX wx-MX es-NI es-PA es-PE qu-PE es-PY gn-PY es-SV en-US nv-US
    //                ck-US oz-US cw-US ci-US mu-US ap-US np-US ls-US hm-US cd-US ax-US oh-US
    //                es-UY es-VE
     78,  88, 153,  32,  45,  77, 157, 158, 245, 288, 289, 321, 322, 323, 324,  84,
     81,  90,  87,  85, 199,  86,  92, 281,  42, 155, 328,  95,  93,  82, 152,  89,
    151,  91,   0, 154, 159, 260, 282, 283, 284, 285, 286, 287, 309, 325, 326, 327,
     94,  83,
    // Europe (110): sq-AL vq-AL de-AT bs-BA bc-BA fr-BE nl-BE wa-BE bg-BG bp-BG cl-BG be-BY
    //               bl-BY de-CH fr-CH rm-CH cs-CZ de-DE ds-DE da-DK et-EE es-ES ca-ES eu-ES
    //               gl-ES at-ES fi-FI se-FI nj-FI tj-FI fo-FO fr-FR br-FR oc-FR co-FR en-GB
    //               cy-GB gd-GB kw-GB el-GR gp-GR hr-HR hu-HU rv-HU en-IE ga-IE og-IE gc-IE
    //               gv-IM is-IS it-IT fu-IT sx-IT sc-IT ld-IT ec-IT lt-LT zm-LT lb-LU lv-LV
    //               ro-MD gz-MD cg-ME me-ME mk-MK mt-MT nl-NL fy-NL nn-NO se-NO nb-NO lj-NO
    //               pl-PL cb-PL sz-PL pz-PL pt-PT ro-RO ct-RO sr-RS rl-RS ry-RS ru-RU tt-RU
    //               ba-RU cv-RU os-RU yk-RU kv-RU ma-RU xl-RU um-RU ih-RU dj-RU cx-RU cu-RU
    //               sv-SE se-SE fk-SE lj-SE aj-SE pj-SE uj-SE ov-SE sl-SI sk-SK uk-UA ct-UA
    //               gt-UA eo-XW
    161, 349,  96, 100, 263,  44,  97, 237,  15, 243, 339,  13, 335,  43, 101, 145,
     26,   1, 225,  24,  31,   3,  98, 143, 144, 228,  22, 202, 267, 268, 103,   2,
    162, 224, 235,  41, 146, 200, 238,  10, 244,  27,  25, 344,  99, 147, 250, 337,
    239,  55,   5, 229, 230, 236, 329, 345,  29, 296, 149,  30, 163, 294, 223, 320,
     34, 148,  19, 234,  23, 150, 164, 311,  16, 226, 227, 240,   4,  17, 331,  33,
    241, 295,  12, 166, 167, 232, 233, 258, 274, 275, 276, 277, 278, 300, 334, 338,
     21, 201, 248, 265, 266, 298, 299, 330, 102,  28,  11, 231, 249, 297,
    // Middle East & Caucasus (32): ar-AE hy-AM az-AZ ac-AZ ar-BH ka-GE ab-GE gk-GE he-IL yi-IL
    //                              ar-IQ ku-IQ md-IQ fa-IR op-IR az-IR ae-IR ar-JO ar-KW ar-LB
    //                              ar-OM ar-PS ar-QA ar-SA ar-SY ut-SY sy-SY tr-TR ku-TR tf-TR
    //                              ot-TR ar-YE
    104,  52,  54, 259, 113,  51, 279, 346,  20, 186,  73,  74, 315,  35, 247, 280,
    342, 106, 109, 107, 110, 111, 112,   9, 105, 246, 255,   6, 168, 242, 341, 108,
    // Africa (60): pt-AO rn-BI tn-BW fr-CD ln-CD fr-CI fr-CM mx-CM ag-CM ar-DZ kb-DZ tz-DZ
    //              ar-EG cp-EG ti-ER am-ET ti-ET om-ET en-GH ak-GH ee-GH ff-GH gh-GH vn-GH
    //              nq-GN ff-GN sw-KE ki-KE st-LS ar-LY ar-MA zg-MA rf-MA fr-MG mg-MG bm-ML
    //              ny-MW pt-MZ yo-NG en-NG ha-NG ig-NG rw-RW ar-SD fr-SN wo-SN so-SO oy-SO
    //              fr-TG ar-TN sw-TZ en-UG lg-UG en-ZA af-ZA zu-ZA xh-ZA ns-ZA en-ZM sn-ZW
    127, 214, 207, 118, 217, 119, 120, 355, 356, 114, 209, 351,  67, 340, 181,  69,
    182, 210, 123, 203, 204, 205, 352, 353, 198, 253,  68, 206, 215, 117,  72, 197,
    354, 122, 211, 208, 212, 128,  70,  71, 169, 170, 175, 115, 121, 174, 173, 316,
    350, 116, 126, 124, 216,  65,  66, 171, 172, 264, 125, 213,
    // Asia (86): ps-AF fa-AF uz-AF bn-BD dz-BT zh-CN ug-CN bo-CN mn-CN lz-CN td-CN tu-CN mz-CN
    //            xb-CN oi-CN pg-CN zh-HK id-ID jv-ID su-ID jw-ID bu-ID rj-ID pe-ID hi-IN mr-IN
    //            bn-IN te-IN ta-IN en-IN gu-IN pa-IN as-IN ks-IN kn-IN ml-IN or-IN ol-IN mm-IN
    //            sa-IN kq-IN bx-IN dg-IN mq-IN jh-IN jk-IN sd-IN mb-IN sb-IN wn-IN mv-IN ja-JP
    //            ja-US ky-KG km-KH ko-KR kk-KZ lo-LA en-LK si-LK my-MM mw-MM rh-MM hn-MM mn-MN
    //            ok-MN dv-MV ms-MY mj-MY ne-NP tl-PH en-PH fb-PH ur-PK en-PK sd-PK en-SG th-TH
    //            tg-TJ tk-TM zh-TW fx-TW xs-TW uz-UZ uc-UZ vi-VN
    156, 257, 301, 129, 195,  18, 184, 194, 251, 305, 306, 307, 317, 318, 319, 347,
     57,  53, 176, 177, 252, 312, 313, 336,  36,  37,  47,  48,  49, 130, 178, 179,
    180, 185, 187, 188, 189, 256, 261, 269, 270, 271, 272, 273, 290, 291, 292, 293,
    308, 310, 348,   8, 160, 135, 191,   7,  14, 192, 134, 190, 193, 302, 303, 304,
     39, 343, 196,  75, 262,  38,  63, 132, 314,  40, 131, 183, 133,  46, 136, 165,
     50, 332, 333,  76, 254,  56,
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

_Static_assert(LANG_SLOTS_PER_PAGE <= LANG_USER_KEY_OFFSET2,
               "the region pages must not reach the user language keys");
_Static_assert(NUM_LANG_REGIONS <= 16, "the region fits the high nibble of lang_pack_state()");
#ifndef LANG_USER_KEYS_SHOWN
#  define LANG_USER_KEYS_SHOWN LANG_USER_KEYS   // the user keys this keymap has (LUSER(0..n-1))
#endif
_Static_assert(LANG_USER_KEYS_SHOWN >= 2 && LANG_USER_KEYS_SHOWN <= LANG_USER_KEYS,
               "the last user key pages, so a keymap needs at least two");

static uint8_t s_region    = 0;
static uint8_t s_page      = 0;
static uint8_t s_user_page = 0;   // with more user languages than user keys

static uint16_t s_synced_user_mask = 0;   // the slave's copy of the master's mask

uint16_t lang_user_mask_candidate(void) {
    uint16_t mask = 0;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        const poly_lang_t lang = user_lang_number(s);
        if (user_lang_filled(lang) && user_lang_base(lang) == LANG_NONE && user_lang_halves_agree(lang)) {
            mask |= (uint16_t)(1u << s);
        }
    }
    return mask;
}

// The mask the user keys use. The slave: the last one received. The master: the last
// one the slave acknowledged (global state), so a key keeps its language until the
// other half shows the new list; with no other half, the candidate.
uint16_t lang_user_mask(void) {
    if (!is_keyboard_master()) return s_synced_user_mask;
    if (!is_transport_connected()) return lang_user_mask_candidate();
    return get_global_state()->user_lang_mask;
}

void lang_apply_user_mask(uint16_t mask) {
    if (mask != s_synced_user_mask) {
        s_synced_user_mask = mask;
        request_disp_refresh();
    }
}

// The master's user keys act only while the slave is known to show the same list and
// page: the candidate mask and the user page equal what the slave last acknowledged.
// Otherwise a sync is pending, or its acknowledgement was lost after the slave already
// applied it, and the slave may show another assignment. The keys act again after the
// next successful sync.
// After a failed state sync the slave may have applied it (only the answer was lost),
// so the acknowledged copy can be wrong even when the values return to it: the keys
// stay inert and the state is sent again until a send succeeds.
static bool s_user_sync_uncertain = false;

void lang_user_sync_failed(void)    { s_user_sync_uncertain = true; }
void lang_user_sync_delivered(void) { s_user_sync_uncertain = false; }
bool lang_user_sync_uncertain(void) { return s_user_sync_uncertain; }

static bool user_keys_settled(void) {
    if (!is_keyboard_master() || !is_transport_connected()) return true;
    if (s_user_sync_uncertain) return false;
    const poly_sync_t* g = get_global_state();
    return lang_user_mask_candidate() == g->user_lang_mask && s_user_page == g->user_lang_page;
}

// The user languages the user keys show, in index order. Both halves list the same
// ones (lang_user_mask), so a key shows the language it selects: the slave draws a
// listed language from its own copy, which matched the master's at the last CHECK.
static uint8_t user_langs(poly_lang_t out[ULANG_SLOTS]) {
    const uint16_t mask = lang_user_mask();
    uint8_t n = 0;
    for (uint8_t s = 0; s < ULANG_SLOTS; s++) {
        if (mask & (1u << s)) out[n++] = user_lang_number(s);
    }
    return n;
}

#define USER_KEYS_PER_PAGE (LANG_USER_KEYS_SHOWN - 1)   // the last key pages

static uint8_t user_page_count(uint8_t n) {
    return n <= LANG_USER_KEYS_SHOWN ? 1u : (uint8_t)((n + USER_KEYS_PER_PAGE - 1) / USER_KEYS_PER_PAGE);
}

int8_t lang_user_key(uint16_t keycode) {
    for (uint8_t k = 0; k < LANG_USER_KEYS_SHOWN; k++) {
        if (keycode == LUSER(k)) return (int8_t)k;
    }
    return -1;
}

bool lang_user_key_is_more(uint16_t keycode) {
    poly_lang_t langs[ULANG_SLOTS];
    return lang_user_key(keycode) == LANG_USER_KEYS_SHOWN - 1 && user_langs(langs) > LANG_USER_KEYS_SHOWN;
}

void lang_user_page_next(void) {
    poly_lang_t langs[ULANG_SLOTS];
    s_user_page = (uint8_t)((s_user_page + 1u) % user_page_count(user_langs(langs)));
    request_disp_refresh();
}

void lang_init(void) {
    s_region    = 0;
    s_page      = 0;
    s_user_page = 0;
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

uint8_t lang_user_page(void) { return s_user_page; }

void lang_apply_user_page(uint8_t page) {
    if (page != s_user_page) {
        s_user_page = page;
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
    const int8_t user_key = lang_user_key(keycode);
    if (user_key >= 0) {
        // Key n is the n-th slot with a new language (user_langs), else blank and inert.
        // With more of them than keys, keys 0..4 show a page of five and the last key
        // pages (lang_display_text).
        poly_lang_t langs[ULANG_SLOTS];
        const uint8_t n = user_langs(langs);
        uint8_t idx = (uint8_t)user_key;
        if (n > LANG_USER_KEYS_SHOWN) {
            if (user_key == LANG_USER_KEYS_SHOWN - 1) return -1;
            idx = (uint8_t)((s_user_page % user_page_count(n)) * USER_KEYS_PER_PAGE + (uint8_t)user_key);
        }
        if (idx >= n || !user_keys_settled()) return -1;
        // The listed language must still be ready when the key acts (a clear or an
        // upload since the last sync): else the key is inert until the next list.
        const poly_lang_t lang = langs[idx];
        if (!user_lang_filled(lang) || user_lang_base(lang) != LANG_NONE || !user_lang_halves_agree(lang)) return -1;
        return (int16_t)lang;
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
    if (lang_user_key_is_more(keycode)) {
        poly_lang_t langs[ULANG_SLOTS];
        const uint8_t pages = user_page_count(user_langs(langs));
        return kdisp_page_key_legend(ICON_RIGHT[0], (uint8_t)(s_user_page % pages), pages);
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
