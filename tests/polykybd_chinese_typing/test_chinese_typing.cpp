// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later

#include <map>
#include <string>

#include "computer_log.hpp"
#include "keycode.h"
#include "test_common.hpp"
#include "test_keymap_key.hpp"

extern "C" {
#include "korean_mock.h"
#include "lang/lang_lut.h"
#include "base/user_lang_output.h"
#include "keys_com/ime_convert.h"
#include "keys_com/user_lang_type.h"

void advance_time(uint32_t ms);

enum { MOCK_IME = SAFE_RANGE };

static int  picked_digit = -1;
static bool host_runs; // it reads in each pass, as the real one does every 20 ms

bool process_record_user(uint16_t keycode, keyrecord_t* record) {
    // The digit is no end of the text when it picks: ime_candidate_key() says so.
    const bool picks = keycode >= KC_1 && keycode <= KC_0 && user_lang_type_digits_pick() && !get_mods();
    if (!picks) user_lang_type_early(keycode, record, false);
    if (keycode == MOCK_IME) {
        if (record->event.pressed && !user_lang_type_ime_key()) tap_code(KC_CAPS_LOCK);
        return false;
    }
    if (picks && record->event.pressed) { // ime_candidates_record()
        picked_digit = keycode - KC_1;
        ime_convert_ask(IME_ASK_PICK, (uint8_t)picked_digit);
        return false;
    }
    return !user_lang_type_record(keycode, record);
}

void housekeeping_task_user(void) {
    if (host_runs) ime_convert_host_read(IME_SCRIPT_KANA | IME_SCRIPTS_CHINESE);
    user_lang_type_task();
}
}

using testing::_;
using testing::AnyNumber;
using testing::Invoke;

class ChineseTyping : public TestFixture {
   protected:
    void SetUp() override {
        EXPECT_CALL(driver, send_keyboard_mock(_)).Times(AnyNumber()).WillRepeatedly(Invoke([this](report_keyboard_t& r) { log.report(r); }));
        set_unicode_input_mode(UNICODE_MODE_LINUX);
        autoshift_disable();
        mock_state      = {};
        mock_state.lang = LANG_ZHCN;
        user_lang_set_typing(UOUT_TYPE_LEGENDS);
        picked_digit = -1;
        host_runs    = true;

        uint8_t n   = 0;
        auto    key = [&](uint16_t kc) {
            keys_.emplace(kc, KeymapKey(0, n % 10, n / 10, kc));
            add_key(keys_.at(kc));
            n++;
        };
        for (uint16_t kc = KC_A; kc <= KC_0; kc++)
            key(kc);
        // The matrix of the test has 40 keys.
        for (uint16_t kc : {(uint16_t)KC_SPACE, (uint16_t)KC_BACKSPACE, (uint16_t)KC_LEFT_SHIFT, (uint16_t)MOCK_IME})
            key(kc);
        run_one_scan_loop();
    }
    void TearDown() override {
        if (user_lang_type_latin()) user_lang_type_ime_key();
        host_runs = false;
        ime_convert_host_read(0);
        mock_state.lang = LANG_ENUS;
        run_one_scan_loop();
        user_lang_set_typing(UOUT_TYPE_KEYS);
        EXPECT_TRUE(log.nothing_held());
        testing::Mock::VerifyAndClearExpectations(&driver);
    }
    // A key that is not in the matrix above takes the place of Z.
    void tap_other(uint16_t kc) {
        KeymapKey& z = keys_.at(KC_Z);
        set_keymap({});
        for (auto& k : keys_)
            if (k.first != KC_Z) add_key(k.second);
        KeymapKey other(0, z.position.col, z.position.row, kc);
        add_key(other);
        other.press();
        run_one_scan_loop();
        other.release();
        run_one_scan_loop();
        set_keymap({});
        for (auto& k : keys_)
            add_key(k.second);
    }
    void tap(uint16_t kc) {
        keys_.at(kc).press();
        run_one_scan_loop();
        keys_.at(kc).release();
        run_one_scan_loop();
    }
    // Each character is the key of a US keyboard. Upper case: with Shift, but K is the keypad's 1.
    void type(const std::string& s) {
        for (char c : s) {
            if (c == 'K') {
                tap_other(KC_KP_1);
            } else if (c == ':') {
                keys_.at(KC_LEFT_SHIFT).press();
                run_one_scan_loop();
                tap_other(KC_SEMICOLON);
                keys_.at(KC_LEFT_SHIFT).release();
                run_one_scan_loop();
            } else if (c >= 'A' && c <= 'Z') {
                keys_.at(KC_LEFT_SHIFT).press();
                run_one_scan_loop();
                tap(KC_A + (c - 'A'));
                keys_.at(KC_LEFT_SHIFT).release();
                run_one_scan_loop();
            } else if (c >= 'a' && c <= 'z') {
                tap(KC_A + (c - 'a'));
            } else if (c >= '1' && c <= '9') {
                tap(KC_1 + (c - '1'));
            } else if (c == '0') {
                tap(KC_0);
            } else if (c == ' ') {
                tap(KC_SPACE);
            } else if (c == '<') {
                tap(KC_BACKSPACE);
            } else {
                tap_other(c == '\n' ? KC_ENTER : c == '\033' ? KC_ESCAPE : c == '\'' ? KC_QUOTE : c == ',' ? KC_COMMA : c == '.' ? KC_DOT : c == ';' ? KC_SEMICOLON : KC_LEFT);
            }
        }
    }
    std::string all_sent() {
        for (int i = 0; i < KANA_MAX * 15; i++)
            run_one_scan_loop();
        std::string s = log.text;
        log.text.clear();
        return s;
    }
    std::u16string host_text() {
        uint16_t text[KANA_MAX];
        uint8_t  n;
        EXPECT_EQ(user_lang_type_text(0, text, KANA_MAX, &n), n);
        return std::u16string(text, text + n);
    }
    bool answer(uint8_t used, const std::u16string& text) {
        return ime_convert_answer(ime_convert_request().id, used, (uint8_t)text.size(), 0, (const uint8_t*)text.data(), (uint8_t)text.size());
    }
    uint8_t open() {
        uint32_t text[KANA_MAX];
        uint8_t  n, open;
        EXPECT_TRUE(user_lang_type_kana(text, KANA_MAX, &n, &open));
        return open;
    }

    TestDriver  driver;
    ComputerLog log;

   private:
    std::map<uint16_t, KeymapKey> keys_;
};

TEST_F(ChineseTyping, PinyinWithSpace) {
    type("nihao");
    EXPECT_EQ(all_sent(), "");
    EXPECT_EQ(host_text(), u"nihao");
    EXPECT_EQ(open(), 5);
    type(" ");
    EXPECT_EQ(ime_convert_request().kind, IME_ASK_SPACE);
    EXPECT_TRUE(answer(5, u"你好"));
    EXPECT_EQ(all_sent(), "你好");
    EXPECT_EQ(host_text(), u"");
    type(" ");
    EXPECT_EQ(all_sent(), " ") << "nothing waits";
}

TEST_F(ChineseTyping, ADigitPicksAndTheRestWaits) {
    type("nihao2");
    EXPECT_EQ(picked_digit, 1);
    EXPECT_TRUE(answer(2, u"尼"));
    EXPECT_EQ(all_sent(), "尼");
    EXPECT_EQ(host_text(), u"hao");
    type("1");
    EXPECT_TRUE(answer(3, u"好"));
    EXPECT_EQ(all_sent(), "好");
    type("1");
    EXPECT_EQ(all_sent(), "1") << "nothing waits: a digit";
}

TEST_F(ChineseTyping, APickThatTheHostDoesNotHaveChangesNothing) {
    type("ni9");
    EXPECT_TRUE(answer(0, u""));
    EXPECT_EQ(all_sent(), "");
    EXPECT_EQ(host_text(), u"ni");
}

TEST_F(ChineseTyping, WhatSpaceDoesNotCoverWaitsAgain) {
    type("nihao ");
    EXPECT_TRUE(answer(2, u"你"));
    EXPECT_EQ(all_sent(), "你");
    EXPECT_EQ(host_text(), u"hao");
    type(" ");
    type("ma");
    EXPECT_EQ(host_text(), u"hao") << "what Space ended";
    EXPECT_TRUE(answer(2, u"哈"));
    EXPECT_EQ(all_sent(), "哈");
    EXPECT_EQ(host_text(), u"oma");
}

TEST_F(ChineseTyping, EnterTypesTheLettersAndEscDropsThem) {
    type("nihao\n");
    EXPECT_EQ(all_sent(), "nihao");
    type("nihap<o\n");
    EXPECT_EQ(all_sent(), "nihao");
    type("nihao\033");
    EXPECT_EQ(all_sent(), "");
    EXPECT_EQ(host_text(), u"");
    type("\n");
    EXPECT_EQ(all_sent(), "<Enter>");
}

TEST_F(ChineseTyping, ASignConvertsAndFollows) {
    type("nihao,");
    EXPECT_EQ(ime_convert_request().kind, IME_ASK_SPACE);
    EXPECT_EQ(host_text(), u"nihao");
    EXPECT_EQ(all_sent(), "");
    type(",A");
    EXPECT_TRUE(answer(5, u"你好"));
    EXPECT_EQ(all_sent(), "<Shift>你好，，A");
    type(",1");
    EXPECT_EQ(all_sent(), "，1") << "also when nothing waits";
}

TEST_F(ChineseTyping, TheKeyboardTypesChineseSigns) {
    const std::map<uint32_t, uint32_t> signs = {{',', 0xFF0C}, {'.', 0x3002}, {'?', 0xFF1F}, {'!', 0xFF01}, {':', 0xFF1A}, {';', 0xFF1B}, {'(', 0xFF08}, {')', 0xFF09}, {'\\', 0x3001}, {'<', 0x300A}, {'>', 0x300B}, {'[', 0x3010}, {']', 0x3011}};
    for (uint32_t cp = 1; cp < 0x3200; cp++) {
        const auto     sign     = signs.find(cp);
        const uint32_t want     = sign == signs.end() ? 0 : sign->second;
        const uint32_t plain[2] = {cp, 0};
        EXPECT_EQ(chinese_sign(IME_SCRIPT_PINYIN, cp), want);
        EXPECT_EQ(chinese_sign(IME_SCRIPT_CANGJIE, cp), cp == '[' || cp == ']' ? 0u : want) << "they are on Shift there";
        EXPECT_EQ(chinese_sign(IME_SCRIPT_ZHUYIN, cp), 0u);
        EXPECT_EQ(chinese_sign_legend(IME_SCRIPT_PINYIN, plain, false)[0], want && want < 0xFF00 ? want : cp);
        EXPECT_EQ(chinese_sign_legend(IME_SCRIPT_PINYIN, plain, true)[0], want && want < 0xFF00 && cp != '.' ? want : cp);
        EXPECT_EQ(chinese_sign_in_number(cp), cp == '.' || cp == ',' || cp == ':');
        EXPECT_EQ(chinese_sign_legend(IME_SCRIPT_KANA, plain, false), plain);
    }
    EXPECT_EQ(chinese_sign_legend(IME_SCRIPT_PINYIN, nullptr, false), nullptr);
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    type(".,");
    EXPECT_EQ(all_sent(), "。，") << "not the keys of the US layout";
    tap(MOCK_IME);
    type(".,");
    EXPECT_EQ(all_sent(), ".,");
}

TEST_F(ChineseTyping, SignsInANumberStayLatin) {
    for (const poly_lang_t lang : {LANG_ZHCN, LANG_ZHHK}) {
        mock_state.lang = lang;
        run_one_scan_loop();
        for (const uint8_t mode : {UOUT_TYPE_LEGENDS, UOUT_TYPE_LEGENDS_US}) {
            user_lang_set_typing(mode);
            type("1.5");
            EXPECT_EQ(all_sent(), "1.5");
            type("1,000.");
            EXPECT_EQ(all_sent(), "1,000.");
            EXPECT_FALSE(user_lang_type_after_digit(false)) << "only directly after the digit";
            type(".");
            EXPECT_EQ(all_sent(), "。");
        }
    }
}

// The second <Shift>: it is still held after a character that goes out without it.
TEST_F(ChineseTyping, TheColonOfATimeStaysLatin) {
    type("12:30");
    EXPECT_EQ(all_sent(), "12<Shift>:<Shift>30") << "Shift does not end the number";
    type(":");
    EXPECT_EQ(all_sent(), "<Shift>:<Shift>");
    type(":");
    EXPECT_EQ(all_sent(), "<Shift>：<Shift>");
    type("5;");
    EXPECT_EQ(all_sent(), "5；") << "only . , :";
}

TEST_F(ChineseTyping, AnotherKeyEndsTheNumber) {
    type("1 .1<.1\n.");
    EXPECT_EQ(all_sent(), "1 。1<Bspc>。1<Enter>。");
    type("1");
    tap(MOCK_IME);
    tap(MOCK_IME);
    type(".");
    EXPECT_EQ(all_sent(), "1。");
    type("1");
    mock_state.lang = LANG_ZHHK;
    run_one_scan_loop();
    type(".");
    EXPECT_EQ(all_sent(), "1。") << "another language";
}

TEST_F(ChineseTyping, ADigitThatPicksIsNoNumber) {
    type("nihao1");
    EXPECT_FALSE(user_lang_type_after_digit(false));
    EXPECT_TRUE(answer(5, u"你好"));
    type(".");
    EXPECT_EQ(all_sent(), "你好。");
}

TEST_F(ChineseTyping, ANumberBehindTextThatTheHostConverts) {
    type("nihao ");
    type("3.5");
    EXPECT_TRUE(answer(5, u"你好"));
    EXPECT_EQ(all_sent(), "你好3.5");
}

TEST_F(ChineseTyping, TheKeypadTypesNumbersToo) {
    type("K.");
    EXPECT_EQ(all_sent(), "<Kp1>。") << "without Num Lock it is the End key";
    led_t led    = {};
    led.num_lock = true;
    driver.set_leds(led.raw);
    type("K.");
    EXPECT_EQ(all_sent(), "<Kp1>.");
    driver.set_leds(0);
}

TEST_F(ChineseTyping, TheKeycapsChangeOnlyAfterAPause) {
    type("1");
    EXPECT_TRUE(user_lang_type_after_digit(false));
    EXPECT_FALSE(user_lang_type_after_digit(true));
    idle_for(300);
    EXPECT_TRUE(user_lang_type_after_digit(true));
    mock_state.lang = LANG_ZHTW;
    EXPECT_FALSE(user_lang_type_after_digit(false)) << "its signs are not on these keys";
    mock_state.lang = LANG_ZHCN;
    type("a\033");
    EXPECT_FALSE(user_lang_type_after_digit(true));
    EXPECT_EQ(all_sent(), "1");
}

TEST_F(ChineseTyping, AnApostropheSeparatesSyllables) {
    type("'");
    EXPECT_EQ(all_sent(), "'") << "nothing waits";
    type("xi'an");
    EXPECT_EQ(host_text(), u"xi'an");
    type("''");
    EXPECT_TRUE(answer(6, u"西安"));
    EXPECT_EQ(all_sent(), "西安'") << "the second one is a sign";
}

TEST_F(ChineseTyping, AKeyForTheComputerEndsTheText) {
    type("ni*");
    EXPECT_EQ(all_sent(), "ni<Left>");
}

TEST_F(ChineseTyping, WithoutTheHostTheComputersInputMethodGetsTheKeys) {
    host_runs = false;
    advance_time(IME_HOST_TIMEOUT_MS);
    EXPECT_FALSE(user_lang_type_makes_text());
    type("ni ");
    EXPECT_EQ(all_sent(), "ni ");
    host_runs = true;
    run_one_scan_loop();
    EXPECT_TRUE(user_lang_type_makes_text());
    mock_state.lang = LANG_ZHTW;
    type("a");
    EXPECT_EQ(host_text(), u"ㄇ");
    type("<");
    mock_state.lang = LANG_ZHCN;
    run_one_scan_loop();
}

TEST_F(ChineseTyping, TheHostStopsWhileTextWaits) {
    type("ni");
    host_runs = false;
    advance_time(IME_HOST_TIMEOUT_MS);
    type("hao");
    EXPECT_EQ(all_sent(), "") << "the text stays together";
    type(" ");
    EXPECT_EQ(all_sent(), "nihao");
    host_runs = true;
    run_one_scan_loop();
    type("ni ");
    host_runs = false;
    advance_time(IME_HOST_TIMEOUT_MS);
    EXPECT_EQ(all_sent(), "ni") << "no answer";
}

TEST_F(ChineseTyping, TheImeKeySwitchesToEnglish) {
    tap(MOCK_IME);
    EXPECT_TRUE(user_lang_type_latin());
    type("ni ,");
    EXPECT_EQ(all_sent(), "ni ,");
    tap(MOCK_IME);
    EXPECT_FALSE(user_lang_type_latin());
    type("ni");
    EXPECT_EQ(host_text(), u"ni");
    tap(MOCK_IME);
    EXPECT_EQ(all_sent(), "ni") << "what waited is typed as letters";
}

TEST_F(ChineseTyping, AnotherLanguageDropsTheText) {
    type("ni");
    mock_state.lang = LANG_ZHTW;
    run_one_scan_loop();
    EXPECT_EQ(host_text(), u"");
    type("a<");
    EXPECT_EQ(all_sent(), "");
    mock_state.lang = LANG_ZHCN;
    run_one_scan_loop();
}

TEST_F(ChineseTyping, AFullTextTakesNoMore) {
    for (int i = 0; i < KANA_MAX + 3; i++)
        type("a");
    EXPECT_EQ(host_text().size(), (size_t)KANA_MAX);
    type(",\033");
    EXPECT_EQ(ime_convert_request().kind, IME_ASK_NOTHING);
    all_sent();
}

TEST_F(ChineseTyping, Zhuyin) {
    mock_state.lang = LANG_ZHTW;
    type("7");
    EXPECT_EQ(all_sent(), "˙") << "a tone without letters is a sign";
    type("su3cl3"); // ㄋㄧˇㄏㄠˇ
    EXPECT_EQ(host_text(), u"ㄋㄧˇㄏㄠˇ");
    EXPECT_EQ(picked_digit, -1) << "the digits are letters and tones";
    EXPECT_EQ(open(), 0);
    type(" ");
    EXPECT_TRUE(answer(6, u"你好"));
    EXPECT_EQ(all_sent(), "你好");
    type("vu "); // ㄒㄧ, first tone
    EXPECT_EQ(host_text(), u"ㄒㄧ ");
    EXPECT_EQ(ime_convert_request().kind, IME_ASK_NOTHING);
    EXPECT_EQ(open(), 0);
    type("vu");
    EXPECT_EQ(open(), 2);
    type("  ");
    EXPECT_EQ(ime_convert_request().kind, IME_ASK_SPACE);
    EXPECT_TRUE(answer(6, u"嘻嘻"));
    EXPECT_EQ(all_sent(), "嘻嘻");
    type("g,"); // the comma key is a letter
    EXPECT_EQ(host_text(), u"ㄕㄝ");
    type("\n");
    EXPECT_EQ(all_sent(), "ㄕㄝ");
}

TEST_F(ChineseTyping, Cangjie) {
    mock_state.lang = LANG_ZHHK;
    type("vnd");
    EXPECT_EQ(host_text(), u"女弓木");
    type("2");
    EXPECT_EQ(picked_digit, 1);
    EXPECT_TRUE(answer(3, u"好"));
    EXPECT_EQ(all_sent(), "好");
    type("onf,");
    EXPECT_TRUE(answer(3, u"你"));
    EXPECT_EQ(all_sent(), "你，");
    type("aA");
    EXPECT_TRUE(answer(1, u"日"));
    EXPECT_EQ(all_sent(), "<Shift>日A");
}
