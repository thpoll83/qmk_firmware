# websim: the PolyKybd in a browser

The split72 firmware, compiled to WebAssembly, behind a 3D model of the keyboard. The page
shows the 72 keycap displays, both status displays and the LEDs. Keys are pressed with the
mouse, a finger or the visitor's own keyboard.

Example: press Shift on the page. The page sets one bit in the simulated key matrix. The
firmware scans it, draws the new legends and sends them over SPI. `websim.c` receives those
bytes as the SSD1306 panel does, and the page draws the panel memory on the keycaps. The USB
report goes to `web/computer.js`, which turns it into text.

## What is real and what is replaced

| real firmware code | replaced in `websim.c` and `platform/` |
|---|---|
| everything `qmk compile` builds for split72: keymap, layers, languages, rendering, overlays, raw HID commands, split sync, EEPROM layout, font packs, idle, greeting and tutorial | SPI with the shift registers and panels, I2C status displays, WS2812 output, matrix pins, USB, flash, timers, the split cable |

- The keyboard has two halves, so the page runs two instances. `polykybd-sim.js` is the split cable.
- core1's loop runs as a task between the main loop's passes.
- Time is virtual: SPI, serial and core1 work take the time they take on the board.
- No firmware file is changed for the simulator.

Not simulated: DOOM, the bulk pipe (CDC), firmware update, audio, trackpad and encoder.
The icon library (`icons.plyi`), the compose table and the emoji dictionary are not installed.

## Build

Needs Emscripten (tested with 7.0.5), Blender 4.1 with Pillow in its Python, the PolyKybd and
PolyKybdHost repos, and the npm package `three` 0.179.1, unpacked. From the qmk_firmware root:

```sh
qmk compile --compiledb -kb polykybd/split72 -km default         # writes compile_commands.json
W=keyboards/polykybd/dev/websim
python3 $W/build.py /tmp/sim                                     # the firmware -> wasm
blender -b --python ../PolyKybd/render/export_sim.py -- /tmp/model
python3 $W/make_overlays.py ../PolyKybdHost /tmp/overlays        # needs the host's Python packages
python3 $W/make_page.py --sim /tmp/sim --model /tmp/model --overlays /tmp/overlays \
        --host ../PolyKybdHost --three /tmp/three/package /tmp/site
python3 -m http.server -d /tmp/site
```

Add `--text` to `make_page.py` for a host that refuses unusual file types, such as a claude.ai
artifact.

## A newer firmware

Run `qmk compile --compiledb`, `build.py` and `make_page.py` again. `build.py` takes the list
of source files and the defines from `compile_commands.json`, so a new source file is included by
itself. It stops with the compiler's message when the firmware uses a peripheral function
that the simulator does not have: add it to `websim.c` or to a header in `platform/`.

The model and the overlays change only with the board or the host app.

## Files

| file | job |
|---|---|
| `build.py` | compiles the firmware with `emcc` |
| `websim.c`, `websim_config.h`, `platform/` | the peripherals, and the functions the page calls (`sim_*`) |
| `polykybd-sim.js` | two halves, split cable, font packs. No DOM: also runs in Node |
| `web/page.html`, `web/style.css`, `web/app.js` | the page (`index.html` in the built folder), its clock and its input |
| `web/scene.js` | the 3D view (three.js) |
| `web/board.js` | the keyboard as the host app sees it: key events, raw HID commands |
| `web/computer.js` | USB reports to text |
| `web/lessons.js` | the lessons under the keyboard |
| `make_overlays.py` | records the reports PolyKybdHost sends for a program's overlays |
| `make_page.py` | puts all files into one folder for a static web server |
