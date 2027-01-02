// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The simulated keyboard as the page uses it: starts it, presses its keys, and talks to it as
// the host app does (raw HID commands, polyhost/device/command_ids.py).

import {PolyKybd} from './polykybd-sim.js';

const CMD = {LANGUAGE: 9, OVERLAY_ON: 11, OVERLAY_OFF: 12, UNICODE_MODE: 20};
export const KEY = {SHIFT: 0, FN: 1, LANGUAGE: 2, EMOJI: 3, NUMBERS: 4, LETTERS: 5};
const letters = (v) => String.fromCharCode(v >>> 24, v >> 16 & 255, v >> 8 & 255, v & 255);

export class Board {
    /** files: {name: Uint8Array}; packs: [{file, offset}] */
    constructor(createHalf, files, packs, scene) {
        Object.assign(this, {createHalf, files, packs, scene, held: new Map(), latched: new Set(), events: [], queue: [], hooks: {}});
        this.module = WebAssembly.compile(files['polykybd-sim.wasm']);
    }

    make(hooks) {
        return PolyKybd.create(this.createHalf, {
            instantiateWasm: (imports, done) => { this.module.then((m) => WebAssembly.instantiate(m, imports).then((i) => done(i, m))); return {}; },
        }, hooks);
    }

    /** Switches the keyboard on. first: as out of the box, with the greeting and the tutorial. */
    async start(first = false) {
        if (!first && !this.saved) {                // once: mark the greeting as seen, like a used keyboard
            const kb = await this.make({});
            kb.boot();
            for (const h of kb.halves) h.m._sim_skip_first_run();
            this.saved = kb.save();
        }
        const kb = await this.make({onReport: (kind, bytes) => this.hooks.onReport?.(kind, bytes), onReset: () => this.hooks.onReset?.()});
        if (!first) kb.restore(this.saved);
        for (const p of this.packs) kb.installFontPack(p.offset, this.files[p.file]);
        kb.boot();
        this.held.clear();
        this.events.length = this.queue.length = 0;
        this.latched.clear();
        for (const k of this.scene.keys) {
            k.panel = kb.panelOfKey(k.row, k.col);
            k.led = kb.left.m._sim_led_of_key(k.row, k.col);
            k.led = k.led === 255 ? -1 : k.led % 36;
            this.scene.press(k.row, k.col, false);
        }
        this.kb = kb;
        this.app = null;
        if (!first) { this.command(CMD.UNICODE_MODE, 0, 1); kb.run(1200); }     // types emoji the Linux way
        // where the keys of a real keyboard are on this keymap
        this.usage = new Map();
        for (const k of this.scene.keys) {
            k.code = kb.left.m._sim_base_keycode(k.row, k.col);
            if (k.code > 3 && k.code < 0x100 && !this.usage.has(k.code)) this.usage.set(k.code, k);
        }
        this.scene.update(kb);
    }

    command(...bytes) { this.kb.rawHid([0x50, ...bytes]); }

    find(what) {
        const i = this.kb.left.m._sim_find_key(what);
        return i < 0 ? null : this.scene.byMatrix.get(i);
    }

    /** A key that works while it is held: a modifier or a layer key. */
    isHold(k) { return (k.code >= 0xe0 && k.code <= 0xe7) || (k.code >= 0x5220 && k.code < 0x5240); }

    /** who: the finger, button or real key that holds it. time: of the event, in ms. */
    down(k, who, time = performance.now()) {
        if (this.held.has(who)) return;
        this.held.set(who, {k, at: time, was: this.latched.delete(k)});
        this.set(k, true);
        this.hooks.onKey?.(k, true);
    }

    /** latch: a short tap on Shift or Fn keeps it down until the next key. */
    up(who, latch = false, time = performance.now()) {
        const h = this.held.get(who);
        if (!h) return;
        this.held.delete(who);
        if (latch && this.isHold(h.k) && !h.was && time - h.at < 350) { this.latched.add(h.k); return; }
        if (![...this.held.values()].some((o) => o.k === h.k)) this.set(h.k, false);
        if (!this.isHold(h.k)) {
            for (const k of this.latched) this.set(k, false);
            this.latched.clear();
        }
        this.hooks.onKey?.(h.k, false);
    }

    set(k, down) {
        this.events.push([k.row, k.col, down]);
        this.scene.press(k.row, k.col, down);
    }

    /** Every key up and the letters back. */
    home() {
        this.releaseAll();
        this.kb.left.m._sim_home();
    }

    releaseAll() {
        for (const who of [...this.held.keys()]) this.up(who);
        for (const k of this.latched) this.set(k, false);
        this.latched.clear();
    }

    run(ms) {
        // One key change at a time, each long enough for the firmware's debounce: a slow page
        // gets a press and its release in one frame.
        while (this.events.length && ms > 0) {
            this.kb.key(...this.events.shift());
            this.kb.run(12);
            ms -= 12;
        }
        if (ms > 0) this.kb.run(ms);
        if (this.queue.length) {                   // a program's images: as fast as USB brings them, 1 ms each
            for (let n = Math.ceil(ms); n && this.queue.length; --n) this.kb.rawHid(this.queue.shift());
        }
    }

    get language() { return letters(this.kb.left.m._sim_language()); }
    set language(code) { this.command(CMD.LANGUAGE, ...[...code].map((c) => c.charCodeAt(0))); }
    get languages() {
        const m = this.kb.left.m;
        return Array.from({length: m._sim_language_count()}, (_, i) => letters(m._sim_language_at(i)));
    }
    get layer() { return this.kb.left.m._sim_layer(); }

    /** The program in front on the computer: its images go to the keycaps, as from the host app. */
    program(name) {
        this.app = name;
        this.queue = [];
        if (!name) { this.command(CMD.OVERLAY_OFF, 1); return; }
        const b = this.files[`${name}.hid`];
        for (let i = 0; i < b.length; i += 64) this.queue.push(b.subarray(i, i + 64));
    }

    character(k, shift, altgr, caps) { return this.kb.left.m._sim_character(k, shift ? 1 : 0, altgr ? 1 : 0, caps ? 1 : 0); }
    leds(bits) { this.kb.left.m._sim_host_leds(bits); }
}
