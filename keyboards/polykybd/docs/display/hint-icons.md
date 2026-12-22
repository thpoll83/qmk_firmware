# OS shortcut-hint icons: the design and the decisions behind it

A keycap shows a **hint** while a modifier is held: a preview of what the chord is
about to do (Win+L lock, Win+V clipboard history, Ctrl+Left word left). Since
2026-10 every hint is one 34×34 icon from one drawn family. This file keeps the
design rules and the reasons for each icon's shape, so the next change starts from
them instead of from the pixels. The mechanics (font, slots, pack) are in
[`docs/display/font-pack.md`](font-pack.md); the procedure for adding or retouching a hint is the
`add-polykybd-shortcut-hint` skill.

## Where things live

| What | Where |
|---|---|
| The drawings (style D, the one that ships) | `dev/tools/hint_icons_stage.py` |
| Slot order, retired set, header writer | `dev/tools/hint_icons.py` (`ICONS`, `RETIRED`) |
| Four other styles, same slots | `dev/tools/hint_icons.py` (a), `_solid` (b), `_bold` (c), `_retro` (e) |
| The generated font `PolyHintIcons` | `fonts/hint_icons.h`, U+100100.. |
| The `ICON_HINT_*` names | `lang/named_glyphs.h`, pasted from `hint_icons.py --macros` |
| Which chord shows which icon | `features/hints/os_hints.c` |
| The pin on that mapping | `features/hints/tests/os_hints_tests.cpp` (`kExpected`) |

The font ships in the `symbol` font-pack bundle, not in the image. A board without
the pack shows no hint at all, and the key keeps its legend.

## The grid

- **34×34, one bit per pixel.** The glyph's own metrics place it on the 72×40
  keycap: xOffset 36 (panel columns 36..69) and top row 3 (rows 3..36), with the
  cursor at y 23 and yAdvance 40 like `IconsFont`. So a hint string is the bare
  glyph, with no leading spaces to tune.
- The right half of the keycap is the hint's; the legend keeps the left.

## Style D, "stage and actor"

A hint is a short sentence: *this thing* (the stage) *has this happen to it* (the
actor).

1. **Stage light, actor heavy.** The stage is what is affected (a window, a screen, a
   page, a speech bubble). It is a **3 px** outline. The actor is what happens. It is
   **solid**, or 4 px. One actor per icon. Where the object itself is the point
   (settings, lock, folder) it is the actor and there is no stage.
2. **Only 0°, 45° and 90°.** Those are the only angles a 1-bit grid draws cleanly, so
   every curve becomes a 45° chamfer and round things are octagons. That is the
   family's signature.
3. **One wedge** for every direction: the same solid 45° wedge.
4. **The corner.** A modifier (plus, minus, clock, record...) is a solid octagon in
   the bottom-right corner with its symbol cut out (`I.corner()`).
5. **Content lines are 2 px.** Lines that are the stage's content, not its outline
   (the clipboard's text lines), stay 2 px so the 3 px board still reads as the frame.

## Decisions from the hardware rounds

Each of these came from the maintainer looking at the icon on a real keycap. The
preview and the panel disagree often enough that a rendered sheet alone did not
settle any of them.

| Icon | What it is | Why |
|---|---|---|
| All outlines | 3 px | 2 px read faint on the panel next to a solid actor. Every screen, bubble and board went to 3 px, then network, volume mixer and Click to Do did too. |
| Narrator (Win+Ctrl+N) | Speech bubble with a speaker and two sound arcs inside | A bare speaker read as volume control. The bubble says the PC is speaking. |
| Speech recognition (Win+Ctrl+S) | The same bubble with four level bars | The bars sit 3 px clear of the 3 px frame on every side; an earlier version touched it. |
| Display (Win/Super+P) | An outlined screen handing over to a second, solid screen in front of it, with a stand | A single screen with a symbol was not identifiable. This was round 2's P7. |
| Network (Win+Ctrl+F) | Three solid nodes joined in a triangle | A tree of one node and two leaves did not read. This was the simplest of a round of simple shapes (S5). |
| Clipboard history (Win+V) | 3 px board, clip, three 2 px text lines, clock corner | The lines are content, so 2 px. They sit high: 2 px below the clip, 4 px above the bottom edge. Lowering them (the first reading of "move the lines") was wrong. |
| Emoji (Win+. and Win+;) | The face fills the whole grid (`ring(0, 0, 33, 33, ch=9, w=3)`) | The mouth is computed, not drawn: every empty pixel below row 19 at least 4 px from the outline. So its gap to the border is the same at the sides, the diagonals and the bottom. |
| Folder (Ctrl+O) | Retired | It was cut off on the right, and Ctrl+O is an app shortcut now anyway. |

## macOS icons (2026-11, not yet checked on a keycap)

| Icon | What it is | Why |
|---|---|---|
| Screenshot / region to clipboard (Ctrl+Cmd+Shift+3/4) | The clipboard-history board and clip, with the screenshot camera or the snip's dashed region inside | The corner-badge version (a clipboard cut out of the corner octagon) read as a plain square at 8×. The region's dashes are 2 px: they are content inside the 3 px board. |
| Force Quit (Opt+Cmd+Esc) | A solid stop octagon with an X cut out | Close is a window with an X; Force Quit has no window stage, so the two stay apart. |
| Log out (Cmd+Shift+Q) | A 3 px door open on the right, a solid arrow leaving it | |
| App Exposé (Ctrl+Down) | Four 3 px windows, each with the same small solid app mark | Win+Tab (window switch) is four tiles with one solid, so it needed a different sign. |

## KDE Plasma icons (2026-12, not yet checked on a keycap)

The chords are Plasma's defaults as KDE's sources define them (KWin's
`useractions.cpp`, `virtualdesktops.cpp` and its overview and zoom effects, Klipper,
the Spectacle and app `.desktop` shortcuts). Meta+Up/Down showed maximize/minimize on
KDE until then; KWin tiles there. It maximizes on Meta+PgUp and minimizes on
Meta+PgDown.

| Icon | Chord | What it is | Why |
|---|---|---|---|
| Tile top / bottom | Meta+Up / Down | The 3 px frame with its top or bottom half solid | The same grammar as snap left/right, turned 90°. |
| Restore | Meta+Backspace | A 3 px outline of the big size behind, the solid smaller window in front with its title line cut out | Maximize is the window with a big solid block; restore had to read as "smaller again", so two sizes. |
| Overview | Meta+W | A 3 px screen with a strip of three desktop thumbnails (2 px content) above two solid windows | Window switch (four tiles, one solid) and App Exposé (four windows, one mark) were taken. |
| Desktop grid | Meta+G | Six tiles, 3×2, the current desktop solid | Six, not four, so it does not read as window switch. |
| Activities | Meta+Q | Three stacked desktops, the two behind outlined, the front one solid | |
| Move to screen | Meta+Shift+Left / Right | Two small screens with stands, the solid window in the source one, the wedge with a shaft below | The display icon's screens, smaller, plus the family's one wedge. |
| Record region / window | Meta+R / Meta+Ctrl+R | The snip's dashed box, or the window, with the record corner | Screen record is the screen with the record corner, so the stage says what is recorded. |
| Active-window screenshot | Meta+Print | The window stage with the screenshot camera inside | |

Reused: kill a window (Meta+Ctrl+Esc) shows macOS's Force Quit; Dolphin (Meta+E),
System Settings (Meta+I), emoji (Meta+.), zoom (Meta+=/-), desktops (Meta+Ctrl+Left/Right),
region screenshot (Meta+Shift+S, Meta+Shift+Print) and screen recording (Meta+Alt+R)
show the Windows icons for the same actions.

## Host-only icons: tiling window managers (2026-12, not yet checked on a keycap)

`HOST_ICONS` in `hint_icons_stage.py` holds style D drawings that are not in the
font. The host draws them as overlay images on the key bindings of Sway, i3,
Hyprland and niri, which have no built-in hints. Its
`scripts/gen_wm_hint_icons.py --firmware <this repo>/keyboards/polykybd` writes them,
together with the font icons it reuses, to `polyhost/res/wm_hint_icons.json`. After
a change here, run it again (`--check` reports a stale file).

⚠️ One icon stands for one action (maintainer's rule, 2026-12-18). A font icon is
reused only for the same action: `close`, `log_out` (end the session), `lock`,
`screenshot` (whole screen), `snip` (region), `screenshot_window`, `fullscreen`,
`maximize`, `overview`, `desktop_next` / `desktop_prev` (next / previous
workspace). An action with no icon of its own gets none, and the key keeps its image.

| Icon | Command | What it is |
|---|---|---|
| Terminal | `exec` of a terminal | The window solid, its title line and a `>_` prompt cut out. `run` (Win+R) is the outlined window with a solid prompt. |
| Launcher | `exec` of dmenu, rofi, wofi, fuzzel ... | The frame with a solid search field and three 2 px list lines below it |
| Focus left / right / up / down | `focus left` .. | Two outlined tiles; the wedge with its shaft in the one the focus leaves, a solid octagon in the one it goes to |
| Move left / right / up / down | `move left` .. | The same two tiles, the target one solid: the window has moved there |
| Workspace N | `workspace number N` | The screen with its stand, the desktop inside it solid. `grid_view` (all desktops) is another action. |
| Move to workspace N | `move container to workspace N` | Four outlined desktop tiles of `grid_view`'s six and the "r" corner, which takes the place of the other two (with one tile left there, the corner's moat cut it to a fragment) |
| Floating | `floating toggle` | The solid window above two outlined tiles |
| Split horizontal / vertical | `splith`, `splitv` | The 3 px frame with a solid 4 px divider |
| Tabbed | `layout tabbed` | The frame with three tabs at the top, the front one solid, the others 2 px |
| Stacked | `layout stacking` | The frame with three title bars stacked, the top one solid, the others 2 px |
| Toggle split | `layout toggle split` | The split frame with the cycle corner (`ref`) |
| Scratchpad | `scratchpad show` | The solid window inside a dashed stage: a window that is hidden |
| To scratchpad | `move scratchpad` | The dashed stage, a smaller solid window and the "+" corner |
| Resize | `mode "resize"` | The outlined window between two wedges |
| Reload | `reload` | The config sheet with the cycle corner. `refresh` (reload a page) is another action. |

## Retired: the app shortcuts

Copy, cut, paste, undo, redo, select all, find, save, open, print, delete, rename
(F2), refresh (F5) and quit stay drawn in every style but are not written to the
font (`RETIRED`). Their chords mean different things in different programs, so the
built-in hints promised Ctrl+S in programs without save. The host's app overlays
draw them now, per program, where the program documents them. OS chords on the same
letters keep their hints (Win+L lock, Ctrl+Cmd+Q lock).

## Styles not chosen

`--style a|b|c|d|e` switches the whole font; the slots and names stay the same. All
five were shown side by side on contact sheets and D was picked, then tuned on
hardware (the table above). The others are kept so a future comparison starts from
real drawings:

- **a**, outline (`hint_icons.py`): authored on a 28 grid and scaled to 34, 2 px strokes.
- **b**, solid (`hint_icons_solid.py`) and **c**, bold (`hint_icons_bold.py`): heavier
  variants of the same shapes.
- **e**, retro (`hint_icons_retro.py`): 80s home-computer pixel art.

A style other than D has not had D's hardware rounds, so switching back means
redoing them.

## Comparing a change

- **Look at a before/after sheet, at 12× with row numbers, before committing.** A
  1 px move is invisible at 4–5×, and "the lines are on the same y in all four" was
  the right reaction to a 5× sheet. `compare_sheet.py` in the
  `add-polykybd-shortcut-hint` skill draws one against any git revision.
- ⚠️ **Never render variants by rewriting one module and `importlib.reload()`-ing
  it.** Python's bytecode cache is keyed by (mtime, size). A variant that changes
  `14` to `12` in the same second keeps the size, so the reload runs the OLD bytecode
  and every variant comes out identical (2026-10-09, the clipboard variants). Give
  each variant its own module name and run with `python3 -B`.
- **A re-applied unshipped bundle keeps its `content_version`, so a tester's board
  does not pick it up on connect.** Hand over the `.plyf` with
  `polyctl fontpack flash --file symbol.plyf --bundle-id 0`.
