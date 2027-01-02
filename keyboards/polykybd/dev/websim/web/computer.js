// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The computer at the other end of the USB cable: it turns keyboard reports into text, as a
// Linux desktop does that is set to the keyboard's language. It knows key numbers only, so a
// wrong report shows as wrong text.

const ENTER = 0x28, ESC = 0x29, BACKSPACE = 0x2a, TAB = 0x2b, SPACE = 0x2c, CAPS = 0x39;
const CTRL = 0x11, SHIFT = 0x22, ALT = 0x04, GUI = 0x88, ALTGR = 0x40;
const NAMES = {
    [ENTER]: 'Enter', [ESC]: 'Esc', [BACKSPACE]: 'Backspace', [TAB]: 'Tab', [SPACE]: 'Space', [CAPS]: 'Caps Lock',
    0x46: 'Print', 0x47: 'Scroll Lock', 0x48: 'Pause', 0x49: 'Insert', 0x4a: 'Home', 0x4b: 'Page Up', 0x4c: 'Delete', 0x4d: 'End', 0x4e: 'Page Down',
    0x4f: 'Right', 0x50: 'Left', 0x51: 'Down', 0x52: 'Up', 0x53: 'Num Lock', 0x65: 'Menu',
};
const PAD = '/*-+\n1234567890.';

export class Computer {
    /** character(key, shift, altgr, caps): what the active layout makes of a key, 0 = nothing. */
    constructor(character, setLeds, onChange) {
        Object.assign(this, {character, setLeds, onChange, text: '', last: '', mods: 0, keys: [], caps: false, hex: null});
    }

    report(kind, bytes) {
        if (kind !== 1 && kind !== 2) return;
        const mods = bytes[0];
        const keys = kind === 1 ? [...bytes.slice(2)].filter((k) => k > 3)
            : [...bytes.slice(1)].flatMap((b, i) => [0, 1, 2, 3, 4, 5, 6, 7].filter((n) => b >> n & 1).map((n) => i * 8 + n));
        const fresh = keys.filter((k) => !this.keys.includes(k));
        const newMods = mods & ~this.mods;
        this.mods = mods;
        this.keys = keys;
        if (newMods && !fresh.length && this.hex === null) this.last = this.held(mods).join(' + ');
        for (const k of fresh) this.press(k);
        this.onChange(this);
    }

    held(m) {
        return [[CTRL, 'Ctrl'], [GUI, 'Super'], [ALT, 'Alt'], [ALTGR, 'AltGr'], [SHIFT, 'Shift']].filter(([bit]) => m & bit).map(([, name]) => name);
    }

    press(k) {
        const m = this.mods, shift = !!(m & SHIFT), altgr = !!(m & ALTGR);
        // Ctrl+Shift+U, a number, Space: how Linux takes a character that no key has.
        if (k === 0x18 && m & CTRL && shift) { this.hex = ''; return; }
        if (this.hex !== null) {
            const digit = k >= 0x1e && k <= 0x27 ? (k - 0x1d) % 10 : k >= 4 && k <= 9 ? k + 6 : -1;
            if (digit >= 0) { this.hex += digit.toString(16); return; }
            const code = parseInt(this.hex, 16);
            if (code && code < 0x110000) {
                this.type(String.fromCodePoint(code));
                this.last = `Ctrl + Shift + U, ${this.hex}, ${k === ENTER ? 'Enter' : 'Space'}`;
            }
            this.hex = null;
            return;
        }
        const code = k <= 0x38 && k !== SPACE && (k < ENTER || k > SPACE) ? this.character(k, shift, altgr, this.caps) : 0;
        const char = code && !(code >= 0xe000 && code <= 0xf8ff) && code < 0xf0000 ? String.fromCodePoint(code) : '';
        const name = NAMES[k] ?? (k >= 0x3a && k <= 0x45 ? `F${k - 0x39}` : k >= 0x68 && k <= 0x73 ? `F${k - 0x5b}`
            : k >= 0x54 && k <= 0x63 ? `Keypad ${PAD[k - 0x54].replace('\n', 'Enter')}` : char.toUpperCase() || `key ${k}`);
        this.last = [...this.held(m), name].join(' + ');
        if (m & (CTRL | GUI | ALT)) return;                  // a shortcut, no text
        if (k === CAPS) { this.caps = !this.caps; this.setLeds(this.caps ? 2 : 0); }
        else if (k === BACKSPACE) this.text = [...this.text].slice(0, -1).join('');
        else if (k === ENTER || k === 0x58) this.type('\n');
        else if (k === TAB) this.type('\t');
        else if (k === SPACE) this.type(' ');
        else if (k >= 0x54 && k <= 0x63) this.type(PAD[k - 0x54]);
        else this.type(char);
    }

    type(s) { this.text = (this.text + s).slice(-400); }
    clear() { this.text = ''; this.last = ''; this.onChange(this); }
}

/** KeyboardEvent.code -> USB key number. */
export const USAGE = (() => {
    const u = {};
    for (let i = 0; i < 26; ++i) u['Key' + String.fromCharCode(65 + i)] = 4 + i;
    for (let i = 0; i < 10; ++i) u['Digit' + (i + 1) % 10] = 0x1e + i;
    for (let i = 1; i <= 12; ++i) u['F' + i] = 0x39 + i;
    return Object.assign(u, {
        Enter: ENTER, Escape: ESC, Backspace: BACKSPACE, Space: SPACE, Minus: 0x2d, Equal: 0x2e, BracketLeft: 0x2f, BracketRight: 0x30,
        Backslash: 0x31, Semicolon: 0x33, Quote: 0x34, Backquote: 0x35, Comma: 0x36, Period: 0x37, Slash: 0x38, CapsLock: CAPS, IntlBackslash: 0x64,
        Insert: 0x49, Home: 0x4a, PageUp: 0x4b, Delete: 0x4c, End: 0x4d, PageDown: 0x4e, ArrowRight: 0x4f, ArrowLeft: 0x50, ArrowDown: 0x51, ArrowUp: 0x52,
        ContextMenu: 0x65, ControlLeft: 0xe0, ShiftLeft: 0xe1, AltLeft: 0xe2, MetaLeft: 0xe3, ControlRight: 0xe4, ShiftRight: 0xe5, AltRight: 0xe6, MetaRight: 0xe7,
    });
})();
