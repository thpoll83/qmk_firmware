// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The whole keyboard: two halves (polykybd-sim.wasm, one instance each) and the split cable
// between them. No drawing and no DOM here; the page and the node test both use it.

export const KEY_W = 72, KEY_H = 40, PANELS = 40, STATUS_W = 128, STATUS_H = 64, LEDS = 36;
export const REPORT = {KEYBOARD: 1, NKRO: 2, MOUSE: 3, EXTRA: 4, RAW: 5, MIDI: 6, SERIAL: 7};

/** A font pack (base/fontpack.h, fonts/fontpack.py) moved to memory address `base`. */
function rebasePack(bytes, base) {
    const out = bytes.slice(), v = new DataView(out.buffer);
    const count = v.getUint32(12, true), table = v.getUint32(16, true), old = v.getUint32(28, true);
    if (String.fromCharCode(...out.subarray(0, 4)) !== 'PlyF') throw new Error('not a font pack');
    for (let i = 0; i < count; ++i) {
        for (const at of [table + i * 20, table + i * 20 + 4]) v.setUint32(at, (v.getUint32(at, true) - old + base) >>> 0, true);
    }
    v.setUint32(28, base, true);
    return out;
}

class Half {
    constructor(m) {
        this.m = m;
        this.heap = m.HEAPU8;
        this.pixels = this.view(m._sim_pixels(), PANELS * KEY_W * KEY_H);
        this.status = this.view(m._sim_status_pixels(), STATUS_W * STATUS_H);
        this.contrast = this.view(m._sim_contrast(), PANELS + 1);
        this.leds = this.view(m._sim_leds(), LEDS * 3);
        this.flash = this.view(m._sim_flash(), 8 << 20);
    }
    view(ptr, len) { return this.heap.subarray(ptr, ptr + len); }
}

export class PolyKybd {
    /** createHalf: the default export of polykybd-sim.mjs. options: passed to it (wasmBinary,
     *  instantiateWasm). hooks: onReport(kind, bytes), onLog(half, line), onReset(half). */
    static async create(createHalf, options = {}, hooks = {}) {
        const kb = new PolyKybd();
        kb.hooks = hooks;
        kb.halves = await Promise.all(['left', 'right'].map(async (name) => {
            const m = await createHalf({
                ...options,
                onSplitTransaction: (id) => kb.transaction(id),
                onReport: (kind, bytes) => hooks.onReport?.(kind, bytes),
                onReset: () => hooks.onReset?.(name),
                print: (line) => hooks.onLog?.(name, line),
            });
            return new Half(m);
        }));
        [kb.left, kb.right] = kb.halves;
        for (const h of kb.halves) h.flash.fill(0xFF);
        return kb;
    }

    /** The master's transaction `id`: its request goes to the other half, the reply comes back. */
    transaction(id) {
        const a = this.left, b = this.right;
        if (!b.booted) return 0;
        let n = a.m._sim_split_size(id, 0);
        if (n) b.heap.set(a.view(a.m._sim_split_buffer(id, 0), n), b.m._sim_split_buffer(id, 0));
        if (!b.m._sim_split_receive(id)) return 0;
        n = a.m._sim_split_size(id, 1);
        if (n) a.heap.set(b.view(b.m._sim_split_buffer(id, 1), n), a.m._sim_split_buffer(id, 1));
        return 1;
    }

    /** Puts a font-pack bundle (fonts/generated/bundles) into both halves' flash. A bundle holds the
     *  flash addresses of its glyphs, so it is moved to where this flash is in memory. */
    installFontPack(offset, bytes) {
        for (const h of this.halves) {
            const at = h.m._sim_flash() + offset;
            h.flash.set(rebasePack(bytes, at), offset);
            const crc = h.m._sim_crc32(at + 32, bytes.length - 32) >>> 0;
            new DataView(h.heap.buffer).setUint32(at + 24, crc, true);
        }
    }

    /** The saved settings of both halves, for restore(). */
    save() { return this.halves.map((h) => h.flash.slice(h.m._sim_eeprom_base(), h.m._sim_eeprom_base() + h.m._sim_eeprom_size())); }
    restore(saved) { saved.forEach((s, i) => this.halves[i].flash.set(s, this.halves[i].m._sim_eeprom_base())); }

    boot() {
        // The slave first: the master talks to it while it starts.
        for (const h of [this.right, this.left]) { h.m._sim_boot(h === this.left ? 1 : 0); h.booted = true; }
        this.time = Math.max(this.left.m._sim_now(), this.right.m._sim_now());
    }

    /** Moves both halves `ms` forward, in slices so the split link stays in step. */
    run(ms, slice = 4) {
        for (const end = this.time + ms; this.time < end;) {
            this.time = Math.min(end, this.time + slice);
            this.right.m._sim_run(this.time);
            this.left.m._sim_run(this.time);
        }
    }

    /** row 0..9 (5..9: the right half), col 0..7: the firmware's matrix. */
    key(row, col, down) { (row < 5 ? this.left : this.right).m._sim_key(row % 5, col, down ? 1 : 0); }
    /** The display of a key: its image index in pixels (0..39 left, 40..79 right), or -1. */
    panelOfKey(row, col) {
        const i = (row < 5 ? this.left : this.right).m._sim_panel_of_key(row % 5, col);
        return i === 255 ? -1 : i + (row < 5 ? 0 : PANELS);
    }
    rawHid(bytes) {
        const m = this.left.m, p = m._sim_raw_buffer();
        this.left.heap.fill(0, p, p + 64);
        this.left.heap.set(bytes, p);
        m._sim_raw_receive();
    }
    get version() { return this.left.m.UTF8ToString(this.left.m._sim_fw_version()); }
    get protocol() { return this.left.m._sim_protocol(); }
}
