// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The short lessons under the keyboard. A step has a text, the key to press (the page draws a
// ring around it), what the page does when the step opens (`enter`), and a test that ends the
// step by itself (`done`). Without `done` the visitor goes on with the button.

import {KEY} from './board.js';

const held = (b, k) => [...b.held.values()].some((h) => h.k === k) || b.latched.has(k);

export const LESSONS = [
    {
        id: 'shift', name: 'Shift', steps: [
            {text: 'Every keycap is a small display. Press Shift and watch the letters and numbers.', key: KEY.SHIFT, done: (b, k) => held(b, k)},
            {text: 'The keycaps now show what Shift types. A short tap keeps Shift down until the next key. Press any letter.', done: (b, _, s) => s.typed},
            {text: 'The line above shows what arrived at the computer. Ctrl, Alt and Super change the keycaps in the same way.'},
        ],
    },
    {
        id: 'layers', name: 'Layers', steps: [
            {text: 'A layer gives every key a second job. Fn opens the function layer. Press it.', key: KEY.FN, done: (b, k) => held(b, k)},
            {text: 'F1 to F12 and the media keys are on the keycaps now. You see each function, so there is nothing to memorise. Press one.', done: (b, _, s) => s.pressed},
            {text: 'The same works for numbers. Press Nm for a number pad under your right hand.', key: KEY.NUMBERS, done: (b, k) => held(b, k)},
            {text: 'You can change all layers in the host app. The keycaps follow your keymap.'},
        ],
    },
    {
        id: 'languages', name: 'Languages', steps: [
            {text: 'The globe key opens the language list. Press it.', key: KEY.LANGUAGE, done: (b, _, s) => s.pressed},
            {text: 'The top row has the regions, the keys below the flags. Press a flag and the keycaps change to that layout.', done: (b, _, s) => b.language !== s.language},
            {text: 'Type something. The computer above is set to the same language, so it gets what the keycaps show. The list below the line has all languages.'},
        ],
    },
    {
        id: 'programs', name: 'Programs', steps: [
            {text: 'The host app tells the keyboard which program is in front. This is GIMP: each tool is on the key that selects it.', enter: (b, ui) => ui.program('gimp')},
            {text: 'Press Shift for the tools behind Shift.', key: KEY.SHIFT, enter: (b, ui) => ui.program('gimp'), done: (b, k) => held(b, k)},
            {text: 'Now Blender, in mesh edit mode. The host app has such images for many programs, and you can draw your own.', enter: (b, ui) => { b.releaseAll(); ui.program('blender'); }},
        ], leave: (b, ui) => ui.program(''),
    },
    {
        id: 'emoji', name: 'Emoji', steps: [
            {text: 'The smiley key opens the emoji keyboard. Press it.', key: KEY.EMOJI, done: (b, _, s) => s.pressed},
            {text: 'The top row has the groups, the keys below the emoji. Press one to type it. “Base” brings the letters back.', done: (b, _, s) => s.typed},
            {text: 'The emoji is in the line above. The keyboard typed its character number, so the computer needs no emoji window.'},
        ],
    },
    {
        id: 'first', name: 'First start', first: true, steps: [
            {text: 'A new keyboard greets you like this, then teaches itself on its own keycaps. Follow what the keys say. Close this to get back.'},
        ],
    },
];
