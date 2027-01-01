// Copyright 2026 Thomas Pollak
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "keycode.h"
#include "test_common.hpp"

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
        static const std::map<uint8_t, std::string> names = {{KC_ENTER, "<Enter>"}, {KC_ESCAPE, "<Esc>"}, {KC_BACKSPACE, "<Bspc>"}, {KC_SPACE, " "}, {KC_LEFT, "<Left>"}, {KC_DOT, "."}, {KC_COMMA, ","}, {KC_SEMICOLON, ";"}, {KC_KP_1, "<Kp1>"}, {KC_MINUS, "-"}, {KC_LANGUAGE_1, "<Lang1>"}};
        if (names.count(k)) return names.at(k);
        if (k >= KC_A && k <= KC_Z) return std::string(1, static_cast<char>('a' + k - KC_A));
        return std::string(1, "1234567890"[k - KC_1]);
    }

    uint8_t     mods_ = 0;
    std::string keys_;
    int64_t     hex_ = -1;
};
