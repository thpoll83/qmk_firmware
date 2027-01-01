// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Romaji to hiragana, from the keys to what the computer gets.

#include "gtest/gtest.h"

extern "C" {
#include "polymod_kana.h"
}

#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

std::string utf8(const std::u32string &s) {
    std::string out;
    for (char32_t c : s) {
        if (c < 0x80) {
            out += (char)c;
        } else {
            out += (char)(0xE0 | c >> 12); // no character here is between U+0080 and U+07FF
            out += (char)(0x80 | (c >> 6 & 0x3F));
            out += (char)(0x80 | (c & 0x3F));
        }
    }
    return out;
}

// A text field and a keyboard. '<' is Backspace, '\n' Enter, ' ' Space, '\033' Esc, '>' an
// arrow key. A key that the module does not use acts in the text field: '<' deletes, the
// others add their character.
class Typist {
   public:
    kana_t         k = {};
    std::u32string field;

    void send_all() {
        while (uint32_t c = kana_next(&k))
            field += (char32_t)c;
    }
    Typist &type(const std::string &keys, bool send = true) {
        for (char c : keys) {
            const kana_key_t   key = c == '<' ? KANA_KEY_BACKSPACE : c == '\n' || c == ' ' ? KANA_KEY_END : c == '\033' ? KANA_KEY_DROP : c == '>' ? KANA_KEY_OTHER : KANA_KEY_CHAR;
            const kana_press_t p   = kana_press(&k, key, key == KANA_KEY_CHAR ? (uint32_t)c : 0u);
            if (p.text) field += (char32_t)p.text;
            if (send || !p.done) send_all();
            if (p.done) continue;
            if (c == '<') {
                if (!field.empty()) field.pop_back();
            } else {
                field += (char32_t)c;
            }
        }
        return *this;
    }
    std::string waits() const {
        uint32_t      out[KANA_MAX];
        uint8_t       open;
        const uint8_t n = kana_tail(&k, out, KANA_MAX, &open);
        return utf8(std::u32string(out, out + n));
    }
    std::string sent() {
        const std::string s = utf8(field);
        field.clear();
        return s;
    }
};

std::string typed(const std::string &keys) {
    Typist t;
    return t.type(keys + "\n").sent();
}

TEST(Kana, TheTextWaitsUntilEnter) {
    Typist t;
    EXPECT_EQ(t.type("k").waits(), "k");
    EXPECT_EQ(t.type("a").waits(), "か");
    EXPECT_EQ(t.type("nj").waits(), "かんj");
    EXPECT_EQ(t.type("i").waits(), "かんじ");
    EXPECT_EQ(t.sent(), "");
    EXPECT_EQ(t.type("\n").sent(), "かんじ");
    EXPECT_FALSE(kana_waiting(&t.k));
    EXPECT_EQ(t.type("\n").sent(), "\n") << "nothing waits: Enter goes to the computer";
}

TEST(Kana, DropForgetsOnlyWhatHasNotEnded) {
    Typist t;
    t.type("ka\nky", false);
    kana_drop(&t.k);
    EXPECT_FALSE(kana_waiting(&t.k));
    EXPECT_EQ(kana_next(&t.k), U'か');
    EXPECT_EQ(kana_next(&t.k), 0u);
}

TEST(Kana, TheFiftySounds) {
    const std::vector<std::pair<std::string, std::string>> lines = {
        // clang-format off
        {"aiueo", "あいうえお"},     {"kakikukeko", "かきくけこ"}, {"sasisuseso", "さしすせそ"}, {"tatituteto", "たちつてと"}, {"naninuneno", "なにぬねの"},
        {"hahihuheho", "はひふへほ"}, {"mamimumemo", "まみむめも"}, {"yayuyo", "やゆよ"},         {"rarirurero", "らりるれろ"}, {"wawonn", "わをん"},
        {"gagigugego", "がぎぐげご"}, {"zazizuzezo", "ざじずぜぞ"}, {"dadidudedo", "だぢづでど"}, {"babibubebo", "ばびぶべぼ"}, {"papipupepo", "ぱぴぷぺぽ"},
        // clang-format on
    };
    for (const auto &line : lines)
        EXPECT_EQ(typed(line.first), line.second);
}

TEST(Kana, BothSpellingsOfASound) {
    EXPECT_EQ(typed("shichitsufuji"), "しちつふじ");
    EXPECT_EQ(typed("shashushosyasyusyo"), "しゃしゅしょしゃしゅしょ");
    EXPECT_EQ(typed("chachuchotyatyutyo"), "ちゃちゅちょちゃちゅちょ");
    EXPECT_EQ(typed("jajujojyajyujyozyazyuzyo"), "じゃじゅじょじゃじゅじょじゃじゅじょ");
}

TEST(Kana, SmallKanaAndForeignSounds) {
    EXPECT_EQ(typed("xaxixuxexoxyaxyuxyoxtu"), "ぁぃぅぇぉゃゅょっ");
    EXPECT_EQ(typed("laliluleloltu"), "ぁぃぅぇぉっ");
    EXPECT_EQ(typed("fafifufefo"), "ふぁふぃふふぇふぉ");
    EXPECT_EQ(typed("thidhitwudwu"), "てぃでぃとぅどぅ");
    EXPECT_EQ(typed("vavivuvevo"), "ゔぁゔぃゔゔぇゔぉ");
    EXPECT_EQ(typed("wiweyewyiwyexwixwe"), "うぃうぇいぇゐゑゐゑ");
    EXPECT_EQ(typed("xkaxke"), "ヵヶ");
}

TEST(Kana, Words) {
    EXPECT_EQ(typed("kitte"), "きって");
    EXPECT_EQ(typed("zasshi"), "ざっし");
    EXPECT_EQ(typed("matcha"), "まっちゃ");
    EXPECT_EQ(typed("kyoukahasamuidesu."), "きょうかはさむいです。");
    EXPECT_EQ(typed("toukyoutosinnjuku"), "とうきょうとしんじゅく");
    EXPECT_EQ(typed("ra-menn"), "らーめん");
    EXPECT_EQ(typed("kennkyuujo"), "けんきゅうじょ");
}

TEST(Kana, WhenNBecomesASoundOfItsOwn) {
    EXPECT_EQ(typed("sanpo"), "さんぽ") << "before a consonant";
    EXPECT_EQ(typed("hon"), "ほん") << "at the end";
    EXPECT_EQ(typed("hon "), "ほん\n") << "Space ends the text, and Enter then goes to the computer";
    EXPECT_EQ(typed("honn"), "ほん");
    EXPECT_EQ(typed("honnwo"), "ほんを");
    EXPECT_EQ(typed("kinyuu"), "きにゅう");
    EXPECT_EQ(typed("kin'yuu"), "きんゆう");
    EXPECT_EQ(typed("kinnyuu"), "きんゆう");
    EXPECT_EQ(typed("konnnichiha"), "こんにちは");
    EXPECT_EQ(typed("konnichiha"), "こんいちは") << "as every Japanese input method";
    EXPECT_EQ(typed("axn"), "あん");
    EXPECT_EQ(typed("dan1"), "だん1");
}

TEST(Kana, LettersThatMakeNoKanaStay) {
    EXPECT_EQ(typed("wwww"), "wwww");
    EXPECT_EQ(typed("aBCka"), "あBCか");
    EXPECT_EQ(typed("kta"), "kた");
    EXPECT_EQ(typed("yi"), "い");
    EXPECT_EQ(typed("wya"), "wや");
}

TEST(Kana, SignsAndDigits) {
    EXPECT_EQ(typed("a-,.[]/~!?"), "あー、。「」・〜！？");
    EXPECT_EQ(typed("dai1kai"), "だい1かい");
    Typist t;
    EXPECT_EQ(t.type(".").sent(), "。") << "nothing waits: typed at once";
    EXPECT_EQ(t.type("[").sent(), "「");
    EXPECT_EQ(t.type("-1A").sent(), "-1A") << "the key itself";
    EXPECT_FALSE(kana_waiting(&t.k));
}

TEST(Kana, BackspaceTakesBackOneCharacter) {
    Typist t;
    EXPECT_EQ(t.type("kya<").waits(), "き");
    EXPECT_EQ(t.type("<sh<").waits(), "s");
    EXPECT_EQ(t.type("i").waits(), "し");
    EXPECT_EQ(t.type("n<ka").waits(), "しか");
    EXPECT_EQ(t.type("<<").waits(), "");
    EXPECT_EQ(t.sent(), "");
    EXPECT_EQ(t.type("ka\n<").sent(), "") << "nothing waits: it deletes in the text field";
}

TEST(Kana, EscForgetsTheText) {
    Typist t;
    EXPECT_EQ(t.type("kanji\033").sent(), "");
    EXPECT_FALSE(kana_waiting(&t.k));
    EXPECT_EQ(t.type("\033").sent(), "\033");
}

TEST(Kana, AnotherKeyComesAfterTheText) {
    EXPECT_EQ(typed("hon>"), "ほん>\n");
}

TEST(Kana, TypingGoesOnWhileTheTextIsSent) {
    Typist t;
    t.type("kanji\nhon", false);
    EXPECT_EQ(t.waits(), "ほn");
    EXPECT_EQ(kana_next(&t.k), U'か');
    t.type("n<", false);
    EXPECT_EQ(t.waits(), "ほ") << "Backspace is for the text that waits";
    t.type("\033", false);
    EXPECT_EQ(t.waits(), "") << "and so is Esc";
    t.type("na\n", false);
    t.send_all();
    EXPECT_EQ(t.sent(), "んじな");
    t.type("ka\n.", false);
    t.send_all();
    EXPECT_EQ(t.sent(), "か。");
    t.type("ka\n1", false);
    EXPECT_EQ(t.sent(), "か1") << "the module does not use the 1: all of the text goes first";
}

TEST(Kana, ALettersOfTheSentTextIsNotPartOfTheNextOne) {
    Typist t;
    t.type("k\na", false);
    EXPECT_EQ(t.waits(), "あ");
    t.type("\nk\nk", false);
    EXPECT_EQ(t.waits(), "k");
}

TEST(Kana, ALongTextLosesNothing) {
    Typist      t;
    std::string all;
    for (int i = 0; i < KANA_MAX; i++)
        all += "か", t.type("ka", false);
    EXPECT_EQ(t.sent(), "") << "the most that waits";
    EXPECT_EQ(t.waits(), all);
    t.type("n", false);
    EXPECT_EQ(t.sent(), "か") << "the first one makes room";
    t.type("nya\n", false);
    t.send_all();
    EXPECT_EQ(t.sent(), all.substr(3) + "んや");
}

TEST(Kana, TheDisplayGetsTheEnd) {
    Typist   t;
    uint32_t out[4];
    uint8_t  open;
    t.type("nihonngosh");
    ASSERT_EQ(kana_tail(&t.k, out, 4, &open), 4);
    EXPECT_EQ(utf8(std::u32string(out, out + 4)), "んごsh");
    EXPECT_EQ(open, 2);
    ASSERT_EQ(kana_tail(&t.k, out, 1, &open), 1);
    EXPECT_EQ(open, 1);
    t.type("i");
    ASSERT_EQ(kana_tail(&t.k, out, 4, &open), 4);
    EXPECT_EQ(open, 0);
}

TEST(Kana, PutSkipAndRead) {
    Typist t;
    t.type("ka");
    EXPECT_FALSE(kana_put(&t.k, ' ')) << "text waits";
    kana_end(&t.k);
    EXPECT_TRUE(kana_put(&t.k, ' '));
    EXPECT_TRUE(kana_put(&t.k, 0x3002));
    EXPECT_FALSE(kana_waiting(&t.k)) << "they have ended too";
    EXPECT_EQ(kana_char_at(&t.k, 0), 0x304Bu);
    EXPECT_EQ(kana_char_at(&t.k, 2), 0x3002u);
    EXPECT_EQ(kana_char_at(&t.k, 3), 0u);
    kana_skip(&t.k, 1);
    EXPECT_EQ(kana_next(&t.k), (uint32_t)' ');
    kana_skip(&t.k, 9);
    EXPECT_EQ(t.k.n, 0);
    EXPECT_EQ(t.k.sends, 0);
    while (kana_put(&t.k, 'A')) {
    }
    EXPECT_EQ(t.k.n, KANA_MAX);
}

// For input methods that keep their letters here as they are.
TEST(Kana, JoinAndWaitAgain) {
    Typist t;
    for (char c : std::string("nihao"))
        EXPECT_TRUE(kana_join(&t.k, (uint32_t)c));
    EXPECT_TRUE(kana_waiting(&t.k));
    EXPECT_EQ(t.k.n, 5) << "no kana";
    kana_end(&t.k);
    kana_skip(&t.k, 2);
    EXPECT_FALSE(kana_waiting(&t.k));
    kana_wait_again(&t.k);
    EXPECT_TRUE(kana_waiting(&t.k));
    EXPECT_EQ(kana_next(&t.k), 0u);
    EXPECT_EQ(kana_char_at(&t.k, 0), (uint32_t)'h');
    while (kana_join(&t.k, 0x3105)) {
    }
    EXPECT_EQ(t.k.n, KANA_MAX);
    EXPECT_EQ(kana_char_at(&t.k, KANA_MAX - 1), 0x3105u);
}

// Any keys: the field and what waits only have characters that a key can make, the text stays
// within its size, and sending late gives the same as sending at once.
TEST(Kana, RandomKeys) {
    std::mt19937      rng(1);
    const std::string keys = "aiueoaiueoaiueokkstnnnhmyrwgzdbpcfjqvxl<\n -.1A'\033>";
    for (int round = 0; round < 300; round++) {
        Typist now, late;
        for (int i = 0; i < 400; i++) {
            // Backspace in the text field needs the same field: only while text waits.
            char c = keys[rng() % keys.size()];
            if (c == '<' && !kana_waiting(&now.k)) c = 'a';
            now.type(std::string(1, c));
            late.type(std::string(1, c), rng() % 4 == 0);
            ASSERT_LE(late.k.n, KANA_MAX);
            ASSERT_LE(late.k.sends, late.k.n);
        }
        now.type("\n>");
        late.type("\n>");
        ASSERT_EQ(now.sent(), late.sent()) << round;
    }
}

} // namespace
