# Fireplace: an RGB effect that burns on the bottom rows

A custom RGB matrix effect: a low fire. The backlight under the thumb keys burns red,
orange and yellow, the bottom letter row glows now and then, and the rows above stay dark
except for a spark that rises from the flames now and then.

- Model: `base/fire_plan.c` (pure, `make test:polykybd_fire_plan`).
- Effect: `FIREPLACE` in `rgb_matrix_kb.inc`, enabled by `RGB_MATRIX_CUSTOM_KB = yes` in
  `rules.mk`, so both split72 and split42 have it. The DOOM monolith
  (`POLYKYBD_DOOM=yes` without the pack) leaves it out, like MIDI: with CI's gcc 15.2 its
  RAM pushed that build 256 B past the RAM bank. The DOOM pack flavour keeps it.
- The status OLED names it "Fireplace" (`base/text_helper.c`).

## How to select it

It is one more mode in the RGB mode cycle (the settings layer's RGB row, or the host's
lighting mode). QMK puts keyboard custom effects after every built-in effect in the enum,
so adding it moved no built-in mode number. ⚠️ A keymap's own effects
(`RGB_MATRIX_CUSTOM_USER`, `rgb_matrix_user.inc`) come after the keyboard's, so each of
them moved up by one: a saved mode or a host mapping that names one needs the new number.
No PolyKybd keymap defines one. Its own number differs between split72 and
split42, because the two variants compile different built-in effects. Read it from the
built ELF, not by counting the enum.

| Setting | What it does |
|---|---|
| value | brightness (0 is off; capped by `RGB_MATRIX_MAXIMUM_BRIGHTNESS`) |
| speed | the time between two steps: 140 ms at 0, 40 ms at 255 |
| hue, saturation | not used |

## The model

A grid of 16 x 8 cells of heat (0..255) over the LED coordinates of `g_led_config`. The
bottom grid row is the bottom of the board.

1. Every other row takes the heat of the row below it: twice the cell below plus its two
   neighbours, divided by 4 (one row per step, so the flames rise and spread sideways).
2. Each cell then cools by 56 plus 0..39 (about 76 a row), so heat from the bottom dies
   out after 2 to 3 rows.
3. The bottom row gets new heat of 140..239 each step, averaged with its old value, so a
   column flickers without jumping from dark to full.
4. One spark flies at a time. While none does, one step in 64 throws one from the top of
   the flames (grid row 5) with heat 210. It rises one row every 3 steps, drifts one
   column left or right on a quarter of those moves each, and loses 22 heat per row, so it
   fades from orange to red and is gone after the top row. It is not written into the grid:
   an LED shows the spark's heat when the spark is in its cell and hotter than the cell.

Each LED shows the cell under its `g_led_config` point. The rows scale by the largest y of
the variant's LEDs (split72 127, split42 60), so both boards burn on the same key rows.
The colour runs from black through red (heat 0..84, no green) to a warm yellow (green at
most 180, never white), scaled by the RGB value. Blue is always 0.

Each half runs its own grid with its own seed, so the halves flicker independently and
nothing is sent over the split link. The effect steps at most once per frame, at the
frame's first LED chunk, so all chunks of a frame read the same grid. On start it runs 16
steps at once, so the first frame already burns.

## RAM

141 bytes per half (the 128-byte grid, the spark, the random state, the step timer and the y
scale), measured on split72.
