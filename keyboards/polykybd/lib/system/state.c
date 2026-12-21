// Copyright 2025 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later

#include "state.h"

#include <string.h>
#include "eeconfig.h"
#include "base/com.h"   // enum poly_flag — the display-state bits guarding the auto push
#include "base/mode_byte.h"

static poly_layer_t l_layer;
static poly_layer_t g_layer;

static poly_sync_t l_state;
static poly_sync_t g_state;

static bool g_brightness_dirty = false;   // lang + brightness need a flush

// The brightness the user chose, which is stored. ⚠️ Save from this, not from
// l_state.contrast: the flush points (suspend, shutdown) run while a transient
// level (DISP_OFF, idle fade) is live.
static uint8_t g_user_brightness = FULL_BRIGHT;

// Active idle (anti-burn-in) display style — persisted alongside lang+brightness.
static uint8_t g_idle_style = POLY_DEFAULT_IDLE_STYLE;

// enum poly_glyph_script; a tail byte, flushed via g_glyph_dirty.
static uint8_t g_glyph_script = GLYPH_STD;
static bool    g_glyph_dirty  = false;

// enum poly_glyph_size; a tail byte, flushed via g_gsize_dirty.
static uint8_t g_glyph_size  = GLYPH_SIZE_S;
static bool    g_gsize_dirty = false;
// enum poly_glyph_place; a tail byte, flushed via g_gplace_dirty.
static uint8_t g_glyph_place  = GLYPH_PLACE_CENTRE;
static bool    g_gplace_dirty = false;
// A tail byte, flushed via g_emj_search_dirty.
static bool    g_emj_search       = false;
static bool    g_emj_search_dirty = false;
// poly_eeconf_t.boot_flags: anything but the "played" value means the intro is pending.
static uint8_t g_boot_flags = 0xFF;
static bool    g_boot_dirty = false;

// Host-driven (daylight) brightness mode: the host's volatile values are applied and
// restored after idle, never stored. Any deliberate set leaves auto mode.
static bool    g_auto_brightness      = false;
static uint8_t g_last_auto_brightness = FULL_BRIGHT;
// Until the host pushes a value, auto mode uses the user's brightness, not the
// FULL_BRIGHT default (get_active_brightness).
static bool    g_auto_value_known     = false;

// ---- Active host OS (enum poly_os), auto/manual like the brightness ----
// g_user_os: the manual pin. g_resolved_os: the last value from host or detection in
// auto mode. Mode and value are stored in poly_eeconf_t.os_state.
static uint8_t g_user_os      = POLY_OS_UNKNOWN;  // the manual pin
static uint8_t g_resolved_os  = POLY_OS_UNKNOWN;  // last host/detection result (auto mode)
static bool    g_os_auto      = true;             // default: auto (accept host + detection)
static bool    g_os_known     = false;            // a real OS has been resolved/pinned
// The host pushed an OS this session: USB detection yields to it. RAM only.
static bool    g_host_os_seen = false;
static bool    g_os_dirty     = false;

static bool          g_def_layer_dirty = false;
static layer_state_t g_def_layer_pending = 0;

// Latin extension table needs a flush (set on edit / on a sync from the master).
static bool g_latin_dirty = false;

// Store-key request (on the slave via SAVE_EEPROM), drained from housekeeping so no
// flash write happens in a sync handler.
static bool g_save_pending = false;

static poly_last_t l_last;
static poly_last_t g_last;

static latin_sync_t g_latin;

void reset_all_states_and_layers(void) {
    memset(&l_layer, 0, sizeof(l_layer));
    memset(&g_layer, 0, sizeof(g_layer));
    memset(&l_state, 0, sizeof(l_state));
    memset(&g_state, 0, sizeof(g_state));
}

// Getters and setters for l_layer
const poly_layer_t* get_local_layer(void) {
    return &l_layer;
}

poly_layer_t* access_local_layer(void) {
    return &l_layer;
}

void copy_local_layer(const poly_layer_t *value) {
    memcpy(&l_layer, value, sizeof(poly_layer_t));
}

// Getters and setters for g_layer
const poly_layer_t* get_global_layer(void) {
    return &g_layer;
}

void copy_global_layer(const poly_layer_t *value) {
    memcpy(&g_layer, value, sizeof(poly_layer_t));
}


// Getters and setters for l_state
const poly_sync_t* get_local_state(void) {
    return &l_state;
}

poly_sync_t* access_local_state(void) {
    return &l_state;
}

void copy_local_state(const poly_sync_t* value) {
    memcpy(&l_state, value, sizeof(poly_sync_t));
}

// Getters and setters for g_state
const poly_sync_t* get_global_state(void) {
    return &g_state;
}

void copy_global_state(const poly_sync_t* value) {
    memcpy(&g_state, value, sizeof(poly_sync_t));
}


// Getters and setters for l_last
const poly_last_t* get_local_last_latin(void) {
    return &l_last;
}

poly_last_t* access_local_last_latin(void) {
    return &l_last;
}

uint16_t get_local_last_latin_keycode(void) {
    return l_last.latin_kc;
}

void set_local_last_latin_keycode(uint16_t keycode) {
    l_last.latin_kc = keycode;
}

void copy_local_last_latin(const poly_last_t* value) {
    memcpy(&l_last, value, sizeof(poly_last_t));
}

const poly_last_t* get_global_last_latin(void) {
    return &g_last;
}

poly_last_t* access_global_last_latin(void) {
    return &g_last;
}

void copy_global_last_latin(const poly_last_t* value) {
    memcpy(&g_last, value, sizeof(poly_last_t));
}

// Getters and setters for g_latin
const latin_sync_t* get_global_latin_table(void) {
    return &g_latin;
}

latin_sync_t* access_global_latin_table(void) {
    return &g_latin;
}

void copy_global_latin_table(const latin_sync_t* value) {
    memcpy(&g_latin, value, sizeof(latin_sync_t));
}


// EEPROM I/O is in state_store.c; this file has the RAM state and dirty flags.

// Stored at the next flush (suspend / store key).
void inc_brightness(void) {
    if (l_state.contrast < FULL_BRIGHT) {
        l_state.contrast += BRIGHT_STEP;
    }
    if (l_state.contrast > FULL_BRIGHT) {
        l_state.contrast = FULL_BRIGHT;
    }
    g_user_brightness  = l_state.contrast;
    g_auto_brightness  = false;   // deliberate change — leave host-auto mode
    g_brightness_dirty = true;
}

// Stored at the next flush (suspend / store key).
void dec_brightness(void) {
    if (l_state.contrast > (MIN_BRIGHT + BRIGHT_STEP)) {
        l_state.contrast -= BRIGHT_STEP;
    } else {
        l_state.contrast = MIN_BRIGHT;
    }
    g_user_brightness  = l_state.contrast;
    g_auto_brightness  = false;   // deliberate change — leave host-auto mode
    g_brightness_dirty = true;
}

// A deliberate level, stored at the next flush. Transient changes (suspend, idle
// fade) write l_state.contrast directly.
void set_user_brightness(uint8_t value) {
    l_state.contrast   = value;
    g_user_brightness  = value;
    g_auto_brightness  = false;   // deliberate change — leave host-auto mode
    g_brightness_dirty = true;
}

// True while host-driven (daylight/auto) brightness is engaged.
bool get_brightness_auto_mode(void) {
    return g_auto_brightness;
}

// True only while the panels show the awake brightness (not suspended, turned off,
// or in the idle fade/pulse).
// ⚠️ The timed host-auto and LTR-559 pushes must not write l_state.contrast
// otherwise: after the turn-off nothing switches the OLEDs off again. The value is
// kept in g_last_auto_brightness and applied at the next wake.
static bool displays_awake(void) {
    return l_state.contrast != DISP_OFF &&
           (l_state.flags & (uint8_t)STATUS_DISP_ON) != 0 &&
           (l_state.flags & ((uint8_t)DISP_IDLE | (uint8_t)IDLE_TRANSITION)) == 0;
}

// Applies the resulting brightness. Mode and last value are stored.
void set_brightness_auto_mode(bool on) {
    g_auto_brightness = on;
    if (displays_awake()) {
        l_state.contrast = get_active_brightness();
    }
    g_brightness_dirty = true;   // persist the new auto-mode state (flushed at suspend/store)
}

// Toggle for the KC_DAUTO key.
void toggle_brightness_auto_mode(void) {
    set_brightness_auto_mode(!g_auto_brightness);
}

// Remembered, applied only in auto mode. Not stored; the user brightness is unchanged.
void set_auto_brightness_value(uint8_t value) {
    g_last_auto_brightness = value;
    g_auto_value_known     = true;
    if (g_auto_brightness) {
        if (displays_awake()) {      // never light dark/idling panels — see displays_awake()
            l_state.contrast = value;
        }
        g_brightness_dirty = true;   // remember the latest auto value for the next boot
    }
}

// The host auto value in auto mode once the host pushed one, else the user's
// brightness. Every restore path uses this.
uint8_t get_active_brightness(void) {
    return (g_auto_brightness && g_auto_value_known) ? g_last_auto_brightness
                                                     : g_user_brightness;
}

// Without marking dirty (boot load, slave adopting the master's contrast).
void note_user_brightness(uint8_t value) {
    g_user_brightness = value;
}

// bit7 = auto engaged, bit6 = host value known, bits0-5 = last auto value. Without
// bit6 the next boot would take the default as a real value. 0 when auto is off.
uint8_t pack_auto_brightness(void) {
    if (!g_auto_brightness) return 0u;        // auto off (bit7 clear = off here)
    return mode_byte_pack(true, g_auto_value_known,
                          g_auto_value_known ? g_last_auto_brightness : 0u);
}

// Auto with a stored value: start at it. Auto without: the manual brightness until
// the host pushes. Off: the manual brightness is untouched.
void load_auto_brightness(uint8_t packed) {
    bool on = mode_byte_flag(packed);
    g_auto_brightness = on;
    if (on) {
        if (mode_byte_known(packed)) {         // a real host auto value was persisted
            uint8_t value = mode_byte_value(packed);
            if (value > FULL_BRIGHT) value = FULL_BRIGHT;
            g_last_auto_brightness = value;
            g_auto_value_known     = true;
        }
        l_state.contrast = get_active_brightness();
    }
}

// Includes changes not yet flushed.
uint8_t get_user_brightness(void) {
    return g_user_brightness;
}

// Marks settings (lang + brightness) as needing an EEPROM write at the next flush.
void mark_settings_dirty(void) {
    g_brightness_dirty = true;
}

// See state.h. Wrapping is harmless: the host re-reads on any change.
static uint16_t g_state_generation = 0;

void poly_state_touch(void) {
    g_state_generation++;
}

uint16_t poly_state_generation(void) {
    return g_state_generation;
}

// The active idle (anti-burn-in) display style.
uint8_t get_idle_style(void) {
    return g_idle_style;
}

// Out-of-range values are ignored.
void set_idle_style(uint8_t style) {
    if (style >= IDLE_STYLE_COUNT) {
        return;
    }
    g_idle_style = style;
    g_brightness_dirty = true;
    poly_state_touch();
}

// Records the idle style without marking settings dirty (boot-time EEPROM load).
void note_idle_style(uint8_t style) {
    g_idle_style = (style < IDLE_STYLE_COUNT) ? style : POLY_DEFAULT_IDLE_STYLE;
}

// ---- Idle timeout (enum poly_idle_timeout, HID cmd 40; base/idle_timeout.h) ----
// The idle style needs time between the fade and the turn-off.
// get_turn_off_deadline_ms() ensures it at run time; this checks the default pair
// needs no adjustment.
_Static_assert(POLY_DEFAULT_IDLE_TIMEOUT_MS + FADE_TRANSITION_TIME + POLY_TURN_OFF_AFTER_FADE_MS
                   <= POLY_DEFAULT_TURN_OFF_MS,
               "the default idle timeout leaves no room for the fade before the default turn-off");

static uint8_t g_idle_timeout = POLY_DEFAULT_IDLE_TIMEOUT;

uint8_t get_idle_timeout(void) {
    return g_idle_timeout;
}

uint32_t get_idle_timeout_ms(void) {
    return idle_timeout_ms_of(g_idle_timeout);
}

// Out-of-range values are ignored. last_update is kept, so a shorter timeout can
// start idle on the next pass.
void set_idle_timeout(uint8_t value) {
    if (value >= IDLE_TIMEOUT_COUNT) {
        return;
    }
    g_idle_timeout = value;
    g_brightness_dirty = true;
    poly_state_touch();
}

// Records the idle timeout without marking settings dirty (boot-time EEPROM load).
void note_idle_timeout(uint8_t value) {
    g_idle_timeout = (value < IDLE_TIMEOUT_COUNT) ? value : (uint8_t)POLY_DEFAULT_IDLE_TIMEOUT;
}

// ---- Display turn-off (enum poly_turn_off, HID cmd 40; base/turn_off.h) ----
// Only the master uses it; each half stores its own.
static uint8_t g_turn_off = POLY_DEFAULT_TURN_OFF;

uint8_t get_turn_off(void) {
    return g_turn_off;
}

uint32_t get_turn_off_ms(void) {
    return turn_off_ms_of(g_turn_off);
}

uint32_t get_turn_off_deadline_ms(void) {
    return turn_off_deadline_ms(get_turn_off_ms(), get_idle_timeout_ms(), FADE_TRANSITION_TIME);
}

void set_turn_off(uint8_t value) {
    if (value >= TURN_OFF_COUNT) {
        return;
    }
    g_turn_off = value;
    g_brightness_dirty = true;
    poly_state_touch();
}

void note_turn_off(uint8_t value) {
    g_turn_off = (value < TURN_OFF_COUNT) ? value : (uint8_t)POLY_DEFAULT_TURN_OFF;
}

// ---- Regional flags (HID cmd 54; lang/regional_flags.yaml) ----
// Each half stores its own copy; the master sends its mask to the slave
// (keys_com/regional_flags.c).
static uint64_t g_regional_mask = 0;

uint64_t get_regional_mask(void) {
    return g_regional_mask;
}

bool set_regional_mask(uint64_t mask) {
    if (mask == g_regional_mask) {
        return false;
    }
    g_regional_mask = mask;
    g_brightness_dirty = true;   // flushed with the settings block at suspend/store
    poly_state_touch();
    return true;
}

void note_regional_mask(uint64_t mask) {
    g_regional_mask = mask;
}

// ---- Tap-hold timing (HID cmd 44; base/tap_terms.h) ----
// Only the master uses these; each half stores its own.
static uint16_t g_tapping_term_ms  = POLY_DEFAULT_TAPPING_TERM_MS;
static uint16_t g_flow_tap_term_ms = POLY_DEFAULT_FLOW_TAP_TERM_MS;

uint16_t get_poly_tapping_term(void) {
    return g_tapping_term_ms;
}

uint16_t get_poly_flow_tap_term(void) {
    return g_flow_tap_term_ms;
}

void set_poly_tapping_term(uint16_t ms) {
    if (!tapping_term_valid(ms) || ms == g_tapping_term_ms) {
        return;
    }
    g_tapping_term_ms  = ms;
    g_brightness_dirty = true;   // flushed with the settings block at suspend/store
}

void set_poly_flow_tap_term(uint16_t ms) {
    if (!flow_tap_term_valid(ms) || ms == g_flow_tap_term_ms) {
        return;
    }
    g_flow_tap_term_ms = ms;
    g_brightness_dirty = true;
}

void note_poly_tap_terms(uint16_t tapping_ms, uint16_t flow_tap_ms) {
    g_tapping_term_ms  = tapping_term_valid(tapping_ms) ? tapping_ms : POLY_DEFAULT_TAPPING_TERM_MS;
    g_flow_tap_term_ms = flow_tap_term_valid(flow_tap_ms) ? flow_tap_ms : POLY_DEFAULT_FLOW_TAP_TERM_MS;
}

// ---- Auto Shift (HID cmd 44) ----
// QMK's live state follows the stored choice; it starts off
// (AUTO_SHIFT_DISABLED_AT_STARTUP) and the EEPROM load turns it on.
static bool     g_auto_shift_on = false;
static uint16_t g_auto_shift_ms = POLY_DEFAULT_AUTO_SHIFT_MS;

static void apply_poly_auto_shift(void) {
#ifdef AUTO_SHIFT_ENABLE
    set_autoshift_timeout(g_auto_shift_ms);
    if (g_auto_shift_on) {
        autoshift_enable();
    } else {
        autoshift_disable();
    }
#endif
}

bool get_poly_auto_shift(void) {
    return g_auto_shift_on;
}

uint16_t get_poly_auto_shift_ms(void) {
    return g_auto_shift_ms;
}

void set_poly_auto_shift(bool on) {
    if (on == g_auto_shift_on) {
        return;
    }
    g_auto_shift_on    = on;
    g_brightness_dirty = true;   // flushed with the settings block at suspend/store
    apply_poly_auto_shift();
}

void set_poly_auto_shift_ms(uint16_t ms) {
    if (!auto_shift_ms_valid(ms) || ms == g_auto_shift_ms) {
        return;
    }
    g_auto_shift_ms    = ms;
    g_brightness_dirty = true;
    apply_poly_auto_shift();
}

void note_poly_auto_shift(bool on, uint16_t ms) {
    g_auto_shift_ms = auto_shift_ms_valid(ms) ? ms : POLY_DEFAULT_AUTO_SHIFT_MS;
    g_auto_shift_on = on;
    apply_poly_auto_shift();
}

// Console-log name for an idle style, from the style table (base/idle_style.c).
const char* idle_style_name(uint8_t style) {
    return style < IDLE_STYLE_COUNT ? idle_style_desc(style)->name : "?";
}

// The active glyph-script override (GLYPH_STD = normal language legends).
uint8_t get_glyph_script(void) {
    return g_glyph_script;
}

// Any index 0..0xFE is accepted; an unknown one renders the normal legend, so the host
// can add scripts without a protocol change. 0xFF is the query value, never stored.
void set_glyph_script(uint8_t script) {
    if (script == 0xFF || script == g_glyph_script) {
        return;   // query sentinel or no-op: don't mark dirty / churn the split sync
    }
    g_glyph_script = script;
    g_glyph_dirty  = true;
    poly_state_touch();
}

// Boot load, not dirty. Only an erased 0xFF maps to normal legends.
void note_glyph_script(uint8_t script) {
    g_glyph_script = (script == 0xFF) ? GLYPH_STD : script;
}

// The active keycap legend size (GLYPH_SIZE_S = the original 27 px face).
uint8_t get_glyph_size(void) {
    return g_glyph_size;
}

// Closed range, unlike set_glyph_script: render_key must know every size.
void set_glyph_size(uint8_t size) {
    if (size >= GLYPH_SIZE_COUNT || size == g_glyph_size) {
        return;   // out of range or no-op: don't mark dirty / churn the split sync
    }
    g_glyph_size  = size;
    g_gsize_dirty = true;
    poly_state_touch();
}

// Records the legend size without marking dirty (boot-time EEPROM load).
void note_glyph_size(uint8_t size) {
    g_glyph_size = (size < GLYPH_SIZE_COUNT) ? size : GLYPH_SIZE_S;
}

// The active glyph-script placement (GLYPH_PLACE_CENTRE = the original).
uint8_t get_glyph_place(void) {
    return g_glyph_place;
}

// Closed range, like set_glyph_size.
void set_glyph_place(uint8_t place) {
    if (place >= GLYPH_PLACE_COUNT || place == g_glyph_place) {
        return;   // out of range or no-op: don't mark dirty / churn the split sync
    }
    g_glyph_place  = place;
    g_gplace_dirty = true;
    poly_state_touch();
}

// Records the placement without marking dirty (boot-time EEPROM load).
void note_glyph_place(uint8_t place) {
    g_glyph_place = (place < GLYPH_PLACE_COUNT) ? place : GLYPH_PLACE_CENTRE;
}

bool get_emj_search_mode(void) {
    return g_emj_search;
}

// Dirty only on a change: the slave calls this on every sync.
void set_emj_search_mode(bool on) {
    if (on == g_emj_search) return;
    g_emj_search       = on;
    g_emj_search_dirty = true;
}

// Any byte but EMJ_SEARCH_MODE_ON (0, 0xFF) is tab mode.
void note_emj_search_mode(uint8_t stored) {
    g_emj_search = stored == EMJ_SEARCH_MODE_ON;
}

// Wraps at the ends: one key (Shift reverses it) would look dead when clamped.
void step_glyph_size(int8_t delta) {
    int8_t next = (int8_t)g_glyph_size + delta;
    while (next < 0) {
        next += (int8_t)GLYPH_SIZE_COUNT;
    }
    while (next >= (int8_t)GLYPH_SIZE_COUNT) {
        next -= (int8_t)GLYPH_SIZE_COUNT;
    }
    set_glyph_size((uint8_t)next);
}

// Console-log name for a legend size. Keep in sync with enum poly_glyph_size.
const char* glyph_size_name(uint8_t size) {
    switch (size) {
        case GLYPH_SIZE_S: return "small";
        case GLYPH_SIZE_M: return "medium";
        case GLYPH_SIZE_L: return "large";
        default:           return "?";
    }
}

// ---- First-boot startup animation marker (poly_eeconf_t.boot_flags) ----
void note_boot_flags(uint8_t flags) {
    g_boot_flags = flags;
}
// The value that means "played": BOOT_INTRO_DONE, or in a test build a value from its
// build stamp, so a newly flashed test image plays once and then stays done.
#ifdef POLYKYBD_TUTORIAL_TEST
#    include "version.h"   // QMK_GIT_HASH, QMK_BUILDDATE
static uint8_t boot_done_value(void) {
    static const char stamp[] = QMK_GIT_HASH QMK_BUILDDATE;
    uint8_t h = 0x5Au;
    for (uint8_t i = 0; stamp[i] != '\0'; ++i) h = (uint8_t)((h * 31u) ^ (uint8_t)stamp[i]);
    // 0 is RESET Eden's "pending" and 0xFF an erased byte; neither may mean "played".
    return (h == 0u || h == 0xFFu) ? BOOT_INTRO_DONE : h;
}
#else
static uint8_t boot_done_value(void) { return BOOT_INTRO_DONE; }
#endif

bool boot_intro_pending(void) {
    return g_boot_flags != boot_done_value();
}
void mark_boot_intro_done(void) {
    if (g_boot_flags == boot_done_value()) return;
    g_boot_flags = boot_done_value();
    // ⚠️ Written at once, not via g_boot_dirty: a cable pull before a flush would show
    // the first-run experience on every boot. Safe in housekeeping: it runs once.
    g_boot_dirty = false;
    save_user_boot_flags();
}

// RESET Eden: Eden and the tutorial return at the next start. Written at once, like
// mark_boot_intro_done().
void rearm_boot_intro(void) {
    if (g_boot_flags == 0) return;
    g_boot_flags = 0;
    g_boot_dirty = false;
    save_user_boot_flags();
}

// The raw boot_flags byte, for the persistence half (save_user_boot_flags).
uint8_t get_boot_flags(void) {
    return g_boot_flags;
}

// ---- Active host-OS (enum poly_os) ----

// The pin, else the last resolved OS (UNKNOWN until host or detection reports one).
uint8_t get_active_os(void) {
    if (!g_os_auto) return g_user_os;
    return g_os_known ? g_resolved_os : (uint8_t)POLY_OS_UNKNOWN;
}

bool get_os_auto_mode(void) {
    return g_os_auto;
}

// Engage/leave auto mode without disturbing the stored pin/resolved value.
void set_os_auto_mode(bool on) {
    if (g_os_auto == on) return;
    g_os_auto   = on;
    g_os_dirty  = true;
    poly_state_touch();
}

// Manual pin: overrides host and detection; the only way to select Android.
void set_user_os(uint8_t os) {
    if (os >= POLY_OS_COUNT) return;
    g_user_os  = os;
    g_os_auto  = false;
    g_os_known = true;
    g_os_dirty = true;
    poly_state_touch();
}

// HID cmd 29. Auto mode only; detection yields for the rest of the session.
void set_host_os(uint8_t os) {
    if (os >= POLY_OS_COUNT) return;
    if (!g_os_auto) return;                 // a manual pin is in charge — ignore the push entirely
    g_host_os_seen = true;                  // only mark "host spoke" once we actually accept it
    if (g_resolved_os == os && g_os_known) return;
    g_resolved_os = os;
    g_os_known    = true;
    g_os_dirty    = true;
}

// QMK os_detection. Auto mode only, until the host pushes one.
void set_detected_os(uint8_t os) {
    if (os >= POLY_OS_COUNT) return;
    if (!g_os_auto || g_host_os_seen) return;
    if (g_resolved_os == os && g_os_known) return;
    g_resolved_os = os;
    g_os_known    = true;
    g_os_dirty    = true;
}

// bit7 = manual pin (so 0 = auto), bit6 = value known, bits0-5 = the pin or the last
// resolved OS.
uint8_t pack_os_state(void) {
    // Opposite polarity to pack_auto_brightness, so 0 is the default.
    return mode_byte_pack(!g_os_auto, g_os_known,
                          g_os_auto ? g_resolved_os : g_user_os);
}

void load_os_state(uint8_t packed) {
    g_os_auto  = !mode_byte_flag(packed);   // bit7 set => manual pin
    g_os_known = mode_byte_known(packed);
    uint8_t val = mode_byte_value(packed);
    if (val >= POLY_OS_COUNT) { val = POLY_OS_UNKNOWN; g_os_known = false; }
    // The retired POLY_OS_IOS (5) may still be stored; it is macOS now.
    if (val == POLY_OS_IOS) { val = POLY_OS_MACOS; }
    if (g_os_auto) g_resolved_os = g_os_known ? val : (uint8_t)POLY_OS_UNKNOWN;
    else           g_user_os     = g_os_known ? val : (uint8_t)POLY_OS_UNKNOWN;
}

// Safe from split sync handlers; written at the next flush.
void defer_default_layer_save(layer_state_t def_layer) {
    g_def_layer_pending = def_layer;
    g_def_layer_dirty   = true;
    poly_state_touch();
}

// Instead of save_user_latin(), so no flash write runs in a split callback.
void mark_latin_dirty(void) {
    g_latin_dirty = true;
}

// Only at flush points (suspend, host shutdown signal, store key).
void save_all_dirty(void) {
    if (g_brightness_dirty) { save_user_settings(); g_brightness_dirty = false; }
    if (g_os_dirty)         { save_user_os();       g_os_dirty = false; }
    if (g_glyph_dirty)      { save_user_glyph_script(); g_glyph_dirty = false; }
    if (g_gsize_dirty)      { save_user_glyph_size();   g_gsize_dirty = false; }
    if (g_gplace_dirty)     { save_user_glyph_place();  g_gplace_dirty = false; }
    if (g_emj_search_dirty) { save_user_emj_search_mode(); g_emj_search_dirty = false; }
    if (g_boot_dirty)       { save_user_boot_flags(); g_boot_dirty = false; }
    if (g_latin_dirty)      { save_user_latin();    g_latin_dirty = false; }
    if (g_def_layer_dirty)  { eeconfig_update_default_layer(g_def_layer_pending); g_def_layer_dirty = false; }
    save_user_mru_if_dirty();
}

// Only sets a flag; safe from a sync handler.
void request_eeprom_save(void) {
    g_save_pending = true;
}

// From housekeeping, on both halves.
void save_all_if_requested(void) {
    if (g_save_pending) {
        save_all_dirty();
        g_save_pending = false;
    }
}
