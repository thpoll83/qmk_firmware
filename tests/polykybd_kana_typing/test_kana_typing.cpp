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
#include "keys_com/user_lang_type.h"

void advance_time(uint32_t ms);

enum { MOCK_IME = SAFE_RANGE, MOCK_EMOJI };

static bool only_wakes; // wake_press_is_dead()
static bool stopped;    // the main loop does not reach housekeeping

bool process_record_user(uint16_t keycode, keyrecord_t* record) {
    user_lang_type_early(keycode, record, only_wakes);
    if (keycode == MOCK_IME) {
        if (record->event.pressed && !user_lang_type_ime_key()) tap_code(KC_CAPS_LOCK);
        return false;
    }
    if (keycode == MOCK_EMOJI) {
        if (record->event.pressed) register_unicode(0x1F600);
        return false;
    }
    if (only_wakes && record->event.pressed) return false;
    return !user_lang_type_record(keycode, record);
}

void housekeeping_task_user(void) {
    if (!stopped) user_lang_type_task();
}
}

using testing::_;
using testing::AnyNumber;
using testing::Invoke;

class KanaTyping : public TestFixture {
   protected:
    void SetUp() override {
        EXPECT_CALL(driver, send_keyboard_mock(_)).Times(AnyNumber()).WillRepeatedly(Invoke([this](report_keyboard_t& r) { log.report(r); }));
        set_unicode_input_mode(UNICODE_MODE_LINUX);
        autoshift_disable();
        mock_state      = {};
        mock_state.lang = LANG_JAJP;
        user_lang_set_typing(UOUT_TYPE_LEGENDS);

        uint8_t        n      = 0;
        const uint16_t keys[] = {KC_A, KC_B, KC_E, KC_H, KC_I, KC_J, KC_K, KC_N, KC_O, KC_S, KC_T, KC_U, KC_Y, KC_1, KC_DOT, KC_MINUS, KC_RIGHT_BRACKET, KC_SPACE, KC_ENTER, KC_BACKSPACE, KC_ESCAPE, KC_LEFT, KC_LEFT_CTRL, KC_LEFT_SHIFT, KC_RIGHT_ALT, MOCK_IME, MOCK_EMOJI, MO(1), LSFT_T(KC_ENTER), OSM(MOD_LSFT)};
        for (uint16_t kc : keys) {
            keys_.emplace(kc, KeymapKey(0, n % 10, n / 10, kc));
            n++;
        }
        for (auto& k : keys_) {
            add_key(k.second);
            if (k.first != MO(1)) add_key(KeymapKey(1, k.second.position.col, k.second.position.row, KC_TRANSPARENT));
        }
    }
    void TearDown() override {
        stopped = only_wakes = false;
        mock_state.lang      = LANG_JAJP;
        user_lang_set_typing(UOUT_TYPE_LEGENDS);
        uint32_t text[1];
        uint8_t  count, open;
        if (!user_lang_type_kana(text, 1, &count, &open)) user_lang_type_ime_key(); // back from Latin
        user_lang_set_typing(UOUT_TYPE_KEYS);
        EXPECT_TRUE(log.nothing_held());
        testing::Mock::VerifyAndClearExpectations(&driver);
    }

    void press(uint16_t kc) {
        keys_.at(kc).press();
        run_one_scan_loop();
    }
    void release(uint16_t kc) {
        keys_.at(kc).release();
        run_one_scan_loop();
    }
    void tap(uint16_t kc) {
        press(kc);
        release(kc);
    }
    // Upper case: with Shift.
    void type(const std::string& s) {
        for (char c : s) {
            const bool shift = c >= 'A' && c <= 'Z';
            if (shift) press(KC_LEFT_SHIFT);
            tap(c == ' ' ? KC_SPACE : c == '\n' ? KC_ENTER : c == '<' ? KC_BACKSPACE : c == '.' ? KC_DOT : c == '-' ? KC_MINUS : c == '[' ? KC_RIGHT_BRACKET : c == '1' ? KC_1 : KC_A + (shift ? c - 'A' : c - 'a'));
            if (shift) release(KC_LEFT_SHIFT);
        }
    }
    std::string sent() {
        std::string s = log.text;
        log.text.clear();
        return s;
    }
    // Everything that is on its way.
    std::string all_sent() {
        for (int i = 0; i < KANA_MAX * 15; i++)
            run_one_scan_loop();
        return sent();
    }
    uint8_t waits() {
        uint32_t text[KANA_MAX];
        uint8_t  n, open;
        EXPECT_TRUE(user_lang_type_kana(text, KANA_MAX, &n, &open));
        return n;
    }

    TestDriver  driver;
    ComputerLog log;

   private:
    std::map<uint16_t, KeymapKey> keys_;
};

TEST_F(KanaTyping, AWordIsSentWithEnter) {
    type("kanji");
    EXPECT_EQ(all_sent(), "");
    EXPECT_EQ(waits(), 3);
    type("\n");
    EXPECT_EQ(all_sent(), "かんじ") << "and no Enter";
    type("\n");
    EXPECT_EQ(all_sent(), "<Enter>") << "nothing waits: Enter goes to the computer";
}

TEST_F(KanaTyping, SpaceEndsTheWordToo) {
    type("hon ");
    EXPECT_EQ(all_sent(), "ほん");
    type(" ");
    EXPECT_EQ(all_sent(), " ");
}

TEST_F(KanaTyping, TheLettersAreNoKeyPressesInTheUsLegendsMode) {
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    type("kanjiT.\n");
    EXPECT_EQ(all_sent(), "<Shift>かんじT。");
}

TEST_F(KanaTyping, TheKeysAreReadBetweenTwoCharacters) {
    type("aiueo");
    press(KC_ENTER);
    EXPECT_EQ(sent(), "あ");
    // The debounce sees a key in one pass and takes it in one at least 5 ms later.
    for (int i = 0; i < 9; i++)
        run_one_scan_loop();
    EXPECT_EQ(sent(), "");
    run_one_scan_loop();
    EXPECT_EQ(sent(), "い");
    advance_time(100); // slow passes
    run_one_scan_loop();
    run_one_scan_loop();
    EXPECT_EQ(sent(), "") << "the time alone is not enough";
    run_one_scan_loop();
    EXPECT_EQ(sent(), "う");
    release(KC_ENTER);
    type("k");
    EXPECT_EQ(all_sent(), "えお") << "typing goes on in between";
    type("a\n");
    EXPECT_EQ(all_sent(), "か");
}

TEST_F(KanaTyping, AKeyForTheComputerComesAfterAllOfTheText) {
    stopped = true;
    type("aiueo\n");
    EXPECT_EQ(sent(), "");
    tap(KC_LEFT);
    EXPECT_EQ(sent(), "あいうえお<Left>");
    type("ka\n1");
    EXPECT_EQ(sent(), "か1");
    type("ka\n<");
    EXPECT_EQ(sent(), "か<Bspc>");
    type("ka\n\n");
    EXPECT_EQ(sent(), "か<Enter>");
}

TEST_F(KanaTyping, OtherKeysEndTheText) {
    type("hon");
    press(KC_LEFT_CTRL);
    EXPECT_EQ(sent(), "ほん<Ctrl>");
    tap(KC_S);
    release(KC_LEFT_CTRL);
    EXPECT_EQ(sent(), "s") << "a shortcut";
    type("ka");
    tap(MOCK_EMOJI);
    EXPECT_EQ(sent(), "か😀");
    type("ka");
    tap(KC_LEFT);
    EXPECT_EQ(sent(), "か<Left>");
}

TEST_F(KanaTyping, BackspaceAndEscStayInTheKeyboard) {
    type("kya<\n");
    EXPECT_EQ(all_sent(), "き");
    type("kanji");
    tap(KC_ESCAPE);
    EXPECT_EQ(all_sent(), "");
    EXPECT_EQ(waits(), 0);
    tap(KC_ESCAPE);
    type("<");
    EXPECT_EQ(all_sent(), "<Esc><Bspc>");
}

TEST_F(KanaTyping, ShiftAndLayerKeysKeepTheText) {
    type("kaT");
    press(MO(1));
    release(MO(1));
    type("ba\n");
    EXPECT_EQ(all_sent(), "<Shift>かTば");
    type("ka");
    tap(OSM(MOD_LSFT));
    type("ta\n");
    EXPECT_EQ(all_sent(), "かTあ") << "the Shift is for one key";
}

TEST_F(KanaTyping, SignsAreJapanese) {
    type(".");
    EXPECT_EQ(all_sent(), "。") << "at once";
    type("[-1");
    EXPECT_EQ(all_sent(), "「-1");
    type("ka-1.\n");
    EXPECT_EQ(all_sent(), "かー1。");
}

TEST_F(KanaTyping, AltGrTypesTheKanaOfTheKey) {
    type("ka");
    press(KC_RIGHT_ALT);
    tap(KC_A);
    release(KC_RIGHT_ALT);
    EXPECT_EQ(all_sent(), "か<Alt>ち<Alt>") << "AltGr is still held after the character";
}

TEST_F(KanaTyping, TheImeKeySwitchesToLatinAndBack) {
    EXPECT_TRUE(user_lang_type_makes_text());
    type("ka");
    tap(MOCK_IME);
    EXPECT_EQ(all_sent(), "か") << "no key goes to the computer";
    uint32_t text[1];
    uint8_t  n, open;
    EXPECT_FALSE(user_lang_type_kana(text, 1, &n, &open));
    EXPECT_FALSE(user_lang_type_latin()) << "the keycaps stay Japanese";
    type("ka.\n");
    EXPECT_EQ(all_sent(), "ka.<Enter>");
    tap(MOCK_IME);
    type("ka\n");
    EXPECT_EQ(all_sent(), "か");
}

TEST_F(KanaTyping, KoreanAndJapaneseRememberTheirOwnChoice) {
    tap(MOCK_IME);
    mock_state.lang = LANG_KOKR;
    EXPECT_FALSE(user_lang_type_latin());
    type("s ");
    EXPECT_EQ(all_sent(), "ㄴ ");
    tap(MOCK_IME);
    EXPECT_TRUE(user_lang_type_latin());
    mock_state.lang = LANG_JAJP;
    EXPECT_FALSE(user_lang_type_latin()) << "the keycaps of the Japanese keyboard stay Japanese";
    mock_state.lang = LANG_KOKR;
    tap(MOCK_IME);
}

TEST_F(KanaTyping, WithoutTheModeTheComputersInputMethodGetsTheKeys) {
    user_lang_set_typing(UOUT_TYPE_KEYS);
    EXPECT_FALSE(user_lang_type_makes_text());
    type("ka ");
    EXPECT_EQ(all_sent(), "ka ");
}

TEST_F(KanaTyping, TextThatHasNotEndedIsGoneWhenUnicodeTypingIsTurnedOff) {
    type("aiu\nkaky");
    user_lang_set_typing(UOUT_TYPE_KEYS);
    EXPECT_EQ(all_sent(), "あいう") << "Enter ended this part";
    user_lang_set_typing(UOUT_TYPE_LEGENDS);
    EXPECT_EQ(waits(), 0);
}

TEST_F(KanaTyping, TheTwoLegendsModesKeepTheText) {
    type("ky");
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    EXPECT_EQ(all_sent(), "");
    type("a");
    user_lang_set_typing(UOUT_TYPE_LEGENDS);
    type("\n");
    EXPECT_EQ(all_sent(), "きゃ");
}

TEST_F(KanaTyping, TextThatHasNotEndedIsGoneInAnotherLanguage) {
    type("kan");
    mock_state.lang = LANG_ENUS;
    run_one_scan_loop();
    mock_state.lang = LANG_JAJP;
    EXPECT_EQ(waits(), 0);
    type("ka");
    mock_state.lang = LANG_JAUS;
    run_one_scan_loop();
    EXPECT_EQ(waits(), 0) << "the other Japanese layout is another language too";
    mock_state.lang = LANG_JAJP;
    stopped         = true;
    type("aiu\nka");
    mock_state.lang = LANG_ENUS;
    type("a");
    EXPECT_EQ(sent(), "あいうa") << "the text that had ended comes first";
}

TEST_F(KanaTyping, TextOnItsWayComesBeforeKoreanTyping) {
    mock_state.lang = LANG_KOKR;
    tap(MOCK_IME); // Korean types Latin letters
    mock_state.lang = LANG_JAJP;
    type("aiueo\n");
    mock_state.lang = LANG_KOKR; // the host changes the language
    run_one_scan_loop();
    type("a");
    EXPECT_EQ(all_sent(), "あいうえおa");
    tap(MOCK_IME); // back to Hangul
}

TEST_F(KanaTyping, APressThatOnlyWakesTheBoardKeepsTheText) {
    type("ka");
    only_wakes = true;
    tap(KC_LEFT);
    tap(KC_LEFT_CTRL);
    only_wakes = false;
    EXPECT_EQ(all_sent(), "");
    type("n\n");
    EXPECT_EQ(all_sent(), "かん");
}

TEST_F(KanaTyping, ATapHoldKeyActsAsTheKeyItTurnsOutToBe) {
    type("ka");
    tap(LSFT_T(KC_ENTER));
    EXPECT_EQ(all_sent(), "か");
    type("ka");
    press(LSFT_T(KC_ENTER));
    idle_for(TAPPING_TERM + 1);
    type("s");
    release(LSFT_T(KC_ENTER));
    type("\n");
    EXPECT_EQ(all_sent(), "<Shift>かS");
}

TEST_F(KanaTyping, CapsWordGivesLatinCapitals) {
    caps_word_on();
    type("kana");
    caps_word_off();
    EXPECT_EQ(all_sent(), "<Shift>K<Shift>A<Shift>N<Shift>A");
    EXPECT_TRUE(log.nothing_held());
}

TEST_F(KanaTyping, AutoShiftKeepsTheOrder) {
    mock_state.lang = LANG_ENUS;
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    autoshift_enable();
    press(KC_1);
    mock_state.lang = LANG_JAJP;
    type("ka\n");
    release(KC_1);
    EXPECT_EQ(all_sent(), "1か") << "1 was pressed first";
}
