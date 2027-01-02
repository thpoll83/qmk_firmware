// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// One keyboard half in the browser: the hardware below the firmware (README.md).
// Each half is its own WebAssembly instance of the same module, as each half of the
// board is its own RP2040 with the same image. This file is the board: pins, the
// keycap panels behind the shift registers, the status panel, flash, LEDs, USB and the
// split cable. Everything above it is the unmodified firmware.

#include QMK_KEYBOARD_H

#include <emscripten/emscripten.h>

#include "websim_hw.h"
#include "base/hand_stamp.h"
#include "base/fontpack.h"
#include "host.h"
#include "host_driver.h"
#include "i2c_master.h"
#include "spi_master.h"
#include "ws2812.h"
#include "wear_leveling.h"
#include "wear_leveling_drivers.h"
#include "wear_leveling_internal.h"
#include "transactions.h"
#include "transport.h"
#include "usb_device_state.h"
#include "raw_hid.h"
#include "hardware_id.h"
#include "lib/drivers/crash_record.h"
#include "lib/drivers/fw_staging.h"
#include "polymod_crc32.h"
#include "polymod_core1.h"
#ifdef MIDI_ENABLE
#    include "qmk_midi.h"
#    include "usb_descriptor.h"
#endif

// ---- the page (websim.js) ----
// Runs transaction `id` on the other half. False: no answer (the cable is out).
EM_JS(int, js_split_transaction, (int id), { return Module.onSplitTransaction ? Module.onSplitTransaction(id) : 0; });
// A report to the computer. kind: see REPORT_*.
EM_JS(void, js_report, (int kind, const void *p, int len), { if (Module.onReport) Module.onReport(kind, HEAPU8.slice(p, p + len)); });
EM_JS(void, js_reset, (void), { if (Module.onReset) Module.onReset(); });
enum { REPORT_KEYBOARD = 1, REPORT_NKRO, REPORT_MOUSE, REPORT_EXTRA, REPORT_RAW, REPORT_MIDI, REPORT_SERIAL };

// ---- time: microseconds, moved by sim_run() and by every wait ----
static uint64_t s_now_us;
static bool     s_is_left;

void     websim_wait_us(uint32_t us) { s_now_us += us; }
void     timer_init(void) {}
void     timer_clear(void) {}
// Reading the clock takes 1 us, so a loop that polls it ends.
uint32_t timer_read32(void) { return (uint32_t)(++s_now_us / 1000u); }
uint16_t timer_read(void) { return (uint16_t)timer_read32(); }
websim_timer_hw_t *websim_timer_hw(void) {
    static websim_timer_hw_t t;
    ++s_now_us;
    t.timerawl = (uint32_t)s_now_us;
    t.timerawh = (uint32_t)(s_now_us >> 32);
    return &t;
}
websim_usb_hw_t      websim_usb_hw;
websim_vreg_hw_t     websim_vreg_hw = {.vreg = 0xC0u};
websim_watchdog_hw_t websim_watchdog_hw;
unsigned int         websim_scratch[3];
__typeof__(websim_usbd) websim_usbd = {4};   // USB_ACTIVE
void watchdog_reboot(uint32_t pc, uint32_t sp, uint32_t delay_ms) { js_reset(); }

// ---- core1: the firmware's own core1_entry() loop, run until it has to wait ----
// core0 puts words in the FIFO; websim_core1_run() lets core1 work them off. When core1
// finds the FIFO empty it would sleep: it jumps back to core0 instead. core1_entry() keeps
// its state in statics, so the next run starts it from the top.
#define CORE1_JOB_US 3000u   // an Eden keycap on core1 (docs/display/idle-styles.md)
static uint32_t s_fifo[256];
static uint8_t  s_fifo_rd, s_fifo_wr;
static bool     s_core1_up, s_on_core1, s_fifo_seen;
static jmp_buf  s_core0;

void websim_core1_push(uint32_t w) { s_fifo[s_fifo_wr++] = w; }
uint32_t websim_core1_pop(void) {
    if (s_fifo_rd == s_fifo_wr) longjmp(s_core0, 1);
    return s_fifo[s_fifo_rd++];
}
websim_sio_hw_t *websim_sio(void) {
    static websim_sio_hw_t h;
    if (!s_on_core1) return &h;
    // core1_fifo_pop_ram() reads fifo_st, then fifo_rd: the second call takes the word.
    if (!s_fifo_seen) {
        if (s_fifo_rd == s_fifo_wr) longjmp(s_core0, 1);
        h.fifo_st   = SIO_FIFO_ST_VLD_BITS;
        s_fifo_seen = true;
    } else {
        h.fifo_rd   = s_fifo[s_fifo_rd++];
        s_fifo_seen = false;
    }
    return &h;
}
extern volatile uint32_t g_core1_entered;
void websim_core1_run(void) {
    if (!s_core1_up || s_on_core1 || (g_core1_entered && s_fifo_rd == s_fifo_wr)) return;
    s_on_core1  = true;
    s_fifo_seen = false;
    if (g_core1_entered) s_now_us += CORE1_JOB_US;
    if (setjmp(s_core0) == 0) core1_entry();
    s_on_core1 = false;
}
void multicore_launch_core1(void) { s_core1_up = true; }
void core1_hw_lock(void) {}
void core1_hw_unlock(void) {}
void core1_hw_force_off(void) { s_core1_up = false; s_fifo_rd = s_fifo_wr; }
void core1_hw_release(void) {}
bool core1_hw_launch_service(void) { s_core1_up = true; websim_core1_run(); return true; }
bool core1_hw_launch(void (*entry)(void), uint32_t *stack, size_t n) { return false; }   // DOOM: not here
void core1_hw_report(const char *what) {}

// ---- a panel controller (SSD1306/SSD1315): the commands this firmware uses ----
typedef struct {
    uint8_t ram[8][128];
    uint8_t col, col0, col1, page, page0, page1;
    uint8_t contrast;
    bool    on, invert, all_on;
    uint8_t cmd, need, have, arg[6];
    bool    dirty;
} panel_t;

static uint8_t arg_count(uint8_t c) {
    switch (c) {
        case 0x20: case 0x81: case 0xA8: case 0xD3: case 0xD5: case 0xD9: case 0xDA: case 0xDB: case 0x8D: case 0xD8: case 0xAD: case 0x23: case 0xD6: return 1;
        case 0x21: case 0x22: case 0xA3: return 2;
        case 0x29: case 0x2A: return 5;
        case 0x26: case 0x27: return 6;
        default: return 0;
    }
}

static void panel_exec(panel_t *p) {
    const uint8_t c = p->cmd;
    switch (c) {
        case 0x21: p->col = p->col0 = p->arg[0] & 127; p->col1 = p->arg[1] & 127; break;
        case 0x22: p->page = p->page0 = p->arg[0] & 7; p->page1 = p->arg[1] & 7; break;
        case 0x81: p->contrast = p->arg[0]; p->dirty = true; break;
        case 0xA4: case 0xA5: p->all_on = c & 1; p->dirty = true; break;
        case 0xA6: case 0xA7: p->invert = c & 1; p->dirty = true; break;
        case 0xAE: case 0xAF: p->on = c & 1; p->dirty = true; break;
        default: break;   // the analogue set-up, scrolling
    }
}

static void panel_cmd(panel_t *p, uint8_t b) {
    if (p->need == 0) {
        p->cmd  = b;
        p->have = 0;
        p->need = arg_count(b);
    } else {
        p->arg[p->have++] = b;
        p->need--;
    }
    if (p->need == 0) panel_exec(p);
}

static void panel_data(panel_t *p, uint8_t b) {
    p->ram[p->page][p->col] = b;
    p->dirty = true;
    if (p->col++ == p->col1) {
        p->col  = p->col0;
        p->page = (p->page == p->page1) ? p->page0 : (uint8_t)((p->page + 1) & 7);
    }
    p->col &= 127;
}

// ---- pins: the key matrix, the shift registers, the encoder ----
#define NUM_PINS 31
static bool     s_level[NUM_PINS], s_output[NUM_PINS];
static uint64_t s_shift, s_select;      // the register chain, and what it latched
#define NUM_PANELS (NUM_SHIFT_REGISTERS * 8)
static panel_t s_panel[NUM_PANELS], s_status;
static bool    s_keys[MATRIX_ROWS_PER_SIDE][MATRIX_COLS];

static const pin_t s_rows[] = MATRIX_ROW_PINS;
static const pin_t s_cols[] = MATRIX_COL_PINS;

void websim_pin_mode(pin_t pin, bool output, bool pullup) {
    if (pin >= NUM_PINS) return;
    s_output[pin] = output;
    if (!output && pullup) s_level[pin] = true;
}

void websim_pin_write(pin_t pin, bool level) {
    if (pin >= NUM_PINS) return;
    const bool rising = level && !s_level[pin];
    s_level[pin]      = level;
    if (pin == SR_CLK_PIN && rising) {
        s_shift = (s_shift << 1) | (s_level[SR_DATA_PIN] ? 1u : 0u);
    } else if (pin == SR_LATCH_PIN && rising) {
        s_select = ~s_shift & ((1ull << NUM_PANELS) - 1u);   // a 0 selects its panel
    }
}

// A closed switch connects its row and its column: reading one while the other is driven
// low gives low, whichever way round the firmware scans.
static bool pulled_low(const pin_t *drive, uint8_t n, bool row_driven, uint8_t sense) {
    for (uint8_t i = 0; i < n; ++i) {
        const bool closed = row_driven ? s_keys[i][sense] : s_keys[sense][i];
        if (closed && drive[i] < NUM_PINS && s_output[drive[i]] && !s_level[drive[i]]) return true;
    }
    return false;
}

bool websim_pin_read(pin_t pin) {
    if (pin >= NUM_PINS) return true;
    if (s_output[pin]) return s_level[pin];
    for (uint8_t r = 0; r < ARRAY_SIZE(s_rows); ++r)
        if (s_rows[r] == pin) return !pulled_low(s_cols, ARRAY_SIZE(s_cols), false, r);
    for (uint8_t c = 0; c < ARRAY_SIZE(s_cols); ++c)
        if (s_cols[c] == pin) return !pulled_low(s_rows, ARRAY_SIZE(s_rows), true, c);
    return s_level[pin];
}

// ---- SPI: every byte goes to each selected panel, and takes its time on the bus ----
static uint32_t s_spi_byte_ns = 800;
static void spi_byte(uint8_t b) {
    static uint32_t ns;
    ns += s_spi_byte_ns;
    s_now_us += ns / 1000u;
    ns %= 1000u;
    const bool data = s_level[SPI_DC_PIN];
    for (uint64_t m = s_select; m; m &= m - 1u) {
        panel_t *p = &s_panel[__builtin_ctzll(m)];
        if (data) panel_data(p, b); else panel_cmd(p, b);
    }
}
void         spi_init(void) {}
bool         spi_start(pin_t pin, bool lsb, uint8_t mode, uint16_t div) { s_spi_byte_ns = 8u * div * 1000u / (CPU_CLOCK / 1000000u); return true; }
bool         spi_start_extended(spi_start_config_t *c) { return true; }
spi_status_t spi_write(uint8_t b) { spi_byte(b); return SPI_STATUS_SUCCESS; }
spi_status_t spi_read(void) { return 0; }
spi_status_t spi_transmit(const uint8_t *d, uint16_t n) {
    while (n--) spi_byte(*d++);
    return SPI_STATUS_SUCCESS;
}
spi_status_t spi_receive(uint8_t *d, uint16_t n) { memset(d, 0, n); return SPI_STATUS_SUCCESS; }
void         spi_stop(void) {}

// ---- I2C: only the status panel answers ----
#define STATUS_ADDR (OLED_DISPLAY_ADDRESS << 1)
static i2c_status_t status_write(uint8_t addr, uint8_t ctrl, const uint8_t *d, uint16_t n) {
    if (addr != STATUS_ADDR) return I2C_STATUS_ERROR;
    for (uint16_t i = 0; i < n; ++i) {
        if (ctrl & 0x40) panel_data(&s_status, d[i]); else panel_cmd(&s_status, d[i]);
    }
    return I2C_STATUS_SUCCESS;
}
void         i2c_init(void) {}
i2c_status_t i2c_transmit(uint8_t a, const uint8_t *d, uint16_t n, uint16_t t) { return n ? status_write(a, d[0], d + 1, n - 1) : I2C_STATUS_ERROR; }
i2c_status_t i2c_receive(uint8_t a, uint8_t *d, uint16_t n, uint16_t t) { return I2C_STATUS_ERROR; }
i2c_status_t i2c_transmit_and_receive(uint8_t a, const uint8_t *x, uint16_t xn, uint8_t *d, uint16_t n, uint16_t t) { return I2C_STATUS_ERROR; }
i2c_status_t i2c_write_register(uint8_t a, uint8_t r, const uint8_t *d, uint16_t n, uint16_t t) { return status_write(a, r, d, n); }
i2c_status_t i2c_write_register16(uint8_t a, uint16_t r, const uint8_t *d, uint16_t n, uint16_t t) { return I2C_STATUS_ERROR; }
i2c_status_t i2c_read_register(uint8_t a, uint8_t r, uint8_t *d, uint16_t n, uint16_t t) { return I2C_STATUS_ERROR; }
i2c_status_t i2c_read_register16(uint8_t a, uint16_t r, uint8_t *d, uint16_t n, uint16_t t) { return I2C_STATUS_ERROR; }
i2c_status_t i2c_ping_address(uint8_t a, uint16_t t) { return a == STATUS_ADDR ? I2C_STATUS_SUCCESS : I2C_STATUS_ERROR; }

// ---- flash, and the EEPROM the firmware keeps in its last two sectors ----
uint8_t         websim_flash[WEBSIM_FLASH_SIZE] __attribute__((aligned(4096)));
static uint32_t s_eeprom_writes;
#define EEPROM_BASE (WEBSIM_FLASH_SIZE - WEAR_LEVELING_BACKING_SIZE)

void flash_range_erase(uint32_t off, size_t n) { if (off + n <= WEBSIM_FLASH_SIZE) memset(websim_flash + off, 0xFF, n); }
void flash_range_program(uint32_t off, const uint8_t *d, size_t n) {
    if (off + n > WEBSIM_FLASH_SIZE) return;
    for (size_t i = 0; i < n; ++i) websim_flash[off + i] &= d[i];
}
void flash_get_unique_id(uint8_t *id) { memcpy(id, s_is_left ? "WEBSIM-L" : "WEBSIM-R", 8); }

bool backing_store_init(void) { return true; }
bool backing_store_unlock(void) { return true; }
bool backing_store_lock(void) { return true; }
bool backing_store_erase(void) { s_eeprom_writes++; flash_range_erase(EEPROM_BASE, WEAR_LEVELING_BACKING_SIZE); return true; }
bool backing_store_write_bulk(uint32_t a, backing_store_int_t *v, size_t n) {
    s_eeprom_writes++;
    for (size_t i = 0; i < n; ++i) {
        const backing_store_int_t x = (backing_store_int_t)~v[i];
        flash_range_program(EEPROM_BASE + a + i * sizeof(x), (const uint8_t *)&x, sizeof(x));
    }
    return true;
}
bool backing_store_write(uint32_t a, backing_store_int_t v) { return backing_store_write_bulk(a, &v, 1); }
bool backing_store_read_bulk(uint32_t a, backing_store_int_t *v, size_t n) {
    memcpy(v, websim_flash + EEPROM_BASE + a, n * sizeof(*v));
    for (size_t i = 0; i < n; ++i) v[i] = (backing_store_int_t)~v[i];
    return true;
}
bool backing_store_read(uint32_t a, backing_store_int_t *v) { return backing_store_read_bulk(a, v, 1); }

uint8_t __flash_binary_start, __flash_binary_end;
void    fw_staging_do_apply(uint32_t size) { js_reset(); }

// ---- LEDs ----
static ws2812_led_t s_led_back[RGB_MATRIX_LED_COUNT];
static uint8_t      s_led[RGB_MATRIX_LED_COUNT][3];
void ws2812_init(void) {}
void ws2812_set_color(int i, uint8_t r, uint8_t g, uint8_t b) { s_led_back[i].r = r; s_led_back[i].g = g; s_led_back[i].b = b; }
void ws2812_set_color_all(uint8_t r, uint8_t g, uint8_t b) { for (int i = 0; i < RGB_MATRIX_LED_COUNT; ++i) ws2812_set_color(i, r, g, b); }
void ws2812_flush(void) {
    for (int i = 0; i < RGB_MATRIX_LED_COUNT; ++i) {
        s_led[i][0] = s_led_back[i].r; s_led[i][1] = s_led_back[i].g; s_led[i][2] = s_led_back[i].b;
    }
}

// ---- the split cable ----
void soft_serial_initiator_init(void) {}
void soft_serial_target_init(void) {}
bool soft_serial_transaction(int id) {
    // The bytes take time on the wire (SERIAL_USART_SPEED, 10 bits a byte).
    const split_transaction_desc_t *t = &split_transaction_table[id];
    s_now_us += (2u + t->initiator2target_buffer_size + t->target2initiator_buffer_size) * 10u * 1000u / (SERIAL_USART_SPEED / 1000u);
    return js_split_transaction(id) != 0;
}
EMSCRIPTEN_KEEPALIVE uint8_t *sim_split_buffer(int id, int to_master) {
    split_transaction_desc_t *t = &split_transaction_table[id];
    return to_master ? (uint8_t *)split_trans_target2initiator_buffer(t) : (uint8_t *)split_trans_initiator2target_buffer(t);
}
EMSCRIPTEN_KEEPALIVE int sim_split_size(int id, int to_master) {
    return to_master ? split_transaction_table[id].target2initiator_buffer_size : split_transaction_table[id].initiator2target_buffer_size;
}
EMSCRIPTEN_KEEPALIVE int sim_split_receive(int id) {
    if (id < 0 || id >= NUM_TOTAL_TRANSACTIONS) return 0;
    split_transaction_desc_t *t = &split_transaction_table[id];
    if (t->slave_callback) {
        t->slave_callback(t->initiator2target_buffer_size, split_trans_initiator2target_buffer(t), t->target2initiator_buffer_size, split_trans_target2initiator_buffer(t));
    }
    return 1;
}

// ---- USB: the left half is plugged in ----
static void send_keyboard_(report_keyboard_t *r) { js_report(REPORT_KEYBOARD, r, sizeof(*r)); }
static void send_nkro_(report_nkro_t *r) { js_report(REPORT_NKRO, r, sizeof(*r)); }
static void send_mouse_(report_mouse_t *r) { js_report(REPORT_MOUSE, r, sizeof(*r)); }
static void send_extra_(report_extra_t *r) { js_report(REPORT_EXTRA, r, sizeof(*r)); }
static void send_raw_hid_(uint8_t *d, uint8_t n) { js_report(REPORT_RAW, d, n); }
static uint8_t s_host_leds;
static uint8_t keyboard_leds_(void) { return s_host_leds; }
static host_driver_t s_driver = {keyboard_leds_, send_keyboard_, send_nkro_, send_mouse_, send_extra_, send_raw_hid_};

void          usb_disconnect(void) {}
bool          usb_connected_state(void) { return s_is_left; }
bool          usb_vbus_state(void) { return s_is_left; }
void          virtser_send(const uint8_t b) { js_report(REPORT_SERIAL, &b, 1); }
void          virtser_init(void) {}
hardware_id_t get_hardware_id(void) { hardware_id_t id = {{0x57454253, 0x494D, s_is_left, 0}}; return id; }
int8_t        sendchar(uint8_t c) { return (int8_t)putchar(c); }
void          bootloader_jump(void) { js_reset(); }
#ifdef MIDI_ENABLE
void send_midi_packet(MIDI_EventPacket_t *e) { js_report(REPORT_MIDI, e, sizeof(*e)); }
bool recv_midi_packet(MIDI_EventPacket_t *const e) { return false; }
#endif

// ---- crash records: there is no fault handler or watchdog here (crash_record.c is left out) ----
uint32_t    crash_phase_enter(uint16_t p, uint16_t a) { return 0; }
void        crash_phase_leave(uint32_t p) {}
void        crash_record_init(void) {}
const char *crash_reset_cause_name(uint8_t r) { return "power-on"; }
void        crash_record_emit_reset_line(void) {}
bool        crash_record_fresh(void) { return false; }
bool        crash_record_archived(poly_crash_record_t *o) { return false; }
void        crash_record_clear(void) {}
int         crash_record_format(const poly_crash_record_t *r, const char *s, char *b, size_t n) { if (n) b[0] = 0; return 0; }
void        crash_record_emit_lines(void) {}
uint8_t     crash_record_hid_body(uint8_t w, uint8_t *o, uint8_t n) { memset(o, 0, n); return MIN(n, CRASH_HID_BODY_LEN); }
void        crash_record_slave_reply(uint8_t *o, uint8_t n) { memset(o, 0, n); }
bool        crash_record_note_slave(const uint8_t *b, uint8_t n) { return false; }
void        crash_record_emit_slave_line(void) {}
void        crash_record_note_host_read(uint8_t w) {}
bool        crash_record_ack_pending(uint32_t *c) { return false; }
void        crash_record_ack_done(void) {}
bool        crash_record_slave_ack(uint32_t c) { return true; }
void        crash_watchdog_start(void) {}
void        crash_watchdog_arm(void) {}
void        crash_watchdog_feed(void) {}
void        crash_watchdog_stop(void) {}
void        crash_record_halt(uint16_t a) { js_reset(); emscripten_force_exit(1); __builtin_unreachable(); }

// ---- the calls from the page ----
void platform_setup(void) {}
void raw_hid_receive(uint8_t *data, uint8_t length);

// Before sim_boot(): the page fills this with 0xFF, then the font packs and the saved EEPROM.
EMSCRIPTEN_KEEPALIVE uint8_t *sim_flash(void) { return websim_flash; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_eeprom_writes(void) { return s_eeprom_writes; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_eeprom_base(void) { return EEPROM_BASE; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_eeprom_size(void) { return WEAR_LEVELING_BACKING_SIZE; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_pack_base(void) { return FW_RESOURCE_OFFSET; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_crc32(const uint8_t *p, uint32_t n) { return crc32_large(p, n, 0); }
EMSCRIPTEN_KEEPALIVE const char *sim_fw_version(void) { return FW_VERSION; }
EMSCRIPTEN_KEEPALIVE int sim_protocol(void) { return PROTOCOL_VERSION; }

void protocol_setup(void);
EMSCRIPTEN_KEEPALIVE void sim_boot(int is_left) {
    s_is_left = is_left != 0;
    for (int i = 0; i < NUM_PINS; ++i) s_level[i] = true;
    for (int i = 0; i < NUM_PANELS; ++i) { s_panel[i].col1 = 127; s_panel[i].page1 = 7; }
    s_status.col1 = 127; s_status.page1 = 7;
    poly_hand_stamp_t st = {.magic = POLY_HAND_STAMP_MAGIC, .is_left = s_is_left, .pad = {POLY_HAND_WRITER_UF2, 0, 0}};
    st.crc = crc32_large((const uint8_t *)&st, offsetof(poly_hand_stamp_t, crc), 0);
    memset(websim_flash + FW_HAND_STAMP_OFFSET, 0xFF, FLASH_SECTOR_SIZE);
    memcpy(websim_flash + FW_HAND_STAMP_OFFSET, &st, sizeof(st));

    // quantum/main.c, without its endless loop.
    usb_device_state_init();
    keyboard_setup();
#ifdef MIDI_ENABLE
    void setup_midi(void);
    setup_midi();
#endif
    keyboard_init();
    host_set_driver(&s_driver);
    if (s_is_left) {
        usb_device_state_set_configuration(true, 1);
        usb_device_state_set_protocol(USB_PROTOCOL_REPORT);
    }
}

void mark_boot_intro_done(void);   // state.c
// The intro and the tutorial of a new board play until this is stored. Call it, save the
// EEPROM and boot again for a board that starts ready to type.
EMSCRIPTEN_KEEPALIVE void sim_skip_first_run(void) { mark_boot_intro_done(); }

#define PASS_US 500u   // one pass of the main loop
static void main_loop_pass(void) {
    websim_core1_run();
    websim_usb_hw.sof_rd = (uint32_t)(s_now_us / 1000u) & USB_SOF_RD_BITS;
    keyboard_task();
    void deferred_exec_task(void);
    deferred_exec_task();
    housekeeping_task();
    s_now_us += PASS_US;
}
// Runs the main loop until the half's clock reaches `ms`. Returns the passes made; a wait
// in the firmware can put the clock ahead, and the next calls then do nothing.
EMSCRIPTEN_KEEPALIVE int sim_run(double ms) {
    const uint64_t until = (uint64_t)(ms * 1000.0);
    int n = 0;
    while (s_now_us < until) { main_loop_pass(); ++n; }
    return n;
}
EMSCRIPTEN_KEEPALIVE double sim_now(void) { return (double)s_now_us / 1000.0; }

// row, col: this half's matrix position (0..4, 0..7).
EMSCRIPTEN_KEEPALIVE void sim_key(int row, int col, int down) {
    if (row >= 0 && row < MATRIX_ROWS_PER_SIDE && col >= 0 && col < MATRIX_COLS) s_keys[row][col] = down != 0;
}
EMSCRIPTEN_KEEPALIVE void sim_host_leds(int leds) { s_host_leds = (uint8_t)leds; usb_device_state_set_leds(s_host_leds); }
static uint8_t s_raw[RAW_EPSIZE];
EMSCRIPTEN_KEEPALIVE uint8_t *sim_raw_buffer(void) { return s_raw; }
EMSCRIPTEN_KEEPALIVE void sim_raw_receive(void) { raw_hid_receive(s_raw, sizeof(s_raw)); }
EMSCRIPTEN_KEEPALIVE uint8_t *sim_leds(void) { return &s_led[0][0]; }

// What the half shows, one byte a pixel. Keycaps: NUM_PANELS images of 72x40, one after
// the other. Returns a bit for each panel drawn again; 0 when nothing changed.
#define KEY_W 72
#define KEY_H 40
#define KEY_X 28   // BUFFER_X (disp_array.h)
static uint8_t s_pix[NUM_PANELS][KEY_H][KEY_W], s_status_pix[64][128];
static uint8_t s_look[NUM_PANELS + 1];
static void panel_draw(panel_t *p, uint8_t *out, uint8_t x0, uint8_t w, uint8_t h) {
    for (uint8_t y = 0; y < h; ++y) {
        const uint8_t *row = p->ram[y >> 3] + x0;
        const uint8_t  bit = (uint8_t)(1u << (y & 7));
        for (uint8_t x = 0; x < w; ++x) {
            *out++ = (p->on && (p->all_on || (((row[x] & bit) != 0) != p->invert))) ? 255 : 0;
        }
    }
    p->dirty = false;
}
EMSCRIPTEN_KEEPALIVE double sim_draw(void) {
    uint64_t changed = 0;
    for (int i = 0; i < NUM_PANELS; ++i) {
        if (!s_panel[i].dirty) continue;
        changed |= 1ull << i;
        panel_draw(&s_panel[i], &s_pix[i][0][0], KEY_X, KEY_W, KEY_H);
        s_look[i] = s_panel[i].contrast;
    }
    return (double)changed;
}
EMSCRIPTEN_KEEPALIVE int sim_draw_status(void) {
    if (!s_status.dirty) return 0;
    panel_draw(&s_status, &s_status_pix[0][0], 0, 128, 64);
    s_look[NUM_PANELS] = s_status.contrast;
    return 1;
}
EMSCRIPTEN_KEEPALIVE uint8_t *sim_pixels(void) { return &s_pix[0][0][0]; }
EMSCRIPTEN_KEEPALIVE uint8_t *sim_status_pixels(void) { return &s_status_pix[0][0]; }
EMSCRIPTEN_KEEPALIVE uint8_t *sim_contrast(void) { return s_look; }
EMSCRIPTEN_KEEPALIVE int sim_panel_of_key(int row, int col) {
    const uint8_t r = (uint8_t)(row + (s_is_left ? 0 : MATRIX_ROWS_PER_SIDE));
    return key_has_display(r, (uint8_t)col) ? key_display_index(r, (uint8_t)col) : 255;
}

// quantum/midi/bytequeue/interrupt_setting.c
typedef uint8_t interrupt_setting_t;
interrupt_setting_t store_and_clear_interrupt(void) { return 0; }
void                restore_interrupt_setting(interrupt_setting_t s) {}

// ---- what the page asks about the keymap ----
#include "lang/lang_lut.h"
#include "lib/system/state.h"
#include "keys_com/keycode_helper.h"
#include "keys_com/layers.h"
#include "keys_com/poly_keymap_internal.h"
// The keycode of a key on the active default layer (row 0..9: the whole board's matrix).
EMSCRIPTEN_KEEPALIVE int sim_base_keycode(int row, int col) {
    return keymap_key_to_keycode(get_local_layer()->def_layer, (keypos_t){.row = (uint8_t)row, .col = (uint8_t)col});
}
EMSCRIPTEN_KEEPALIVE int sim_led_of_key(int row, int col) { return g_led_config.matrix_co[row][col]; }
// Back to the letters, whatever layer is open.
EMSCRIPTEN_KEEPALIVE void sim_home(void) { layer_reset_to(get_local_layer()->def_layer); }
EMSCRIPTEN_KEEPALIVE int sim_layer(void) { return get_highest_layer(layer_state | default_layer_state); }
// The character a computer set to the keyboard's language makes of `keycode`; 0 = none.
EMSCRIPTEN_KEEPALIVE uint32_t sim_character(int keycode, int shift, int altgr, int caps) {
    const poly_lang_t lang = get_local_state()->lang;
    const uint32_t   *t    = altgr ? translate_keycode_altgr_hint(lang, (uint16_t)keycode, shift) : translate_keycode(lang, (uint16_t)keycode, shift, caps);
    if (!t || !t[0]) return 0;
    uint32_t out[UOUT_PRESS_TEXT];            // a keycap glyph stands for one or more characters
    return lang_mark_text(t[0], out) ? out[0] : t[0];
}
// The language as four letters in one number ("enUS").
EMSCRIPTEN_KEEPALIVE uint32_t sim_language(void) { return decode_lang(get_local_state()->lang); }
EMSCRIPTEN_KEEPALIVE int      sim_language_count(void) { return NUM_LANG; }
EMSCRIPTEN_KEEPALIVE uint32_t sim_language_at(int i) { return decode_lang((poly_lang_t)i); }

// The keys a page explains. They are looked up by what they do, so a changed keymap moves
// them along. Returns row * 8 + col, or -1 when the active default layer has none.
enum { SIM_KEY_SHIFT, SIM_KEY_FN, SIM_KEY_LANG, SIM_KEY_EMOJI, SIM_KEY_NUM, SIM_KEY_INTL };
EMSCRIPTEN_KEEPALIVE int sim_find_key(int what) {
    static const uint16_t code[] = {KC_LSFT, MO(_FL), KC_LANG, TO(_EMJ), MO(_NL), MO(_ADDLANG1)};
    if (what < 0 || what >= (int)ARRAY_SIZE(code)) return -1;
    for (int r = 0; r < MATRIX_ROWS; ++r)
        for (int c = 0; c < MATRIX_COLS; ++c)
            if (sim_base_keycode(r, c) == code[what]) return r * 8 + c;
    return -1;
}
