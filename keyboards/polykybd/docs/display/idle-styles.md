# Idle anti-burn-in styles, and the Eden screensaver

The four idle styles — PULSE, JITTER, IDDQD and EDEN — and the procedural
per-keycap animation two of them drive. Moved out of `CLAUDE.md` on 2026-09-10:
~16 KB read while you are in `kdisp_idle()`, `features/anim/startup_anim.c` or the idle
paths of `poly_keymap.c`.

⚠️ **The looping idle frame is TIME-SLICED and must never be rendered as one
blocking unit.** A full frame is ~36 keycaps and ~150 ms of CPU measured on
hardware; rendered whole, a short tap that starts *and* ends inside a frame is
simply never seen — which reached the field as *"Eden doesn't wake on the first
keypress"* — and on the slave it stalls that half's own scan and the master's
matrix pull as well.

⚠️ **The DEFAULT is board-dependent** (`POLY_DEFAULT_IDLE_STYLE`): EDEN on split72,
PULSE everywhere else, gated on the same board macro the animation compiles itself
on — so a default whose renderer is not in the image is not expressible.

---

## How long before idle: the timeout preset (HID cmd 40, protocol v18+)

The delay between the last key event and the start of the idle fade was the
compile-time **`FADE_OUT_TIME` (2 minutes)** on every board. Since protocol v18 it is
a per-board setting: **`enum poly_idle_timeout`** in `base/idle_timeout.h`, six
presets — 15 s, 30 s, 45 s, 1 min, 2 min, 5 min — read through
`get_idle_timeout_ms()` and set over HID cmd 40 (`polyctl idle-timeout`, or the tray's
*Idle Display → Idle After*). The default is **1 minute** (2 minutes until 2026-12-28). A
keyboard that stored the old default keeps 2 minutes, because `save_user_settings()`
writes the timeout with every save.

- **`FADE_OUT_TIME` is deleted, not deprecated.** A stale `> FADE_OUT_TIME` left
  anywhere would compile and then silently ignore the user's choice, which is the
  quietest possible failure for a setting. Its four runtime readers all moved:
  the housekeeping engage and the pulse-phase base (`poly_keymap.c`), the HID
  "start idle" backdate (`hid_com.c` case 15 — it must backdate by the CONFIGURED
  interval, or "start idle" on a 5-minute board does nothing visible for three
  minutes), and the doom screensaver's runtime (`doom_saver_max_ms()`, now a
  function: its window is what is LEFT of the suspend deadline, so it grows as the
  idle delay shrinks).
- ⚠️ **`TURN_OFF_TIME` (20 min, displays off + suspend; the overlays come back on at the wake) is NOT scaled by it**, and
  that is deliberate — when the screensaver starts and when the panels give up are
  different questions. `state.c` `_Static_assert`s **per preset** that it still
  leaves `FADE_TRANSITION_TIME` inside that deadline: the housekeeping chain tests
  the fade branch before the suspend branch, so a preset at or past `TURN_OFF_TIME`
  would reach suspend having never entered the idle style, and every `IDLE_STYLE_*`
  would silently do nothing. Mutation-checked — a 21-minute preset fails the build
  by name.
- **Setting it does NOT reset the activity timestamp.** The new delay is measured
  against the `last_update` that is already running, so picking a timeout shorter
  than the time since the last keypress idles the board on the next housekeeping
  pass. That is what makes the setting feel like it took effect.
- ⚠️ **Persisted as the enum BIASED BY ONE** (`poly_eeconf_t.idle_timeout`,
  `idle_timeout_pack()` / `idle_timeout_unpack()`), so a byte reading 0 — what QMK's
  wear levelling hands back for a byte no build ever wrote — is unambiguously "never
  chosen" and resolves to the default. **This deliberately replaces a second
  sentinel byte of the `idle_style_fmt` kind.** That one had to exist because
  `IDLE_STYLE_PULSE` is 0, so an explicit choice and an unwritten byte were the same
  value and no scheme could separate them *afterwards*; biasing removes the collision
  *at the source*. It costs one byte instead of two, and a future change of
  `POLY_DEFAULT_IDLE_TIMEOUT` cannot overwrite a real choice, because a real choice
  was never stored as zero. `eeconfig_init_user()` must write it through
  `idle_timeout_pack()` — storing the enum raw would save `IDLE_TIMEOUT_15S` as a 0
  the loader then reads back as unset.
- **The encoding is host-testable** (`base/idle_timeout.h` is header-only and pure:
  no `quantum.h`, no `config.h`), `make test:polykybd_idle_timeout`. The
  keyboard-config half — the ceiling assert — cannot live there and stays in
  `state.c` over the same `POLY_IDLE_TIMEOUT_LIST`.
- **There is a KEY for it on the board**, `KC_IDLE_TIMEOUT`, on the settings layer's
  advanced row beside `KC_IDLE_STYLE` — one picks which animation, the other when.
  Its legend is `IDLE` over the active duration, with a half-scale 🕑 in the label
  line's right margin (`HINT_HALF` + `HINT_POS_IDLECLK`; the glyph is a pack one, so
  the words carry the meaning without it).
  It cycles with wrap (no skipped value, unlike the style key, which steps over
  `IDLE_STYLE_IDDQD` to keep the easter egg off a settings key) and is gated behind
  `KC_SETTINGS_MORE` like the rest of that row. ⚠️ Cycling past `15s` on a board that
  has been quiet can idle it under your finger; the press itself is activity, so the
  next housekeeping pass restarts the countdown.
- **The SET range is CLOSED** (an unknown preset NACKs) while the QUERY reply carries
  the duration in seconds, so a host older than a firmware that adds a preset can
  still label what it reads back. See `docs/protocol/protocol-history.md` → v18 for why those two
  are not in tension.

---

## Idle anti-burn-in styles (`poly_keymap.c`)
When the keyboard idles, the keycap legends would otherwise burn the **same**
pixels in. **Four** styles (EEPROM `poly_eeconf_t.idle_style`, HID cmd 28, enum
`poly_idle_style` in `state.h`): `IDLE_STYLE_PULSE` (0), `IDLE_STYLE_JITTER` (1),
`IDLE_STYLE_IDDQD` (2, the DOOM attract-demo screensaver), `IDLE_STYLE_EDEN` (3,
the looping "Eden" comet-field screensaver). The first two are described in detail
below; IDDQD/EDEN are full-screen animations that own the keycaps via their own
tick (`doom_tick()` / `startup_anim_tick()`), so `update_displays()` early-returns
while they run (see "Eden startup animation & idle screensaver" below for EDEN):

⚠️ **The DEFAULT is board-dependent since 2026-08-31: `POLY_DEFAULT_IDLE_STYLE`
(`state.h`) is EDEN on split72 and PULSE everywhere else.** Three things about that
change generalise well beyond this setting:
- ⚠️ **EDEN on split42 would have been an anti-burn-in setting that does NOTHING —
  and the enum's own comment claimed it "behaves like PULSE".** It does not.
  `features/anim/startup_anim.c` is `#if defined(KEYBOARD_polykybd_split72)` with no-op
  stubs, *and* every other idle painter stands down for EDEN by design:
  `kdisp_idle()` returns immediately, the engage branch holds contrast at
  `EDEN_IDLE_BRIGHTNESS` instead of computing a pulse, and `update_displays()`
  early-returns while `DISP_IDLE`. So the legends **freeze**, dim and unmoving,
  until the TURN_OFF suspend — the one outcome this whole feature exists to
  prevent. The default macro is gated on the **same** board macro the animation
  compiles itself on, so a default whose renderer is not in the image is not
  expressible. **Before defaulting anything to a feature with stubs, check what the
  stub path actually leaves running** — "degrades gracefully" was written down and
  was wrong.
- ⚠️ **An explicit PULSE on a pre-2026-08-31 board is NOT RECOVERABLE, because the
  old format never recorded it.** `IDLE_STYLE_PULSE` is 0 and QMK's wear levelling
  hands back a cleared byte as **zero** (the trap that made `latin_assign` read as
  "every key hosts 'a'"), so "chose pulse" and "never chose" are the *same byte*. No
  migration scheme can separate them, which is what makes the one-time move of the
  whole pre-sentinel population to the board default the honest reading rather than
  a compromise. Say so plainly in release notes: **existing keyboards that never
  picked JITTER/IDDQD/EDEN will come up in the new default once.**
- **The fix for next time is the `idle_style_fmt` sentinel** (`0x3C`, tail byte,
  same shape as `latin_ext_fmt` / `keymap_layers_fmt`). `load_user_eeconf()`
  substitutes the board default while it is unstamped; `save_user_settings()` stamps
  it **after** the block it guards, so an interrupted write cannot claim a choice
  that was not stored. From the first save onwards the byte is taken verbatim — so a
  *future* default change can no longer overwrite a real choice, which is exactly
  the property this one lacked. `eeconfig_init_user()` writes both, so a fresh
  EEPROM is born stamped and never migrates. Cost: `EECONFIG_USER_DATA_SIZE`
  156 → 157, well inside the 256-byte reservation, so **no keymap relocation and no
  user reset**.
- **Verify the gate in the compiled object, not the preprocessor.** `g_idle_style`
  lands in `.data` on split72 (initialiser `03` = EDEN) and in `.bss` on split42
  (zero = PULSE) — one check per board, against the image that actually ships.
  - ⚠️ **`objdump -s -j .data.<sym>` is NOT that check — it prints only the
    file-format header and looks like an empty section.** GCC merges the symbol into
    plain `.data` here, so no per-symbol section exists. ⚠️ `nm` is misleading too:
    it reported `g_idle_style` as type **`t`** (text) for a symbol whose address is
    inside `.data`'s VMA range. **Classify by ADDRESS against the section VMAs, then
    read the byte** — which also gives you the value, not just the section:
    ```bash
    ELF=.build/polykybd_split72_default.elf
    # nm -S prints "ADDR SIZE TYPE NAME"; objdump -h puts the VMA in column 4.
    ADDR=0x$(arm-none-eabi-nm -S "$ELF" | awk '$4=="g_idle_style"{print $1}')
    VMA=0x$(arm-none-eabi-objdump -h "$ELF" | awk '$2==".data"{print $4}')
    arm-none-eabi-objcopy -O binary --only-section=.data "$ELF" /tmp/data.bin
    od -An -tu1 -j $(( ADDR - VMA )) -N1 /tmp/data.bin
    ```
    ⚠️ **Assign `ADDR` and `VMA` — do not leave them as prose placeholders.** An
    unset name is **0** inside `$(( ))`, so the offset collapses to zero and `od`
    reports the first byte of `.data` instead of this symbol's: a plausible wrong
    answer rather than an error. The `$ELF` placeholder fails loudly if you forget
    it; this one does not.

    `.data` membership alone already proves it is not PULSE — a zero-initialised
    static would be in `.bss`.
- ⚠️ **A `static inline` helper is often emitted OUT-OF-LINE, so "grep the caller for
  the flag address" reads as "the fix didn't take".** Verifying `kdisp_plot_ink`, all
  five composite primitives showed **0** references to `s_gfx_erase`/`s_gfx_scanline`
  — and were correct: GCC emitted the helper as a real local function and they `bl`
  it. Grep for the **call**, not the data address:
  `objdump -d <elf> | grep -c "bl.*<kdisp_plot_ink>"`. Same family as the note above:
  when checking a change in the image, find the thing that MOVED, not the thing you
  wrote.

- **`IDLE_STYLE_PULSE` (0, legacy; the default on boards without Eden):** `kdisp_idle()` only modulates each
  keycap's SSD1306 contrast register (a per-key out-of-phase "breathing"). The
  buffer is never re-rendered, so the lit pixels never move — the burn-in risk.
- **`IDLE_STYLE_JITTER` (1):** keeps the pulse, but **each key independently**
  relocates its own legend to a fresh random spot the instant that key's
  out-of-phase pulse dims it to black — so the lit pixels migrate per key, not in
  lockstep. Mechanics (all in `kdisp_idle()`):
  - `kdisp_idle()` already computes a **per-key brightness** (`to_brightness((contrast
    + per-key phase) % 50)`) and walks every key on this half with the shift register
    selecting each in turn. On the **lit→dark edge** (`idle_brightness==0` and the
    `s_idle_was_dark[r][c]` latch was clear) in JITTER style it **switches that key's
    panel OFF first, then** calls **`render_idle_key(kc, led_state, seed)`** to redraw
    *that one key* straight into the currently selected (now-dark) display. Writing the
    new frame *after* the off-switch is what makes the move invisible — the glyph
    reappears already at its new spot on the next bright cycle (~once per ~15 s per key);
    writing before the off-switch flashed it at the old contrast first (a visible jump
    just before the key dimmed out). `s_idle_was_dark` gates it to once per dark episode
    (a 1-bit-per-key latch, this-half-only). `render_idle_key()` **returns false without
    touching the buffer** when the keycode has no plain-text legend (a language flag,
    emoji, region tab, MRU control — full-bleed images that can't be jittered), so those
    keys keep their current frame and just pulse instead of being blanked (the
    language-layer flags no longer disappear on the first idle cycle).
  - **No shared offset, so nothing extra crosses the UART.** Each half runs
    `kdisp_idle()` on its own keys with the synced pulse `contrast`; only the **style
    bit** is synced (`poly_sync_t.idle_style`, set from `idle_fade_tick()` and
    `master_state_sync_tick()` in `keys_com/housekeeping.c` on the master, adopted by
    the slave's `copy_local_state`) so the slave jitters iff the master's style says so. The legend is **re-derived from the keycode** on every
    relocation — nothing is stored in the OLED's own memory (the panel only holds the
    last frame we send).
  - `update_displays()` **early-returns while `DISP_IDLE` is set** (it would otherwise
    fight `kdisp_idle()` and redraw the awake chrome) — the keycaps already hold the
    last centred awake render when idle begins, and `kdisp_idle()` owns all idle
    visuals from there. `render_idle_key()` draws **only the resting normal legend** —
    no shift/AltGr preview, no overlay image, no tab/MRU chrome. The relocated keycode
    is resolved through **`display_keycode_at()`** — the shared helper (also used by the
    awake `update_displays`) that honours the active momentary stack **and the default
    layer** (`def_layer`, folded in so a Colemak/Neo base shows its own legends, not
    `_BL`) with a one-level transparent fallback — so a jittered key matches what was on
    screen rather than snapping to the base layer.
  - **The travel range is derived per glyph from its own on-screen slack** — there is
    deliberately **no global `±N` offset envelope**. `render_idle_key()` measures the
    legend with `kdisp_gfx_text_bbox()` (full x+y box, mirroring the draw's cursor
    rules and per-glyph yAdvance shift; `kdisp_gfx_text_bounds()` is now a wrapper over
    it) and `roll_idle_offset()` rolls a **uniform random position within that glyph's
    free space** inside the visible window `[BUFFER_X, BUFFER_X+SCREEN_WIDTH-1] × [0,
    SCREEN_HEIGHT-1]` (= `[28,99]×[0,39]`). So a slim `i` roams its full free width
    while a wide `w` (or a full-width CJK legend) moves only as far as it can without
    clipping — each uses all *and only* the room it has, for any script. A fixed cap
    would be counter-productive: it would throttle the slim glyph and edge-bias the
    wide one (most rolls clamping to the same boundary). A glyph with no slack in an
    axis borrows a few px off the window edge rather than freezing — see the next two
    bullets; everything with room of its own still moves only inside it, so ordinary
    legends never clip. `SET_PIXEL_CLIPPED` in `disp_array.c` remains the
    memory-safety backstop, but is not relied on for visibility.
  - ⚠️ **"No slack" used to mean "does not move", which is silent total failure on
    exactly the keycaps that need an idle style most.** A legend is clamped into the
    72×40 window, so a **40 px tall icon has zero vertical travel** and held the same
    pixels for the entire idle session — the burn this feature exists to prevent —
    while still looking like it was working, because it drifted horizontally. Measured
    over the resident fonts: **9 of 1130 glyphs have ≤3 px of vertical travel and 2
    have none** (🌐 `U+1F310` 40×40, `U+2756` 39×40; then 😀 🔧 🐐 at 1 px, `U+0095`
    🖳 at 2, ⎈ ⎙ at 3). **Horizontally nothing is even close** — the widest glyph in
    the tree is 68 px against a 72 px window — so this is a vertical problem, and the
    west/east budget is a safety net for a future wide legend rather than something
    that fires today.
  - **Those glyphs now BORROW travel off the window edge** (`IDLE_TRAVEL_OVERHANG_PX`,
    3 px, spent by `legend_plan_idle_travel()` in `base/legend_plan.c`, unit-tested by
    `make test:polykybd_legend_plan`). The clipping costs nothing in memory: the
    scratch buffer is **128×64** against a 72×40 window at `BUFFER_X`, so there is
    real storage 28 px west, 28 px east and 24 px south — and `kdisp_send_window()`
    streams the window and nothing else, so ink in the slack is simply never shown
    (`disp_array.h`'s `BUFFER_SLACK_*`, which the `_Static_assert`s beside
    `IDLE_TRAVEL_OVERHANG_PX` check the constant against).
    - ⚠️ **NORTH is not on offer**: row 0 is the first row of storage, so a glyph
      needing vertical room takes it all from the south. A negative y is not a cheaper
      clip — besides being outside the array it drops the glyph out of both in-buffer
      draw paths in `disp_array.c` onto the per-pixel clipped one.
    - **Only the SHORTFALL is borrowed**, and only up to 3 px of travel: a legend that
      already has room is untouched. Borrowing unconditionally was rejected — 3 px off
      the west edge *deletes the stem of an `i`*, which is a 4 px glyph.
    - **An OVER-SIZE legend is left alone** (`hi >= lo` gates the widening): he-IL's
      43 px nikud already clips at the edge `legend_plan_clamp()` chose, and widening
      its range cannot open travel, only move the clip to the other edge and pin it
      there.
    - **What it buys, measured on the glyph bitmaps**: the globe at `dy=3` loses 33 of
      its 502 lit px (6.6%, a slightly flattened bottom cap) and `U+2756` loses 6 —
      and across the four positions only **35%** of the globe's shape (69% of
      `U+2756`'s) still has a 100% duty cycle, against 100% of it before.
    - It applies to **both** animated idle paths, because they share
      `roll_idle_offset()` and the defect is identical in each: JITTER's
      `render_idle_key()` and EDEN's `eden_idle_erase_legend()`.
  - The per-key latch is cleared by **`reset_idle_jitter()`** on every wake/suspend
    path (`display_wakeup`, `poly_suspend`, `suspend_wakeup_init_kb`, cmd 15
    stop-idle), so a fresh idle session starts from the centred awake legend and
    relocates every key cleanly. (This **replaces** the earlier global-offset jitter,
    where the master picked one `idle_dx/idle_dy` per ~15 s cycle, synced it, and all
    keys shifted together — the per-key version is the nicer effect *and* drops the
    synced offset.)
  A "Matrix-style" idle animation was considered but shelved — it defeats the
  "glance at the dimmed legend and resume typing" hint the pulse preserves; jitter
  was chosen as the default-preserving, legibility-preserving fix. ⚠️ **That
  reasoning no longer describes the shipped default on split72**, which is EDEN (see
  the board-default note at the top of this section) — a deliberate trade of the
  glance affordance for a screensaver that actually repaints the panel. It still
  describes why JITTER, not an animation, was the fix *within* the pulse family.

---

## Eden startup animation & idle screensaver (`features/anim/startup_anim.*`, `poly_keymap.c`)
A **fully procedural** (no framebuffer) per-keycap comet-field animation that
converges into the "EDEN" letters. It has **two lifetimes**, sharing one engine:
- **One-shot intro** — `startup_anim_start()` (`s_loop == false`): runs to black
  then ends. Fired by the **`KC_EDEN`** keycode and the host **HID cmd 31**
  (REPLAY_ANIM). ⚠️ **cmd 31 is NOT protocol-gated / bumps NO `PROTOCOL_VERSION`**
  — it's dispatched independently in `hid_com.c` case 31, like the fontpack cmds.
  There is deliberately **no boot auto-play yet** (see the TODO in
  `features/anim/startup_anim.h`: play the intro after the boot splash with a fade-in).
- **Looping screensaver** — `IDLE_STYLE_EDEN` (3): `startup_anim_start_loop(contrast)`
  holds the opening comet field open forever at the idle brightness, no letters/
  converge/fade. `eden_idle_tick()` in `keys_com/display_sync.c` drives it; it is a **no-op
  while awake** (only runs when `idle_style == EDEN` and idle). While the animation
  owns the keycaps (`startup_anim_active()`), `update_displays()` early-returns.
- ⚠️ **The looping idle frame is TIME-SLICED — never render it as one blocking unit.**
  A full frame is ~36 keycaps × (procedural 72×40 background + comet trails + the
  drifting legend + a 360 B SPI push), tens of ms during which the main loop cannot
  scan the matrix. Rendered whole, a short tap that starts *and* ends inside a frame
  is simply never seen — the "Eden doesn't wake on the first keypress" report
  (2026-07-29) — and on the slave half it also stalls that half's own scan and the
  master's matrix pull. `startup_anim_tick()` therefore renders keycaps until
  `EDEN_IDLE_SLICE_MS` (3) is spent, returns, and **resumes at the same keycap** on
  the next pass; `el` and the spark set are latched once per frame (`s_frame_el` /
  `sa_build_sparks`) so the slices compose into one coherent frame, and
  `EDEN_IDLE_FRAME_MS` (10) still gates the gap between frames measured from the
  **end** of the last one. `startup_anim_stop()` drops a half-rendered frame so its
  leftover slices can't paint comets over freshly-woken legends. The idle log
  reports `frame Nms, worst slice Nms` at frame END (first frame of a session
  immediately, then ~5 s) — **the worst slice is the responsiveness number**; tune
  `EDEN_IDLE_SLICE_MS` against it, not against the frame time.
  - **The idle loop on core1.** A keycap's ~4.3 ms is ~93 % compute, and that part
    (`sa_idle_key_compute()`: plasma, ripple, comets) runs on core1 through
    `CORE1_CMD_EDEN_KEY` (`multicore_exec.c`) into a compact 360 B buffer. core0 keeps
    what needs its peripherals and tables: it copies the result into the scratch window,
    hands core1 the next keycap at once, cuts the legend out and pushes the SPI window
    (the SPI driver needs IRQs, which core1 runs masked). So core0 spends the copy + the
    legend + the push per keycap, and the frame is bound by core1's compute.
    - ⚠️ **Two buffers, and core0 collects every finished keycap each pass.** With one
      buffer, core1 waited from finishing a key until core0's next pass collected it,
      and a pass costs ~7 ms while the status panel flushes over I2C: the rig's first
      frame took 249 ms at one key per pass, against 197 ms on core0 alone. Jobs finish
      in FIFO order; a sequence number in the argument word says which one did.
    - **Pixels are unchanged, proven on the host**: the old core0 render, the new core0
      render and the core1 job were compared byte for byte over both halves, every key
      and 34 frame times, and the boot intro (which shares the spark and star helpers)
      over its whole timeline.
    - ⚠️ **core1's stack budget, measured with `-fstack-usage -fcallgraph-info=su`**:
      `core1_entry` 48 → `startup_anim_core1_job` 16 → `sa_idle_key_compute` 112 →
      `sa_plot_sparks` 96 → divider 8 = 280 B, plus 20 B of launch frames = 300 B. A
      fault at that depth adds the 32 B exception frame and ~64 B of crash handler, so
      `CORE1_STACK_SIZE` went from 384 to 512. Keep the compute `noinline`, keep
      `printf` and `is_left_side()` off core1 (the half travels in the argument), and
      re-measure after touching this chain: `qmk clean`, then build with
      `-e EXTRAFLAGS="-fstack-usage -fcallgraph-info=su"` and walk the `.ci` graph from
      `core1_entry` (a command-line `EXTRAFLAGS` replaces the `rules.mk` ones, which
      is harmless for this measurement but breaks a DOOM flavour). On hardware,
      `OPT_DEFS += -DCORE1_STACK_HWM` in `rules.mk` makes the Eden idle log print the
      real high-water mark (readme, "Diagnostics").
    - **Nothing that stops idle can race it.** A firmware or font-pack write and an
      overlay upload end the idle session first, and DOOM takes core1 only as its own
      idle style (`core1_eden_available()` also checks `doom_mode_active()`). Anything
      else that halts core1 hits `SA_C1_TIMEOUT_MS` (100 ms): the session renders on
      core0 from that keycap on, and the log says `core0`.
    - ⚠️ **A session starts on core1 only once core1 has finished every job it was
      handed** (`s_c1_off = s_c1_done != s_c1_seq` in `sa_begin()`), whether the last
      session timed out or a keypress stopped it first. Each job is two FIFO words,
      the FIFO holds eight, and `core1_eden_key()` pushes with
      `multicore_fifo_push_blocking()`: handing jobs to a core1 that stopped consuming
      on every new session would fill the FIFO by the third one and stall the main
      loop before the timeout could run (CodeRabbit on #325, twice: the first fix
      gated only the timeout path, and a wake inside 100 ms skipped it). A healthy
      core1 finishes a job in ~3 ms, long before the next idle timeout, so this never
      costs a working board its core1. A core1 relaunch loses the jobs in flight;
      `startup_anim_core1_lost()` marks them done, so the next session uses core1
      again.
    - **A USB suspend holds core1 in reset and the wake relaunches it**
      (`core1_suspend_tick()` / `core1_resume()`, decision logic in
      `base/core1_suspend.c`, master only). Twice in the field (2026-10-09,
      2026-10-12) core1 stopped inside an Eden job with no host attached, and the
      raw-HID gate recovered it only 500 ms into the first overlay switch, losing that
      fragment. The hold waits for the jobs `poly_suspend()` left in flight; work still
      owed after 500 ms is recorded as a stall and printed after the wake as
      `WARNING core1 stalled: no answer for N ms at suspend …`. That line means core1
      had died before the host slept. The same line without `at suspend` after a wake
      means it died after the wake.
    - ⚠️ **No EEPROM write while core1 may be running from flash.** QMK's RP2040
      wear-levelling driver masks only core0's interrupts, so a flush while an Eden
      job runs wedges core1 (the stall above) or the whole bus (a watchdog reset in
      phase 7, USB suspend). Both happened on 2026-10-12, at suspends with Eden on
      core1, and the suspend flush is the likely cause of the 2026-10-09 stall too.
      The master's suspend flush waits for the hold (`core1_suspend_flush_ready()`);
      the slave's waits until its core1 owes no Eden job or fragment, because only
      the slave's split thread may touch its core1. That is enough because core1's
      FIFO wait runs from RAM (`core1_fifo_pop_ram()`): an idle core1 fetches
      nothing from flash. Before 2026-10-12 the wait was flash-resident, so even an
      idle core1 could fault on the cache flush (`fw_staging.c`, "Dual-core flash
      safety"). HID cmds 24 and 26 flush through
      `core1_off_during()`. Every other EEPROM write (keymap and macro edits from the
      host on both halves, macro recording, KC_STORE_EE, RGB keys) is covered in the
      driver itself: `wear_leveling_rp2040_flash_quiesce()` sends core1 a PARK word
      with interrupts off and waits until core1 acknowledges it from its RAM wait
      loop. Without an acknowledgement within 50 ms it forces core1 off (recorded as
      `core1 stalled … at EEPROM write`, then relaunched). DOOM's engine is not
      covered.
  - ⚠️ **The status panel's idle screen takes turns with the loop only on the core0
    fallback path**, where every 3 ms slice waited behind ~6 ms of its I2C flush.
    `eden_idle_tick()` then starts no frame while a status frame is being sent
    (`status_idle_holds_bus()`), and the panel composes only between Eden frames
    (`startup_anim_frame_busy()`, which is false while core1 computes). The idle log's
    `N frames` is the rate the keycaps actually got, and its last word says which core
    computed them; see `docs/display/status-oled.md` → frame pacing.
  - **`EDEN_IDLE_FRAME_MS` is NOT a latency dial** — it was 55 ms only because it
    was once the sole thing handing the main loop back between unsliced frames. With
    slicing it just cost frame rate (22% of a measured ~250 ms period), so it is now
    10 ms: one guaranteed clean main-loop pass per frame as a backstop, nothing more.
    Don't raise it to "help responsiveness" (that's `EDEN_IDLE_SLICE_MS`) and don't
    take it to 0.
  - ⚠️ **Measured on hardware (2026-07-31), so don't re-litigate it by arithmetic:**
    a frame is **~150 ms** of CPU for ~36 keycaps (~4.3 ms each, of which only
    ~0.3 ms is the 360 B SPI push — so ~93% is compute in the 2,880-px inner loop /
    `sa_plot_sparks` / the legend draw). An A/B probe alternating the 4 KB `SA_NOISE`
    tile between XIP flash and SRAM *every frame* measured **154 ms vs 145 ms — ~6%**,
    refuting the theory that XIP stalls dominate. **The tile stays in flash**; moving
    it is not worth 4 KB of the ~5.8 KB free SRAM (the `.heap` remainder, and there is
    no allocator in the image to consume it). If you want the frame cost down, stub
    out one stage at a time and read the `frame Nms` line — estimating from cycle
    counts was off by 2.5× and sent this chase down a dead end.
  The boot intro (`sa_render_frame`) is deliberately left unsliced/unthrottled: it is
  brief, swallows every key anyway, and owns the CPU.
- **The idle path's background is 2×2-coarsened on the ROTATED thumbs too** (the boot
  intro keeps them full-res, so its look is byte-identical): in local space it is the
  same block approximation the flat keys already use and it cuts a thumb's `sa_bg`
  calls 4×. Both paths also early-out on `bgv == 0` before the noise lookup — exactly
  equivalent (0 can never exceed an unsigned threshold) and most pixels are 0 at this
  faint density.
- **The idle legend** (the resting key label drawn over the comet haze) is rendered
  **LIT + scanline** (`kdisp_set_gfx_scanline(true, phase)` around the text draw), not
  erased — the scanline halves the lit pixels so the legend reads as a dim overlay
  while still drifting via `roll_idle_offset()`. (ERASE mode was tried but looked
  worse with the drifting glyphs.) ⚠️ The `phase` is not optional here — it is rolled
  off the same `epoch` as the drift, because the scanline gate is on ABSOLUTE buffer
  y and a fixed phase would light the same panel rows forever; see the plotter-mode
  note in the per-keycap rendering gotchas.
- **split72-only.** `features/anim/startup_anim.c` gates on
  `#if defined(KEYBOARD_polykybd_split72)` (else no-op stubs) because it needs the
  generated per-board geometry header `features/anim/startup_anim_geom.h` (key OLED
  positions/rotations + splash-letter targets), produced by
  `PolyKybdHost/tools/startup_anim_demo.py --emit-geom … --kle …`. **The recipe to
  add split42 is `docs/design/split42-eden.md`** (author a split42 KLE + splash plan,
  regenerate the geom header, drop the stub).
- **Boot-intro-done persistence** rides the suspend-only dirty-flag EEPROM model:
  `mark_boot_intro_done()` sets `g_boot_dirty` (NOT a direct write); `save_all_dirty()`
  flushes it — do not add a direct EEPROM write here.
