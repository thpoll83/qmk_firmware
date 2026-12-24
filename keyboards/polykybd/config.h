// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#define RP2040

#define UNICODE_CYCLE_PERSIST true
#define UNICODE_KEY_WINC      KC_RIGHT_ALT
// Key held while QMK's macOS mode types hex digits: Option, or F20 in MacCompose (v38).
#define UNICODE_KEY_MAC       poly_unicode_key_mac()
#if !defined(__ASSEMBLER__)
unsigned char poly_unicode_key_mac(void);
#endif

#define TAP_CODE_DELAY 4

#define DIODE_DIRECTION ROW2COL


// Split link: full-duplex UART (GP5 TX, GP4 RX). The cable is wired straight, so
// SERIAL_USART_PIN_SWAP swaps TX/RX on the master only (serial_vendor.c); one image
// serves both halves.
#define SERIAL_USART_TX_PIN GP5
#define SERIAL_USART_RX_PIN GP4
#define SERIAL_USART_FULL_DUPLEX
#define SERIAL_USART_PIN_SWAP
// Split-link baud; overrides the halconf.h speed table. The PIO UART reaches
// clk_sys/8. 1843200 needs SERIAL_PIO_RX_DMA and passed HIL with 0 link faults
// (docs/protocol/bulk-pipe.md, split-link table). `-e POLYKYBD_SPLIT_BAUD=460800`
// rebuilds the old speed for an A/B on the rig.
#ifndef SERIAL_USART_SPEED
#    define SERIAL_USART_SPEED 1843200
#endif
// ⚠️ RX through DMA into a 256-byte ring (serial_vendor.c). Without it the 8-entry PIO
// RX FIFO leaves 43 us of slack at 1843200 baud; a late drain loses bytes and
// desynchronises the link.
#define SERIAL_PIO_RX_DMA

#define SPLIT_TRANSPORT_MIRROR
#define SPLIT_WPM_ENABLE
// ⚠️ NUM_TOTAL_TRANSACTIONS is capped at 32 and nearly full. A new sync should
// multiplex onto an existing id by payload size (as USER_SYNC_OVERLAY_MAP_DATA does)
// or by op/kind byte (USER_SYNC_FLASH_STAGE, USER_SYNC_SLAVE_DATA).
// USER_SYNC_SLAVE_DATA is the slave->master pull channel (enum slave_data_kind):
// LTR-559 readings and the slave's crash record, the only way a slave crash reaches
// a console. It is unconditional despite the LTR559 name.
#define POLY_LTR559_TXN , USER_SYNC_SLAVE_DATA
// split42 experiment (-DPOLY_DUMMY_TXN_TEST): 3 dummy transactions reproduce the
// transaction count of a SPLIT_POINTING_ENABLE build, to test whether the link
// failure depends on NUM_TOTAL_TRANSACTIONS.
#ifdef POLY_DUMMY_TXN_TEST
#    define POLY_DUMMY_TXN , USER_SYNC_DUMMY1, USER_SYNC_DUMMY2, USER_SYNC_DUMMY3
#else
#    define POLY_DUMMY_TXN
#endif
#define SPLIT_TRANSACTION_IDS_USER USER_SYNC_POLY_DATA, USER_SYNC_LAYER_DATA, USER_SYNC_LASTKEY_DATA, USER_SYNC_LATIN_EX_DATA, USER_SYNC_OVERLAY_DATA, USER_SYNC_COMPRESSED_DATA, USER_SYNC_ROI_DATA, USER_SYNC_DYNAMIC_KEYMAP_DATA, USER_SYNC_OVERLAY_MAP_DATA, USER_SYNC_FLASH_STAGE, USER_SYNC_RESET POLY_LTR559_TXN POLY_DUMMY_TXN, USER_SYNC_FX_DATA
// ⚠️ Append new IDs at the END: a split firmware update has an old and a new half talking
// to each other, and an ID that moves reaches the wrong handler on the old half.

// ⚠️ No EE_HANDS. Handedness is the flash stamp (base/hand_stamp.h). QMK's wear-levelling
// recovery can clear the emulated EEPROM, and EE_HANDS then reads the zero byte as
// `right`. With EE_HANDS defined, split_pre_init() would also erase the whole store
// when eeconfig is not enabled.
// ⚠️ The handedness byte is still written (poly_hand_flush_pending) so a downgrade to
// firmware without the stamp picks the right side.

#define I2C_DRIVER I2CD0
#define I2C1_SCL_PIN GP0
#define I2C1_SDA_PIN GP1
#define I2C1_OPMODE OPMODE_I2C
#define I2C1_CLOCK_SPEED 400000

#define OLED_INIT

#define NOP_FUDGE 0.4

#define SPI_DIVISOR (CPU_CLOCK / 10000000) // CPU_CLOCK is the live clk_sys, so
                                           // SPI stays at 10 MHz whatever the clock

#define RP2040_BOOTLOADER_DOUBLE_TAP_RESET
#define RP2040_BOOTLOADER_DOUBLE_TAP_RESET_TIMEOUT 1000U

// ⚠️ Master to slave: a capacity cap (RAM in split_shared_memory_t), not a transfer size.
// An oversized payload makes transaction_rpc_exec() fail silently, so the halves
// diverge with no log. 252 holds the firmware relay chunk (asserted in
// split_fw_up.h); the RPC length field is a uint8_t, so 255 is the hard cap.
#define RPC_M2S_BUFFER_SIZE 252
// Slave to master: replies are a single ack byte, so this needs no headroom.
#define RPC_S2M_BUFFER_SIZE 72

// During fw_up the slave erases sector by sector (~50 ms each, 62+ sectors) and its
// UART stalls each time. QMK's default of 10 errors would trip after ~4 sectors and
// throttle all RPC for 500 ms.
#define SPLIT_MAX_CONNECTION_ERRORS 200

//######################################
//#          PolyKybd specific         #
//######################################
#define FW_VERSION "1.28.10"
// Each version's wire change: docs/protocol/protocol-history.md.
#define PROTOCOL_VERSION 55
#define POLY_ANIM_NONE  0
#define POLY_ANIM_INTRO 1
#define POLY_ANIM_IDLE  2

// The tap-hold terms are runtime settings (cmd 44): QMK asks the get_*_term()
// hooks in keys_com/tap_hold.c for every tap-hold decision.
#define TAPPING_TERM_PER_KEY
#define QUICK_TAP_TERM_PER_KEY

// Auto Shift (cmd 44 v30) is a runtime setting, off by default: QMK starts with it
// off and the EEPROM load turns it on (note_poly_auto_shift(), state.c).
#define AUTO_SHIFT_DISABLED_AT_STARTUP
// Caps Word: CW_TOGG, or both Shift keys pressed together.
#define BOTH_SHIFTS_TURNS_ON_CAPS_WORD

#define FULL_BRIGHT 50
#define MIN_BRIGHT 1
#define DISP_OFF 0
#define BRIGHT_STEP 1

#define FADE_TRANSITION_TIME 10000
// ⚠️ There is no TURN_OFF_TIME or FADE_OUT_TIME constant: both are per-board settings
// (HID cmd 40), read through get_turn_off_deadline_ms() (base/turn_off.h) and
// get_idle_timeout_ms() (state.h).
// The turn-off is not scaled by the idle timeout; get_turn_off_deadline_ms() waits
// for the fade to end.

// Idle "jitter" style: a key moves its legend to a random spot each time its pulse is
// dark (kdisp_idle). The travel range comes from each glyph's own slack
// (roll_idle_offset, legend_plan_idle_travel()), not from a global cap.
// The pulse is dark ~every 7.5 s; moving on every 3rd dark phase gives ~22 s per key.
#define IDLE_JITTER_PERIOD 3

// Overlay-burst coalescing (base/update.c): a program switch sends a burst of overlay
// reports, and each would trigger a ~50-100 ms re-render. The render waits until:
//   QUIET_MS    - no overlay command for this long;
//   FLUSH_COUNT - this many commands arrived (lower = keys fill in sooner, more renders);
//   MAX_MS      - total hold limit.
// Tune against the LoopProf "ovltot" line on hardware.
#define OVERLAY_COALESCE_QUIET_MS   12
#define OVERLAY_COALESCE_FLUSH_COUNT 8
#define OVERLAY_COALESCE_MAX_MS     120

//######################################
//#          Overlays specific         #
//######################################
#define HID_REPORT_SIZE RAW_EPSIZE

// Bulk pipe (poly_pipe.h): 64-byte CDC packets (QMK default 16; patched guard in
// usb_descriptor.h, docs/build/upstream-patches.md). virtser_task() drains the OUT
// queue once per loop, so CDC_OUT_CAPACITY x 64 B per loop is the host->keyboard
// limit (~500 KB/s). RAM: (IN + OUT capacity) x 64 B.
#ifdef POLYKYBD_BULK_PIPE
#    define CDC_EPSIZE 64
#    define CDC_IN_CAPACITY 4
#    define CDC_OUT_CAPACITY 8
#endif

// USB MIDI. MIDI_ADVANCED handles every QMK_MIDI_* keycode the host editor offers.
// MIDI_SEND_ONLY is a PolyKybd patch (docs/build/upstream-patches.md) that drops the
// computer->keyboard endpoint. Two 64 B send buffers hold 32 note events.
#ifdef MIDI_ENABLE
#    define MIDI_ADVANCED
#    define MIDI_SEND_ONLY
#    define MIDI_STREAM_IN_CAPACITY 2
#endif

// 6 x 60 = 360 bytes = one 72x40 overlay
#define NUM_SEGMENTS_PER_OVERLAY 6
#define BYTES_PER_SEGMENT 60

#define HID_DATA_MAX (HID_REPORT_SIZE-2) // minus VIA cmd byte and PolyKybd cmd byte
#define COMPRESSED_MAX HID_DATA_MAX
#define COMPRESSED_START (HID_REPORT_SIZE-4) // also minus keycode and modifier

#define ROI_MAX (HID_REPORT_SIZE-2) // minus VIA cmd byte and PolyKybd cmd byte
#define ROI_START (HID_REPORT_SIZE-7) // also minus keycode and 4-byte ROI header

#define NUM_OVERLAYS 90
// The modifier variant is the L/R-folded QMK modifier bitmask (bit0 Ctrl, bit1 Shift,
// bit2 Alt, bit3 GUI). ⚠️ Growing it needs wider overlay-mapping fields (see below).
#define NUM_VARIATIONS_WITH_MAP 16

// Number of distinct 360-byte images resident at once. display_to_pool[] maps each
// (slot, variant) to a pool slot, so shared artwork costs one slot. The heaviest
// shipped app needs 62 images.
// ⚠️ The lower bound is set by DOOM: the pool is the game arena (base/overlay.c,
// doom/doom_arena.h), at least ~205 KB / 584 slots.
// ⚠️ Mirrored in ld/RP2040_FLASH_TIMECRIT_DOOM.ld, ld/RP2040_FLASH_TIMECRIT_DOOMPACK.ld,
// doom/pack/build_pack.sh (RAM_SIZE) and PolyKybdHost device_settings.py — all five
// must move together, and the pack's .plyx carries the size in its header.
#define NUM_OVERLAY_SLOTS 600
#define OVERLAY_MAP_IDX_CNT (NUM_OVERLAYS*NUM_VARIATIONS_WITH_MAP)
// --- overlay-mapping wire widths -------------------------------------------
// A mapping report is an LSB-first bit stream of equal-width values, alternating
// `from` (flat (slot, variant) index) and `to` (pool slot).
//   cmd 21 SEND_OVERLAY_MAPPING   - fixed 10 bits (the only one before v12).
//   cmd 33 SEND_OVERLAY_MAPPING_W - data[2] is the width, data[3..] the stream; the
//                                   host groups pairs by the width they need.
#define OVERLAY_MAP_IDX_BITS 10                 // cmd 21's fixed width
#define OVERLAY_MAP_IDX_CNT_PER_REPORT (HID_DATA_MAX*8/OVERLAY_MAP_IDX_BITS)
// cmd 33: one extra header byte for the width, so one fewer data byte.
#define OVERLAY_MAP_W_HDR   3                   // report id + cmd + width
#define OVERLAY_MAP_W_BYTES (HID_REPORT_SIZE-OVERLAY_MAP_W_HDR)
// Widths the decoder accepts; wider than the 8..11 the host sends, for later growth.
// ⚠️ Memory is protected by the per-value range check, not by this range.
#define OVERLAY_MAP_WIDTH_MIN 8
#define OVERLAY_MAP_WIDTH_MAX 16
// cmd 33's width byte also carries flags (v21+). The handler forwards only the masked
// width: bit 7 means OVERLAY_MAP_ICON_FILL on the split transaction.
#define OVERLAY_MAP_W_WIDTH_MASK 0x1Fu
#define OVERLAY_MAP_W_SHOW       0x20u  // enable overlays after applying (cmd 11, 0x01)
#define OVERLAY_MAP_W_RESET      0x40u  // prepare before applying (cmd 11, 0x04|0x40|0x80)
// v23: draw every pair in this report dimmed. Forwarded to the slave as
// OVERLAY_MAP_SYNC_DIM, since 0x80 means OVERLAY_MAP_ICON_FILL there.
#define OVERLAY_MAP_W_DIM        0x80u
// v25: a mapping `to` value offset by this is drawn without the key legend. It stays
// below 2*NUM_OVERLAY_SLOTS (1200), so the repair width (11) holds it.
#define OVERLAY_MAP_NO_LEGEND_OFFSET NUM_OVERLAY_SLOTS
// ⚠️ Values in a stream of `bytes` bytes at `width` bits. There is no count field, so
// host and firmware must agree on this; the host pads by repeating the last pair.
#define OVERLAY_MAP_VALUES(bytes, width) ((uint16_t)((bytes)*8/(width)))
#define OVERLAY_MAP_REPAIR_WIDTH 11
// v40: a `from` of OVERLAY_MAP_KEY_BASE + row * MATRIX_COLS + col is a physical key's
// image. 80 = the split72 matrix, fixed because the test builds have no matrix;
// key_render_helpers.c asserts it fits.
#define OVERLAY_MAP_KEY_BASE  (OVERLAY_MAP_IDX_CNT + 16)
#define OVERLAY_MAP_KEY_CNT   80
#define OVERLAY_MAP_TABLE_CNT (OVERLAY_MAP_IDX_CNT + OVERLAY_MAP_KEY_CNT)
#define UNSET_OVERLAY_MAPPING 0xffff

#define PICO_FLASH_SIZE_BYTES (8 * 1024 * 1024)

// ⚠️ The wear-levelling EEPROM store is at the top of flash (0x7FE000..0x800000),
// inside the resource region (flash map in lib/drivers/fw_staging.h). Raising it grows
// the store down into the DoomPack slot; fw_staging.c asserts the fit.
#define WEAR_LEVELING_BACKING_SIZE 8192

#define OLED_FONT_START	32
#define OLED_FONT_END	126
#define OLED_FONT_H "fonts/base_font.h"
#define OLED_BRIGHTNESS 60
#define OLED_DISABLE_TIMEOUT
#define OLED_UPDATE_INTERVAL 66 //15fps
// Dirty 64-byte blocks sent per loop pass (QMK default 1). One cannot keep up with a
// full-panel redraw every 66 ms. Each block costs ~1.5 ms of I2C; 4 made Eden's core0
// work wait visibly, 2 does not.
#define OLED_UPDATE_PROCESS_LIMIT 2

#define MOUSEKEY_MOVE_DELTA	2

#define USE_CORE1

#define DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT 9

// Only layers 0..8 are stored in EEPROM; the layers from _SL up come from flash
// (poly_keycode_at()). DYNAMIC_KEYMAP_LAYER_COUNT must stay 13 for QMK's assert, so the
// encoder map and macro buffer are placed after the write cap instead, and the macro
// buffer gets the freed space. The bodies expand at the use site (nvm_dynamic_keymap.c).
//
// ⚠️ This needs nothing to write layers >= the cap. The host setters clamp to it and
// our reset walks it. QMK's dynamic_keymap_reset() does not: it writes layers 9..12
// over the encoder map and macros. It is still reachable from eeconfig_init_quantum();
// eeconfig_init_kb() repairs after it (keys_com/board_init.c). Do not add a third call site.
#define DYNAMIC_KEYMAP_ENCODER_EEPROM_ADDR \
    (DYNAMIC_KEYMAP_EEPROM_ADDR + (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * MATRIX_ROWS * MATRIX_COLS * 2))
#define DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR \
    (DYNAMIC_KEYMAP_ENCODER_EEPROM_ADDR + (DYNAMIC_KEYMAP_UPDATE_MAX_LAYER_COUNT * NUM_ENCODERS * 2 * 2))

// --- Macro labels -----------------------------------------------------------
// Labels are a fixed-stride, NUL-padded array at the top of the macro region, outside
// the NUL-delimited body buffer, so the render path finds label(n) without scanning.
// Shrinking DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE keeps QMK's body code away from them.
// 12 bytes fits the 72 px panel in the 10 px face on average; the render truncates by
// pixel width (render_macro_key(), render_key.c).
#define POLY_MACRO_LABEL_LEN   12
#define POLY_MACRO_COUNT       16
#define DYNAMIC_KEYMAP_MACRO_COUNT POLY_MACRO_COUNT

// A macro owns its keycap (it cannot sit inside MT/LT), so each record also says how
// to draw it:
//   style  1 B   POLY_MACRO_STYLE_*
//   icon   4 B   codepoint above the caption, 0 = none (emoji need more than 16 bits)
//   text  12 B   the caption
// One record, not parallel arrays, so the slave never gets half of an update.
#define POLY_MACRO_ICON_LEN    4
#define POLY_MACRO_LOOK_LEN    (1 + POLY_MACRO_ICON_LEN + POLY_MACRO_LABEL_LEN)
#define POLY_MACRO_LABEL_BYTES (POLY_MACRO_COUNT * POLY_MACRO_LOOK_LEN)

// QMK defines this only inside nvm_dynamic_keymap.c; defining it here gives
// poly_macro.c the same value.
#ifndef DYNAMIC_KEYMAP_EEPROM_MAX_ADDR
#    define DYNAMIC_KEYMAP_EEPROM_MAX_ADDR (TOTAL_EEPROM_BYTE_COUNT - 1)
#endif

#define DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE \
    ((DYNAMIC_KEYMAP_EEPROM_MAX_ADDR - DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + 1) - POLY_MACRO_LABEL_BYTES)
#define POLY_MACRO_LABEL_ADDR \
    (DYNAMIC_KEYMAP_MACRO_EEPROM_ADDR + DYNAMIC_KEYMAP_MACRO_EEPROM_SIZE)
