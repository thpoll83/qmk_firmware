#include "overlay.h"
#include "config.h" //for all constants

#include "lib/drivers/disp_array.h"
#include "polymod_rle.h"
#include "map_codec.h"

#include <print.h>
#include <string.h>

// Bit capacity of one keycap overlay row (72x40 = 2880 bits = 360 bytes). Single
// source of truth for the copy-loop "done"/overflow sentinel so the bounds stay
// correct if the display geometry ever changes.
#define OVERLAY_BIT_CAPACITY (SCREEN_WIDTH * SCREEN_HEIGHT)

// Sized for the keycode positions AND, since v40, one entry per physical key after
// them (OVERLAY_MAP_TABLE_CNT, config.h).
static volatile uint8_t display_has_overlay_bits[(OVERLAY_MAP_TABLE_CNT/8)+1];
// Display positions whose overlay is drawn dimmed (cmd 33's OVERLAY_MAP_W_DIM, v23).
// Indexed like display_has_overlay_bits and cleared with it.
static volatile uint8_t display_dim_bits[(OVERLAY_MAP_TABLE_CNT/8)+1];
// ⚠️ overlay_pool[] is the doom easter egg's entire game arena (NUM_OVERLAY_SLOTS*360
// B). Keep it >= ~205 KB: the engine needs ~144 KB of fixed structure plus a >= ~58 KB
// zone heap. The monolith link fails on overflow (.doom_shared is pool-sized), but the
// DoomPack pins its statics at this array's address, so verify both flavours
// (doom/doom_arena.h, doom/README.md "Engine integration state").
#if defined(POLYKYBD_DOOM) && !defined(POLYKYBD_DOOM_PACK)
// Doom dev builds: the pool is the linker's .doom_shared block, shared with the
// engine's zero-init statics (ld/RP2040_FLASH_TIMECRIT_DOOM.ld); game and overlays are
// mutually exclusive. Not zeroed by crt0: the usage bits gate every read, and the reset
// and refill paths memset it.
extern uint8_t __doom_shared_base__[];
#define overlay_pool ((uint8_t (*)[72*40/8])__doom_shared_base__)
#define OVERLAY_POOL_SIZE (NUM_OVERLAY_SLOTS*(72*40/8))
#elif defined(POLYKYBD_DOOM_PACK)
// DoomPack flavour: the pool is pinned at 0x20000000 (.overlay_pool,
// ld/RP2040_FLASH_TIMECRIT_DOOMPACK.ld), so the engine pack's RAM base is constant.
// NOLOAD like .doom_shared.
static uint8_t overlay_pool [NUM_OVERLAY_SLOTS][72*40/8] __attribute__((section(".overlay_pool")));
#define OVERLAY_POOL_SIZE sizeof(overlay_pool)
#else
static /*volatile*/ uint8_t overlay_pool [NUM_OVERLAY_SLOTS][72*40/8]; // ResX*ResY/PixelPerByte
#define OVERLAY_POOL_SIZE sizeof(overlay_pool)
#endif
static uint16_t display_to_pool [OVERLAY_MAP_TABLE_CNT];
_Static_assert(OVERLAY_MAP_KEY_BASE + OVERLAY_MAP_KEY_CNT - 1 < (1u << OVERLAY_MAP_REPAIR_WIDTH),
               "a physical-key `from` must fit the repair width");
_Static_assert(OVERLAY_MAP_KEY_BASE > OVERLAY_MAP_IDX_CNT,
               "the host pads with OVERLAY_MAP_IDX_CNT; it must not name a key");
// v25: bit 15 of a display_to_pool[] entry (MAP_CODEC_ENTRY_NO_LEGEND) marks a
// position whose overlay is drawn without the key legend. The flag costs no RAM.
// Every plain write (set_display_pool_slot, the resets) clears it.
_Static_assert(OVERLAY_MAP_TABLE_CNT <= MAP_CODEC_ENTRY_NO_LEGEND,
               "display_to_pool values must stay below the no-legend bit");

static overlay_fragment_context_t g_fragment_context = {0};


const overlay_fragment_context_t* get_fragment_context(void) {
    return &g_fragment_context;
}

overlay_fragment_context_t* access_fragment_context(void) {
    return &g_fragment_context;
}

void reset_fragment_context(void) {
    memset(&g_fragment_context, 0, sizeof(overlay_fragment_context_t));
}

roi_bounds_t set_fragment_context_from_buffer(const uint8_t *buffer) {
    g_fragment_context.msg_count= 0;
    g_fragment_context.bit_index = 0;
    g_fragment_context.keycode = buffer[0];
    g_fragment_context.modifier = buffer[1]&0x0f;
    g_fragment_context.roi.y = (buffer[2]&0x03) | ((buffer[1]>>2)&0x3c);
    g_fragment_context.roi.yy = buffer[2] >> 2;
    g_fragment_context.roi.x = buffer[3];
    g_fragment_context.roi.xx = buffer[4]&0x7f;
    g_fragment_context.roi.compressed = ((buffer[4]&0x80)!=0);
    // SECURITY: the ROI bounds are raw host bytes, but the keycap is 72x40; unclamped,
    // copy_rectangle_to_overlay_xy would write past the overlay. Clip to the window.
    // x/y are inclusive starts (max SCREEN_-1), xx/yy exclusive ends (max SCREEN_);
    // x == xx is an empty region. The copy loop has a second check.
    bool clamped = false;
    if (g_fragment_context.roi.xx > SCREEN_WIDTH)   { g_fragment_context.roi.xx = SCREEN_WIDTH;      clamped = true; }
    if (g_fragment_context.roi.yy > SCREEN_HEIGHT)  { g_fragment_context.roi.yy = SCREEN_HEIGHT;     clamped = true; }
    if (g_fragment_context.roi.x  >= SCREEN_WIDTH)  { g_fragment_context.roi.x  = SCREEN_WIDTH  - 1; clamped = true; }
    if (g_fragment_context.roi.y  >= SCREEN_HEIGHT) { g_fragment_context.roi.y  = SCREEN_HEIGHT - 1; clamped = true; }
    // Enforce the x<=xx / y<=yy invariant: an inverted/empty range from malformed
    // host input must produce no write (degenerate ROI), never an underflowing loop.
    if (g_fragment_context.roi.x > g_fragment_context.roi.xx) { g_fragment_context.roi.x = g_fragment_context.roi.xx; clamped = true; }
    if (g_fragment_context.roi.y > g_fragment_context.roi.yy) { g_fragment_context.roi.y = g_fragment_context.roi.yy; clamped = true; }
    // Report clamping so the HID layer can log a misbehaving/hostile host instead
    // of silently swallowing out-of-bounds ROI bounds.
    return clamped ? ROI_BOUNDS_CLAMPED : ROI_BOUNDS_OK;
}

void set_fragment_context_key(uint8_t keycode, uint8_t modifier) {
    g_fragment_context.keycode = keycode;
    g_fragment_context.modifier = modifier;
}

void set_fragment_context_bit_index(uint16_t bit_index) {
    g_fragment_context.bit_index = bit_index;
}

void set_fragment_context_byte_len(uint8_t byte_len) {
    g_fragment_context.byte_len = byte_len;
}

void set_fragment_context_msg_count(uint8_t msg_count) {
    g_fragment_context.msg_count = msg_count;
}

void set_fragment_context_roi(uint8_t x, uint8_t y, uint8_t xx, uint8_t yy, bool compressed) {
    g_fragment_context.roi.x = x;
    g_fragment_context.roi.y = y;
    g_fragment_context.roi.xx = xx;
    g_fragment_context.roi.yy = yy;
    g_fragment_context.roi.compressed = compressed;
}


uint8_t (* get_overlay_pool(void))[72*40/8] {
    return overlay_pool;
}

// Throwaway row returned for an out-of-range overlay index — so an OOB access
// neither reads past the pool nor corrupts a real slot. Writes land here and are
// dropped; reads come back blank instead of slot 0's legitimate keycap image.
static uint8_t s_overlay_discard[72*40/8];

uint8_t* get_overlay(uint16_t overlay_idx) {
    // SECURITY: the only place overlay_pool[] is dereferenced. The index comes from the
    // host-programmed mapping (display_to_pool[], cmd 21), so an out-of-range value goes
    // to a discard row (no real slot is read or overwritten), logged once.
    if (overlay_idx >= NUM_OVERLAY_SLOTS) {
        static bool s_logged = false;
        if (!s_logged) {
            s_logged = true;
            uprintf("get_overlay: index %u out of range (max %u) — discarding.\n",
                    (unsigned)overlay_idx, (unsigned)(NUM_OVERLAY_SLOTS - 1));
        }
        return s_overlay_discard;
    }
    return overlay_pool[overlay_idx];
}

uint16_t get_display_pool_slot(uint16_t overlay_idx) {
    return map_codec_entry_slot(display_to_pool[overlay_idx]);
}

void set_display_pool_slot(uint16_t overlay_idx, uint16_t val) {
    display_to_pool[overlay_idx] = val;
}

void mark_display_has_overlay(uint16_t overlay_idx) {
    display_has_overlay_bits[overlay_idx/8] |= (1<<(overlay_idx%8));
}

bool display_has_overlay(uint16_t overlay_idx) {
    return (display_has_overlay_bits[overlay_idx/8] & (1<<(overlay_idx%8))) != 0;
}

void set_display_dim(uint16_t overlay_idx, bool dim) {
    if (dim) {
        display_dim_bits[overlay_idx/8] |= (uint8_t)(1<<(overlay_idx%8));
    } else {
        display_dim_bits[overlay_idx/8] &= (uint8_t)~(1<<(overlay_idx%8));
    }
}

bool display_is_dim(uint16_t overlay_idx) {
    return (display_dim_bits[overlay_idx/8] & (1<<(overlay_idx%8))) != 0;
}

void set_display_no_legend(uint16_t overlay_idx, bool no_legend) {
    display_to_pool[overlay_idx] = map_codec_entry_with_no_legend(display_to_pool[overlay_idx], no_legend);
}

bool display_is_no_legend(uint16_t overlay_idx) {
    return map_codec_entry_no_legend(display_to_pool[overlay_idx]);
}

void reset_overlay_pool(void) {
    memset(overlay_pool, 0, OVERLAY_POOL_SIZE);
}

void clear_display_has_overlay(void) {
    for(int16_t i = 0; i < sizeof(display_has_overlay_bits); ++i) {
        display_has_overlay_bits[i] = 0;
        display_dim_bits[i] = 0;
    }
}

void set_all_display_has_overlay(void) {
    for(int16_t i = 0; i < sizeof(display_has_overlay_bits); ++i) {
        display_has_overlay_bits[i] = 0xff;
        display_dim_bits[i] = 0;
    }
    // MAPPING_ALLSET is the legacy identity mode (pool slot == display position).
    // It never covers the physical-key entries: they map to slot 0 until the host
    // assigns them, so lighting them would draw slot 0 on every key.
    for(uint16_t i = OVERLAY_MAP_IDX_CNT; i < OVERLAY_MAP_TABLE_CNT; ++i) {
        display_has_overlay_bits[i/8] &= (uint8_t)~(1u << (i%8));
    }
}

// Reset every (keycode-slot, modifier-variant) -> pool-slot entry to the identity.
// Rendering uses the host's mapping (cmd 21), but uploads still address a pool slot by
// its flat (slot, variant) index, through this table.
void reset_display_to_pool(void) {
    // ⚠️ The identity is required for uploads; do not zero-fill. Every upload resolves
    // its destination through this table (fill_overlay.c: adjust_overlay_idx_to_mod(),
    // get_display_pool_slot()), and the host uploads images before it sends the
    // mapping (OverlayMRUCache.pool_slot_to_firmware_address: keycode_slot = N % 90,
    // modifier_var = N / 90). Zeroed, every image went to slot 0.
    for(int16_t i = 0; i < NUM_OVERLAY_SLOTS; ++i) {
        display_to_pool[i] = i;
    }
    // Flat indices past the pool can never be an upload destination (the host only
    // ever addresses slots < capacity), so they just need to be in range. Rendering
    // is gated on the usage bits, which every caller clears alongside this.
    for(int16_t i = NUM_OVERLAY_SLOTS; i < OVERLAY_MAP_TABLE_CNT; ++i) {
        display_to_pool[i] = 0;
    }
}

uint16_t copy_rectangle_to_overlay_xy(uint16_t bit_index, uint8_t* dest, const volatile uint8_t* data, const volatile roi_update_data_t* roi, const uint16_t bitlen) {
    uint16_t bit_cnt = 0;
    uint8_t  start_y = bit_index / SCREEN_WIDTH;
    for (uint8_t dest_y = start_y; dest_y < roi->yy; dest_y++) {
        uint8_t start_x = bit_cnt == 0 ? bit_index % SCREEN_WIDTH : roi->x;
        if (start_x == roi->xx) {
            start_x = roi->x;
            dest_y++;
            if (dest_y >= roi->yy) {
                return bit_index;
            }
        } else if(start_x < roi->x) {
            start_x = roi->x;
        }
        for (uint8_t dest_x = start_x; dest_x < roi->xx; dest_x++) {
            bit_index = dest_y * SCREEN_WIDTH + dest_x;
            // SECURITY backstop: dest is a single SCREEN_WIDTH*SCREEN_HEIGHT-bit
            // (360-byte) overlay row. Even if a caller hands us an out-of-range roi
            // (e.g. via the split bridge), never write past it — bail at the row
            // boundary, returning the geometry-derived "done" sentinel callers test.
            if (bit_index >= OVERLAY_BIT_CAPACITY) {
                return OVERLAY_BIT_CAPACITY;
            }
            uint8_t data_byte   = data[bit_cnt / 8];
            uint8_t bit_in_byte = bit_cnt % 8;
            bool    bit_is_set  = ((0x80 >> bit_in_byte) & data_byte) != 0;

            if (bit_is_set) {
                dest[bit_index / 8] |= 0x80 >> (bit_index % 8);
            } else {
                dest[bit_index / 8] &= ~(0x80 >> (bit_index % 8));
            }

            bit_cnt++;
            if (bit_cnt >= bitlen) {
                bit_index++; //for the next call
                return bit_index;
            }
        }
    }
    return OVERLAY_BIT_CAPACITY;
}

uint16_t copy_rectangle_to_overlay(uint16_t bit_index, uint8_t* dest, const volatile uint8_t* data, const volatile roi_update_data_t* roi, const uint8_t data_len) {
    if(roi->compressed) {
        for (uint8_t i = 0; i < data_len; i++) {
            uint8_t buffer[16];
            uint16_t num_bits = rle_decompress(buffer, 16, &data[i], 1, 0);
            bit_index = copy_rectangle_to_overlay_xy(bit_index, dest, buffer, roi, num_bits);
            if( bit_index >= OVERLAY_BIT_CAPACITY) {
                return bit_index;
            }
        }
    } else {
        bit_index = copy_rectangle_to_overlay_xy(bit_index, dest, data, roi, data_len*8);
    }
    return bit_index >= ((roi->yy-1) * SCREEN_WIDTH + roi->xx) ? OVERLAY_BIT_CAPACITY : bit_index;
}
