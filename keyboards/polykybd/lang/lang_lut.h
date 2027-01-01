// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

//File content partially generated!
//Execute the following command to do so (via cogapp):
//cog -r lang_lut.h
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "named_glyphs.h"
#include "base/lang_num.h"
#include "base/altgr_digit.h"
#include "base/user_lang_output.h"   // UOUT_PRESS_TEXT

// Pack a 4-char language code ("enUS") into one big-endian uint32 — the form
// decode_lang() answers with and the HID change-language command compares
// against. These live HERE because they are the lang-code encoding, not a HID
// concern: they used to sit in hid_com.h, which forced this cog-generated
// module to reach sideways into the HID layer for one macro (the include graph's
// only upward edge out of lang/).
#define LANG_TO_UI32(a,b,c,d) (((uint32_t)(a))<<24 | ((uint32_t)(b))<<16 | ((uint32_t)(c))<<8 | (d))
#define LANG_TO_UI32_ARR(arr) (((uint32_t)(arr[0]))<<24 | ((uint32_t)(arr[1]))<<16 | ((uint32_t)(arr[2]))<<8 | (arr[3]))

enum {ALPHA = 26, NUM = 10, ADDITIONAL = 18};
enum variation_index{VAR_SMALL = 0, VAR_SHIFT, VAR_CAPS, VAR_ALTGR};
enum lang_layer {
    /*[[[cog
    import cog
    import os
    import os, sys
    sys.path.insert(0, os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(cog.inFile)), ".")))
    import lang_table  # the YAML in lang/lut/, read like the old lang_lut.xlsx
    wb = lang_table.load_workbook()
    sheet = wb['key_lut']

    lang_index = 0
    lang_key = sheet["B1"].value
    while lang_key:
        lang_key = lang_key.replace("-", "").upper()
        if lang_index==0:
            cog.outl(f"\tLANG_{lang_key} = 0,")
        else:
            cog.outl(f"\tLANG_{lang_key},")
        lang_index = lang_index + 1
        lang_key = sheet.cell(row = 1, column = 2 + lang_index*4).value
    ]]]*/
    LANG_ENUS = 0,
    LANG_DEDE,
    LANG_FRFR,
    LANG_ESES,
    LANG_PTPT,
    LANG_ITIT,
    LANG_TRTR,
    LANG_KOKR,
    LANG_JAJP,
    LANG_ARSA,
    LANG_ELGR,
    LANG_UKUA,
    LANG_RURU,
    LANG_BEBY,
    LANG_KKKZ,
    LANG_BGBG,
    LANG_PLPL,
    LANG_RORO,
    LANG_ZHCN,
    LANG_NLNL,
    LANG_HEIL,
    LANG_SVSE,
    LANG_FIFI,
    LANG_NNNO,
    LANG_DADK,
    LANG_HUHU,
    LANG_CSCZ,
    LANG_HRHR,
    LANG_SKSK,
    LANG_LTLT,
    LANG_LVLV,
    LANG_ETEE,
    LANG_PTBR,
    LANG_SRRS,
    LANG_MKMK,
    LANG_FAIR,
    LANG_HIIN,
    LANG_MRIN,
    LANG_NENP,
    LANG_MNMN,
    LANG_URPK,
    LANG_ENGB,
    LANG_ESMX,
    LANG_DECH,
    LANG_FRBE,
    LANG_FRCA,
    LANG_THTH,
    LANG_BNIN,
    LANG_TEIN,
    LANG_TAIN,
    LANG_ZHTW,
    LANG_KAGE,
    LANG_HYAM,
    LANG_IDID,
    LANG_AZAZ,
    LANG_ISIS,
    LANG_VIVN,
    LANG_ZHHK,
    LANG_ENAU,
    LANG_ENNZ,
    LANG_MINZ,
    LANG_SMWS,
    LANG_FJFJ,
    LANG_TLPH,
    LANG_HWUS,
    LANG_ENZA,
    LANG_AFZA,
    LANG_AREG,
    LANG_SWKE,
    LANG_AMET,
    LANG_YONG,
    LANG_ENNG,
    LANG_ARMA,
    LANG_ARIQ,
    LANG_KUIQ,
    LANG_MSMY,
    LANG_UZUZ,
    LANG_ENCA,
    LANG_ESAR,
    LANG_ENPG,
    LANG_TYPF,
    LANG_ESCO,
    LANG_ESPE,
    LANG_ESVE,
    LANG_ESCL,
    LANG_ESEC,
    LANG_ESGT,
    LANG_ESDO,
    LANG_ESBO,
    LANG_ESPY,
    LANG_ESCR,
    LANG_ESSV,
    LANG_ESHN,
    LANG_ESPA,
    LANG_ESUY,
    LANG_ESNI,
    LANG_DEAT,
    LANG_NLBE,
    LANG_CAES,
    LANG_ENIE,
    LANG_BSBA,
    LANG_FRCH,
    LANG_SLSI,
    LANG_FOFO,
    LANG_ARAE,
    LANG_ARSY,
    LANG_ARJO,
    LANG_ARLB,
    LANG_ARYE,
    LANG_ARKW,
    LANG_AROM,
    LANG_ARPS,
    LANG_ARQA,
    LANG_ARBH,
    LANG_ARDZ,
    LANG_ARSD,
    LANG_ARTN,
    LANG_ARLY,
    LANG_FRCD,
    LANG_FRCI,
    LANG_FRCM,
    LANG_FRSN,
    LANG_FRMG,
    LANG_ENGH,
    LANG_ENUG,
    LANG_ENZM,
    LANG_SWTZ,
    LANG_PTAO,
    LANG_PTMZ,
    LANG_BNBD,
    LANG_ENIN,
    LANG_ENPK,
    LANG_ENPH,
    LANG_ENSG,
    LANG_ENLK,
    LANG_KYKG,
    LANG_TGTJ,
    LANG_ENGU,
    LANG_ENSB,
    LANG_ENVU,
    LANG_ENFM,
    LANG_FRNC,
    LANG_TOTO,
    LANG_EUES,
    LANG_GLES,
    LANG_RMCH,
    LANG_CYGB,
    LANG_GAIE,
    LANG_MTMT,
    LANG_LBLU,
    LANG_SENO,
    LANG_GNPY,
    LANG_QUPE,
    LANG_AYBO,
    LANG_NVUS,
    LANG_NHMX,
    LANG_PSAF,
    LANG_IUCA,
    LANG_CRCA,
    LANG_CKUS,
    LANG_JAUS,
    LANG_SQAL,
    LANG_BRFR,
    LANG_ROMD,
    LANG_NBNO,
    LANG_TKTM,
    LANG_TTRU,
    LANG_BARU,
    LANG_KUTR,
    LANG_HANG,
    LANG_IGNG,
    LANG_ZUZA,
    LANG_XHZA,
    LANG_SOSO,
    LANG_WOSN,
    LANG_RWRW,
    LANG_JVID,
    LANG_SUID,
    LANG_GUIN,
    LANG_PAIN,
    LANG_ASIN,
    LANG_TIER,
    LANG_TIET,
    LANG_SDPK,
    LANG_UGCN,
    LANG_KSIN,
    LANG_YIIL,
    LANG_KNIN,
    LANG_MLIN,
    LANG_ORIN,
    LANG_SILK,
    LANG_KMKH,
    LANG_LOLA,
    LANG_MYMM,
    LANG_BOCN,
    LANG_DZBT,
    LANG_DVMV,
    LANG_ZGMA,
    LANG_NQGN,
    LANG_KLGL,
    LANG_GDGB,
    LANG_SESE,
    LANG_SEFI,
    LANG_AKGH,
    LANG_EEGH,
    LANG_FFGH,
    LANG_KIKE,
    LANG_TNBW,
    LANG_BMML,
    LANG_KBDZ,
    LANG_OMET,
    LANG_MGMG,
    LANG_NYMW,
    LANG_SNZW,
    LANG_RNBI,
    LANG_STLS,
    LANG_LGUG,
    LANG_LNCD,
    LANG_TPPG,
    LANG_BIVU,
    LANG_CHGU,
    LANG_MHMH,
    LANG_RRCK,
    LANG_CGME,
    LANG_OCFR,
    LANG_DSDE,
    LANG_CBPL,
    LANG_SZPL,
    LANG_ATES,
    LANG_FUIT,
    LANG_SXIT,
    LANG_CTUA,
    LANG_CVRU,
    LANG_OSRU,
    LANG_FYNL,
    LANG_COFR,
    LANG_SCIT,
    LANG_WABE,
    LANG_KWGB,
    LANG_GVIM,
    LANG_PZPL,
    LANG_RLRS,
    LANG_TFTR,
    LANG_BPBG,
    LANG_GPGR,
    LANG_ILCA,
    LANG_UTSY,
    LANG_OPIR,
    LANG_FKSE,
    LANG_GTUA,
    LANG_OGIE,
    LANG_MNCN,
    LANG_JWID,
    LANG_FFGN,
    LANG_UCUZ,
    LANG_SYSY,
    LANG_OLIN,
    LANG_FAAF,
    LANG_YKRU,
    LANG_ACAZ,
    LANG_OZUS,
    LANG_MMIN,
    LANG_MJMY,
    LANG_BCBA,
    LANG_NSZA,
    LANG_LJSE,
    LANG_AJSE,
    LANG_NJFI,
    LANG_TJFI,
    LANG_SAIN,
    LANG_KQIN,
    LANG_BXIN,
    LANG_DGIN,
    LANG_MQIN,
    LANG_KVRU,
    LANG_MARU,
    LANG_XLRU,
    LANG_UMRU,
    LANG_IHRU,
    LANG_ABGE,
    LANG_AZIR,
    LANG_HTHT,
    LANG_CWUS,
    LANG_CIUS,
    LANG_MUUS,
    LANG_APUS,
    LANG_NPUS,
    LANG_LSUS,
    LANG_MCCA,
    LANG_PQCA,
    LANG_JHIN,
    LANG_JKIN,
    LANG_SDIN,
    LANG_MBIN,
    LANG_GZMD,
    LANG_RYRS,
    LANG_ZMLT,
    LANG_EOXW,
    LANG_PJSE,
    LANG_UJSE,
    LANG_DJRU,
    LANG_UZAF,
    LANG_MWMM,
    LANG_RHMM,
    LANG_HNMM,
    LANG_LZCN,
    LANG_TDCN,
    LANG_TUCN,
    LANG_SBIN,
    LANG_HMUS,
    LANG_WNIN,
    LANG_LJNO,
    LANG_BUID,
    LANG_RJID,
    LANG_FBPH,
    LANG_MDIQ,
    LANG_OYSO,
    LANG_MZCN,
    LANG_XBCN,
    LANG_OICN,
    LANG_MEME,
    LANG_NTCA,
    LANG_NKCA,
    LANG_KTCA,
    LANG_SPCA,
    LANG_CDUS,
    LANG_AXUS,
    LANG_OHUS,
    LANG_WXMX,
    LANG_LDIT,
    LANG_OVSE,
    LANG_CTRO,
    LANG_FXTW,
    LANG_XSTW,
    LANG_CXRU,
    LANG_BLBY,
    LANG_PEID,
    LANG_GCIE,
    LANG_CURU,
    LANG_CLBG,
    LANG_CPEG,
    LANG_OTTR,
    LANG_AEIR,
    LANG_OKMN,
    LANG_RVHU,
    LANG_ECIT,
    LANG_GKGE,
    LANG_PGCN,
    LANG_MVIN,
    LANG_VQAL,
    LANG_FRTG,
    LANG_TZDZ,
    LANG_GHGH,
    LANG_VNGH,
    LANG_RFMA,
    LANG_MXCM,
    LANG_AGCM,
    //[[[end]]]
    NUM_LANG };

const uint32_t* translate_keycode_only_shift(poly_lang_t used_lang, uint16_t keycode);

const uint32_t* translate_keycode_only_altgr(poly_lang_t used_lang, uint16_t keycode);

// The AltGr legend for the modifiers held now: the AltGr cell, or while Shift is held what
// Shift+AltGr types on the active OS. NULL when that is nothing. The keycap shows it, and
// the keyboard types it when the computer has no layout (keys_com/user_lang_type.c).
const uint32_t* translate_keycode_altgr_hint(poly_lang_t used_lang, uint16_t keycode, bool shift);

// The Shift+AltGr character of a key without an AltGr hint, when the character is used in
// everyday writing (lang/altgr_use.py, at_rest()), else NULL. The keycap shows it
// without modifiers, with every other line dark: it needs Shift too.
const uint32_t* translate_keycode_rest_hint(poly_lang_t used_lang, uint16_t keycode);

// The digits that the keyboard types with AltGr in this language on the active OS.
altgr_digits_t lang_altgr_digits(poly_lang_t lang);

const uint32_t* translate_keycode(poly_lang_t used_lang, uint16_t keycode, bool shift, bool caps_lock);

// The characters a glyph stands for: DEVA_DC_093E -> U+093E, DEVA_CJ_0915_094D_0937 -> क्ष,
// the ligature U+FEFB -> لا. Returns how many there are, 0 for none.
uint8_t lang_mark_text(uint32_t glyph, uint32_t out[UOUT_PRESS_TEXT]);

// The language is written from right to left: its keycaps show brackets mirrored
// (base/bidi_mirror.h). A user language is when most of its letter keys have a letter of
// such a script.
bool lang_is_rtl(poly_lang_t lang);

typedef enum { LANG_DEAD_BASE, LANG_DEAD_SHIFT, LANG_DEAD_ALTGR, LANG_DEAD_SHIFT_ALTGR } lang_dead_t;

// The legend of a key at this level is a dead key on the active OS (lang/dead_levels.yaml).
// LANG_DEAD_BASE has only the keys whose legend is no DK_* glyph (the Ethiopic vowels).
// `key` is the row: KC_A..KC_SLASH from 0, then KC_NONUS_BACKSLASH. False for a user language.
bool lang_dead_level(poly_lang_t lang, uint8_t key, lang_dead_t level);

enum settings_keys {
    /*[[[cog
    #skip all letters
    key_index = 2
    key_name = sheet["A2"].value
    glyph_code = sheet["D2"].value
    while not key_name.startswith("{"):
        key_index = key_index + 1
        key_name = sheet.cell(row = key_index, column = 1).value

    #collect all settings keys
    all_keys = []
    last_key = key_name
    while key_name:
        all_keys.append("SETTING_" + key_name.strip('{}').replace('.','_').upper())
        key_index = key_index + 1
        last_key = key_name
        key_name = sheet.cell(row = key_index, column = 1).value
    cog.outl(',\n'.join(str_key + ( " = 0" if str_key==all_keys[0] else "") for str_key in all_keys) + ',')
    cog.outl("SETTINGS_NUM")
    ]]]*/
    SETTING_LETTER_HOFFSET = 0,
    SETTING_LETTER_VOFFSET,
    SETTING_NUM_HOFFSET,
    SETTING_NUM_VOFFSET,
    SETTING_SYM_HOFFSET,
    SETTING_SYM_VOFFSET,
    SETTING_LETTER_ALTGRHALF,
    SETTING_NUM_ALTGRHALF,
    SETTING_SYM_ALTGRHALF,
    SETTING_LETTER_HELDHOFFSET,
    SETTING_LETTER_HELDVOFFSET,
    SETTING_NUM_HELDHOFFSET,
    SETTING_NUM_HELDVOFFSET,
    SETTING_SYM_HELDHOFFSET,
    SETTING_SYM_HELDVOFFSET,
    SETTINGS_NUM
    //[[[end]]]
};

enum settings_constants {
    HIDE_KEY = -128
};

int8_t get_setting(uint8_t setting, poly_lang_t lang, uint8_t variation);

uint32_t decode_lang(poly_lang_t index);

uint8_t translate_a_to_z(uint8_t keycode);

