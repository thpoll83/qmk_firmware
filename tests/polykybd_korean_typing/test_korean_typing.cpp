// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later

#include <map>
#include <string>

#include "keyboard_report_util.hpp"
#include "keycode.h"
#include "test_common.hpp"
#include "test_keymap_key.hpp"

extern "C" {
#include "korean_mock.h"
#include "lang/lang_lut.h"
#include "base/user_lang_output.h"
#include "keys_com/user_lang_type.h"

enum { MOCK_IME = SAFE_RANGE, MOCK_EMOJI };

static bool only_wakes; // wake_press_is_dead()

bool process_record_user(uint16_t keycode, keyrecord_t* record) {
    user_lang_type_early(keycode, record, only_wakes);
    if (keycode == MOCK_IME) {
        if (record->event.pressed && !user_lang_type_ime_key()) tap_code(KC_LANGUAGE_1);
        return false;
    }
    if (keycode == MOCK_EMOJI) {
        if (record->event.pressed) register_unicode(0x1F600);
        return false;
    }
    if (only_wakes && record->event.pressed) return false;
    return !user_lang_type_record(keycode, record);
}
}

using testing::_;
using testing::AnyNumber;
using testing::Invoke;

// What the computer sees, in order: the characters of the Unicode sequences (Linux mode), and
// every other press as <Ctrl>, <Shift>, <Enter> ...
class ComputerLog {
   public:
    void report(const report_keyboard_t& r) {
        const uint8_t mods = r.mods;
        std::string   keys;
        for (int i = 0; i < KEYBOARD_REPORT_KEYS; i++) {
            if (r.keys[i]) keys.push_back(static_cast<char>(r.keys[i]));
        }
        const uint8_t new_mods = mods & ~mods_;
        std::string   new_keys;
        for (char k : keys) {
            if (keys_.find(k) == std::string::npos) new_keys.push_back(k);
        }
        mods_ = mods;
        keys_ = keys;
        if (hex_ < 0) {
            if (new_mods & MOD_MASK_CTRL) text += "<Ctrl>";
            if (new_mods & MOD_MASK_SHIFT) text += "<Shift>";
            if (new_mods & MOD_MASK_ALT) text += "<Alt>";
            if (new_mods & MOD_MASK_GUI) text += "<Gui>";
        }
        for (char k : new_keys) {
            if (hex_ >= 0) {
                hex_key(static_cast<uint8_t>(k));
            } else if (k == KC_U && mods == (MOD_BIT_LCTRL | MOD_BIT_LSHIFT)) {
                // The sequence starts: its Ctrl and Shift are not presses of the user.
                hex_ = 0;
                if (text.size() >= 13 && text.compare(text.size() - 13, 13, "<Ctrl><Shift>") == 0) text.resize(text.size() - 13);
            } else {
                text += name(static_cast<uint8_t>(k));
                key_mods = mods;
            }
        }
    }

    std::string text;
    uint8_t     key_mods = 0; // the modifiers in the report of the last key

    uint8_t mods() const {
        return mods_;
    }
    bool nothing_held() const {
        return mods_ == 0 && keys_.empty() && hex_ < 0;
    }

   private:
    void hex_key(uint8_t k) {
        if (k == KC_SPACE) {
            utf8(static_cast<uint32_t>(hex_));
            hex_ = -1;
        } else {
            hex_ = hex_ * 16 + (k >= KC_1 ? (k - KC_1 + 1) % 10 : k - KC_A + 10);
        }
    }
    void utf8(uint32_t c) {
        if (c < 0x80) {
            text += static_cast<char>(c);
            return;
        }
        if (c >= 0x10000) {
            text += static_cast<char>(0xF0 | c >> 18);
            text += static_cast<char>(0x80 | (c >> 12 & 0x3F));
        } else if (c >= 0x800) {
            text += static_cast<char>(0xE0 | c >> 12);
        }
        if (c < 0x800) {
            text += static_cast<char>(0xC0 | c >> 6);
        } else {
            text += static_cast<char>(0x80 | (c >> 6 & 0x3F));
        }
        text += static_cast<char>(0x80 | (c & 0x3F));
    }
    static std::string name(uint8_t k) {
        static const std::map<uint8_t, std::string> names = {{KC_ENTER, "<Enter>"}, {KC_ESCAPE, "<Esc>"}, {KC_BACKSPACE, "<Bspc>"}, {KC_SPACE, " "}, {KC_LEFT, "<Left>"}, {KC_DOT, "."}, {KC_MINUS, "-"}, {KC_LANGUAGE_1, "<Lang1>"}};
        if (names.count(k)) return names.at(k);
        if (k >= KC_A && k <= KC_Z) return std::string(1, static_cast<char>('a' + k - KC_A));
        return std::string(1, "1234567890"[k - KC_1]);
    }

    uint8_t     mods_ = 0;
    std::string keys_;
    int64_t     hex_ = -1;
};

class KoreanTyping : public TestFixture {
   protected:
    void SetUp() override {
        EXPECT_CALL(driver, send_keyboard_mock(_)).Times(AnyNumber()).WillRepeatedly(Invoke([this](report_keyboard_t& r) { log.report(r); }));
        set_unicode_input_mode(UNICODE_MODE_LINUX);
        autoshift_disable();
        mock_state      = {};
        mock_state.lang = LANG_KOKR;
        user_lang_set_typing(UOUT_TYPE_LEGENDS);

        uint8_t col = 0;
        for (uint16_t kc = KC_A; kc <= KC_Z; kc++) {
            if (std::string("bcinpqvwxyz").find(static_cast<char>('a' + kc - KC_A)) == std::string::npos) add(kc, col % 10, col / 10), col++;
        }
        const uint16_t others[] = {KC_SPACE, KC_ENTER, KC_BACKSPACE, KC_ESCAPE, KC_LEFT, KC_1, KC_DOT, KC_MINUS, KC_LEFT_CTRL, KC_LEFT_SHIFT, KC_LEFT_GUI, MOCK_IME, MOCK_EMOJI, MO(1), LSFT_T(KC_ESCAPE), RCTL_T(KC_ENTER), RALT_T(KC_LEFT), OSM(MOD_LSFT), LM(1, MOD_LSFT), LM(1, MOD_LCTL)};
        for (uint16_t kc : others)
            add(kc, col % 10, col / 10), col++;
        ASSERT_LE(col, MATRIX_ROWS * MATRIX_COLS);
        set_keymap_keys();
    }
    void TearDown() override {
        user_lang_set_typing(UOUT_TYPE_KEYS);
        if (latin_on()) toggle_latin();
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
    // Lower case: the key. Upper case: with Shift.
    void type(const std::string& s) {
        for (char c : s) {
            const bool shift = c >= 'A' && c <= 'Z';
            if (shift) press(KC_LEFT_SHIFT);
            tap(c == ' ' ? KC_SPACE : c == '.' ? KC_DOT : c == '1' ? KC_1 : KC_A + (shift ? c - 'A' : c - 'a'));
            if (shift) release(KC_LEFT_SHIFT);
        }
    }
    std::string sent() {
        std::string s = log.text;
        log.text.clear();
        return s;
    }

    TestDriver  driver;
    ComputerLog log;

   private:
    void add(uint16_t kc, uint8_t c, uint8_t r) {
        keys_.emplace(kc, KeymapKey(0, c, r, kc));
    }
    void set_keymap_keys() {
        for (auto& k : keys_) {
            add_key(k.second);
            if (k.first != MO(1)) add_key(KeymapKey(1, k.second.position.col, k.second.position.row, KC_TRANSPARENT));
        }
    }
    bool latin_on() {
        user_lang_set_typing(UOUT_TYPE_LEGENDS);
        mock_state.lang = LANG_KOKR;
        const bool on   = user_lang_type_latin();
        user_lang_set_typing(UOUT_TYPE_KEYS);
        return on;
    }
    void toggle_latin() {
        user_lang_set_typing(UOUT_TYPE_LEGENDS);
        user_lang_type_ime_key();
        user_lang_set_typing(UOUT_TYPE_KEYS);
    }

    std::map<uint16_t, KeymapKey> keys_;
};

TEST_F(KoreanTyping, ASyllableIsSentWhenTheNextOneStarts) {
    type("gks");
    EXPECT_EQ(sent(), "");
    type("r");
    EXPECT_EQ(sent(), "한");
    type("mf ");
    EXPECT_EQ(sent(), "글 ");
}

TEST_F(KoreanTyping, WorksWithTheUsLegendsModeToo) {
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    type("dkssud 1");
    EXPECT_EQ(sent(), "안녕 1");
}

TEST_F(KoreanTyping, ShiftGivesTheDoubleConsonantAndDoesNotEndTheSyllable) {
    type("dlTdjTdj.");
    EXPECT_EQ(sent(), "<Shift>있<Shift>었어.") << "Shift comes before the syllable that its key ends";
}

TEST_F(KoreanTyping, BackspaceTakesBackOneKey) {
    type("gks");
    tap(KC_BACKSPACE);
    EXPECT_EQ(sent(), "");
    type("f ");
    EXPECT_EQ(sent(), "할 ");
    tap(KC_BACKSPACE);
    EXPECT_EQ(sent(), "<Bspc>") << "nothing waits: the computer deletes";
}

TEST_F(KoreanTyping, EnterAndEscComeAfterTheSyllable) {
    type("rk");
    tap(KC_ENTER);
    EXPECT_EQ(sent(), "가<Enter>");
    type("sk");
    tap(KC_ESCAPE);
    EXPECT_EQ(sent(), "나<Esc>");
    type("ek");
    tap(KC_LEFT);
    EXPECT_EQ(sent(), "다<Left>");
}

TEST_F(KoreanTyping, ASyllableGoesOutBeforeCtrlAndGui) {
    type("rk");
    press(KC_LEFT_CTRL);
    EXPECT_EQ(sent(), "가<Ctrl>");
    tap(KC_S);
    release(KC_LEFT_CTRL);
    EXPECT_EQ(sent(), "s") << "a shortcut, not ㄴ";
    EXPECT_EQ(log.key_mods, MOD_BIT_LCTRL);
    type("sk");
    tap(KC_LEFT_GUI);
    EXPECT_EQ(sent(), "나<Gui>");
}

TEST_F(KoreanTyping, AnEmojiComesAfterTheSyllable) {
    type("rk");
    tap(MOCK_EMOJI);
    EXPECT_EQ(sent(), "가😀");
}

TEST_F(KoreanTyping, ALayerKeyKeepsTheSyllable) {
    type("rk");
    press(MO(1));
    EXPECT_EQ(sent(), "");
    tap(KC_1);
    release(MO(1));
    EXPECT_EQ(sent(), "가1");
}

TEST_F(KoreanTyping, TheImeKeySwitchesToLatinAndBack) {
    type("rk");
    tap(MOCK_IME);
    EXPECT_EQ(sent(), "가") << "no key goes to the computer";
    EXPECT_TRUE(user_lang_type_latin());
    type("rk");
    EXPECT_EQ(sent(), "rk");
    tap(MOCK_IME);
    EXPECT_FALSE(user_lang_type_latin());
    type("rk ");
    EXPECT_EQ(sent(), "가 ");
}

TEST_F(KoreanTyping, WithoutTheModeTheComputersInputMethodGetsTheKeys) {
    user_lang_set_typing(UOUT_TYPE_KEYS);
    type("gks");
    tap(MOCK_IME);
    EXPECT_EQ(sent(), "gks<Lang1>");
}

TEST_F(KoreanTyping, NoSyllableIsLostWhenTheModeOrTheLanguageChanges) {
    type("rk");
    user_lang_set_typing(UOUT_TYPE_KEYS);
    EXPECT_EQ(sent(), "가");
    user_lang_set_typing(UOUT_TYPE_LEGENDS);
    type("sk");
    mock_state.lang = LANG_ENUS;
    type("a");
    EXPECT_EQ(sent(), "나a");
}

TEST_F(KoreanTyping, OnlyAnotherModeEndsTheSyllable) {
    type("r");
    user_lang_set_typing(UOUT_TYPE_LEGENDS);
    EXPECT_EQ(sent(), "") << "the same mode";
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    EXPECT_EQ(sent(), "ㄱ");
    type("k");
    user_lang_set_typing(UOUT_TYPE_LEGENDS);
    EXPECT_EQ(sent(), "ㅏ");
}

TEST_F(KoreanTyping, AnotherLanguageEndsTheSyllableWithoutAKey) {
    type("r");
    user_lang_type_task();
    EXPECT_EQ(sent(), "");
    mock_state.lang = LANG_ENUS;
    user_lang_type_task();
    EXPECT_EQ(sent(), "ㄱ");
    mock_state.lang = LANG_KOKR;
    type("k ");
    EXPECT_EQ(sent(), "ㅏ ");
}

TEST_F(KoreanTyping, APressThatOnlyWakesTheBoardKeepsTheSyllable) {
    type("rk");
    only_wakes = true;
    tap(KC_LEFT);
    tap(KC_LEFT_CTRL);
    tap(KC_S);
    EXPECT_EQ(sent(), "");
    tap(MOCK_EMOJI);
    EXPECT_EQ(sent(), "가😀") << "this one acts, so the syllable goes first";
    only_wakes = false;
    type("rk");
    only_wakes = true;
    tap(KC_LEFT);
    only_wakes = false;
    type("s ");
    EXPECT_EQ(sent(), "간 ");
}

TEST_F(KoreanTyping, AnIntlLetterEndsTheSyllableFirst) {
    type("rk");
    user_lang_type_end_syllable(); // what latin_picker.c calls
    register_unicode(0xE4);
    type("s ");
    EXPECT_EQ(sent(), "가äㄴ ");
}

TEST_F(KoreanTyping, ALayerKeyWithShiftKeepsTheSyllable) {
    type("r");
    press(LM(1, MOD_LSFT));
    release(LM(1, MOD_LSFT));
    type("k");
    press(LM(1, MOD_LCTL));
    EXPECT_EQ(sent(), "<Shift>가<Ctrl>");
    release(LM(1, MOD_LCTL));
}

TEST_F(KoreanTyping, WinComposeGetsNoRightAltAfterASyllable) {
    set_unicode_input_mode(UNICODE_MODE_WINCOMPOSE);
    press(RALT_T(KC_LEFT));
    idle_for(TAPPING_TERM + 1);
    tap(KC_1); // ㄴ on AltGr
    tap(KC_1);
    EXPECT_NE(sent(), "") << "the first ㄴ was typed";
    EXPECT_EQ(log.mods(), 0) << "right Alt goes out with the next key";
    release(RALT_T(KC_LEFT));
    tap(KC_ESCAPE);
}

TEST_F(KoreanTyping, AutoShiftKeepsTheOrder) {
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US); // 1 is a key press here, not Unicode
    autoshift_enable();
    press(KC_1);
    type("rksk");
    EXPECT_EQ(sent(), "1가") << "1 was pressed first";
    release(KC_1);
    type(" ");
    EXPECT_EQ(sent(), "나 ");
}

TEST_F(KoreanTyping, AOneShotShiftCountsForOneKey) {
    tap(OSM(MOD_LSFT));
    type("ro ");
    EXPECT_EQ(sent(), "깨 ") << "ㅐ, not ㅒ";
    type("rk");
    tap(OSM(MOD_LSFT));
    EXPECT_EQ(sent(), "") << "the syllable still waits";
    type("1");
    EXPECT_EQ(sent(), "가!") << "the Shift is for the 1";
    user_lang_set_typing(UOUT_TYPE_LEGENDS_US);
    type("rk");
    tap(OSM(MOD_LSFT));
    type("1");
    EXPECT_EQ(sent(), "가<Shift>1") << "the same as a key press";
}

TEST_F(KoreanTyping, CapsWordKeepsItsShiftForTheKeyAfterTheSyllable) {
    caps_word_on();
    type("dk");
    EXPECT_EQ(sent(), "<Shift><Shift>") << "QMK sends it for every letter";
    EXPECT_TRUE(log.nothing_held()) << "the syllable waits, the Shift must not";
    tap(KC_MINUS);
    EXPECT_EQ(sent(), "<Shift>아<Shift>-");
    caps_word_off();
}

TEST_F(KoreanTyping, ATapHoldKeyActsAsTheKeyItTurnsOutToBe) {
    type("rk");
    press(LSFT_T(KC_ESCAPE));
    idle_for(TAPPING_TERM + 1);
    EXPECT_EQ(sent(), "<Shift>") << "Shift keeps the syllable";
    release(LSFT_T(KC_ESCAPE));
    tap(LSFT_T(KC_ESCAPE));
    EXPECT_EQ(sent(), "가<Esc>");
    type("sk");
    press(RCTL_T(KC_ENTER));
    idle_for(TAPPING_TERM + 1);
    EXPECT_EQ(sent(), "나<Ctrl>");
    release(RCTL_T(KC_ENTER));
}

TEST_F(KoreanTyping, TheStatusDisplayGetsTheWaitingKeys) {
    uint32_t text[HANGUL_MAX_KEYS + 1];
    EXPECT_TRUE(user_lang_type_syllable(text));
    EXPECT_EQ(text[0], 0u);
    type("rhk");
    EXPECT_TRUE(user_lang_type_syllable(text));
    EXPECT_EQ(std::u32string(text, text + 4), std::u32string({0x1100, 0x1169, 0x1161, 0}));
    tap(MOCK_IME);
    EXPECT_FALSE(user_lang_type_syllable(text));
    EXPECT_EQ(sent(), "과");
}

// The jamo in the frame of the status display.
static std::u32string framed() {
    uint32_t text[HANGUL_MAX_KEYS + 1];
    user_lang_type_done(text);
    std::u32string out;
    for (int i = 0; text[i]; i++)
        out += (char32_t)text[i];
    return out;
}

TEST_F(KoreanTyping, TheStatusDisplayFramesTheSyllableThatWasTyped) {
    const std::u32string ga = {0x1100, 0x1161}, ro = {0x1105, 0x1169};
    type("rk");
    EXPECT_EQ(framed(), U"") << "가 can still get a final";
    type("fh");
    EXPECT_EQ(sent(), "가");
    EXPECT_EQ(framed(), ga) << "without the ㄹ that moved to 로";
    type(" ");
    EXPECT_EQ(sent(), "로 ");
    EXPECT_EQ(framed(), ro) << "the key that ended the syllable";
    type("r");
    EXPECT_EQ(framed(), ro) << "until the next one is typed";
}

TEST_F(KoreanTyping, TheFrameGoesWhenAKeyReachesTheComputer) {
    const std::u32string ga       = {0x1100, 0x1161};
    auto                 typed_ga = [&]() {
        type("rk ");
        ASSERT_EQ(framed(), ga);
    };
    typed_ga();
    type("r");
    tap(KC_BACKSPACE);
    EXPECT_EQ(framed(), ga) << "Backspace took the waiting jamo";
    tap(KC_BACKSPACE);
    EXPECT_EQ(framed(), U"") << "Backspace went to the computer";
    typed_ga();
    type(" ");
    EXPECT_EQ(framed(), U"");
    typed_ga();
    tap(KC_ESCAPE);
    EXPECT_EQ(framed(), U"");
    typed_ga();
    tap(KC_LEFT_CTRL);
    EXPECT_EQ(framed(), U"");
    typed_ga();
    tap(MOCK_EMOJI);
    EXPECT_EQ(framed(), U"");
    typed_ga();
    tap(KC_LEFT_SHIFT);
    EXPECT_EQ(framed(), ga);
}

TEST_F(KoreanTyping, NoFrameIsLeftFromBeforeLatinMode) {
    type("rk");
    tap(MOCK_IME);
    type("rk");
    tap(MOCK_IME);
    EXPECT_EQ(framed(), U"");
}

TEST_F(KoreanTyping, TheWaitingJamoBlinkFromTheLastKey) {
    type("r");
    EXPECT_TRUE(user_lang_type_blink_on());
    idle_for(500);
    EXPECT_TRUE(user_lang_type_blink_on());
    idle_for(100);
    EXPECT_FALSE(user_lang_type_blink_on());
    idle_for(530);
    EXPECT_TRUE(user_lang_type_blink_on());
    idle_for(530);
    ASSERT_FALSE(user_lang_type_blink_on());
    type("k");
    EXPECT_TRUE(user_lang_type_blink_on()) << "a new jamo is visible at once";
    idle_for(600);
    ASSERT_FALSE(user_lang_type_blink_on());
    tap(KC_BACKSPACE);
    EXPECT_TRUE(user_lang_type_blink_on());
}
