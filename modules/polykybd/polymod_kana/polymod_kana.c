// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Hiragana from romaji. API and rules: polymod_kana.h, README.md.

#include "polymod_kana.h"

#define KANA_N 0x3093u         // ん
#define KANA_SMALL_TSU 0x3063u // っ

// The Japanese signs, and the ASCII sign that types each.
static const struct {
    uint16_t cp;
    char     sign;
} signs[] = {
    {0x30FC, '-'}, // ー, only inside a text
    {0x3001, ','}, // 、
    {0x3002, '.'}, // 。
    {0x300C, '['}, // 「
    {0x300D, ']'}, // 」
    {0x30FB, '/'}, // ・
    {0x301C, '~'}, // 〜
    {0xFF01, '!'}, // ！
    {0xFF1F, '?'}, // ？
};
#define SIGNS (sizeof(signs) / sizeof(signs[0]))

// The letters before the vowel, then two characters for each of a i u e o. A space is no
// character: for the second one the kana is alone, for the first one there is no kana.
#define ONSET_MAX 3
// clang-format off
static const struct {
    char     onset[ONSET_MAX + 1];
    uint16_t kana[11];
} rows[] = {
    {"", u"あ い う え お "},    {"k", u"か き く け こ "},   {"s", u"さ し す せ そ "},   {"t", u"た ち つ て と "},
    {"n", u"な に ぬ ね の "},   {"h", u"は ひ ふ へ ほ "},   {"m", u"ま み む め も "},   {"y", u"や い ゆ いぇよ "},
    {"r", u"ら り る れ ろ "},   {"w", u"わ うぃう うぇを "}, {"g", u"が ぎ ぐ げ ご "},   {"z", u"ざ じ ず ぜ ぞ "},
    {"d", u"だ ぢ づ で ど "},   {"b", u"ば び ぶ べ ぼ "},   {"p", u"ぱ ぴ ぷ ぺ ぽ "},   {"c", u"か し く せ こ "},
    {"f", u"ふぁふぃふ ふぇふぉ"}, {"j", u"じゃじ じゅじぇじょ"}, {"q", u"くぁくぃく くぇくぉ"}, {"v", u"ゔぁゔぃゔ ゔぇゔぉ"},
    {"x", u"ぁ ぃ ぅ ぇ ぉ "},   {"l", u"ぁ ぃ ぅ ぇ ぉ "},
    {"ky", u"きゃきぃきゅきぇきょ"}, {"gy", u"ぎゃぎぃぎゅぎぇぎょ"}, {"sy", u"しゃしぃしゅしぇしょ"}, {"zy", u"じゃじぃじゅじぇじょ"},
    {"jy", u"じゃじぃじゅじぇじょ"}, {"ty", u"ちゃちぃちゅちぇちょ"}, {"cy", u"ちゃちぃちゅちぇちょ"}, {"dy", u"ぢゃぢぃぢゅぢぇぢょ"},
    {"ny", u"にゃにぃにゅにぇにょ"}, {"hy", u"ひゃひぃひゅひぇひょ"}, {"by", u"びゃびぃびゅびぇびょ"}, {"py", u"ぴゃぴぃぴゅぴぇぴょ"},
    {"my", u"みゃみぃみゅみぇみょ"}, {"ry", u"りゃりぃりゅりぇりょ"}, {"fy", u"ふゃふぃふゅふぇふょ"}, {"vy", u"ゔゃゔぃゔゅゔぇゔょ"},
    {"sh", u"しゃし しゅしぇしょ"}, {"ch", u"ちゃち ちゅちぇちょ"}, {"ts", u"つぁつぃつ つぇつぉ"}, {"th", u"てゃてぃてゅてぇてょ"},
    {"dh", u"でゃでぃでゅでぇでょ"}, {"tw", u"とぁとぃとぅとぇとぉ"}, {"dw", u"どぁどぃどぅどぇどぉ"}, {"kw", u"くぁくぃくぅくぇくぉ"},
    {"gw", u"ぐぁぐぃぐぅぐぇぐぉ"}, {"wh", u"うぁうぃう うぇうぉ"}, {"wy", u"  ゐ   ゑ   "},
    {"xy", u"ゃ ぃ ゅ ぇ ょ "},  {"ly", u"ゃ ぃ ゅ ぇ ょ "},  {"xt", u"    っ     "},    {"lt", u"    っ     "},
    {"xts", u"    っ     "},     {"lts", u"    っ     "},     {"xw", u"ゎ ゐ   ゑ   "},   {"lw", u"ゎ ゐ   ゑ   "},
    {"xk", u"ヵ     ヶ   "},     {"lk", u"ヵ     ヶ   "},
};
// clang-format on
#define ROWS (sizeof(rows) / sizeof(rows[0]))

static bool is_letter(uint32_t c) {
    return c >= 'a' && c <= 'z';
}

// 0..4 for a i u e o, 5 for another character.
static uint8_t vowel_of(uint32_t c) {
    static const char vowels[] = "aiueo";
    uint8_t           v        = 0;
    while (v < 5u && (uint32_t)(uint8_t)vowels[v] != c)
        v++;
    return v;
}

// The Japanese sign for an ASCII one, or the same character.
static uint32_t japanese_sign(uint32_t cp) {
    for (uint8_t i = 0; i < SIGNS; i++) {
        if ((uint32_t)(uint8_t)signs[i].sign == cp) return signs[i].cp;
    }
    return cp;
}

static uint8_t onset_length(const char *onset) {
    uint8_t n = 0;
    while (onset[n])
        n++;
    return n;
}

// The kana of the letters at the end of the text and this vowel; the longest onset is the
// one that is meant: s h i is し, not sひ.
static void type_vowel(kana_t *k, uint8_t vowel) {
    uint8_t best = 0, best_length = 0; // rows[0]: the vowel alone
    for (uint8_t r = 1; r < ROWS; r++) {
        const uint8_t length = onset_length(rows[r].onset);
        if (length <= best_length || length > k->n - k->sends || rows[r].kana[2 * vowel] == ' ') continue;
        uint8_t i = 0;
        while (i < length && k->text[k->n - length + i] == (uint16_t)(uint8_t)rows[r].onset[i])
            i++;
        if (i == length) {
            best        = r;
            best_length = length;
        }
    }
    const uint16_t *kana = &rows[best].kana[2 * vowel];
    k->n                 = (uint8_t)(k->n - best_length);
    k->text[k->n++]      = kana[0];
    if (kana[1] != ' ') k->text[k->n++] = kana[1];
}

// One character joins the text. There is room for it.
static void add(kana_t *k, uint32_t cp) {
    const uint8_t vowel = vowel_of(cp);
    if (vowel < 5u) {
        type_vowel(k, vowel);
        return;
    }
    uint16_t *last = kana_waiting(k) ? &k->text[k->n - 1u] : (uint16_t *)0;
    if (last && *last == 'n') {
        if (cp == 'n' || cp == '\'') { // nn, n'
            *last = KANA_N;
            return;
        }
        if (cp != 'y') *last = KANA_N; // かnj is かんj
    } else if (last && cp == 'n' && *last == 'x') {
        *last = KANA_N;
        return;
    } else if (last && is_letter(cp) && ((*last == cp && cp != 'w') || (*last == 't' && cp == 'c'))) {
        *last = KANA_SMALL_TSU; // kk, tch; www stays as it is
    }
    k->text[k->n++] = (uint16_t)(is_letter(cp) ? cp : japanese_sign(cp));
}

bool kana_waiting(const kana_t *k) {
    return k->n > k->sends;
}

void kana_end(kana_t *k) {
    if (kana_waiting(k) && k->text[k->n - 1u] == 'n') k->text[k->n - 1u] = KANA_N;
    k->sends = k->n;
}

void kana_drop(kana_t *k) {
    k->n = k->sends;
}

bool kana_put(kana_t *k, uint32_t cp) {
    if (kana_waiting(k) || k->n >= KANA_MAX) return false;
    k->text[k->n++] = (uint16_t)cp;
    k->sends        = k->n;
    return true;
}

bool kana_join(kana_t *k, uint32_t cp) {
    if (k->n >= KANA_MAX) return false;
    k->text[k->n++] = (uint16_t)cp;
    return true;
}

void kana_wait_again(kana_t *k) {
    k->sends = 0;
}

void kana_skip(kana_t *k, uint8_t count) {
    if (count > k->n) count = k->n;
    k->n     = (uint8_t)(k->n - count);
    k->sends = k->sends > count ? (uint8_t)(k->sends - count) : 0u;
    for (uint8_t i = 0; i < k->n; i++)
        k->text[i] = k->text[i + count];
}

uint32_t kana_char_at(const kana_t *k, uint8_t index) {
    return index < k->n ? k->text[index] : 0u;
}

uint32_t kana_next(kana_t *k) {
    if (k->sends == 0u) return 0;
    const uint32_t cp = k->text[0];
    kana_skip(k, 1);
    return cp;
}

kana_press_t kana_press(kana_t *k, kana_key_t key, uint32_t cp) {
    kana_press_t p       = {0, true};
    const bool   waiting = kana_waiting(k);
    if (key == KANA_KEY_CHAR && cp > ' ' && cp <= '~') {
        // What starts a text is a letter. A sign that Japanese writes with another character is
        // typed at once; a digit, a capital and a minus are typed as the key has them.
        const bool sign = !is_letter(cp) && cp != '-' && japanese_sign(cp) != cp;
        if (waiting || sign || is_letter(cp)) {
            add(k, cp);
            if (!waiting && sign) k->sends = k->n;
            if (k->n > KANA_MAX) {
                if (k->sends == 0u) k->sends = 1;
                p.text = kana_next(k);
            }
            return p;
        }
    } else if (waiting && key == KANA_KEY_BACKSPACE) {
        k->n--;
        return p;
    } else if (waiting && key == KANA_KEY_DROP) {
        kana_drop(k);
        return p;
    } else if (waiting && key == KANA_KEY_END) {
        kana_end(k);
        return p;
    }
    kana_end(k);
    p.done = false;
    return p;
}

uint8_t kana_tail(const kana_t *k, uint32_t *out, uint8_t max, uint8_t *open) {
    const uint8_t waits = (uint8_t)(k->n - k->sends);
    const uint8_t count = waits < max ? waits : max;
    *open               = 0;
    for (uint8_t i = 0; i < count; i++) {
        out[i] = k->text[k->n - count + i];
        *open  = is_letter(out[i]) ? (uint8_t)(*open + 1u) : 0u;
    }
    return count;
}
