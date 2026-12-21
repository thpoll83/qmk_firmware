#pragma once

// Overlay vocabulary:
//   overlay_pool[NUM_OVERLAY_SLOTS][360]  the bank of keycap images, addressed by a
//                                         pool slot (0..599).
//   display_to_pool[OVERLAY_MAP_IDX_CNT]  display position -> pool slot. A display
//                                         position is keycode slot (0..89) + 90 *
//                                         modifier variant (0..15).
//   display_has_overlay_bits[]            1 bit per display position: has an image
//                                         (the render gate).
// Variants with the same artwork share one pool slot, so the pool (600) is smaller
// than the position space (1440). The host uses the same terms (OverlayMRUCache:
// display_flat_idx(), pool_slot_to_firmware_address()); keep them aligned.

#include <stdint.h>
#include <stdbool.h>


typedef struct _roi_update_data_t{
    uint8_t x;
    uint8_t y;
    uint8_t xx;
    uint8_t yy;
    bool compressed;
} roi_update_data_t;

typedef struct _overlay_fragment_context_t {
    uint8_t           keycode;
    uint8_t           modifier;
    uint8_t           byte_len;
    roi_update_data_t roi;
    uint16_t          bit_index;
    uint8_t           msg_count; //only used for the bridge
} overlay_fragment_context_t;

// Outcome of decoding an ROI overlay header (see set_fragment_context_from_buffer).
// Named so the call site reads unambiguously instead of testing a bare bool.
typedef enum {
    ROI_BOUNDS_OK = 0,       // host bounds were within the display
    ROI_BOUNDS_CLAMPED = 1,  // out-of-range bounds had to be clamped (log it)
} roi_bounds_t;

const overlay_fragment_context_t* get_fragment_context(void);
overlay_fragment_context_t* access_fragment_context(void);
void reset_fragment_context(void);
// Decode an ROI overlay header from a HID payload into the fragment context,
// clamping out-of-range ROI coords to the display. Returns ROI_BOUNDS_CLAMPED if
// any value had to be clamped (the host sent out-of-bounds bounds), so the caller
// can log it, else ROI_BOUNDS_OK.
roi_bounds_t set_fragment_context_from_buffer(const uint8_t* buffer);
void set_fragment_context_key(uint8_t keycode, uint8_t modifier);
void set_fragment_context_bit_index(uint16_t bit_index);
void set_fragment_context_byte_len(uint8_t byte_len);
void set_fragment_context_msg_count(uint8_t msg_count);
void set_fragment_context_roi(uint8_t x, uint8_t y, uint8_t xx, uint8_t yy, bool compressed);

uint8_t (*get_overlay_pool(void))[72*40/8];

uint8_t* get_overlay(uint16_t overlay_idx);

uint16_t get_display_pool_slot(uint16_t overlay_idx);

void set_display_pool_slot(uint16_t overlay_idx, uint16_t val);

void mark_display_has_overlay(uint16_t overlay_idx);

// Checks if the specified overlay is marked as being used.
// Global variables: display_has_overlay_bits
bool display_has_overlay(uint16_t overlay_idx);

// Marks a display position's overlay as drawn dimmed, or full (v23, cmd 33 bit 7).
// Global variables: display_dim_bits
void set_display_dim(uint16_t overlay_idx, bool dim);

// True when the display position's overlay is drawn dimmed. Cleared with
// display_has_overlay_bits (clear_display_has_overlay / set_all_display_has_overlay).
bool display_is_dim(uint16_t overlay_idx);

// Marks a display position's overlay as drawn without the key legend (v25, a mapping
// `to` offset by OVERLAY_MAP_NO_LEGEND_OFFSET). Stored in display_to_pool[]'s bit 15, so call it
// AFTER set_display_pool_slot(), which clears the bit.
// Global variables: display_to_pool
void set_display_no_legend(uint16_t overlay_idx, bool no_legend);

// True when the display position's overlay replaces the whole keycap: the cell is
// cleared before the icon is drawn, so no part of the legend shows.
bool display_is_no_legend(uint16_t overlay_idx);

// Clears all overlay buffer data by setting it to zero.
// Global variables: overlays
void reset_overlay_pool(void);

// Resets all overlay usage flags by clearing the entire usage array.
// Global variables: display_has_overlay_bits
void clear_display_has_overlay(void);

// Marks every overlay slot as used (inverse of clear_display_has_overlay).
// Global variables: display_has_overlay_bits
void set_all_display_has_overlay(void);

// Initializes the overlay mapping indices: standard entries map 1:1, followed by modifier combinations.
// Global variables: display_to_pool
void reset_display_to_pool(void);

// Copies rectangle region of overlay data handling both compressed and uncompressed formats.
// Global variables: (none - uses passed parameters only)
uint16_t copy_rectangle_to_overlay(uint16_t bit_index, uint8_t* dest, const volatile uint8_t* data, const volatile roi_update_data_t* roi, const uint8_t data_len);
