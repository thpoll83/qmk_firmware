// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The page: loads the files, runs the clock, and connects pointer, keyboard and panel to the
// simulated PolyKybd. Files: polykybd-sim.js (the two halves), board.js (the keyboard as the
// host app sees it), computer.js (USB reports to text), scene.js (3D), lessons.js.

import createHalf from './polykybd-sim.mjs';
import {Board} from './board.js';
import {Computer, USAGE} from './computer.js';
import {LESSONS} from './lessons.js';
import {Scene} from './scene.js';

const $ = (id) => document.getElementById(id);
const canvas = $('keyboard');
const still = matchMedia('(prefers-reduced-motion: reduce)');
const LANGUAGES = ['enUS', 'deDE', 'frFR', 'esES', 'plPL', 'ukUA', 'elGR', 'trTR', 'heIL', 'arSA', 'hiIN', 'thTH', 'koKR', 'jaJP'];

// ---- loading ----
async function load() {
    const manifest = await (await fetch('manifest.json')).json();
    const total = manifest.files.reduce((s, f) => s + f.size, 0);
    let got = 0;
    const files = {};
    await Promise.all(manifest.files.map(async ({name, path, size, base64}) => {
        const r = await fetch(path);
        if (!r.ok) throw new Error(`${path}: ${r.status}`);
        const buf = new Uint8Array(size);
        let n = 0;
        for (const rd = r.body.getReader(); ;) {
            const {done, value} = await rd.read();
            if (done) break;
            buf.set(value, n);
            n += value.length;
            got += value.length;
            $('loading-bar').value = got / total;
        }
        files[name] = base64 ? Uint8Array.from(atob(JSON.parse(new TextDecoder().decode(buf))), (c) => c.charCodeAt(0)) : buf;
    }));
    return {manifest, files};
}

let scene, board, computer, lesson = null;

async function main() {
    const {manifest, files} = await load();
    $('loading-text').textContent = 'Starting the firmware';
    scene = await Scene.create(canvas, files);
    board = new Board(createHalf, files, manifest.packs, scene);
    computer = new Computer((...a) => board.character(...a), (bits) => board.leds(bits), showText);
    board.hooks = {onReport: (kind, bytes) => computer.report(kind, bytes), onKey, onReset: () => setTimeout(() => board.start())};
    await board.start();
    $('loading').remove();
    $('dock').hidden = false;
    $('about').textContent = `${matchMedia('(pointer: coarse)').matches ? 'Tap a key.' : 'Click a key or type on your keyboard.'} Runs firmware ${board.kb.version}.`;
    fillLanguages();
    for (const l of LESSONS) {
        const b = document.createElement('button');
        b.type = 'button';
        b.id = `lesson-${l.id}`;
        b.textContent = l.name;
        b.onclick = () => openLesson(l);
        $('lessons').append(b);
    }
    showText(computer);
    new ResizeObserver(resize).observe(canvas);
    resize();
    requestAnimationFrame(tick);
    window.polykybd = {scene, board, computer, stats};       // for the tests and the curious
}

// ---- the clock ----
const stats = {frames: 0, drawn: 0, sim: 0, draw: 0};
let before = 0;
function tick(now) {
    requestAnimationFrame(tick);
    const dt = Math.min(now - before, 100);
    before = now;
    if (!board.kb) return;
    const a = performance.now();
    board.run(dt);
    scene.update(board.kb, now);
    const b = performance.now();
    scene.still = still.matches;
    if (scene.frame(dt)) ++stats.drawn;
    ++stats.frames;
    stats.sim += b - a;
    stats.draw += performance.now() - b;
    if (lesson) checkLesson();
    const code = board.language;
    if ($('language').value !== code) $('language').value = code;
    pace(dt);
}

// A phone that cannot keep up gets a coarser picture before it gets a slow one. When that does
// not help (a browser that draws 30 frames a second to save power), the fine picture comes back.
const quality = {sum: 0, n: 0, before: 0, done: false};
function pace(dt) {
    const q = quality;
    if (q.done || dt >= 100) return;
    q.sum += dt;
    if (++q.n < 90) return;
    const mean = q.sum / q.n;
    q.sum = q.n = 0;
    if (q.before && mean > q.before * .85) { scene.pixelRatio = q.ratio; q.done = true; }
    else if (mean > 21 && scene.pixelRatio > 1) { q.before = mean; q.ratio = scene.pixelRatio; scene.pixelRatio = Math.max(1, scene.pixelRatio - .5); }
    else return;
    resize();
}

function resize() {
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (!w || !h) return;
    const title = document.querySelector('header'), top = title.offsetTop + title.offsetHeight;
    scene.resize(w, h, {top: w > h && h < 400 ? top - 24 : top + 4, bottom: h < 400 ? 6 : 24, side: Math.min(24, w * .03)});
}

// ---- the computer's text ----
function showText(c) {
    const out = $('typed'), span = document.createElement('span');
    out.textContent = '';
    out.classList.toggle('empty', !c.text);
    span.textContent = c.text ? c.text.slice(-80).replaceAll('\n', '⏎').replaceAll('\t', '  ') : 'What you type arrives here';
    out.append(span);
    if (c.text) out.append(document.createElement('i'));
    out.classList.toggle('long', out.scrollWidth > out.clientWidth || span.offsetWidth > out.clientWidth - 6);
    $('last').textContent = c.last;
}
$('clear').onclick = () => computer.clear();

// ---- language and program ----
function fillLanguages() {
    const lang = new Intl.DisplayNames(['en'], {type: 'language'}), place = new Intl.DisplayNames(['en'], {type: 'region'});
    const name = (code) => {
        const l = code.slice(0, 2), r = code.slice(2);
        try {
            const a = lang.of(l), b = place.of(r);
            return a === l || b === r ? null : `${a} (${b})`;
        } catch { return null; }
    };
    const all = board.languages.map((code) => [code, name(code) ?? `${code.slice(0, 2)}-${code.slice(2)}`]);
    const group = (label, list) => {
        const g = document.createElement('optgroup');
        g.label = label;
        g.append(...list.map(([code, text]) => new Option(text, code)));
        $('language').append(g);
    };
    const some = LANGUAGES.map((c) => all.find(([code]) => code === c)).filter(Boolean);
    group('Selection', some);
    group(`All ${all.length}`, all.filter((e) => !some.includes(e)).sort((a, b) => a[1].localeCompare(b[1])));
}
$('language').onchange = (e) => { board.language = e.target.value; canvas.focus(); };
$('program').onchange = (e) => { board.program(e.target.value); canvas.focus(); };

// ---- lessons ----
const ui = {program(name) { $('program').value = name; if (board.app !== (name || null) && (name || board.app)) board.program(name); }};
async function openLesson(l) {
    board.home();
    computer.clear();
    lesson = {l, step: -1, seen: {}};
    $('lessons').hidden = true;
    $('lesson').hidden = false;
    if (l.first) await board.start(true);
    nextStep();
    canvas.focus();
}
function nextStep() {
    const s = lesson.l.steps[++lesson.step];
    if (!s) return closeLesson();
    lesson.seen = {language: board.language, text: computer.text};
    $('lesson-text').textContent = s.text;
    $('lesson-next').textContent = lesson.step === lesson.l.steps.length - 1 ? 'Done' : 'Next';
    $('lesson-next').hidden = !!lesson.l.first;
    lesson.key = s.key === undefined ? null : board.find(s.key);
    s.enter?.(board, ui);
    scene.highlight(lesson.key);
}
function checkLesson() {
    const s = lesson.l.steps[lesson.step];
    lesson.seen.typed = computer.text.length > (lesson.seen.text?.length ?? 0);
    if (s?.done?.(board, lesson.key, lesson.seen)) nextStep();
}
async function closeLesson() {
    const {l} = lesson;
    lesson = null;
    scene.highlight(null);
    $('lesson').hidden = true;
    $('lessons').hidden = false;
    board.home();
    l.leave?.(board, ui);
    if (l.first) await board.start();
    $(`lesson-${l.id}`).focus({preventScroll: true});
}
function onKey(k, down) {
    if (!lesson || down || board.isHold(k)) return;
    if (!lesson.key || lesson.key === k) lesson.seen.pressed = true;
}
$('lesson-next').onclick = nextStep;
$('lesson-close').onclick = closeLesson;

// ---- mouse and fingers: on a key it presses, beside the keys it turns the keyboard ----
const pointers = new Map();
const at = (e) => { const r = canvas.getBoundingClientRect(); return [e.clientX - r.left, e.clientY - r.top]; };
canvas.addEventListener('pointerdown', (e) => {
    if (!board?.kb) return;
    canvas.focus({preventScroll: true});
    canvas.setPointerCapture(e.pointerId);
    const [x, y] = at(e), key = e.button ? null : scene.pick(x, y);
    pointers.set(e.pointerId, {x, y, key, x0: x, y0: y});
    if (key) board.down(key, `p${e.pointerId}`, e.timeStamp);
    else canvas.classList.add('turning');
});
canvas.addEventListener('pointermove', (e) => {
    const p = pointers.get(e.pointerId), [x, y] = at(e);
    if (!p) { if (scene && e.pointerType === 'mouse') canvas.classList.toggle('on-key', !!scene.pick(x, y)); return; }
    const two = pointers.size === 2 ? [...pointers.values()] : null;
    if (two) {
        // Two fingers that move are a zoom, two that rest are two keys.
        const moved = two.some((q) => Math.hypot(q.x - q.x0, q.y - q.y0) > 14);
        if (moved && !pointers.pinch) { pointers.pinch = true; board.releaseAll(); }
        if (pointers.pinch) {
            const other = two.find((q) => q !== p), d0 = Math.hypot(p.x - other.x, p.y - other.y), d1 = Math.hypot(x - other.x, y - other.y);
            zoom(d1 / Math.max(d0, 1));
            move((x - p.x) / 2, (y - p.y) / 2);
        }
    } else if (!p.key && !pointers.pinch) {
        if (e.buttons & 6 || e.shiftKey) move(x - p.x, y - p.y);
        else turn(x - p.x, y - p.y);
    }
    p.x = x;
    p.y = y;
});
for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
    canvas.addEventListener(type, (e) => {
        if (!pointers.delete(e.pointerId)) return;
        board.up(`p${e.pointerId}`, type === 'pointerup', e.timeStamp);
        if (!pointers.size) { pointers.pinch = false; canvas.classList.remove('turning'); }
    });
}
canvas.addEventListener('contextmenu', (e) => e.preventDefault());
canvas.addEventListener('wheel', (e) => { e.preventDefault(); if (scene) zoom(Math.exp(-e.deltaY * (e.deltaMode ? .05 : .0015))); }, {passive: false});

const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
function touched() { scene.dirty = true; $('reset-view').hidden = false; }
function turn(dx, dy) {
    const g = scene.goal;
    g.az = clamp(g.az - dx * .25, -75, 75);
    g.el = clamp(g.el + dy * .25, 14, 89);
    touched();
}
function zoom(f) { const g = scene.goal; g.zoom = clamp(g.zoom * f, .6, 6); if (g.zoom <= 1) g.x = g.y = 0; touched(); }
function move(dx, dy) {
    const g = scene.goal;
    g.x = clamp(g.x - dx * scene.mmPerPx, -220, 220);
    g.y = clamp(g.y + dy * scene.mmPerPx, -170, 170);
    touched();
}
$('reset-view').onclick = () => { scene.home(); $('reset-view').hidden = true; canvas.focus(); };

// ---- the visitor's own keyboard ----
const inPanel = (e) => e.target instanceof HTMLSelectElement || (e.target instanceof HTMLButtonElement && ['Enter', 'Space', 'Escape'].includes(e.code));
addEventListener('keydown', (e) => {
    if (!board?.kb || inPanel(e)) return;
    const k = board.usage.get(USAGE[e.code]);
    if (!k) return;                                            // Tab too: it moves the focus
    if (!(e.ctrlKey || e.metaKey) || e.code.startsWith('Control')) e.preventDefault();   // browser shortcuts still work
    if (!e.repeat) board.down(k, e.code);
});
addEventListener('keyup', (e) => {
    board?.up(e.code);
    if (e.code.startsWith('Meta')) releaseKeys();              // macOS sends no keyup for keys held with Cmd
});
const releaseKeys = () => { if (board?.kb) board.releaseAll(); };
addEventListener('blur', releaseKeys);
document.addEventListener('visibilitychange', releaseKeys);

main().catch((e) => {
    console.error(e);
    $('loading-text').textContent = `The simulator could not start: ${e.message}`;
    $('loading-bar').hidden = true;
});
