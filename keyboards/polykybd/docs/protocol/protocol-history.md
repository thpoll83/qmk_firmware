# HID protocol history (PolyKybd)

The per-version narrative moved out of `CLAUDE.md` on 2026-09-10. `CLAUDE.md` keeps
the version TABLE and the rules that still bind; this file is why each version did
what it did.

⚠️ **This is history. The wire facts here are true of the version they describe, not
necessarily of today** — read `CLAUDE.md` and the code first, and treat a rationale
here as the reasoning of the day it was written. Several entries explain a decision
by contrast with a neighbouring command, and those contrasts are the part worth
reading before you change either one.

---

- **`PROTOCOL_VERSION`** (`config.h`, reported in the GET_ID string) gates host
  features. **v2** added `GET_LANG_LIST_PACKED` (cmd `27` / `0x1b`): the language
  list as a count byte + one `(ISO 639-1 idx, ISO 3166-1 alpha-2 idx)` **2-byte
  pair per language** instead of the 4 ASCII chars of cmd `0x08` — it halves the
  emitted bytes/lang and the report count. As of the **P2-only cleanup** (until v46, which
  added cmd `53`), cmd `27` was the only language-list command: the legacy ASCII cmd `0x08` has been
  **retired and now NACKs** (`P\x08!`), dropping its ~570 B `.rodata` table. The
  host has **no ASCII fallback**, and
  firmware older than v2 is unsupported; the rig asserts cmd `0x08` NACKs. The
  index↔code tables are the **frozen, append-only** `lang/iso_lang_country.py`
  (see "Language list encoding" below). **v3** made `SEND_OVERLAY_MAPPING`
  (cmd `21`) **silent** — no per-chunk ACK, matching the other bulk overlay
  commands (`0x0A`, `0x10`/`0x11`, `0x12`/`0x13`). The old ACK was informationless
  (always `.`), discarded unread by the host, and arrived only after the blocking
  UART bridge to the slave — escaped ACKs were the main source of stale replies
  the host had to drain. The host (protocol 3) no longer drains after mapping
  sends; ordering for `enable_overlays` (case 11) is preserved because HID
  reports dispatch sequentially and the bridge completes before case 21 returns.
  **v4** added `GET/SET_IDLE_STYLE` (cmd `28` / `0x1c`): selects the idle
  (anti-burn-in) display style — payload `0xFF` queries (reply byte = current
  style), else sets it (`0` = legacy pulse, `1` = jitter); out-of-range NACKs.
  Persisted in `poly_eeconf_t.idle_style` (flushed at the next suspend/store) so
  it survives reboots. The host (PolyKybdHost) toggles it over this command; the
  rig has a v4-gated round-trip HIL test. See "Idle anti-burn-in styles" below.
  **v5** added the brightness flags (`SET_BRIGHTNESS` cmd 13 payload byte: volatile /
  host-auto). **v6** appends a **per-bundle font-pack version block** to the `GET_ID`
  (cmd 6) reply — AFTER the NUL-terminated id string: `['V'][count][u16 little-endian
  content_version × count]` in bundle-slot order. The host reads it to flash only the
  font-pack bundles the keyboard is missing/behind on (no extra query); older hosts
  stop at the NUL and ignore it. See "Font pack" below. **v9** added
  `GET/SET_GLYPH_SCRIPT` (cmd `30` / `0x1e`): a glyph-script **override** that swaps
  the language-layer letter/digit legends for an alternative script (`0` = standard/off,
  `1` = Tengwar), leaving overlays and OS-hints untouched. `0xFF` queries (reply byte =
  current script), else sets it; out-of-range NACKs. Persisted in
  `poly_eeconf_t.glyph_script`, synced via `poly_sync_t.glyph_script`. The Tengwar
  glyphs ship in a new **`fantasy`** font-pack bundle (the host flashes it on connect);
  with no bundle the override falls back to Latin. See "Glyph-script override" below.
  **v10** makes the glyph script an **open-ended index** and ships 9 more scripts,
  values `2..10`: Elder Futhark runes, Aurebesh, Standard Galactic Alphabet,
  Cirth/Angerthas, IBM VGA/CP437, Commodore 64, Amiga Topaz, APL, Braille — all in the
  (regrown) `fantasy` bundle (`content_version` bumped 1→2). The wire format is unchanged
  (one script byte); the semantic change is that the firmware now **accepts any index
  `0..0xFE`** — an index it doesn't know, or whose font isn't flashed, renders the normal
  legend instead of NACKing. This **decouples "add a font face" from the protocol**: within
  v10 the script set can grow freely (the host may offer more scripts than a keyboard has;
  older keyboards degrade gracefully), so **adding scripts never bumps the protocol again** —
  only a real wire/semantic change would. `0xFF` stays the query sentinel.
  **v11** reframes the **plain (uncompressed) overlay upload** (cmd `10` / `0x0A`): `modifier`
  and `segment` now share **one** header byte — `(segment << 4) | (modifier & 0x0F)` — so the
  header is 4 bytes (`id, cmd, keycode, packed`) and a full 60-byte segment fits the 64-byte
  report **exactly**. The pre-v11 layout carried modifier and segment in *separate* bytes (5-byte
  header), leaving only 59 bytes for a 60-byte segment, so the firmware `memcpy`'d 60 bytes and
  read **1 byte past the report** — harmless on the no-MMU RP2040 but the last byte of each
  segment was undefined (the old FW-7 finding; fixed in the wire format instead of a bounce
  buffer). The firmware unpacks the byte in `hid_com.c` case 10 *before* `set_fragment_context_key`,
  so `adjust_overlay_idx_to_mod` is unchanged; **compressed (`0x10`/`0x11`) and ROI (`0x12`/`0x13`)
  paths are untouched** (their headers already fit).
  **v13** adds `GET/SET_GLYPH_SIZE` (cmd `34` / `0x22`): the size a key's MAIN legend
  is drawn at — `0` small (the original 27 px face), `1` medium, `2` large; `0xFF`
  queries. Persisted in `poly_eeconf_t.glyph_size`, synced via `poly_sync_t.glyph_size`;
  also reachable from the board via `KC_GLYPH_SIZE` on the settings layer.
  ⚠️ **Its range is CLOSED and an unknown value NACKs — the deliberate OPPOSITE of the
  glyph script's open-ended index one command over, and that asymmetry is the thing to
  understand before "fixing" either.** An unknown SCRIPT index falls through to the
  normal legend, so accepting it costs nothing and buys the host freedom to ship faces a
  keyboard lacks. A SIZE names a rendering TIER whose relocation base and baseline the
  firmware must know, so accepting an unknown one would store, sync and persist a
  setting that silently renders small. The two HIL tests assert opposite things about
  their neighbouring commands on purpose (`test_glyph_size_round_trip` /
  `test_glyph_script_expansion`). See "Keycap legend size" below.
  **v14** adds `GET_LAYER_NAMES` (cmd `35` / `0x23`): a read-only reply of
  `[total][count]` followed by `count` NUL-terminated ASCII names of at most 8 chars,
  split across as many reports as they need (54 bytes / one report today). `total` is
  the whole payload length, that byte included.
  The count is deliberately the SAME `DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT` that
  `id_dynamic_keymap_get_layer_count` already answers with — the host editor sizes
  its tab strip from that command and labels the tabs from this one, so two counts
  could let it draw a tab it has no name for. See "Layer names over the wire" below.
  **v15** adds **macros**: `MACRO_INFO` (cmd `36` / `0x24`, read-only — count, label
  stride, capacity u16, bytes-used u16), `MACRO_BODY` (cmd `37` / `0x25`, windowed
  read/write of the shared body buffer: `data[2]` 0 read / 1 write, `data[3..4]` offset
  LE, `data[5]` count, `data[6..]` bytes) and `MACRO_LABEL` (cmd `38` / `0x26`,
  `data[2]` id, `data[3]` 0xFF query else length, `data[4..]` text). All three sit
  behind ONE host feature gate — a host that could read the info header but not the
  bodies would render an editor over data it cannot fetch. See "Dynamic macros" below.
  **v17** adds the **VOLATILE flag** to `SET_UNICODE_MODE` (cmd `20`, `data[3]`):
  non-zero applies the mode in RAM only, leaving EEPROM alone. It exists because at
  Windows logon the host cannot tell "WinCompose is not installed" from "WinCompose
  has not started yet" — so it applies its early reading volatile (plain `Windows`
  IS how the keyboard should type while WinCompose is absent) and re-asserts it
  persistently once it can tell the two apart. Without it, every logon on a
  WinCompose machine wrote `Windows` and then `WinCompose` back over it.
  ⚠️ **The wire change is backwards-compatible in one direction only.** An older
  HOST sends a zero-padded report, so `data[3]` reads 0 = persist — fine. An older
  FIRMWARE ignores `data[3]` and would silently STORE a mode the caller asked not to
  store, which is precisely the transient value the flag exists to keep out of
  EEPROM — so the host gates it (`FEATURE_MIN_PROTOCOL["unicode_mode_volatile"]`) and
  falls back to withholding the ambiguous reading entirely.
  **v18** adds the **idle TIMEOUT** (cmd `40` / `0x28`): `data[2]` 0xFF queries,
  otherwise it is a preset index from `enum poly_idle_timeout`
  (`base/idle_timeout.h`) — 15 s / 30 s / 45 s / 1 min / 2 min / 5 min. The reply is
  `data[3]` = the preset and `data[4..5]` = its duration in SECONDS, little-endian.
  It replaces what was the compile-time `FADE_OUT_TIME`, 2 minutes on every board,
  which was `IDLE_TIMEOUT_2MIN` and the default, so an untouched keyboard behaved
  as before. The default is `IDLE_TIMEOUT_1MIN` since 2026-12-28.
  - ⚠️ **The SET range is CLOSED, the deliberate opposite of the glyph SCRIPT one
    command family over (v10).** An unknown script degrades to the normal legend, so
    accepting it costs nothing and lets the host offer faces a keyboard lacks; an
    unknown timeout would be stored, synced and persisted while the board silently
    resolved it to some other duration. Same reasoning as v13's `GlyphSize`.
  - **The reply carries SECONDS for exactly one reason**: a firmware NEWER than the
    host can add a preset, and the menu should read "10 min" rather than "preset 6".
    That is the only forward-compatibility concession — reading is open, writing is
    not, and the two are not in tension because the host can only offer what it can
    also name.
  - ⚠️ **TURN_OFF_TIME is NOT scaled by it.** They answer different questions: when
    the screensaver starts, and when the panels give up entirely (10 min, still
    fixed). `state.c` `_Static_assert`s per preset that the longest one still leaves
    `FADE_TRANSITION_TIME` inside that deadline — the housekeeping chain tests the
    fade branch before the suspend branch, so a preset past it would reach suspend
    having never entered the idle style at all, and every `IDLE_STYLE_*` would
    silently do nothing.
  - **Persisted as the enum BIASED BY ONE** (`poly_eeconf_t.idle_timeout`), so a
    byte reading 0 — what wear levelling hands back for a byte no build ever wrote —
    is unambiguously "never chosen". That deliberately replaces a second sentinel
    byte of the `idle_style_fmt` kind: that one had to exist because `PULSE` is 0 and
    an explicit choice was indistinguishable from an unwritten byte. Biasing removes
    the collision at the source, costs one byte instead of two, and means a future
    change of the default cannot overwrite a real choice.
  **v19** adds **PRC overlay images** (cmd `41` / `0x29`), PRC for Predictive Range
  Coding. A report carries
  whole images back to back as records: a 6-byte bit-field header (keycode, modifier,
  ROI box, payload length, 4 reserved bits) and the payload; a keycode byte of 0 or the
  end of the report ends the list. Each ROI pixel is range-coded against a probability
  looked up in a fixed 1 KB table (`prc_table_v1.h` in the `polymod_prc` module) by its 10 already
  decoded neighbours. On the shipped templates an icon averages ~28 bytes against ~87
  for the best of the four older encodings, so most images take one report and small
  ones share it. The decoder, the table and the golden vectors are the
  `modules/polykybd/polymod_prc` community module (`make test:polymod_prc`); the
  cmd 41 record header is `base/prc_record.{c,h}` (`make test:polykybd_prc_record`).
  - **The host picks it per image, only where it saves a report**, so the older
    encodings stay in use and in the protocol. An image whose payload does not fit
    one record (15 of 937 template cells) goes out the old way.
  - ⚠️ **The table is part of the format.** Host (`polyhost/res/prc_table_v1.bin`) and
    firmware decode with the identical bytes or draw garbage with nothing reporting an
    error. A retrained table is a new table and a new protocol version; v1 is frozen.
    The firmware test pins its byte sum and three spot values.
  - **Addressed like cmds 16-19** (keycode + modifier variant, through
    `upload_keycode()` and the pool mapping), so MRU and non-MRU uploads resolve the
    same slot whichever encoding carried the image.
  - ⚠️ **Under `MIRROR_OVERLAYS` (MRU mode) the keycode is a POOL SLOT address, not
    a letter, so no upload path runs `translate_a_to_z` there** (`upload_keycode()`
    in `fill_overlay.c`, 2026-10-01). It used to: under a layout that swaps letters
    (de-DE Y/Z, fr-FR A/Q and Z/W) the images in those letter-address slots traded
    places, while the display, which reads by physical keycode, never translated.
    Found by the host's firmware emulator, not on hardware; nothing reported it.
  - **No new split transaction.** The slave copy rides `USER_SYNC_COMPRESSED_DATA` with
    `PRC_BRIDGE_FLAG` (0x80) set in `len`; RLE fragments only ever use 60 and 62. The
    split42 transaction budget is why. A frame that passes its CRC but describes no
    valid image is answered `SYNC_NACK_REFUSED`.
  - ⚠️ **Both halves must run v19.** The master cannot see the slave's version, and
    a pre-v19 slave reads a flagged frame as an RLE fragment: it draws a wrong image
    on its keycaps and desynchronises its RLE fragment state until the next image.
    No out-of-bounds read, because `USE_CORE1` (always on) ignores `len`. The HID
    updater stages the same image to both halves, so this needs one half flashed
    by UF2 on its own, which already breaks other split syncs whenever
    `poly_sync_t` changes.
  - **Decoded on core0 in the HID handler**, not on core1: the receive is already
    gated on core1 being idle, and an icon is estimated at ~0.7 ms (~150 cycles per
    ROI pixel at 200 MHz; not yet measured on the rig). The slave
    waits for core1 to go idle before decoding, like `core1_decompress_fragment`.
  **v20** adds the **overlay icon library** (cmd `42` / `0x2A`,
  `docs/design/overlay-icon-library.md`). Icons the host's templates share live in flash on
  both halves as a PlyI bundle (font-pack layout v2, bundle id 8, the 256 KB tail slot,
  `base/icon_lib.{c,h}`). The host fills a pool slot by sending a `(pool slot, icon id)`
  pair instead of the bitmap: cmd 33's packing (`data[2]` = width 8..16, then 61 bytes
  of pairs, padded by repeating the last pair). Each half blits the glyph from its own
  flash. Measured through the host send path on top of PRC, it cuts cold-switch
  reports over all templates from 1,882 to 776.
  - **Replied, unlike the other bulk writes**: `.` when every pair applied on both
    halves, `!` and `data[3]` = the first pair the host must upload as a bitmap itself.
    A slave that missed or refused the report is pair 0, because a bitmap upload goes
    to both halves and redoing the master's fills is harmless. That is the repair; the
    design's 4-report retry queue was dropped as a second path to the same place.
  - **No new split transaction.** The slave copy rides `USER_SYNC_OVERLAY_MAP_DATA` with
    `OVERLAY_MAP_ICON_FILL` (0x80) set in `width`; a real mapping width never sets it.
    The slave refuses (`SYNC_NACK_REFUSED`) when any pair fails, most likely because it
    lacks the library.
  - **PlyI, not PlyF, is the type check.** The font loader accepts only `PlyF` and the
    icon loader only `PlyI`, so an icon id can never enter the legend lookup. Glyphs
    are row-major MSB-first with their 72x40 placement baked into x/yOffset, and a
    bundle may carry several records because `bitmapOffset` is 16 bits.
  - **The GET_ID `V` block reports `min(master, slave)`** per bundle (new
    `FLASH_STAGE_VERSIONS` op, read from housekeeping at boot and after each COMMIT).
    A half that missed a flash reads as behind and the host's autocheck re-flashes it.
    An older slave never answers the op, so the master's versions stand.
    Later firmware (same protocol): halves that differ report the lower
    version minus one, so the host also re-flashes a slave that is NEWER than the
    master (`fw_up_combined_bundle_version()`).
  **v21** lets cmd `33` carry the **prepare and enable steps** of an app switch as
  flags in its width byte: `OVERLAY_MAP_W_RESET` (0x40) runs cmd `11`'s prepare
  (`MIRROR_OVERLAYS | MAPPING_RESET | USAGE_RESET`) before the pairs are applied, and
  `OVERLAY_MAP_W_SHOW` (0x20) runs cmd `11`'s enable (`DISPLAY_OVERLAYS`) after. Both
  call the same `overlay_flags_on()` as cmd `11`, slave sync and repair arming included,
  so only the USB side changes. A warm switch was prepare + mapping + enable, 3–4
  reports; now it is its mapping reports alone. Measured over all 60 overlay sets
  through the host send path: warm 249 → 129 reports, cold 744 → 684 (a cold switch
  keeps its separate prepare, because the reset must come before the image uploads).
  - **The width is masked** (`OVERLAY_MAP_W_WIDTH_MASK`, 0x1F) before it reaches the
    decoder or the slave. Before v21 the raw byte was forwarded, so a host byte with
    bit 7 set would have been refused on the master as a bad width but read by the
    slave as `OVERLAY_MAP_ICON_FILL`.
  - **A bad masked width is refused before either flag runs**, and the report is not
    bridged. Checking it only in the decoder would run the reset and the enable
    around pairs that are then dropped, leaving overlays on with a stale mapping
    (Sourcery on #319).
  - **Gated on the host side**: a v20 keyboard reads a flagged byte as a width above
    16 and drops the report, so the host sets the flags only at v21+.
  ⚠️ QMK has **no `set_unicode_input_mode_noeeprom()`**; `unicode_config` is `extern`
  and `unicode_input_mode_set_kb()` is the notification the keycap legend rides on,
  so `apply_unicode_mode()` in `hid_com.c` is the persisting path minus one call —
  **no upstream patch**. Note the persisting path never needed help: QMK's
  `eeprom_update_byte` already skips a write when the byte matches, so re-asserting
  the SAME mode has always been free; only the transient wrong value is new.
  ⚠️ **A QMK `*_set_user` hook is a NOTIFICATION, never a setter — and calling one
  to CHANGE state fails in the quietest possible way: the UI moves and the
  behaviour does not.** `unicode_input_mode_set_user()` is what QMK fires *from*
  `set_unicode_input_mode()`, and our override of it (`poly_keymap.c`) does exactly
  one thing: mirror the value into `local_state->unicode_mode` so the language
  layer's Mac/Lnx/Win/WinC/BSD keycaps can draw their ON/OFF switch. Cmd 20 called
  it directly for years, so a host push relabelled those keys while
  `unicode_config.input_mode` — which decides how codepoints are actually typed —
  never moved. Field report 2026-09-08: the layer read **Win ON** at startup while
  emoji still worked (i.e. the keyboard was really in WinCompose mode), and pressing
  the Win key — the one path through the real setter — made behaviour follow the
  legend and broke emoji. **The tell is a state whose display and effect disagree**;
  when you find one, check whether the write went through the setter or the
  callback. The same shape applies to every `*_set_user` QMK exposes, so grep for
  one being called rather than implemented.
  **Bump `FW_VERSION` +
  `PROTOCOL_VERSION` (config.h) and `__protocol__` (PolyKybdHost `_version.py`) in
  lockstep.** ⚠️ The old note here said "the host connect gate is exact-match"; it is
  not, and has not been for a while — the host connects to any protocol `>=
  MIN_SUPPORTED_PROTOCOL` and gates each feature separately through
  `FEATURE_MIN_PROTOCOL` (see `polykybd-claude/docs/repos/PolyKybdHost.md`). So forgetting the bump no
  longer rejects the keyboard; it silently leaves the new feature disabled, which is
  quieter and worse.
  **v22** adds cmd `43` (**REBOOT**): reboot both halves, nothing persisted. It
  exists for the host's boot-loop diagnostic (reboot, wait for the GET_ID fresh-boot
  marker, read cmd `39`, repeat), which needs a reboot it can issue 50 times.
  - **Not cmd `25`.** Set-handedness also reboots both halves, but it rewrites the
    EEPROM byte and the handedness flash stamp on every call.
  - **ACK before the reset**, since the reset never returns; then the slave, with the
    QK_REBOOT key's hardened handoff (20 retries, the whole round re-fired once).
    `shutdown_user()` flushes only dirty state and disarms the watchdog, so a
    deliberate reboot is never archived as a crash.
  - ⚠️ **"ACK before the reset" means the host has the ACK, not that it was
    queued.** A reply waits in the USB endpoint until the host fetches it, 71..103 ms
    after the request on the HIL rig. A reset before that loses it, and a reset
    during the transfer delivers a cut-off report whose last byte is garbage (the
    boot loop's `0xee` and `0xfe` status bytes, 2026-10-21). Every reply followed by
    a deliberate reset (cmds `23`, `25`, `43`, and `FW_UP_APPLY`) goes through
    `raw_hid_send_before_reset()`, which waits up to 200 ms for the endpoint to
    finish. Probe `reboot_ack` (100 reboots on the rig): 60 full replies, 37 lost
    and 3 cut off before, 96 full and 4 lost after.
  - Older firmware NACKs an unknown command; the host gates it on v22.
  **v23** adds cmd `33`'s **DIM** flag (width byte bit 7, `OVERLAY_MAP_W_DIM`): every
  pair in that report is drawn dimmed. On a website the host layers the site's
  overlay over the browser's, and marks the positions the browser's files still own
  (`handler/common.Underlay`), so the site's own shortcuts stand out.
  - **The keyboard draws the dimming, not the host.** Dimming the bitmaps on the
    host would make every browser image a new image to the cache: a re-upload on
    each switch between the plain browser and a website, and no icon-library fill
    (it matches exact pixels). The pool image never changes; the bit lives in
    `display_dim_bits[]`, beside `display_has_overlay_bits[]` and cleared with it.
  - **The ICON is dimmed, never the keycap.** `draw_overlay()` draws every other row
    and column of the bitmap (25% of its pixels, picked on hardware over every-other-
    row and a checkerboard), and cuts the courtyard from the FULL icon, so the legend
    keeps its clearance and its strength. Per-panel contrast was rejected for that
    reason: it would dim the legend too.
  - **Per report, not per pair:** the host sends dimmed and plain pairs in separate
    reports. Every pair writes the bit either way, so a position that moves to a
    plain report is drawn full again.
  - **Two bits for one flag.** Bit 7 is `OVERLAY_MAP_ICON_FILL` on the split
    transaction, so the master forwards the flag as `OVERLAY_MAP_SYNC_DIM` (0x40),
    and the mapping repair replays plain pairs, then dimmed ones.
  - v21/v22 firmware masks the width with 0x1F and draws those icons at full
    strength; the host sets the bit only at v23.
  **v24** adds a **board-flag byte** to cmd `25` (`data[HID_DATA_IDX+1]`,
  `poly_board_op_t`): `0` keeps the stored flags, `1` clears and `2` sets
  `POLY_HAND_FLAG_SPLIT_VBUS` in this half's handedness stamp (`pad[1]`). The flag
  marks a Rev.2 board, which passes VBUS over the split cable, so GP24 reads high on
  both halves; with it set, `is_keyboard_master_impl()` picks the half that
  enumerates on USB (2 s timeout) instead. Rev3 boards are unchanged.
  - **0 means keep**, so an older host, which zero-pads the report, cannot clear the
    flag by setting the side. A value of `3` or more is NACKed before anything is
    written.
  - **This half only.** The flag describes the PCB the master runs on; it is not sent
    to the slave (`poly_reset_sync_t` is unchanged). A Rev.2 pair cannot link before
    the flag is set anyway, so each half is set on its own, plugged in alone.
  - v23 and older firmware ignore the byte and set only the side; the host sends a
    non-zero op only at v24. The boot banner reports the flags on a `board:` line.
  **v25** reads a mapping pair's `to` value of `NUM_OVERLAY_SLOTS` to
  `2*NUM_OVERLAY_SLOTS-1` (600..1199) as pool slot `to - 600`, drawn WITHOUT the
  key legend (`OVERLAY_MAP_NO_LEGEND_OFFSET`, cmd 21 and 33):
  `copy_overlay_to_buffer()` clears the whole 72x40 cell instead of the 3 px
  courtyard, then draws the icon. The host sets it for keys whose overlay replaces
  the keycap, such as a game's ESC mark. It restores per key what the global
  `CLEAR_*` overlay flags did before ea8c0ccef1 (2026-05-07) removed them.
  - **Per pair, in the value itself.** No new command and no flag byte, so flagged
    and plain pairs share reports. A slot below 424 still fits in 10 bits; the
    rest need 11, which the host's width planner already handles.
  - **No RAM.** The flag is bit 15 of the position's `display_to_pool[]` entry: a
    pool slot needs 10 bits and the identity default 11. `get_display_pool_slot()`
    masks it, and every plain write and reset clears it, so `set_display_no_legend()`
    must run after `set_display_pool_slot()`. The slave decodes the same stream,
    and the mapping repair packs the offset back in at width 11.
  - Older firmware rejects such a pair (`to out of pool`) and the key stays blank,
    so the host adds the offset only at v25.
  **v26** adds a **placement op byte** to cmd `30` (glyph script,
  `data[HID_DATA_IDX+1]`, `base/glyph_place_op.h`): `0` keeps the stored placement,
  `1` centres the glyph-script letters and digits, `2` puts their ink at x 1, y 1
  (top-left), so an overlay icon on the right of the keycap leaves them whole. The
  reply adds the placement (`enum poly_glyph_place`, 0 centre, 1 top-left) in
  `data[4]`. It is persisted in `poly_eeconf_t.glyph_place` and synced in
  `poly_sync_t.glyph_place`; the C64 keycap face packs its letter and two cells into
  x 1..30 in top-left mode.
  - **0 means keep**, the cmd 25 v24 pattern: an older host zero-pads the report, so
    setting a script cannot reset a placement chosen with a newer host.
  - **Script `0xFF` with a non-zero op changes the placement only.** `0xFF` was already
    the read request, so an older host's read is unchanged.
  - **A closed range.** An op of `3` or more is NACKed before the script or the
    placement changes.
  - v25 and older firmware ignore the byte and always centre, so the host sends a
    non-zero op only at v26.
  **v27** is font-pack **layout v3** (`fontpack_layout.h`, from `fonts.yaml`
  `bundles:`). No command changes.

  | slot | v2 offset, size | v3 offset, size |
  |---|---|---|
  | emoji | 0x089000, 768 KB | 0x089000, 512 KB |
  | fantasy | 0x149000, 128 KB | 0x109000, 128 KB |
  | latinbig | 0x169000, 348 KB | 0x129000, 348 KB |
  | icons | 0x1C0000, 256 KB | 0x180000, 512 KB |

  - The icon library outgrew 256 KB once every eligible overlay icon is in it
    (448,416 B). Emoji used 220,628 B of its 768 KB.
  - Symbol to emoji keep their start, so their stored bundles stay valid. Fantasy,
    latinbig and icons move: no new slot start equals an old one, so the loader
    (magic, CRC, size) finds no valid header there, reports them missing, and the
    host flashes them once (about 645 KB).
  - BEGIN carries a bundle id, never an offset, so no command changes.
  - The emoji slot limit is now 512 KB. The shipped bundle is 220,628 B; a hand-built
    emoji bundle over 512 KB (developer font-pack tools) fails the v3 loader's size
    check, reads as missing, and the host flashes the shipped bundle in its place.
  - v26 and older firmware have a 256 KB icon slot and refuse a larger library at
    BEGIN, so the host sends a library over 256 KB only at v27.
  **v28** appends an **`A` block** to the GET_ID reply, after `G`: `['A'][u8]`, what
  owns the keycaps. `0` no animation, `1` the one-shot Eden show (the boot intro or
  `KC_EDEN`), `2` the Eden screensaver (`IDLE_STYLE_EDEN`). No command changes.
  - Field 2026-11-09: after a firmware apply the host's connect-time font-pack flash
    ran during the boot intro. The master drew its legends over Eden and the slave
    stayed in Eden. The host now holds that flash until the block reads `0`.
  - The intro starts at the end of `keyboard_post_init_user()`, before the host's
    first GET_ID, so the first reply after a boot already reads `1`.
  - It is the MASTER's state. The slave's show starts from the master's `anim_nonce`
    a few housekeeping passes later and ends at about the same time.
  - v27 and older firmware have no block. The host flashes at once, as before.
  **v29** adds cmd `44`, the **tap-hold terms** (`base/tap_terms.h`).
  - Request: `data[2]` op (0 query, 1 set), `data[3..4]` tapping term ms,
    `data[5..6]` Flow Tap term ms, little-endian. `0xFFFF` leaves a term unchanged.
  - Reply, ACK and NACK alike: `data[3..4]` tapping term, `data[5..6]` Flow Tap
    term, `data[7]` flags (bit 0: Flow Tap is compiled in; 0 on split42).
  - Both ranges are CLOSED, like cmd 40: tapping term 100..500 ms, Flow Tap term
    0..300 ms (0 = off), 10 ms steps. A report with one bad field is NACKed and
    changes neither term.
  - Stored in `poly_eeconf_t.tapping_term` / `.flow_tap_term` as ms / 10 plus one,
    so an unwritten byte (0) means the default (200 / 150 ms), and "off" is not 0.
    Written at the next settings flush, like the idle timeout.
  - Only the master uses the values. Each half stores its own.
  - v28 and older firmware NACK the command; their terms are the compile-time
    200 / 150 ms.
  **v30** extends cmd `44` with **Auto Shift** (QMK `AUTO_SHIFT_ENABLE`).
  - Request: `data[7]` Auto Shift op (0 keep, 1 off, 2 on), `data[8..9]` timeout
    ms, little-endian (0 or `0xFFFF` keeps it). 0 means "keep" because a v29 host
    zero-pads the report: its sets must leave Auto Shift as it is.
  - Reply: `data[7]` gains bit 1 (Auto Shift is compiled in) and bit 2 (Auto Shift
    is on); `data[8..9]` is the timeout.
  - Timeout range 100..500 ms, 10 ms steps, CLOSED like the terms. The default is
    180 ms, because QMK's 175 ms is off the grid. Off by default
    (`AUTO_SHIFT_DISABLED_AT_STARTUP`). A report with any bad field changes nothing.
  - Stored in `poly_eeconf_t.auto_shift` (bit 7 on, bits 0..6 ms / 10), so 0 means
    off at the default. It is after `tail_fmt`, so it has its own marker,
    `tail2_fmt` (0xB6 at offset 164, a high byte of the old keymap).
  - The `AS_TOGG`, `AS_ON`, `AS_OFF`, `AS_UP`, `AS_DOWN` keycodes change the same
    persisted setting (`process_record_user()`); `AS_UP`/`AS_DOWN` step 10 ms.
  - A v29 firmware ignores the new bytes and ACKs, so the host gates them on v30.
  **v31** adds cmd `45` AI and cmd `46` AI_CARD for **AI mode** (`ai_mode.h`,
  `base/ai_events.h`; design: PolyKybdHost `docs/agent-registry-plan.md`). The
  `KC_AI` key (0x7E2A, bound in no keymap) turns the number row `1`..`0` into agent
  cards, ESC into the pager, `-` into dictation and `=` (`+`) into "next waiting
  agent". The keys are found by their keycode on the active default layer
  (`def_layer`). All of it is RAM only and synced to the slave in `poly_sync_t`
  (100 -> 136 bytes).
  - Cmd `45`, op in `data[2]`, closed: any other op NACKs.
    - `0` QUERY. Reply `data[3]` AI mode (0/1), `data[4]` newest event seq (0 = none),
      `data[5]` number keys found on the default layer (0..10), `data[6]` 1 if ESC was found.
    - `1` SET_KEYS. `data[3..12]` state of keys 0..9 (0 empty, 1 working, 2 waiting,
      3 done, 4 idle, 5 stale), `data[13]` flags (bit 0 ESC attention, bit 1 more
      than one page: ESC shows "Next" and pages, bit 2 an agent waits: `+` blinks red
      in AI mode, bit 3 the `-`/`+` cards are there), `data[14..37]` 12 card pool
      slots, u16 little-endian, keys 1..9,0 then `-` then `+`, `0xFFFF` = no card. A
      state past 5, any other flag bit, or a slot of 600 or more (other than `0xFFFF`)
      NACKs and changes nothing. ACK has no data. A number key draws its card only
      when its state is not empty, and `-`/`+` only with flag bit 3, because the
      zeroed slots read as the valid pool slot 0 until the host has sent op 1.
      The host sends op 1 every second, changed or not. The master clears the
      states, flags and slots (and leaves AI mode) at USB suspend and after
      `AI_KEYS_HOST_TIMEOUT_MS` (30 s) without an op 1, so a host that quit, slept or
      was killed leaves no lit key. A host that sends op 1 only on a change sees its
      keys cleared after 30 s.
    - `2` READ_EVENTS. `data[3]` the last seq the host has seen (0 = none). Reply
      `data[3]` newest seq, `data[4]` count n (0..8), then n pairs `data[5+2i]` seq,
      `data[6+2i]` key, oldest first, only the events after the host's seq in ring
      order; a seq not in the ring returns every event held. Nothing is cleared.
  - Cmd `46`: `data[2..3]` u16 little-endian, bits 0..9 pool slot, bits 12..14
    segment 0..5; `data[4..63]` that 60-byte segment of the 360-byte image. Written
    straight into the pool slot, NOT through `display_to_pool`, because the cards are
    written while an app's mapping is live. Relayed to the slave on
    `USER_SYNC_OVERLAY_DATA` with `OVERLAY_SEG_RAW_SLOT` (segment bit 7), so the slave
    marks no display position for it. A slot of 600 or more or a segment past 5 NACKs,
    and so does a segment the slave did not confirm: the master's copy is written, and
    the host sends the whole card again on its next pass.
    Dropped without a reply while DOOM borrows the pool, like cmd 42.
  - A key event in AI mode (a number key 0..9, ESC = 10 the pager, only with flag
    bit 1; `-` = 11 dictation; `+` = 12 next waiting agent) goes into a ring
    of 8 `{seq, key}` entries. seq starts at 1 and wraps from 255 to 1. Each event
    increments the GET_ID `G` counter and prints `ai ev <seq> <key>` on the console.
    Host writes (op 1, cmd 46) do not move `G`.
  - Older firmware NACKs both commands.

  **v32** adds cmd `47` **KEY ATTENTION** (`features/anim/key_attention.h`): the Eden
  intro's focus ripple (`features/anim/focus_ring.h`) on one key, for a program tutorial or
  anything else that points at a key.
  - `data[2]` op, closed: `0` START, `1` CANCEL; any other op NACKs.
  - START: `data[3]` row, `data[4]` col (matrix position; a key without a display
    NACKs), `data[5]` number of ripples (0 = until cancelled), `data[6]` period in
    100 ms units, CLOSED 23..100 (one ripple runs 2.2 s). A bad field NACKs and
    changes nothing; a START replaces a running request.
  - CANCEL ends the request; a ripple already running finishes, so no arc is left
    on the keys it was crossing.
  - Reply `"P\x2F."` / `"P\x2F!"`, no data. RAM only: the request reaches the
    slave in `poly_sync_t` (`attn_seq`, `attn_slot`, `attn_count`, `attn_period`;
    136 -> 140 bytes), and each half starts its own ripples when it sees a new
    `attn_seq`.
  - split42 has no per-keycap ripple: it ACKs a valid request and draws nothing.
  - While a request runs, AI mode's waiting-agent ripple (protocol v31) waits.
  - Older firmware NACKs the command.
  **v33** adds cmd `48`, **runtime combos and tap dance** (`poly_combos.c`,
  `base/combo_store.h`).
  - `data[2]` op: 0 info (`[3]` combo slots, `[4]` tap-dance slots, `[5]` record bytes,
    `[6]` bit 0 available, `[7..8]` combo term ms), 1 get / 2 set (`[3]` kind 0 combo,
    1 tap dance, `[4]` index, `[5..14]` the record), 3 commit (`[3]` bit 0: the other
    half stored the copy, i.e. its flash CRC matches). Set changes RAM only; commit
    writes the flash. SET and COMMIT are refused during a firmware update.
  - Records are five little-endian uint16. Combo: 2..4 trigger keycodes packed from
    the front, then the result. Tap dance: on tap, on hold, on double tap, on
    tap-then-hold, term (0 = the global tapping term, else 100..500 ms in 10 ms
    steps). Tap-dance actions accept basic and modified keycodes, MO, TO and TG only.
    All-zero is an empty slot. Both are CLOSED: a bad record is NACKed.
  - 16 + 16 slots, `TD(0)`..`TD(15)`, in two 4 KB sectors of their own
    (`FW_COMBO_STORE_OFFSET`, below the handedness stamp), so `FW_UP_MAX_SIZE` shrank
    0x1F5000 -> 0x1F3000. A commit appends an image to a free 512 B slot and erases
    only the sector that does not hold the newest image, so power lost during a
    commit keeps the previous records.
  - Each half keeps its own copy. Commit sends every record and the slave writes its
    flash in housekeeping; the master then asks with split op `0xB4` (its record CRC)
    until the slave's flash matches, and only then sets the commit's bit 0. The same
    check runs 3 s after boot and every 60 s, and a mismatch sends every record again.
  - The DOOM monolith has no runtime combos and NACKs every op. v32 and older
    firmware NACK the command.

  **v34** adds op `2` **GUIDE** to cmd `47` (`base/attn_guide.h`): the ripple walks
  the user along a path of layer keys to a target layer. The host's MIDI guide
  sends "Fn on the base layer, then the MIDI key on the Fn layer, until the MIDI
  layer is active".
  - `data[3]` ripples in total (0 = until done or cancelled), `data[4]` period in
    100 ms units (the same closed range as START), `data[5]` target layer,
    `data[6]` number of steps 1..4, then `{row, col, layer}` per step from `data[7]`.
    `layer` is the layer the key is on. A step on the target layer, two steps on
    one layer, a key without a display or any field out of range NACKs and changes
    nothing.
  - The master reads the active layer (the highest of the layer and default layer
    states) on each housekeeping tick and writes the step for it into the same
    `attn_*` fields START uses, so the slave needs nothing new and `poly_sync_t`
    does not grow. Holding Fn moves the ripple at once (a new step replaces the
    running ripple); letting go moves it back. On a layer no step names, nothing
    ripples until one does. The guide ends when the target layer is active, when
    its ripples run out, or on a CANCEL or START.
  - Console: `attn: guide N step(s) to layer L`, `attn: guide step I`,
    `attn: guide done`, `attn: guide ran out`, `attn: refused guide`.
  - A v33 or older firmware NACKs op 2 (the op range is closed).

  **v35** adds cmd `49`, the **host tutorial** (`features/anim/host_tutorial.c`,
  `base/host_tutorial_plan.h`): the host's tutorial scripts (PolyKybdHost
  `services/tutorials`) put two lines on the status displays, darken every key outside
  a set of keys (the spotlight), light them again with the board-reveal wave, and ask
  the master to watch for a key, a layer or a keycode. `data[2]` op, a closed range:
  - `0` INFO: reply `[3]` op bitmask `0x7F`, `[4]` max conditions 4, `[5]` watchdog
    10 s, `[6]` text bytes 59.
  - `1` TEXT: `[3]` length, line 0, then length, line 1, both in the one report
    (together at most 59 bytes); every byte `0x20..0x7E`, the status face. Both empty
    clears the text. The host measures each line against the 128 px panel.
  - `2` SPOTLIGHT: `[3]` flags (bit 0 on; another bit NACKs), `[4..13]` matrix mask,
    bit `row * cols + col`. The dark keys still act when pressed, like the first-run
    lesson's intro mode.
  - `3` REVEAL: `[3]` row, `[4]` col of a key with a display: the board-reveal front
    starts there, lights each dark key it passes and ends the spotlight.
  - `4` ARM: `[3]` count 0..4, then `{kind, a, b}`: `1` key (row, col) pressed, `2`
    layer `a` on (`b` = 0), `3` a key with keycode `a | b << 8` pressed. Replaces the
    set and clears the matches.
  - `5` POLL: reply `[3]` flags (1 text, 2 spotlight, 4 armed), `[4]` armed count,
    `[5]` matched bits (sticky since ARM), `[6]` the highest active layer.
  - `6` END: clears text, spotlight and conditions on both halves.
  - The master forwards TEXT, SPOTLIGHT, REVEAL and END to the slave as the report
    (`docs/protocol/split-sync.md` → *Host state goes to the slave as the report*); `poly_sync_t`
    does not grow. TEXT, SPOTLIGHT and END are resent from housekeeping until the
    slave acks them. Conditions live on the master: only it runs `process_record`.
  - Every 2 s while text or a spotlight is on (no reveal running), the master sends the
    slave a VERIFY report (op `0x80`, relay only, a checksum of the state); a slave that
    restarted unnoticed refuses it and gets TEXT and SPOTLIGHT again. After a link drop
    the master resends them as well.
  - A session with no cmd 49 report for 10 s ends by itself, so a host that crashed
    does not leave the board dark. The host polls every 0.5 s while a tutorial runs.
  - While the first-run tutorial runs, TEXT, SPOTLIGHT, REVEAL and ARM NACK.
  - Not in the DOOM monolith (`POLY_HOST_TUTORIAL`, `rules.mk`): there cmd 49 NACKs as
    an unknown command. RAM in the pack firmware: +108 B.
  - Console: `host tut: op N refused, first-run tutorial active`,
    `host tut: unknown op N`, `host tut: reveal did not reach the slave`,
    `host tut: no host for 10 s, ending`.
  - A v34 or older firmware NACKs cmd 49 (unknown command).

  **v36** adds three **page bytes** to cmd `45` op 1 (SET_KEYS), after the 35 bytes of
  states, flags and slots (`base/ai_events.h`, `AI_SET_KEYS_PAGE_LEN`): the page the
  host shows (0-based), the page count, and a counter the host increases when an agent
  on another page finishes its turn. They reach the slave in `poly_sync_t` (`ai_page`,
  `ai_pages`, `ai_done_seq`).
  - Esc in AI mode shows "Next" and the page as `1/2`.
  - A page change is a new start for the finished-agent ripple: paging from a stale
    agent's key to a done agent's key rang that key before (2026-11-16).
  - The AI key ripples while an agent on another page waits (flag `0x01`), and three
    times when the counter takes a new nonzero value. The first value after a boot is
    the start; `0` is a restarted host and rings nothing.
  - Leaving AI mode records event `13` (`AI_EVENT_LEAVE`) in the op 2 ring while there
    is more than one page, so the host shows page 1 again.
  - Compatibility runs both ways: a host before v36 zero-pads the report, and page
    count `0` keeps the v35 behaviour; a v35 firmware ignores the bytes, so the host
    sends them only from v36. A page not below its count, or a page without a count,
    is NACKed with the rest of the report, before anything changes.

  **v37** adds cmd `50`, the **hardware IDs** of both halves (`lib/drivers/hw_uid.h`): the
  64-bit unique ID of each half's QSPI flash chip (RUID command `0x4B`). The host
  hashes them for the telemetry device count. Reply `P\x32.`, then `data[3]` flags
  (bit 0: `data[4..11]` valid, bit 1: `data[12..19]` valid), `data[4..11]` the ID of
  the half the host talks to, `data[12..19]` the other half's. No request payload.
  - The ID is read once in `keyboard_setup()`, before core1 starts, with interrupts
    off: the read takes the flash out of XIP mode. The handlers use the RAM copy.
  - The master reads the slave's ID on each cmd 50 over `USER_SYNC_FLASH_STAGE` op `5`
    (`FLASH_STAGE_HW_UID`, one retry). The reply carries a magic, because an older
    slave leaves the reply zeroed and the CRC of zeros is 0.
  - Cmd 50 always ACKs. A slave that is unplugged or runs older firmware clears flag
    bit 1, and the host still gets the master's ID. A chip that answers all `0x00` or
    all `0xFF` has no usable ID and clears its bit.
  - A v36 or older firmware NACKs cmd 50 (unknown command).

  **v38** adds value `6`, **MacCompose**, to `SET_UNICODE_MODE` (cmd `20`,
  `data[2]`). It is QMK's macOS mode with F20 held instead of Option while the hex
  digits are typed. The host's keyboard event tap reads the digits between F20 down
  and F20 up, drops them and posts the character with
  `CGEventKeyboardSetUnicodeString`, so Unicode works with every macOS input source.
  QMK's macOS mode needs Unicode Hex Input selected, and since host v1.2.8 the host
  selects the layout that matches the keyboard language.
  - The wire values and their QMK modes are in `base/host_unicode_mode.h`; the
    host's `InputMethod` numbers macOS `1`, QMK numbers it `0`. Value `5` is the
    host's `InputMethod.Unknown` and stays NACKed, like `7` and up.
  - `UNICODE_KEY_MAC` (`config.h`) is `poly_unicode_key_mac()`, which returns
    `KC_F20` in MacCompose and `KC_LEFT_ALT` otherwise. No QMK file changes.
  - The F20 flag is RAM only, on the master. With the VOLATILE flag clear, value `6`
    stores plain macOS, so a keyboard taken to a Mac without the host types
    Option+hex again. `unicode_input_mode_set_user()` clears the flag, so any
    other mode change (another cmd 20 value, a `QK_UNICODE_MODE_*` key) ends it.
  - A code point above U+FFFF still goes out as a UTF-16 surrogate pair (8 digits),
    as in the macOS mode, and the host combines the pair.
  - A v37 or older firmware NACKs value `6`, so the host sends it only from v38.

  **v39** handles **VIA's RGB matrix channel** on the legacy report ids `0x07`
  (`id_custom_set_value`) and `0x08` (`id_custom_get_value`), ported from QMK's
  `quantum/via.c` (`via_qmk_rgb_matrix_set_value` / `_get_value`), which is not built
  because `VIA_ENABLE` is off. The report is VIA's: `data[0]` the id, `data[1]` the
  channel (`3`, `id_qmk_rgb_matrix_channel`), `data[2]` the value id, `data[3..]` the
  value. The reply is the same report, with the value filled in for a get.
  - Value ids: `1` brightness (0..255, scaled to `RGB_MATRIX_MAXIMUM_BRIGHTNESS`; the
    get rounds up where VIA rounds down, so a set of a value a get returned restores
    the stored level exactly), `2`
    effect (`0` switches the matrix off, any other value switches it on with that
    effect, clamped to the built effects), `3` speed, `4` colour (hue, saturation).
  - RAM only: the `_noeeprom` setters. VIA's save (`id_custom_save`, `0x09`) is taken
    by the PolyKybd command dispatch, so nothing is written to EEPROM, and a reboot
    restores the stored settings. The slave follows through `SPLIT_TRANSPORT_MIRROR`.
  - Any other channel or value id is answered as VIA does, with `data[0]` set to
    `id_unhandled` (`0xFF`).
  - Three of VIA's keyboard values come along, also ported from `quantum/via.c`:
    - `0x02` (`id_get_keyboard_value`) value `0x01` (`id_uptime`): this half's
      `timer_read32()`, ms since boot, big-endian in `data[2..5]`. It wraps after about
      49.7 days.
    - `0x03` (`id_set_keyboard_value`) value `0x05` (`id_device_indication`): toggles
      the RGB matrix, RAM only. VIA sends it six times, 200 ms apart, so the matrix ends
      as it started.
    - `0x02` value `0x03` (`id_switch_matrix_state`): `data[2]` is the first row, then
      as many whole rows as fit in `data[3..30]`, each big-endian (1 byte per row on
      both variants, so all rows fit). On the master the rows cover both halves. Any
      program on the host can read the raw HID interface, so a live matrix is a
      keylogger. VIA answers zeros unless built with `VIA_INSECURE`; here the value is
      answered only while `debug_enable` is on (the DB_TOGG key, or a `POLYKYBD_DEBUG`
      test build), the same gate as cmd 14. With debug off it is `id_unhandled`.
    - Any other value id is answered with `id_unhandled`.
  - A v38 or older firmware sends no reply to `0x02`, `0x03`, `0x07` or `0x08` (the
    legacy handler did not know them), so the host and the rig use them only from v39.

  **v40** adds an **image per physical key** to the overlay mapping (cmd `33`), with
  no new command and no new byte: a `from` of `OVERLAY_MAP_KEY_BASE` (1456) +
  `row * MATRIX_COLS + col` names that matrix position, whatever keycode it sends.
  It is for the host's "always show this on that key" drawings (PolyKybdHost
  `docs/mcp-server-plan.md`, version 2b).
  - The entry is stored after the 1440 keycode positions in `display_to_pool[]`
    (`OVERLAY_MAP_TABLE_CNT`), so the no-legend `to` offset (v25), the dim flag (v23)
    and the slave repair work on it unchanged. The repair writes the wire value back
    (`map_codec_index_from()`).
  - `update_displays()` draws it only where the key's keycode has no image
    (`copy_key_overlay_to_buffer()` after `copy_overlay_to_buffer()`), in every
    modifier state, so an app's own icon stays on top.
  - 1440..1455 name nothing: the host pads a report with 1440/1440. `MAPPING_ALLSET`
    leaves the physical-key entries off.
  - The highest value is 1535, so a physical-key pair needs width 11.
  - Compatibility: a v39 or older keyboard ignores every `from` from 1440 up as
    padding, so a host that sends these pairs to it gets no image, not a wrong one.
    The host still sends them only from v40.

  **v41** adds **user language slots** (cmd `51`, `keys_com/user_lang.c`): three keycap
  languages the host defines at run time. Detail: `docs/features/user-languages.md`.
  - Ops: 0 info, 1 begin, 2 data, 3 commit, 4 clear, 5 read. The reply has the status
    (`ULANG_OK` or a `ULANG_ERR_*` reason, `base/user_lang_store.h`) in `data[3]` and
    the slot in `data[4]`.
  - Slot `s` is language number `NUM_LANG + s` (161..163). A slot with a new code is
    appended to the cmd `27` list; a slot that overrides a built-in has that
    language's code, adds no entry, and takes its place in cmd `9` and on the
    language layer.
  - Each slot is one 4 KB flash sector (`FW_USER_LANG_OFFSET`, below the combo store),
    so `FW_UP_MAX_SIZE` shrank 0x1F3000 -> 0x1F0000.
  - The copy to the other half runs in housekeeping, not in the commit; info bit 3
    reports when it matches.
  - cmd `9` NACKs a code that names no language (before v41 it was ACKed and the
    language did not change).
  - cmd `27` is now built at run time from a generated pair table; the built-in part of
    the stream is byte-identical to the v40 literals.
  - Compatibility: a v40 or older keyboard NACKs cmd `51` as unknown, and its cmd `27`
    list has no slot entries. The DOOM monolith answers info with flags 0.

  **v42** adds **screen effects** (cmd `52`, `features/anim/screen_fx.c`): a particle
  engine that draws 8x8 sprites over every keycap of a half for a limited time. The
  firmware knows no effect by name; the host sends the sprites and the motion.
  - Start, one report: `[2]` 1, `[3]` count 1..48, `[4]` sprites 1..4, `[5]` vx and `[6]`
    vy (signed, quarter px per frame, -32..32), `[7]` jitter 0..16, `[8]` drift 0..4 px,
    `[9]` period 4..64 frames (when drift > 0), `[10]` spawn (0 top, 1 bottom, 2 left,
    3 right, 4 anywhere, 5 burst; an edge needs a speed onto the board, a burst needs
    vx > 0 and life > 0), `[11]` life 0..255 frames, `[12]` flags (bit 0 halo, bit 1 per key: every particle on every key at a per-key
    offset, wrapping inside the key; needs spawn 4; bits 4..7: sprite 0..3 scaled, 16x16 px,
    only for a sprite the request has; bit 2: scaled sprites at 4x, 32x32 px; bit 3: EPX
    instead of pixel doubling; bits 2 and 3 need a scaled sprite),
    `[13]` gravity 0..4 (quarter px per frame added to vy each frame; a bottom spawn with
    gravity needs vy² ≥ 384 × gravity), `[14..15]` seconds 1..300 and
    `[16..17]` frame ms 100..1000 (little-endian), `[18..49]` four sprites of 8 rows,
    bit 7 is the left pixel. Stop: `[2]` 0. The whole report is checked
    (`base/screen_fx_plan.c`) before anything changes; split42 NACKs a start.
  - The master sends the request to the other half in its own split transaction,
    `USER_SYNC_FX_DATA`, and NACKs when the connected half does not acknowledge (it then
    sends that half a stop, because a lost reply does not prove a refusal, but not after an
    explicit refusal; if that stop
    also gets no answer, the other half can run the effect alone until its time ends). Each
    half runs its own particles and timer, so nothing is sent per frame. Not in
    `poly_sync_t`.
  - Compatibility: a v41 or older keyboard NACKs cmd `52` as unknown.

  **v43** marks **font-pack layout v5** (`fonts/fonts.yaml`): the asia slot (bundle 3)
  grows from 128 KB to 256 KB for the tier 3 Indic and Southeast Asian scripts. No
  command changes.
  - latinbig gives the 128 KB (348 -> 220 KB, about 163 KB used). flags, emoji,
    emojidict, fantasy and latinbig each start 128 KB later; asia, the slots before it
    and icons keep their place.
  - Three new slot starts equal an old one: flags at the old emoji start, fantasy at the
    old latinbig start, emojidict at the old fantasy start. The loader still rejects what
    it finds there, so each reads as missing and the host flashes it once: the old emoji
    pack (220,628 B) and the old latinbig pack (162,528 B) are larger than the flags and
    fantasy slots (128 KB), and the dictionary loader refuses a pack that has fonts.
  - Older firmware refuses an asia bundle over 128 KB at BEGIN, so the host sends one only
    to v43 or later. While the asia bundle stays within 128 KB (tier 3a: 122,764 B after
    the shadowed-glyph prune), every firmware takes it.
  - A downgrade below v43 does not restore the old layout. A bundle header has no bundle
    id, so older firmware can accept a v5 bundle it finds at another slot's address (for
    example the flags pack at the old emoji start) and report its version for that slot.
    After a downgrade run `polyctl fontpack sync --force`, which flashes every bundle.
  **v44** makes the **display turn-off time a setting** and adds **"turn off now"**.
  Both reuse unused values of existing bytes instead of new commands.
  - Cmd `40` (idle timeout) takes `0x80 + preset` to set the turn-off and `0xFE` to read
    it (`base/turn_off.h`, enum `poly_turn_off`: 0 = 5 min, 1 = 10 min, 2 = 20 min,
    the default, 3 = 30 min, 4 = 60 min). The reply has the idle-timeout shape:
    `data[3]` the preset, `data[4..5]` its seconds, little-endian. A preset past 4 is
    NACKed. Firmware from v18 to v43 NACKs both ranges, because it accepts only 0..5
    and `0xFF` there. Every cmd 40 reply, idle timeout included, echoes the request
    byte in `data[6]` (older firmware leaves 0 there), so the host can tell a late
    idle-timeout reply from a turn-off reply.
  - The compile-time `TURN_OFF_TIME` (20 min) is gone. The deadline is
    `get_turn_off_deadline_ms()`: the preset, but at least 1 s after the idle fade ends,
    so idle 5 min with turn-off 5 min goes dark at 5 min 11 s. The banner's `turn_off=`
    prints that deadline and the preset.
  - The preset is stored biased by one in `poly_eeconf_t.turn_off` (user offset 167)
    with the marker `tail3_fmt` (offset 168, `TAIL3_FMT_OK` 0xD4). The block grows from
    167 to 169 bytes; the datablock version stays 159. Only the master uses the value,
    and each half stores its own, as with the tap terms.
  - Cmd `15` value `2` turns the displays off now, the same end state as the turn-off
    deadline (`poly_suspend()`, idle tracking off, the activity timestamp past the
    deadline so a dead-key wake stays a wake), and prints `Turning off (host).`. A
    key press or cmd `15` value `0` wakes the board. It is NACKed while an
    ACCEPT/REJECT prompt is up or a real DOOM game runs. Firmware before v44 reads any
    non-zero value as "start idle", so value 2 starts the idle fade there; the host
    sends it only to v44. The host uses it on macOS when the computer is awake with
    its display asleep (a DarkWake resumes USB, and the resume lights the keycaps).

  **v45** adds four host-detected Linux desktops to cmd `29`: `POLY_OS_LINUX_XFCE` (8),
  `_CINNAMON` (9), `_COSMIC` (10) and `_MATE` (11), from `$XDG_CURRENT_DESKTOP`. Each has
  its own shortcut hints (`de_hint()` in `features/hints/os_hints.c`), taken from the
  desktop's default bindings; the generic Linux Super rules do not apply to them.
  Otherwise they behave as Linux: the OS action keys send the Linux chords, the
  language legends use the Linux column. The OS key shows the desktop's own logo
  (`ICON_OS_XFCE`, `_CINNAMON`, `_COSMIC`, `_MATE`). Like GNOME and KDE they are
  auto-only (no pin key).
  - Compatibility: older firmware NACKs an OS value of 8 or more, so the host sends these
    only from v45 and plain Linux before.

  **v46** adds cmd `53`, the language set. The built-in language list is numbered by
  `lang/lang_sets.json`: append-only sets of 4-character codes, set N being sets 1..N
  concatenated. Op 0 replies with `LANG_SET_VERSION`, a CRC32 of the built-in codes back
  to back, `NUM_LANG` (u16) and the user slots' codes. A host whose copy of
  `lang_sets.json` has that version with that CRC uses its own list, so a connect reads
  one report instead of the 7 of cmd `27`. Op 1 pages the built-in codes, 14 per report,
  for a host that does not know the set. Cog refuses to generate `hid_com.c` when
  `key_lut` and the sets differ.
  - Compatibility: older firmware NACKs cmd 53, so the host reads cmd `27` below v46.
    cmd 27 is unchanged. The codes and the count in op 1 do not depend on the one-byte
    ISO index table, so the list can grow past what cmd 27 can carry.

  **v47** adds language tags to cmd `53` and moves the language keycodes. A tag is 9
  bytes: language (ISO 639, 2 or 3 letters), script (ISO 15924, 4 letters, empty when
  unused) and country (ISO 3166 alpha-2), each NUL-padded. It is a subset of BCP 47, so
  the private 2-letter stand-ins of the 4-character codes (`hwUS`, `kbDZ`) get their real
  ISO 639-3 code (`haw-US`, `kab-DZ`). `lang_sets.json` lists a tag for each code and
  pins a `tag_crc32` per set. Op 2 pages the built-in tags, 6 per report. Op 3 is op 0
  with the tag CRC32 and 9-byte slot tags. A slot tag is its built-in's tag when a
  built-in has the same code, else `xx-YY` from the slot code. The language keycodes are
  now `0xA000 + enum lang` (`KCL_ENUS` .. `KCL_END`), past the QK_USER range, so their
  count no longer ends at `0x7FFF`. This is the upper part of QMK's Unicode Map range
  (`UM(n)` = `0x8000 + n`): `unicode_map` is limited to `0x2000` entries, so `UM()` keycodes
  end at `0x9FFF`, and `process_unicodemap_poly` skips `0xA000..0xBFFF`. Boot rewrites a stored keymap and the encoder map
  once (`KEYMAP_MIG_LANG_A000`), each keycode with one 2-byte EEPROM write, and the
  stored combos' triggers and results are rewritten too; `0x7E40..0x7EDF` and
  `0x7FA9..0x7FFF` are free.
  - Compatibility: older firmware NACKs ops 2 and 3, so the host uses op 0 and op 1
    below v47. The host names a language keycode in the 0xA000 range from v47 on.

  **v48** gives the user language slots (cmd `51`) a 9-byte tag and fixed language
  numbers. Slot `s` is language `252 + s`, whatever `NUM_LANG` is, so the built-ins end
  at 251 at most and the boot renumbering of a stored language (`lang_num`,
  `ulang_rebase`) is gone; its EEPROM bytes 169..172 stay unused. The slot header is
  version 2 (56 bytes): the tag replaces the 4-character code and the ISO indexes. Begin
  takes the tag at `[5..13]`; info reports it at `[10..18]`, then the overridden
  built-in, the legend CRC32, the language number and the largest chunk. A slot has no
  4-character code of its own: on cmd `7`, `9` and `27` an override has its built-in's
  code and a new language the fixed code of its slot, `qaZZ`, `qbZZ`, `qcZZ` (appended
  to `lang/iso_lang_country.py`: `qa`, `qb`, `qc` and `ZZ`). cmd `53` op 0 lists those
  codes and op 3 the slots' own tags, in the same order.
  - Compatibility: a slot written by v41..v47 reads as empty. An older host's begin
    (code and ISO indexes) is refused with `ULANG_ERR_CODE`, so the host sends the tag
    form only from v48 and offers no slots below it.

  **v49** makes language numbers 16 bits (`poly_lang_t`, `base/lang_num.h`). The
  built-ins can grow to 8189 (`LANG_MAX_BUILTIN`), and the user slots are 8189, 8190
  and 8191, the top of the language keycode range (`KCL_ENUS + n`, `0xA000..0xBFFF`).
  cmd `27` starts with a 2-byte count, little-endian, instead of one byte. cmd `51`
  info appends the overridden built-in at `[26..27]` (`0xFFFF` none) and the slot's
  language number at `[28..29]`, both little-endian; `[19]` and `[24]` keep the byte
  form (`252 + slot`, `0xFF` none). The slot header is version 3: the old reserved byte
  is the high byte of the overridden built-in. The EEPROM keeps the active language's
  byte form in `lang` and the 16-bit number in bytes 169 and 171, valid when byte 170
  is `0xE7` and the byte form matches `lang`. The language recents stay one byte each
  and skip a built-in at 252 or above.
  - Compatibility: version 2 slots and the EEPROM of v48 still read; a stored 252..254
    becomes 8189..8191. A host before v49 reads cmd `27`'s low count byte as the count
    and the high byte as the first pair, so the host reads the 2-byte count from v49 on.

  **v50** adds cmd `54`, the regional flag mask (`keys_com/regional_flags.c`,
  [`docs/lang/regional-flags.md`](../lang/regional-flags.md)). `data[2]` is 0 to read
  and 1 to set; a set carries the 64-bit mask in `data[3..10]`, little-endian, and every
  ACK has the mask in use there. Bit n shows the regional flag with bit n in
  `lang/regional_flags.yaml` on its languages' keys. Another op is NACKed. The master
  stores the mask in EEPROM bytes 173..180, valid when byte 182 is `0xE9` (`tail5_fmt`),
  and forwards the report to the slave on the keymap transaction; it sends it again
  after a failure and every 30 s, so a restarted slave catches up. The regional glyphs
  are in flags bundle 9; with an older bundle every key shows its whole national flag
  (no regional flags, no badges).
  - Compatibility: the mask is 0 on an upgraded board, which shows national flags until
    a v50 host sets it. fr-NC and zg-MA show the flags of France and Morocco while their
    bit is clear (before, the Kanak and Amazigh flags), and zh-TW shows the badge ㄅ.

  **v51** has 16 user languages instead of 3 ([`docs/features/user-languages.md`](../features/user-languages.md)).
  User language i is language number 8176 + i, so the built-in languages end at 8175.
  cmd `51` info `[5]` is 16 and `[28..29]` is 8176 + i; `[24]` (byte form) is 252..254
  for 8189..8191 and `0xFF` for the others. cmd `53` op 4 lists every user language:
  request `[3..4]` first index; reply `[3]` first index, `[4]` count (16), `[5]` n,
  then n entries of 14 bytes (flags: bit 0 filled, bit 1 override; the 4-character
  code; the 9-byte tag), four per report. Op 0 and op 3 and cmd `27` list user languages
  0..2 only: the frozen table has codes for "qa".."qc" only. The codes are "qaZZ".."qpZZ" on cmd `7` and `9`. The sectors take 64 KB at the
  top of staging, so `FW_UP_MAX_SIZE` is 0x1E3000 (was 0x1F0000). The language recents
  hold 16-bit numbers: the high bytes are in EEPROM bytes 185..196, valid when byte 184
  is `0xEB` (`tail6_fmt`) and byte 183 is the CRC-8 of the low and high bytes
  (`mru_lang_check`). A save writes `0xEC` (in progress) alone, the CRC, both arrays,
  then `0xEB` alone; with `0xEC`, or `0xEB` and a wrong CRC, the language recents start
  empty. A power loss inside the first marker write can leave `0x00`, which reads as
  the byte form before v51. The split recents message is 12 bytes longer.
  `poly_sync_t` has `user_lang_mask` after `lang` (the user languages the language
  layer lists), the old `lang_reserved` byte is `user_lang_page`, and `ai_pad` shrinks
  to 1 byte. split72's language layer has user
  language keys `LUSER(3..5)` in the right outer column; with more than six listed,
  `LUSER(5)` pages. On split42, `LUSER(1)` pages with more than two.
  - Compatibility: the three user languages of v49 and v50 (8189..8191) are indices
    13..15, so stored keymaps, the stored active language and the sectors stay valid.
    Their header keeps the old index 0..2 (also when v51 writes it), so a downgrade
    still reads them. A host before v51 lists
    only indices 0..2, so it does not see them: publish the host first. An image larger than 1,932 KB
    is refused (today's is about 750 KB). After a downgrade, user languages 0..12 are
    lost and the recents read the low bytes as old byte forms.

  **v52** adds what the keys of a user language type
  ([`docs/features/user-languages.md`](../features/user-languages.md) → *What the keys type*).
  cmd `51` ops 6 begin (`[4..5]` section length, 0 removes the outputs), 7 data, 8 commit
  (`[4..7]` CRC32), 9 read, 10 typing mode (`[4]` 0 keys, 1 remaps, 2 remaps and
  Unicode, 3 and 4 also the legends of a language without outputs, 3 on a computer with
  the US layout, `0xFF` asks; reply `[5]`). Op 0 info also has `[30..31]` the output length (0
  without outputs), `[32..35]` their CRC32 and `[36]` the typing mode, and its bit 3
  covers the outputs. New status 11: the outputs are damaged or not of the format. The
  slot must be filled before op 6; op 1 and op 4 remove the outputs. On the split link
  the ULANG messages take sector numbers 16..31 for the outputs. The sectors take 64 KB
  below the user languages, so `FW_UP_MAX_SIZE` is 0x1D3000 (was 0x1E3000).
  In modes 2 to 4 a dead key waits for the next letter. The pairs are in the new font-pack
  bundle `compose` (id 10, 8 KB at 0x147000), so the bundle layout is version 7 and the
  GET_ID version block has 11 entries. No other bundle moved or changed; the slot of
  `fantasy` shrank from 128 to 120 KB. A host before v52 ignores the bundle.
  - Compatibility: the typing mode is 0 after a boot, so with a host before v52 nothing
    changes. An image larger than 1,868 KB is refused. A firmware before v52 ignores
    the output sectors, and staging an image above 1,868 KB with it overwrites stored
    outputs from the lowest slot up (store them again after the return to v52). A keyboard that returns to v52 after
    the legends were replaced drops the old outputs: their legend CRC does not match.

  **v53** lets the user choose the flag of a user language. cmd `51` op 1 with bit 1 of
  the flag byte `[4]` takes `[14..15]` LE, the number of the built-in language whose flag
  the slot shows. Without the bit the keyboard chooses the flag as before: the one of the
  built-in it overrides, else of a built-in from the country of the tag. Op 0 info has the
  chosen number in `[37..38]` LE, `0xFFFF` for none. New status 12: no built-in language
  has this number. A chosen flag is drawn without the script badge of its language.
  - Stored after the slot's header, outside the header CRC, with its own check value
    (`ulang_flag_t`). So a firmware before v53 still reads the slot and shows the flag of
    the country. The CHECK between the halves includes the choice (`ulang_slot_crc`).
  - A firmware before v53 refuses the bit (status 6), so a host never believes a flag was
    stored when it was not.

  **v54** lets a user language show its own flag picture. cmd `51` op 1 takes the flag number
  `0xFFFE` for it. The upload then has 284 more bytes after the 3456 legend bytes: a
  56 x 40 picture (1 bit per pixel, rows from the top, bit 7 is the leftmost pixel, 280
  bytes) and its CRC32 LE. Op 3 answers status 4 when that CRC is wrong. Op 0 info has
  `0xFFFE` in `[37..38]` and the CRC32 of the picture in `[39..42]` LE, 0 without one. Op 5
  reads the 280 bytes at offset 3456.
  - 56 columns are the space left of the language code on a language key.
  - A firmware v53 refuses the number (status 12). A slot that a v54 firmware stored shows
    the flag of the country there. The CHECK between the halves includes the CRC of the
    picture (`ulang_slot_crc`).

  **v55** gives a user language a Shift + AltGr level: a legend and an output for each of its
  54 keys. No command changes. The section that cmd `51` op 6 announces can have version 2
  ([`docs/features/user-languages.md`](../features/user-languages.md) → *Shift + AltGr*).
  - The host sends version 1 for a language without anything on Shift + AltGr.
  - A firmware v52 to v54 refuses version 2 (status 11). After a return to one, the outputs
    of such a language are ignored and its keys send the physical keys.

  **v56** lets the user choose the writing direction of a user language. cmd `51` op 1 has two
  more flag bits in `[4]`: bit 2 left to right, bit 3 right to left. The keycaps of a
  right-to-left language draw their brackets mirrored. Without a bit the letters decide, as
  since firmware 1.29.0. Op 0 info has the choice in `[43]`: 0 none, 1 left to right, 2 right
  to left.
  - Both bits together are refused (status 6).
  - Stored after the chosen flag, outside the header CRC, with its own check value
    (`ulang_dir_t`). So a firmware before v56 still reads the slot, and its letters decide.
    The CHECK between the halves includes the choice (`ulang_slot_crc`).
  - A firmware before v56 refuses the bits (status 6), so a host never believes a direction
    was stored when it was not.

  **v57** stores the key lighting that the host set. New value id `5` on the RGB matrix
  channel (v39, legacy id `0x07`): `data[3]` is `0` (store the lights as off), `1` (as on)
  or `2` (the host did not change the switch). It writes the current effect, brightness,
  speed and colour to EEPROM. The setters of v39 stay RAM only.
  - It also updates the synced `RGB_ON` flag. The wake from dark displays reads that flag,
    so lights switched off without a save come back at the next wake.
  - With `2` while the displays are dark, the stored state is `RGB_ON`, because dark
    displays switch the matrix off (`base/rgb_save.h`).
  - Since v57 brightness and colour are also taken while the matrix is off. Before, QMK's
    setter dropped them and the reply still said ok.
  - Refused with `id_unhandled` (`0xFF`) for another `data[3]`, for a get, and while the
    flash cue, the tutorial or Doom has the matrix.
  - A firmware before v57 answers `id_unhandled`, as for every unknown value id.

  **v58** types Korean in the keyboard. No command changes. With the typing modes 3 and 4 of
  cmd `51` op 10 a ko-KR keyboard sends whole syllables as Unicode, and `KC_IME` switches
  between Hangul and Latin letters without a key for the computer
  ([`docs/features/user-languages.md`](../features/user-languages.md) → *Korean syllables*).
  - The last byte of `poly_sync_t` was unused and now has `typing_flags`. The size is the same.
  - A firmware before v58 takes modes 3 and 4 too, and for ko-KR sends the physical keys in
    them. So the host checks the version before it chooses such a mode for Korean.

  **v59** retires `GET_LANG_LIST_PACKED` (cmd `27`): it NACKs (`P\x1b!`), like cmd `8` since
  v2. Its one byte for the language code can name 256 codes, and all 256 are in use, so it
  could not list another language with a private code. cmd `53` (v46) sends the codes as text.
  - A host from v46 reads cmd `53` and is not affected. It asked cmd `27` only after cmd `53`
    failed; that second way is gone.
  - A host before v46 gets no language list. It already misread the list of a v49 or newer
    firmware: it takes the low byte of the 2-byte count as the count, and every pair after
    it is shifted by one byte.
  - A host still needs cmd `27` and the frozen table for firmware v2..v45.

  **v60** marks **font-pack layout v8** (`fonts/fonts.yaml`): each script is in the bundle of
  its region. No command changes.
  - New bundle `ancient` (id 11): runes, Gothic, Ogham and cuneiform. Adlam moved from
    `syllabic` to `mideast`; Hanifi Rohingya, Lisu, Sora Sompeng, Pahawh Hmong and Wancho moved
    from `syllabic` to `asia`. The joined Latin, Greek and Cyrillic letters moved from `asia` to
    `latinbig`, the signs of the invisible characters from `asia` to `symbol`, and the Mayan digits
    from `symbol` to `syllabic`.
  - `syllabic`, `asia` and `flags` have a new start. Their old bundles are not at an address
    that the firmware reads, so they read as absent and the host flashes them once. `symbol`,
    `mideast` and `latinbig` keep their start: the old bundles stay valid until the host flashes
    the new versions. `emoji` keeps its start and has a slot of 256 KB. All other slots are
    unchanged.
  - The host sends `symbol`, `mideast`, `syllabic`, `asia`, `flags`, `latinbig` and `ancient`
    only to v60 or later.
    Older firmware keeps the bundles that it has: it reads the slots of layout v7.
  - After a downgrade below v60, the scripts of `syllabic` and `asia` and the flags are missing
    until the firmware is updated again.

  **v61** types Japanese kana in the keyboard. No command changes. With the typing modes 3 and 4
  a ja-JP or ja-US keyboard makes hiragana from Latin letters and sends the text with Enter
  ([`docs/features/user-languages.md`](../features/user-languages.md) → *Japanese kana*).
  - `typing_flags` has a second bit, `TYPING_MAKES_TEXT`: `KC_IME` is the keyboard's own switch.
  - The keyboard makes no kanji. The host says so in the window that offers the mode.

  **v62** adds cmd 55, the text conversion by the host: Japanese kana become kanji, and Pinyin,
  Zhuyin and Cangjie become Chinese characters. `data[2]`
  is the op, the reply is `P`, 55, `.` or `!`. All numbers are little-endian.

  | op | request, from `data[3]` | reply, from `data[3]` |
  |---|---|---|
  | 0 read | offset, what the host converts (1 kana, 2 Pinyin, 4 Zhuyin, 8 Cangjie) | flags (1: the keyboard keeps text for the host now, 2: Intl held, bits 4 to 7: what the letters of the shown language are, one of the same four numbers), serial of the text, request (0 none, 1 Space, 2 pick, 3 next page, 4 previous page), its id, its argument, serial of the list shown, length of the text, offset, up to 26 characters UTF-16 |
  | 1 picture | strips back to back: pool slot (u16, bit 15 clears the slot first), top, left, height, width, length, PRC payload | |
  | 2 show | serial, count (0..10), page `<< 4` \| pages, 10 slots of the small and 10 of the large pictures (0xFFFF: none) | |
  | 3 answer | id of the request, characters used, length of the answer, offset, units in this report, UTF-16 | |

  The host polls with op 0. A host that has not read for 1 s does not convert
  (`IME_HOST_TIMEOUT_MS`), and Space types the kana as before v62. Chinese keys then go to the computer. Op 2 is refused when nothing
  waits, op 3 when the id is not that of the open request. A build without user languages (the
  DOOM monolith) refuses every op. The feature:
  [`docs/features/user-languages.md`](../features/user-languages.md) → *Kanji*, *Chinese*.
  `typing_flags` has a third bit, `TYPING_AFTER_DIGIT`: the `.` keycap shows the Latin sign.

## HID protocol (host → firmware)
- 64-byte raw HID reports; byte 0 = Report ID, byte 1 = Command ID, byte 2+ = payload
- All responses are prefixed `"P\xNN."` (ACK) or `"P\xNN!"` (NACK)
- **`PROTOCOL_VERSION`** (`config.h`, reported in the GET_ID string) gates host
  features. The per-version rationale is
  [`keyboards/polykybd/docs/protocol/protocol-history.md`](protocol-history.md)
  — **read it before changing any of these commands**, because several were shaped
  by a contrast with their neighbour that the wire format does not show. What each
  version added:

  | v | command | what it did |
  |---|---|---|
  | 2 | `27` GET_LANG_LIST_PACKED | 2-byte ISO index pair per language; the ASCII cmd `8` is RETIRED and NACKs |
  | 3 | `21` SEND_OVERLAY_MAPPING | made silent (no per-chunk ACK), like the other bulk overlay commands |
  | 4 | `28` GET/SET_IDLE_STYLE | idle anti-burn-in style; `0xFF` queries |
  | 5 | `13` SET_BRIGHTNESS | volatile / host-auto flag byte |
  | 6 | `6` GET_ID | appends the per-bundle font-pack version block `['V'][count][u16 × count]` |
  | 9 | `30` GET/SET_GLYPH_SCRIPT | glyph-script override; `0xFF` queries |
  | 10 | `30` | script index becomes OPEN-ENDED — an unknown index renders the normal legend instead of NACKing, so new faces need no protocol bump |
  | 11 | `10` plain overlay upload | modifier+segment packed into ONE header byte, so a 60-byte segment fits the report exactly |
  | 12 | `33` SEND_OVERLAY_MAPPING_W | variable-width mapping (8/9/10/11 bits), silent like cmd 21 |
  | 13 | `34` GET/SET_GLYPH_SIZE | keycap legend size 0/1/2; range CLOSED, unknown NACKs |
  | 14 | `35` GET_LAYER_NAMES | read-only `[total][count]` + NUL-terminated names |
  | 15 | `36`/`37`/`38` | macros: info / body window / label, behind ONE host feature gate |
  | 16 | `39` | crash record read + clear |
  | 17 | `20` SET_UNICODE_MODE | VOLATILE flag in `data[3]` — apply in RAM, leave EEPROM alone |
  | 25 | `33` SEND_OVERLAY_MAPPING_W | a `to` of 600..1199 is slot `to - 600` drawn without the legend |
  | 29 | `44` GET/SET_TAP_TERMS | tapping term and Flow Tap term; ranges CLOSED, unknown NACKs |
  | 31 | `45` AI, `46` AI_CARD | AI mode: number-row states and cards, key events; op and states CLOSED |
  | 32 | `47` KEY_ATTENTION | the focus ripple on one key; op and period CLOSED |
  | 34 | `47` op 2 GUIDE | the ripple follows a path of layer keys to a target layer |
  | 37 | `50` HW_ID | flash unique IDs of both halves; always ACKs, flag bits say which are valid |
  | 38 | `20` SET_UNICODE_MODE | value `6` MacCompose: macOS mode with F20 held instead of Option; RAM only |
  | 46 | `53` LANG_SET | language set version + CRC32 (op 0), built-in codes 14 per report (op 1) |
  | 47 | `53` ops 2, 3 | 9-byte language tags, 6 per report (op 2), tag CRC32 + slot tags (op 3); language keycodes at `0xA000` |
  | 59 | `27` GET_LANG_LIST_PACKED | RETIRED and NACKs; `53` is the only language list |
  | 60 | — | font-pack layout v8: scripts by region, new bundle `ancient` (id 11); no command changes |

  ⚠️ **v13's CLOSED range is the deliberate OPPOSITE of v10's open one, one command
  over.** An unknown SCRIPT falls through to the normal legend, so accepting it costs
  nothing and lets the host ship faces a keyboard lacks. A SIZE names a rendering tier
  whose relocation base and baseline the firmware must know, so accepting an unknown
  one would store, sync and persist a setting that silently renders small. The two HIL
  tests assert opposite things about neighbouring commands **on purpose** — do not
  "make them consistent".

  ⚠️ **A QMK `*_set_user` hook is a NOTIFICATION, never a setter — and calling one to
  CHANGE state fails in the quietest possible way: the UI moves and the behaviour does
  not.** `unicode_input_mode_set_user()` is what QMK fires *from*
  `set_unicode_input_mode()`, and our override only mirrors the value for the keycap
  legend. Cmd 20 called it directly for years, so a host push relabelled those keys
  while `unicode_config.input_mode` never moved (field, 2026-09-08: the layer read
  **Win ON** while emoji still worked). **The tell is a state whose display and effect
  disagree**; when you find one, check whether the write went through the setter or the
  callback. Grep for any `*_set_user` being CALLED rather than implemented.

  **Bump `FW_VERSION` + `PROTOCOL_VERSION` (config.h) and `__protocol__`
  (PolyKybdHost `_version.py`) in lockstep.** ⚠️ The connect gate is NOT exact-match —
  the host connects to any protocol `>= MIN_SUPPORTED_PROTOCOL` and gates each feature
  through `FEATURE_MIN_PROTOCOL` — so forgetting the bump no longer rejects the
  keyboard, it silently leaves the new feature disabled. Quieter, and worse.
- **Cmd `32` = main-loop profiler control — present ONLY in a
  `POLYKYBD_LOOP_PROFILE` build, and bumps NO `PROTOCOL_VERSION`** (dispatched
  independently like cmd 31 / the fontpack commands). Sub-commands `0` RESET / `1`
  READ (binary snapshot, `data[3]` = page) / `2` LOG. ⚠️ The whole `case 32` is
  inside `#ifdef POLYKYBD_LOOP_PROFILE`, so a normal build **NACKs** it — that
  NACK is the deliberate capability signal telling a host "no profiler here"
  instead of handing back a page of zeros. Consumed by the rig's automated perf
  run; see `keyboards/polykybd/dev/profiling/README.md`.
- Overlay transmission: each keycap overlay (360 bytes) is split into 6 × 60-byte segments (cmd `0x0A`, protocol 11+: modifier+segment packed into one header byte), or sent RLE-compressed in 1–2 packets (cmds `0x10`/`0x11`)
- ROI updates (cmds `0x12`/`0x13`) allow partial refresh of a keycap's display area
- Overlay index = `keycode_slot + 90 * modifier_variant` (9 variants: bare, Ctrl, Shift, Ctrl+Shift, Alt, Ctrl+Alt, Alt+Shift, Ctrl+Alt+Shift, GUI)
- ⚠️ **That flat index is the only ADDRESS an overlay upload has, and it is
  resolved through `overlay_map[]` — so `reset_overlay_mapping()`'s identity
  default is LOAD-BEARING FOR WRITES, not just a display convenience.** All three
  write sites in `fill_overlay.c` (plain / compressed / ROI) run the same pair the
  render path does — `adjust_overlay_idx_to_mod()` then `get_overlay_mapping()` —
  and the host addresses pool slot N by sending the (keycode, modifier) pair whose
  flat index *is* N (`OverlayMRUCache.pool_slot_to_firmware_address`: `kc = N % 90`,
  `mod = N // 90`). It uploads every image **before** sending the real display→pool
  mapping, so the identity must hold throughout that window. Zeroing the table
  "because the pool is no longer variant-indexed" sent every image to slot 0:
  nearly every keycap blank, the whole set piled onto Esc (field, 2026-08-01 —
  cost a hardware round). The pool being smaller (600) than the flat index space
  (810) only changes the identity's **extent**: indices `< NUM_OVERLAY_SLOTS` are
  identity, the rest are a 0 fill that can never be an upload destination.

## Telling the host something changed ON THE BOARD

Most state flows host → keyboard, so the host knows what it set. The reverse
direction — the user changes something with a keycode, records a macro, remaps a
key — has no natural notification, and the host's caches then go stale. There are
exactly three ways to close that, and the ranking is not obvious:

| | extra HID reports | latency | new machinery |
|---|---|---|---|
| a counter on a reply the host ALREADY polls | **0** | ≤1 s | none |
| a dedicated command the host polls | 1 per interval | the interval | one command + an RPC method |
| an unsolicited report pushed by the firmware | 1 per event | instant | a reader, framing, drain routing |

⚠️ **Check what the host already asks for BEFORE reaching for a back channel.** The
host's reconnect probe sends **GET_ID and GET_LANG every second**, forever, whenever
a keyboard is attached (`PolyKybdHost` `poly_core.py`, `RECONNECT_CYCLE_MSEC = 1000`).
So a byte on the GET_ID reply reaches the host within a second at **zero** additional
cost, and both other options are solving a problem that does not exist. This was
nearly missed twice — once by designing a MACRO_INFO field the editor would have had
to poll, once by proposing a console line — because the existing poll is invisible
from the firmware side.

- ⚠️ **UNSOLICITED raw HID is not a drop-in, and the cost is NOT bandwidth.** The event
  rate for anything a human does on the board is tens per day against the ~173,000
  exchanges/day the probe alone already generates, so volume is a non-issue and should
  not be the argument. What stops it is that **nothing reads that interface except a
  pending command**: `send_and_read_validate` writes, then reads until it matches the
  expected prefix and **drains everything else**, so an unsolicited report is discarded
  by the next probe within a second. Its comment states the invariant the drain rests
  on — *"Since protocol v3 the firmware sends no unsolicited replies, so a stale reply
  here means one thing only"* — and v3 was the change that made `SEND_OVERLAY_MAPPING`
  silent precisely to reduce escaped ACKs. Push makes a stale reply mean two things, in
  the code path with the stale-reply bug history. Do not add it without a distinguishable
  prefix, routing in the drain, and an idle reader.
- **The CONSOLE is push-shaped and already tapped** (`CrashScanner` on the host, the
  rig's `ConsoleTap`), so it is the cheapest push — but it is lossy by construction
  (QMK drops output nobody drains, and nothing drains it during a flash), it does not
  survive a re-enumeration, it arrives as report-sized FRAGMENTS rather than lines, and
  **any local process can read it**, which is why keystroke logging is gated on
  `debug_enable`. So: **the console may announce, never define.** Anything it says must
  also be answerable over raw HID, and the pull is the truth. `crash_record` is the
  model — the console line announces, cmd 39 reads the same record back — and nothing
  breaks when the line is lost.

**The mechanism: `['G'][u16 state_generation]` in the GET_ID reply**, bumped by
`poly_state_touch()` whenever the BOARD changes something the host may be caching. One
counter covers macros, glyph script, glyph size, idle style, the OS pin, the default
layer and a board-side key reassignment; the host re-reads whatever it has open when
the value moves. It does not say WHAT changed, which is all "refresh what is on screen"
needs.

- ⚠️ **It goes AFTER the `V` font-pack block, never before it.** The host finds that
  block positionally — `parse_id_version_block` (`hid_fontpack.py`) requires `'V'` at
  exactly `nul + 1` — so prepending anything makes every deployed host read "no bundles
  on the device" and **re-flash all eight bundles on every connect**. Both blocks are
  tag-led, so a new host parses `V` first and then looks for `G`.
- **The budget is a `_Static_assert` in `hid_com.c`, not a number in a comment** —
  `sizeof(POLY_GET_ID_STR) + 2 + FONTPACK_BUNDLE_COUNT*2 + 3 <= HID_REPORT_SIZE`. Every
  term moves (the version string grows; the `V` block grows TWO BYTES PER BUNDLE), so a
  measured figure would go stale, and both emitters DROP their block rather than
  truncate if it does not fit — which would cost the host its font-pack versions
  silently and re-flash every bundle on every connect. Mutation-checked: lowering the
  bound fails the build with the assert's own message. Roughly 11 bytes spare at 8
  bundles, i.e. five more.
- **A missing `G` block means "no generation available"**, so an older firmware degrades
  to the previous behaviour (the host re-reads when a view is opened) rather than
  failing.
- **Bump it for host-initiated changes too.** Distinguishing them saves one re-read and
  costs a rule someone has to remember.
- ⚠️ **This IS an enumerated list of call sites, which is the shape that goes stale here
  — and it is acceptable ONLY because of how it fails.** Forgetting a `poly_state_touch()`
  leaves the host's view stale until something else refreshes it, i.e. exactly today's
  behaviour; it can never corrupt state or mis-classify anything. Contrast
  `sync_is_link_fault()`, where a forgotten case produces a WRONG answer, and which is
  therefore written as a complement rather than a list.

