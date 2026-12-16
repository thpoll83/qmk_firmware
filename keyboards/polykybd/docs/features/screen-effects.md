# Screen effects (cmd 52, protocol v42)

A particle engine that draws small sprites over every keycap of a half for a limited
time, on top of the legends. The firmware knows no effect by name. The host sends the
sprites and the motion in one report; snow, rain and stars are host presets
(PolyKybdHost `polyhost/services/screen_fx_presets.py`).

- Engine: `features/anim/screen_fx.c`.
- Request layout, limits, parse and check: `base/screen_fx_plan.c` (unit test
  `base/tests/screen_fx_plan_tests.cpp`).
- Wire format: `docs/protocol/protocol-history.md` → v42.
- split72 only: split42 has no board geometry and NACKs a start.

## The request

| Field | Range | Meaning |
|---|---|---|
| `count` | 1..48 | particles per half |
| `n_sprites`, `sprites` | 1..4 sprites of 8x8 px | 1 bit per pixel, row by row, bit 7 is the left pixel; each particle picks one at random |
| `vx`, `vy` | -32..32 | quarter pixels per frame; positive `vy` is down (burst: `vx` is the speed, > 0, and `vy` a constant drift) |
| `jitter` | 0..16 | quarter pixels added at random to each particle's speed, per axis, away from 0 |
| `drift`, `period` | 0..4 px, 4..64 frames | sideways wobble, a triangle wave (`period` is free when `drift` is 0) |
| `spawn` | top, bottom, left, right, anywhere, burst | where a particle enters; an edge needs a speed onto the board (a top spawn may use gravity instead) |
| `gravity` | 0..4 | quarter pixels per frame added to every particle's `vy` each frame; a bottom spawn with gravity starts 8 px below the board and needs `vy`² ≥ 384 × `gravity` (a rise of 48 px) |
| `life` | 0..255 frames | a particle respawns after this many frames; 0 = when it leaves the board |
| `flags` | bit 0 halo, bit 1 per key, bit 2 4x, bit 3 EPX, bits 4..7 scaled sprites | halo: a black ring around each sprite pixel, so it shows over a legend; per key: see below; bit 4 + n scales sprite n (only a sprite the request has), 2x or with bit 2 4x; bit 3 smooths the scaled sprites with EPX; bits 2 and 3 need a scaled sprite |
| `frame_ms` | 100..1000 | time between frames |
| `secs` | 1..300 | the run ends by itself after this |

The first frame places every particle anywhere on the board, so an effect does not start
empty. A particle with `spawn = anywhere` and `life > 0` reappears at a new place, which
gives twinkling stars.

A **burst** (fireworks) starts every particle at one random point in the upper two
thirds of the half, each in one of 16 directions at speed `vx` plus jitter. `life` is
required: a spark whose life is over, or that leaves the board, is hidden until every
spark of the burst is over, and then a new burst starts at a new point. With gravity the
sparks fall in arcs. Each half runs its own bursts.

A **per-key** effect (flags bit 1, needs `spawn = anywhere`) shows every particle on
every key: `count` particles give `count` sprites per key, for a snowstorm. The
particles move in one key cell, the 72x40 panel plus 4 px on each side, and wrap around
inside it. Each key shifts every particle by its own fixed offset, computed from the key
and particle numbers, so neighbouring keys do not show the same picture. Positions are
key pixels, so on a rotated thumb key the motion follows the keycap. A sprite does not
cross from one key into the next. `life` places a particle anew in the cell.

A **scaled** sprite (flags bit 4 + n for sprite n) covers 16x16 px, or 32x32 px with
bit 2 (4x). All scaled sprites of one effect have the same size; small and scaled sprites
can be mixed, for example near and far snowflakes. The halo is one pixel around each
block. With any scaled sprite, a per-key cell grows to the panel plus half the scaled
size on each side (8 or 16 px).

Bit 3 scales with **EPX** (Scale2x) instead of plain pixel doubling: a dark pixel between
two lit neighbours on one corner takes their colour on that side, so diagonal edges step
by half a source pixel. A neighbour outside the sprite repeats the edge pixel. At 4x the
EPX 2x picture is doubled. `start()` computes the EPX picture of each scaled sprite once
(`screen_fx_epx2()` in `base/screen_fx_plan.c`) into a 128-byte table (4 sprites x 16 rows
x 2 bytes), so a frame only reads it.

## Drawing

- Each half keeps its particles in board quarter pixels (the `startup_anim` geometry,
  where a key's display spans `cx-36..cx+35`, `cy-20..cy+19`; thumb keys are rotated).
  A particle in a gap between keys is not drawn. In per-key mode every visible key is
  redrawn each frame. Sprites are not rotated. A key a
  tutorial or spotlight hides shows no sprite.
- A frame redraws only the keys a particle was on or is on now: the key's own legend
  (`poly_key_repaint_begin()`, which also draws a physical key's own image, v40), then
  the sprites.
- When the normal key renderer (`update_displays()`) redraws a key while an effect runs,
  for example after a modifier, a layer or an app overlay changes the legends, it draws
  the particles on top before it sends the key (`screen_fx_overlay()`, after the focus
  ripple). Without that the key showed no particles until the next effect frame, and
  the effect blinked on every Shift, Ctrl or Alt press.
- At most 6 keys are redrawn per main-loop pass, so a frame is spread over several
  passes and typing is not held up.
- The effect pauses while another owner draws the keycaps: the idle style, the tutorial,
  the firmware prompt, a key ripple, Mines or Doom. It keeps the record of the keys that
  showed a particle and repaints them when it may draw again, because a ripple repaints
  only the keys within its radius.
- A firmware or font-pack flash stops it on both halves. `poly_prepare_for_flash()` calls
  `screen_fx_stop_for_flash()` on the master: it sends the other half a stop, then takes
  a stop locally (it also replaces a start that is still pending) and repaints the keys
  that show a particle at once, not through the legend redraw, which can be deferred or
  split over two passes. While a transfer runs, the normal tick is halted, and each half
  calls `screen_fx_flash_tick()` instead: it stops a running effect itself and repaints
  one key per main-loop pass until none shows a particle, so a half that missed the stop
  or took it after its last redraw does not keep frozen particles. One key per pass
  keeps the display work short, because the transfer needs the split link.
- A key that the normal key renderer draws with particles is added to the record of keys
  that show one, so a stop before the next frame also wipes it (for example a key a
  spotlight revealed between two frames).
- Typing does not stop it. It ends after `secs` or on a stop, and then redraws the keys
  that still show a particle. RGB lighting does not change.

## Halves

The master checks the report and sends the same 52-byte request to the other half in
its own split transaction, `USER_SYNC_FX_DATA`, before it starts anything. When the
other half is connected and does not acknowledge, the master does not start and the host
gets a NACK. A lost reply does not prove that the other half refused, so the master then
sends it a stop as well, unless the other half answered with a refusal (it recorded
nothing and keeps any effect it runs). If that stop also gets no answer, the other half can run the
effect alone until its time ends. Each half runs its own particles and its own timer, so nothing is sent per
frame. The receive handler only records the request (a sequence lock); the main loop's
`screen_fx_tick()` starts it.

The request is not in `poly_sync_t`, so a whole-state resend never starts an effect
again. A half that reboots during a run shows no effect for the rest of that run.

## RAM

655 bytes per half in `screen_fx.o` (measured on split72): 48 particles of 8 bytes (384), the
EPX table (128), the running request and the pending request (52 bytes each), and the
masks and timers. The
first version, with 24 particles, grew the whole image by 352 bytes of RAM, which
includes the new split transaction; 48 particles add 192 more. Per-key mode uses no RAM:
each key's offsets are computed when drawn.
