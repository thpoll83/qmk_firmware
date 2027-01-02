// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The keyboard in 3D. Each part is one mesh drawn once for all its keys (instancing), and
// all 72 keycap displays and both status panels share one texture, so a frame is about 40
// draw calls. Nothing is drawn while nothing changes.
//
// Units are the board's: millimetres, z up (render/export_sim.py in the PolyKybd repo).

import * as THREE from 'three';
import {GLTFLoader} from './vendor/loaders/GLTFLoader.js';
import {KEY_W, KEY_H, PANELS, STATUS_W, STATUS_H} from './polykybd-sim.js';

const TRAVEL = 3.4;                       // mm a key goes down
const ACCENT = 0x1f5fd6;

// The display texture: 80 cells of 80x48 (72x40 and a black margin), then the status panels.
const CELL_W = KEY_W + 8, CELL_H = KEY_H + 8, COLS = 10, ROWS = 8;
const ATLAS_W = COLS * CELL_W, ATLAS_H = ROWS * CELL_H + STATUS_H + 16;
const cellX = (i) => (i < 80 ? (i % COLS) * CELL_W + 4 : 8 + (i - 80) * (STATUS_W + 16));
const cellY = (i) => (i < 80 ? Math.floor(i / COLS) * CELL_H + 4 : ROWS * CELL_H + 8);

const ATLAS_GLSL = /* glsl */`
uniform sampler2D atlas;
// uv 0..1 over the lit area (origin bottom left) of the image at \`cell\`, \`size\` pixels big.
// Close up each OLED pixel keeps its edges; far away the mip levels average them.
float oled(vec2 uv, vec2 cell, vec2 size) {
    if (uv.x < 0. || uv.y < 0. || uv.x > 1. || uv.y > 1.) return 0.;
    vec2 p = vec2(uv.x, 1. - uv.y) * size;
    vec2 w = max(fwidth(p), vec2(1e-4));
    vec2 f = floor(p + .5);
    vec2 q = f + clamp((p - f) / w, -.5, .5);
    float lod = clamp(log2(max(w.x, w.y)), 0., 2.);
    return textureLod(atlas, (cell + mix(p, q, step(max(w.x, w.y), 1.))) / vec2(${ATLAS_W}., ${ATLAS_H}.), lod).r;
}`;

export class Scene {
    /** files: {name: Uint8Array} with the output of export_sim.py. */
    static async create(canvas, files) {
        // glTF puts v = 0 at the top of a picture, three's planes at the bottom
        const picture = async (name, type, flip, srgb) => {
            const t = new THREE.Texture(await createImageBitmap(new Blob([files[name]], {type}), {imageOrientation: flip ? 'flipY' : 'none', premultiplyAlpha: 'none'}));
            t.flipY = false;
            t.colorSpace = srgb ? THREE.SRGBColorSpace : THREE.NoColorSpace;
            t.needsUpdate = true;
            return t;
        };
        const [glb, glass, flex, pl, pr, sl, sr] = await Promise.all([
            new GLTFLoader().parseAsync(files['polykybd-model.glb'].buffer, ''),
            picture('display_front.jpg', 'image/jpeg', true, true), picture('flex.jpg', 'image/jpeg', false, true),
            picture('plate_left.webp', 'image/webp', false), picture('plate_right.webp', 'image/webp', false),
            picture('shadow_left.png', 'image/png', true), picture('shadow_right.png', 'image/png', true)]);
        const model = JSON.parse(new TextDecoder().decode(files['polykybd-model.json']));
        return new Scene(canvas, model, glb.scene, {glass, flex, plate: [pl, pr], shadow: [sl, sr]});
    }

    constructor(canvas, model, parts, textures) {
        this.model = model;
        const r = this.renderer = new THREE.WebGLRenderer({canvas, antialias: true, alpha: false, powerPreference: 'high-performance'});
        r.toneMapping = THREE.NeutralToneMapping;
        r.setClearColor(0xffffff, 1);
        this.pixelRatio = Math.min(window.devicePixelRatio || 1, 2);
        this.scene = new THREE.Scene();
        this.scene.environment = this.studio();
        const sun = new THREE.DirectionalLight(0xffffff, .9);
        sun.position.set(-220, -260, 420);       // from the front, so no cap top mirrors it
        this.scene.add(sun, sun.target);
        this.camera = new THREE.PerspectiveCamera(26, 1, 50, 4000);
        this.camera.up.set(0, 0, 1);
        this.view = {az: 0, el: 58, zoom: 1, x: 0, y: 0};
        this.goal = {...this.view};
        this.build(parts, textures);
        this.dirty = true;
    }

    // The light around the keyboard: a white room, a bright soft box above the front, and a dark
    // card behind, which the flat cap tops mirror, so the displays read through them (studio.py).
    studio() {
        const room = new THREE.Scene();
        const box = (w, h, d, x, y, z, v) => {
            const m = new THREE.Mesh(new THREE.BoxGeometry(w, h, d), new THREE.MeshBasicMaterial({color: new THREE.Color(v, v, v), side: THREE.DoubleSide}));
            m.position.set(x, y, z);
            room.add(m);
        };
        box(20, 20, 20, 0, 0, 0, 0.55);
        box(20, 20, .1, 0, 0, -9.8, 0.9);
        box(19, 15, .2, 0, 2.2, 9.7, 0.02);       // the flat cap tops mirror this: black from above
        box(19, .2, 14, 0, 9.5, 3, 0.02);         // and this, seen from the front
        box(14, 2.6, .2, 0, -7.6, 9.4, 6);        // a long lamp at the front edge of the ceiling
        box(12, .2, 3, 0, -9.6, 5, 2.2);
        box(.2, 5, 4, -9.6, -3, 3, 2.6);
        box(.2, 5, 4, 9.6, -3, 3, 2.6);
        const pm = new THREE.PMREMGenerator(this.renderer);
        const env = pm.fromScene(room, 0.02).texture;
        pm.dispose();
        return env;
    }

    build(parts, tx) {
        const geo = {};
        parts.traverse((o) => { if (o.isMesh) geo[o.name] = o.geometry; });
        const keys = this.keys = this.model.keys.map((k, i) => ({...k, i, down: 0, target: 0}));
        const std = (o) => new THREE.MeshStandardMaterial(o);
        const mats = {
            case: std({color: 0x161618, roughness: .62, envMapIntensity: .55}),
            stem: std({color: 0x121214, roughness: .5, envMapIntensity: .6}),
            sw: std({color: 0xf0ead6, roughness: .5}), swb: std({color: 0xe8c458, roughness: .45}), swc: std({color: 0xe4ab32, roughness: .4}),
            body: std({color: 0x0a0a0c, roughness: .25}),
            flex: std({map: tx.flex, color: 0xc8c0b8, roughness: .45, side: THREE.DoubleSide}),
            resin: std({color: 0xe9edf2, roughness: .5}),
            glass: std({color: 0x050507, roughness: .1}),
            cap: this.capMaterial(),
        };
        this.halves = ['left', 'right'].map((side, h) => {
            const g = new THREE.Group();
            g.userData.side = side;
            const add = (name, mat) => { const m = new THREE.Mesh(geo[name], mat); g.add(m); return m; };
            add(`case_${side}`, mats.case);
            g.userData.hull = this.outline(geo[`case_${side}`], keys.filter((k) => k.half === side));
            add(`plate_${side}`, this.plateMaterial(tx.plate[h]));
            add(`diffuser_${side}`, mats.resin);
            add(`lid_${side}`, mats.case);
            add(`status_holder_${side}`, mats.case);
            add(`status_glass_${side}`, mats.glass);
            const [x0, y0, x1, y1] = this.model.shadow[side];
            const sh = new THREE.Mesh(new THREE.PlaneGeometry(x1 - x0, y1 - y0), new THREE.MeshBasicMaterial({map: tx.shadow[h], transparent: true, depthWrite: false, toneMapped: false}));
            sh.position.set((x0 + x1) / 2, (y0 + y1) / 2, 0);
            sh.renderOrder = -1;
            g.add(sh);
            this.scene.add(g);
            return g;
        });

        // the shared display texture
        this.atlas = new THREE.DataTexture(new Uint8Array(ATLAS_W * ATLAS_H), ATLAS_W, ATLAS_H, THREE.RedFormat);
        Object.assign(this.atlas, {minFilter: THREE.LinearMipmapLinearFilter, magFilter: THREE.LinearFilter, generateMipmaps: true, unpackAlignment: 1, needsUpdate: true});
        this.uniforms = {atlas: {value: this.atlas}};

        // the keys, one instanced mesh per part and half (each half moves as one)
        const d = this.model.display;
        const decal = new THREE.PlaneGeometry(d.x1 - d.x0, d.y1 - d.y0).translate((d.x0 + d.x1) / 2, (d.y0 + d.y1) / 2, d.z + .02);
        const spot = new THREE.PlaneGeometry(40, 40);
        this.parts = [];                  // {mesh, keys, moves}
        for (const [h, g] of this.halves.entries()) {
            const own = keys.filter((k) => k.half === g.userData.side);
            const inst = (geometry, mat, list, moves, order = 0) => {
                const m = new THREE.InstancedMesh(geometry, mat, list.length);
                m.instanceMatrix.setUsage(moves ? THREE.DynamicDrawUsage : THREE.StaticDrawUsage);
                m.frustumCulled = false;
                m.renderOrder = order;
                g.add(m);
                this.parts.push({mesh: m, keys: list, moves});
                return m;
            };
            inst(geo.switch_bottom, mats.swb, own, false);
            inst(geo.switch_top, mats.sw, own, false);
            inst(geo.switch_stem, mats.swc, own, true);
            inst(geo.flex, mats.flex, own, true);
            inst(geo.display, mats.body, own, true);
            for (const [name, wide] of [['1u', false], ['1u25', true]]) {
                const list = own.filter((k) => k.wide === wide);
                inst(geo[`stem_${name}`], mats.stem, list, true);
                const cap = inst(geo[`cap_${name}`], mats.cap, list, true, 3);
                cap.instanceColor = new THREE.InstancedBufferAttribute(new Float32Array(list.length * 3), 3).setUsage(THREE.DynamicDrawUsage);
                list.forEach((k, j) => { k.cap = cap.instanceColor; k.capSlot = j; });
            }
            const geoD = decal.clone();
            const cell = new Float32Array(own.length * 3);   // x, y, brightness
            own.forEach((k, j) => { cell[j * 3] = -1; k.slot = j; k.hi = h; });
            geoD.setAttribute('cell', new THREE.InstancedBufferAttribute(cell, 3).setUsage(THREE.DynamicDrawUsage));
            g.userData.cells = geoD.attributes.cell;
            inst(geoD, this.displayMaterial(tx.glass), own, true);
            const glow = inst(spot, this.glowMaterial(), own, false, 1);
            glow.instanceColor = new THREE.InstancedBufferAttribute(new Float32Array(own.length * 3), 3).setUsage(THREE.DynamicDrawUsage);
            g.userData.glow = glow;

            const [x0, y0, x1, y1, z] = this.model.status[g.userData.side];
            const st = new THREE.Mesh(new THREE.PlaneGeometry(x1 - x0, y1 - y0), this.statusMaterial(80 + h));
            st.position.set((x0 + x1) / 2, (y0 + y1) / 2, z + .03);
            g.add(st);
        }
        this.ring = new THREE.Mesh(this.ringGeometry(), new THREE.MeshBasicMaterial({color: ACCENT, transparent: true, depthTest: false, toneMapped: false}));
        this.ring.renderOrder = 9;
        this.ring.visible = false;
        this.scene.add(this.ring);
        for (const p of this.parts) p.keys.forEach((k, j) => this.place(p, k, j));
        this.byMatrix = new Map(keys.map((k) => [k.row * 8 + k.col, k]));
    }

    /** The points of a half that lie furthest out, for the camera distance. */
    outline(geometry, keys) {
        const p = geometry.attributes.position, pts = [], top = this.model.key_z + 18.7;
        for (let i = 0; i < p.count; ++i) pts.push(new THREE.Vector3().fromBufferAttribute(p, i));
        for (const k of keys) for (const x of [-8, 8]) for (const y of [-8, 8]) pts.push(new THREE.Vector3(k.x + x, k.y + y, top));
        const out = new Set(), d = new THREE.Vector3();
        for (let a = 0; a < 24; ++a) for (const z of [-1, 0, .5, 1.5]) {
            d.set(Math.cos(a * Math.PI / 12), Math.sin(a * Math.PI / 12), z);
            out.add(pts.reduce((best, q) => (q.dot(d) > best.dot(d) ? q : best)));
        }
        return [...out];
    }

    place(part, k, j) {
        const m = Scene.m ??= new THREE.Matrix4();
        m.makeRotationZ(k.rot * Math.PI / 180);
        if (part.mesh === this.halves[k.half === 'left' ? 0 : 1].userData.glow) {
            const a = k.rot * Math.PI / 180;              // the LED is 8.89 mm behind the switch
            m.setPosition(k.x - Math.sin(a) * 8.89, k.y + Math.cos(a) * 8.89, this.model.key_z + 5.06);
        } else {
            m.setPosition(k.x, k.y, this.model.key_z - (part.moves ? k.down * TRAVEL : 0));
        }
        part.mesh.setMatrixAt(j, m);
        part.mesh.instanceMatrix.needsUpdate = true;
    }

    // ---- materials ----
    plateMaterial(map) {
        map.anisotropy = 4;
        const m = new THREE.MeshStandardMaterial({color: 0xffffff, map, roughness: .5, metalness: .6, envMapIntensity: .9});
        m.onBeforeCompile = (s) => {     // red: white print, green: the shade under the keys
            s.fragmentShader = s.fragmentShader
                .replace('#include <map_fragment>', 'vec4 art = texture2D(map, vMapUv); diffuseColor.rgb = mix(vec3(.30,.305,.32), vec3(.86), art.r);')
                .replace('#include <metalnessmap_fragment>', 'float metalnessFactor = metalness * (1. - art.r);')
                .replace('#include <opaque_fragment>', 'outgoingLight *= art.g * art.g;\n#include <opaque_fragment>');
        };
        return m;
    }

    // Clear plastic without a second render pass: what the cap mirrors, plus the key's LED light,
    // which clear plastic carries to its edges and its sides.
    capMaterial() {
        const m = new THREE.MeshStandardMaterial({color: 0xffffff, roughness: .08, metalness: 0, transparent: true, depthWrite: false});
        m.onBeforeCompile = (s) => {
            s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vLed; varying float vSide;')
                .replace('#include <color_vertex>', 'vLed = instanceColor; vSide = 1. - smoothstep(.55, .95, normal.z);');
            s.fragmentShader = s.fragmentShader.replace('#include <common>', '#include <common>\nvarying vec3 vLed; varying float vSide;')
                .replace('#include <color_fragment>', '')
                .replace('#include <opaque_fragment>', `
                float shine = max(totalSpecular.r, max(totalSpecular.g, totalSpecular.b));
                float level = max(vLed.r, max(vLed.g, vLed.b));
                float edge = pow(1. - abs(dot(normal, normalize(vViewPosition))), 2.);
                float glow = level * vSide * (.5 + .28 * edge);
                float rim = vSide * (.13 + .12 * edge);
                vec3 light = totalSpecular + vLed / max(level, 1e-3) * glow + vec3(.8, .84, .9) * rim;
                float a = clamp(shine + glow + rim, 0., 1.);
                gl_FragColor = vec4(light / max(a, 1e-3), a);`);
        };
        return m;
    }

    displayMaterial(map) {
        const m = new THREE.MeshStandardMaterial({map, roughness: .22, metalness: 0, envMapIntensity: .5});
        const a = this.model.display.active;
        m.onBeforeCompile = (s) => {
            Object.assign(s.uniforms, this.uniforms);
            s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nattribute vec3 cell;\nvarying vec3 vCell;')
                .replace('#include <begin_vertex>', '#include <begin_vertex>\nvCell = cell;');
            s.fragmentShader = s.fragmentShader.replace('#include <common>', `#include <common>\nvarying vec3 vCell;\n${ATLAS_GLSL}`)
                .replace('#include <emissivemap_fragment>', `
                vec2 lit = (vMapUv - vec2(${a[0]}, ${a[1]})) / vec2(${(a[2] - a[0]).toFixed(5)}, ${(a[3] - a[1]).toFixed(5)});
                if (vCell.x >= 0.) totalEmissiveRadiance += vec3(.93, .97, 1.) * vCell.z * oled(lit, vCell.xy, vec2(${KEY_W}., ${KEY_H}.));`);
        };
        return m;
    }

    statusMaterial(i) {
        const m = new THREE.ShaderMaterial({
            uniforms: {...this.uniforms, level: {value: 1}},
            vertexShader: 'varying vec2 vUv; void main() { vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.); }',
            fragmentShader: `varying vec2 vUv; uniform float level; ${ATLAS_GLSL}
                void main() { gl_FragColor = vec4(vec3(.004) + vec3(.93, .97, 1.) * level * oled(vUv, vec2(${cellX(i)}., ${cellY(i)}.), vec2(${STATUS_W}., ${STATUS_H}.)), 1.);
                #include <colorspace_fragment>
                }`,
        });
        return m;
    }

    glowMaterial() {                      // an LED's light on the plate
        return new THREE.ShaderMaterial({
            transparent: true, depthWrite: false,
            vertexShader: 'varying vec2 vUv; varying vec3 vC; void main() { vUv = uv * 2. - 1.; vC = instanceColor; gl_Position = projectionMatrix * modelViewMatrix * instanceMatrix * vec4(position, 1.); }',
            fragmentShader: `varying vec2 vUv; varying vec3 vC; void main() {
                float r = length(vUv), level = max(vC.r, max(vC.g, vC.b));
                float core = smoothstep(.15, .03, r), g = pow(max(1. - r, 0.), 1.8);
                gl_FragColor = vec4(mix(vC / max(level, 1e-3), vec3(1.), core * .45), level * max(g * .8, core));
                #include <colorspace_fragment>
            }`,
        });
    }

    ringGeometry() {
        const shape = (w, h, r) => {
            const s = new THREE.Shape();
            s.moveTo(-w + r, -h); s.lineTo(w - r, -h); s.quadraticCurveTo(w, -h, w, -h + r);
            s.lineTo(w, h - r); s.quadraticCurveTo(w, h, w - r, h); s.lineTo(-w + r, h);
            s.quadraticCurveTo(-w, h, -w, h - r); s.lineTo(-w, -h + r); s.quadraticCurveTo(-w, -h, -w + r, -h);
            return s;
        };
        const s = shape(10.6, 10.6, 2.6);
        s.holes.push(shape(9.3, 9.3, 1.8));
        return new THREE.ShapeGeometry(s, 6);
    }

    // ---- what the firmware shows ----
    /** Copies the changed displays of both halves into the texture. */
    update(kb, now = 0) {
        let any = false;
        kb.halves.forEach((half, h) => {
            const changed = half.m._sim_draw();
            const at = this.atlas.image.data;
            if (changed) {
                for (let i = 0; i < PANELS; ++i) {
                    if (!(Math.floor(changed / 2 ** i) % 2)) continue;
                    blit(at, half.pixels, i * KEY_W * KEY_H, KEY_W, KEY_H, cellX(i + h * 40), cellY(i + h * 40));
                }
                const cells = this.halves[h].userData.cells;
                for (const k of this.keys) {
                    if (k.hi !== h || k.panel < 0) continue;
                    cells.setXYZ(k.slot, cellX(k.panel), cellY(k.panel), brightness(half.contrast[k.panel % PANELS]));
                }
                cells.needsUpdate = true;
                any = true;
            }
            if (half.m._sim_draw_status()) {
                blit(at, half.status, 0, STATUS_W, STATUS_H, cellX(80 + h), cellY(80 + h));
                any = true;
            }
        });
        if (any) this.atlas.needsUpdate = this.dirty = true;
        if (now - (this.ledsAt ?? -99) > 30) { this.ledsAt = now; this.leds(kb); }     // the firmware's LED effects need no more
    }

    leds(kb) {
        kb.halves.forEach((half, h) => {
            const {glow} = this.halves[h].userData, c = glow.instanceColor.array;
            let moved = false;
            for (const k of this.keys) {
                if (k.hi !== h || k.led < 0) continue;
                const led = k.led * 3, top = Math.max(half.leds[led], half.leds[led + 1], half.leds[led + 2]);
                for (let i = 0; i < 3; ++i) {
                    const v = top && ledLevel(top) * half.leds[led + i] / top;
                    if (Math.abs(c[k.slot * 3 + i] - v) > .004) { c[k.slot * 3 + i] = k.cap.array[k.capSlot * 3 + i] = v; k.cap.needsUpdate = moved = true; }
                }
            }
            if (moved) { glow.instanceColor.needsUpdate = true; this.dirty = true; }
        });
    }

    press(row, col, down) {
        const k = this.byMatrix.get(row * 8 + col);
        if (k) { k.target = down ? 1 : 0; this.moving = true; }
    }

    highlight(key) {
        this.ring.visible = !!key;
        this.ringKey = key;
        this.dirty = true;
    }

    // ---- the picture ----
    /** Side by side on a wide screen; on a tall one the left half above the right one. */
    resize(w, h, margin) {
        this.size = [w, h];
        this.margin = margin;
        this.renderer.setPixelRatio(this.pixelRatio);
        this.renderer.setSize(w, h, false);
        this.camera.aspect = w / h;
        const stacked = w / h < .95;
        if (stacked !== this.stacked) {
            this.stacked = stacked;
            this.goal.el = stacked ? 72 : 58;
            if (!this.ready) { this.ready = true; this.view.el = this.goal.el; }
        }
        const [l, r] = this.halves;
        if (stacked) {
            l.position.set(-4, 82, 0); r.position.set(4, -82, 0);
            l.rotation.z = r.rotation.z = 0;
        } else {
            l.position.set(-103, 0, 0); r.position.set(103, 0, 0);
            l.rotation.z = -.11; r.rotation.z = .11;
        }
        for (const g of this.halves) g.updateMatrixWorld(true);
        this.dirty = true;
    }

    home() { Object.assign(this.goal, {az: 0, el: this.stacked ? 72 : 58, zoom: 1, x: 0, y: 0}); this.dirty = true; }

    /** Camera for the current view: the distance at which the whole keyboard fits. */
    aim() {
        const v = this.view, c = this.camera, a = v.az * Math.PI / 180, e = v.el * Math.PI / 180;
        const dir = new THREE.Vector3(Math.sin(a) * Math.cos(e), -Math.cos(a) * Math.cos(e), Math.sin(e));
        const pts = this.halves.flatMap((g) => g.userData.hull.map((p) => p.clone().applyMatrix4(g.matrixWorld)));
        c.position.copy(dir); c.lookAt(0, 0, 0); c.updateMatrixWorld();
        const inv = c.matrixWorld.clone().setPosition(0, 0, 0).invert();
        const ty = Math.tan(c.fov * Math.PI / 360), tx = ty * c.aspect, [w, h] = this.size, mg = this.margin;
        const fx = tx * (1 - 2 * mg.side / w), fy = ty * (1 - (mg.top + mg.bottom) / h);
        // extents in camera space; two passes, since the middle depends on the distance
        const q = pts.map((p) => p.applyMatrix4(inv));
        let dist = 0, ox = 0, oy = 0;
        for (let n = 0; n < 6; ++n) {
            dist = Math.max(...q.map((p) => p.z + Math.max(Math.abs(p.x - ox) / fx, Math.abs(p.y - oy) / fy)));
            const ys = q.map((p) => p.y / (dist - p.z)), xs = q.map((p) => p.x / (dist - p.z));
            oy = (Math.max(...ys) + Math.min(...ys)) / 2 * dist; ox = (Math.max(...xs) + Math.min(...xs)) / 2 * dist;
        }
        const d = dist / v.zoom;
        oy += (mg.top - mg.bottom) / h * ty * d;
        const right = new THREE.Vector3().setFromMatrixColumn(c.matrixWorld, 0), up = new THREE.Vector3().setFromMatrixColumn(c.matrixWorld, 1);
        this.mmPerPx = 2 * ty * d / h;
        c.position.copy(dir).multiplyScalar(d).addScaledVector(right, ox + v.x).addScaledVector(up, oy + v.y);
        c.near = Math.max(20, d - 500); c.far = d + 700;
        c.updateProjectionMatrix(); c.updateMatrixWorld();
    }

    /** Draws a frame if something changed. Returns true when it did. */
    frame(dt) {
        const k = 1 - Math.exp(-dt / 90);
        for (const p of ['az', 'el', 'zoom', 'x', 'y']) {
            const d = this.goal[p] - this.view[p];
            if (Math.abs(d) > .002) { this.view[p] += d * k; this.dirty = true; }
        }
        if (this.moving) {
            this.moving = false;
            const step = 1 - Math.exp(-dt / 22);
            for (const key of this.keys) {
                key.moved = key.down !== key.target;
                if (!key.moved) continue;
                key.down += (key.target - key.down) * step;
                if (Math.abs(key.down - key.target) < .01) key.down = key.target; else this.moving = true;
            }
            for (const p of this.parts) if (p.moves) p.keys.forEach((key, j) => { if (key.moved) this.place(p, key, j); });
            this.dirty = true;
        }
        if (this.ring.visible) {
            const key = this.ringKey, g = this.halves[key.hi];
            this.ring.position.set(key.x, key.y, this.model.key_z + 18.4 - key.down * TRAVEL);
            this.ring.position.applyMatrix4(g.matrixWorld);
            this.ring.rotation.z = g.rotation.z + key.rot * Math.PI / 180;
            const pulse = this.still ? 0 : Math.sin(performance.now() / 260);
            this.ring.scale.set((key.wide ? 1.22 : 1) + pulse * .025, 1 + pulse * .025, 1);
            this.ring.material.opacity = .82 + pulse * .18;
            this.dirty = true;
        }
        if (!this.dirty) return false;
        this.dirty = false;
        this.aim();
        this.renderer.render(this.scene, this.camera);
        return true;
    }

    /** The key under a point of the canvas (CSS pixels), or null. */
    pick(px, py) {
        const ray = this.raycaster ??= new THREE.Raycaster();
        ray.setFromCamera(new THREE.Vector2(px / this.size[0] * 2 - 1, 1 - py / this.size[1] * 2), this.camera);
        let best = null, near = Infinity;
        for (const g of this.halves) {
            const o = g.worldToLocal(ray.ray.origin.clone()), e = g.worldToLocal(ray.ray.origin.clone().add(ray.ray.direction)).sub(o);
            for (const z of [18, 12]) {                 // the cap's top, then its middle (the front face)
                const t = (this.model.key_z + z - o.z) / e.z, x = o.x + e.x * t, y = o.y + e.y * t;
                for (const k of this.keys) {
                    if (this.halves[k.hi] !== g) continue;
                    const a = -k.rot * Math.PI / 180, dx = x - k.x, dy = y - k.y;
                    const u = Math.abs(dx * Math.cos(a) - dy * Math.sin(a)) / (k.wide ? 11.9 : 9.5), v = Math.abs(dx * Math.sin(a) + dy * Math.cos(a)) / 9.5;
                    const s = Math.max(u, v) + (z === 12 ? 1 : 0);
                    if (Math.max(u, v) <= 1 && s < near) { near = s; best = k; }
                }
            }
        }
        return best;
    }
}

function blit(dst, src, at, w, h, x, y) {
    for (let r = 0; r < h; ++r) dst.set(src.subarray(at + r * w, at + r * w + w), (y + r) * ATLAS_W + x);
}
// The panels' contrast register, as the eye sees it on a white page.
const brightness = (c) => Math.min(1.25, 1.75 * Math.pow(c / 255, .35));
// An LED at a fifth of its power is still bright to the eye.
const ledLevel = (v) => .15 + .85 * Math.pow(v / 255, .45);
