# Split synchronisation

Extracted from `CLAUDE.md` 2026-09-14. The prose is unchanged; only heading levels
and relative links were adjusted to suit a standalone file.

## Split synchronisation
Twelve custom QMK transaction IDs (the `SPLIT_TRANSACTION_IDS_USER` list in `config.h`, 15 with `-DPOLY_DUMMY_TXN_TEST`; `USER_SYNC_POLY_DATA`, `USER_SYNC_OVERLAY_DATA`, `USER_SYNC_COMPRESSED_DATA`, `USER_SYNC_ROI_DATA`, etc.) carry state and overlay data to the slave half over UART with CRC32 validation and up to 10 retries.

⚠️ **`RPC_M2S_BUFFER_SIZE` is a SILENT CEILING on every one of them, and it is a
CAPACITY, not a transfer size.** Two independent facts, both easy to get backwards:

- **Outgrowing it does not fail loudly.** `transaction_rpc_exec()`
  (`quantum/split_common/transactions.c`) checks `initiator2target_buffer_size >
  RPC_M2S_BUFFER_SIZE` and **returns false before sending anything** — while the bulk
  `send_to_bridge()` call sites discard the ack (the *discarding* sibling of the
  "never bool-test `send_to_bridge()`" rule). So a struct that grows past the cap
  produces a master that applies the change and a slave that never hears it, with
  **nothing in the log**. Caught in review, 2026-08-13: `latin_sync_t` went 63 → 90 B
  when the Intl remap gained the punctuation targets. `state.h` now carries a
  `static_assert(sizeof(latin_sync_t) <= RPC_M2S_BUFFER_SIZE)`; add one for any
  struct that can grow.
- ⚠️ **WHERE a wide member goes matters too, and the assert says nothing about it: a
  new `uint32_t` in `poly_sync_t` belongs directly after `crc32`.** The per-transaction
  CRC is computed over `&buf[4]` to the end (`crc32_1byte(&((uint8_t *)in_data)[4],
  in_len - 4, 0)`), so it covers **every** byte of the struct including padding. The
  struct is a `uint32_t` followed by a long run of `uint8_t`, which today has no
  interior padding at all; dropping a 4-byte member into that run makes the compiler
  insert up to 3 alignment bytes **inside the checksummed range**. Both halves run the
  same image and the struct lives in `.bss`, so those bytes are zero and the CRC
  matches — which is exactly why the mistake would not show up in testing, and why the
  rule is positional rather than diagnostic. `doom_pack_auth_crc` (2026-09-19, #298) is
  placed this way and says so in its comment.
- **Raising it costs RAM and nothing else — measured, not reasoned.** The constant
  appears in exactly three places in QMK: the array declaration and the two rejection
  checks. Both ends size the real transfer from `rpc_info.payload.m2s_length`, i.e.
  the caller's own byte count. Verified by building the same tree at 96 and 128 and
  diffing the disassembly: `.text` identical in size, `.bss` +32 (exactly the delta),
  and of 954 differing lines **922 are `.word` RAM address literals**; the only real
  instruction changes are the `cmp` bounds check and two `adds` offsets into shmem.
  **No length, loop-count or transfer-size instruction changes anywhere in the
  image** — so unrelated traffic (matrix scan, pointing pull, overlay bursts) is
  byte-for-byte unaffected. Raised 72 → 96 in the same change; the monolith's `.heap`
  went 3852 → 3828.

⚠️ **The overlay path sits 3 bytes under the old cap — check it before adding a
field.** The 72 was sized for exactly these, all derived from `HID_REPORT_SIZE` 64:
`overlay_sync_t` 67 B, `overlay_map_sync_t` / `dynamic_keymap_sync_t` 68 B, and
**`compressed_overlay_sync_t` / `roi_overlay_sync_t` 69 B**. One more field, or an
`HID_REPORT_SIZE` bump, and an app switch would hit the silent rejection above and
present as missing keycap images. At 96 that path has 27 B of headroom.

Raised 96 → 252 on 2026-10-19 for the firmware relay chunk (`fw_up_chunk_sync_t`:
16-byte header + `FW_UP_RELAY_CHUNK_MAX` 236 data bytes, asserted in `split_fw_up.h`),
so the bulk pipe's 236-byte frames cross the link in one RPC instead of five. 255 is
the hard cap: `transaction_rpc_exec()` takes the length as a `uint8_t`, and
`rpc_sync_info_t.m2s_length` is one byte. The chunk message is sent at its real
length (header + `len`), so a 56-byte HID chunk still costs a 72-byte transaction.


## Split synchronisation

_Moved verbatim from `CLAUDE.md` on 2026-10-10. CLAUDE.md keeps a short pointer._


Twelve custom QMK transaction IDs carry state and overlay data to the slave over UART with
CRC32 validation and up to 10 retries. Sizes, the buffer ceiling arithmetic and the
split42 shmem guard are
[`keyboards/polykybd/docs/protocol/split-sync.md`](split-sync.md).

⚠️ **`RPC_M2S_BUFFER_SIZE` is a SILENT CEILING on every one of them, and it is a CAPACITY
rather than a transfer size.** `transaction_rpc_exec()` returns false **before sending
anything** when a payload exceeds it, and the bulk call sites discard the ack — so a
struct that grows past the cap produces a master that applies the change and a slave that
never hears it, with **nothing in the log**. `state.h` carries `static_assert`s; add one
for any struct that can grow. ⚠️ **The overlay path sits 3 bytes under the old cap** —
one more field, or an `HID_REPORT_SIZE` bump, and an app switch presents as missing
keycap images. Raising the cap costs RAM and nothing else (measured, not reasoned: `.bss`
+32, `.text` identical).

⚠️ **A `user_sync_*` handler runs on the SLAVE's split-protocol THREAD**
(`serial_protocol.c`'s `SlaveThread`, `HIGHPRIO`), concurrently with the slave's main
loop — not in it. So a handler must never touch the keycap SPI bus, the shift registers
or anything the main thread may be mid-way through: record the request and let
housekeeping act (`split_sync_drain_anim_replay()` is the pattern). Starting Eden from
the handler collided with the slave's own boot render and froze it at "100%" with no
render sub-steps — the boot hang that kept the first-run intro off for months (fixed
2026-09-25).

⚠️ **The same thread can call `request_disp_refresh()` while the slave renders.** The end
of a render must not erase that request. `sync_and_refresh_displays()` calls
`begin_disp_refresh()` when a fresh render starts and `finish_disp_refresh()` when it
ends, which keeps a request that arrived in between pending. Before this, the render
ended with `set_disp_refresh(DONE_ALL)` and dropped it. With the master on the right, a
warm app switch's reset started a slave render, ESC (row 0) was drawn before the mapping
chunk arrived, and the ESC program mark stayed stale until the next refresh (fixed
2026-10-18).

## Host state goes to the slave as the report

Maintainer's rule, 2026-11-15. When a host HID command sets state that the slave also
draws (text, a key mask, a mode), the master forwards the HID report itself. It does not
add fields to `poly_sync_t`.

How:

1. The master handles the report, then copies it into `dynamic_keymap_sync_t.commands`
   (`RAW_EPSIZE`, 64 bytes) and sends it on `USER_SYNC_DYNAMIC_KEYMAP_DATA`. The VIA
   keymap writes and cmd 14 (KEYPRESS) do this in `hid_com.c`.
2. `user_sync_dynamic_keymap_data_handler()` (`split_sync.c`) dispatches on
   `commands[0]` and, for `'P'`, on the command byte after it. It runs on the slave's
   split-protocol thread, so it copies the report and sets a flag; housekeeping applies
   it.
3. Both halves run the same parse and apply code on the same bytes.

The overlay uploads (cmds 10, 16-19, 41) follow the same idea on transactions of their
own: `fill_overlay.c` copies the bytes from the report into `overlay_sync_t`,
`compressed_overlay_sync_t` or `roi_overlay_sync_t`, with only the target slot added.

### A keymap write the slave did not acknowledge

Each half stores its own copy of the keymap in its EEPROM and draws its legends from
it. `keymap_relay_report()` (`split_sync.c`) relays a keymap write (set keycode, set
buffer, reset) with 10 attempts and decides the answer to the host
(`base/keymap_relay.h`, `make test:polykybd_keymap_relay`):

| relay result | split link (`is_transport_connected()`) | answer to the host |
|---|---|---|
| acknowledged | any | the report, unchanged |
| not acknowledged | down (a board that runs with one half) | the report, unchanged |
| not acknowledged | up | byte 0 is `id_unhandled` (0xFF) |

The host compares byte 0 of the answer with the command it sent, so 0xFF reads as a
failed write. `PROTOCOL_VERSION` is unchanged. The master has stored the write in
both failure cases.

After any write that was not acknowledged, the master resends its stored keymap to
the slave: `keymap_relay_tick()` (housekeeping) sends one
`id_dynamic_keymap_set_buffer` frame of up to 60 bytes per pass, 24 frames on
split72. It waits while the link is down or a firmware update is active, and waits
1 s after 3 failed attempts for one frame. A later failed write restarts the resend
from offset 0. The flag is in RAM: a slave that was absent for the write and is
connected after the master's next power cycle keeps its old keymap until the host
writes the keymap again. The resend covers the key layers, not the encoder map and
not the macro buffer.

Why:

- `poly_sync_t` is sent whole on every state change (language, layer page, MIDI octave,
  idle, ...). Each byte added there costs every sync, also when the feature is not in use.
- A report is at most 64 bytes, so the relay needs no second size limit. The limit the
  host checks is the report and the feature's own one (pixels on a panel).

What the relay does not give for free: `poly_sync_t` is resent until the slave has it;
a relayed report is sent once. A feature that must not lose state keeps the last report
of each kind and resends it from housekeeping until `sync_succeeded()`, and resends it
after the link comes back.

`poly_sync_t` stays the place for state the master derives itself, such as the active
layer, the idle state and mode flags.
