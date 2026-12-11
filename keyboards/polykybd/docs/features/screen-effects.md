# Screen effects (cmd 52, protocol v42)

An animation drawn over every keycap of a half for a limited time, on top of the
legends. The code is in `features/anim/screen_fx.c`; the wire format is in
`docs/protocol/protocol-history.md` → v42. split72 only: split42 has no board geometry
and NACKs a start.

## Snow (effect 1)

- Each half keeps 18 flakes in board pixels (the `startup_anim` geometry, where a key's
  display spans `cx-36..cx+35`, `cy-20..cy+19`; thumb keys are rotated). A flake in a
  gap between keys is not drawn.
- One frame every 200 ms at most. A frame redraws only the keys a flake was on or is on
  now: the key's own legend (`poly_key_repaint_begin()`), then the flakes with a black
  halo so they stay visible over a legend.
- At most 6 keys are redrawn per main-loop pass, so a frame is spread over several
  passes and typing is not held up.
- The effect pauses while another owner draws the keycaps: the idle style, the
  tutorial, the firmware prompt, a key ripple, Mines or Doom. It keeps the record of the
  keys that showed a flake and repaints them when it may draw again, because a ripple
  repaints only the keys within its radius.
- The repaint is the legend `update_displays()` draws, including a physical key's own
  image (v40) where the keycode has none (`tutorial_draw_board_legend()`).
- Typing does not stop it. It ends after its time (at most `SCREEN_FX_MAX_SECS` = 300 s
  per start) or on a stop (effect 0), and then redraws the keys that still show a flake.

## Halves

The master writes the request into `poly_sync_t` (`fx_seq`, `fx_effect`, `fx_secs`).
Each half sees the new `fx_seq`, seeds its own flakes and runs its own timer. Nothing is
sent per frame. When the master's run ends, `screen_fx_expire()` sets `fx_effect` and `fx_secs` to 0
without a new `fx_seq`, unless a newer request waits. `housekeeping_task_user()` calls
it first in every main-loop pass, also during a firmware transfer, which skips the
display path; `screen_fx_tick()` calls it before the pause check. A slave that reboots then receives effect 0 and starts nothing, and a slave that
sees effect 0 during its own run ends it. The state is also sent from other places (HID
cmds 11 and 12, among others); one of those can still send the old request in the one
main-loop pass between the end of the run and the clear.
