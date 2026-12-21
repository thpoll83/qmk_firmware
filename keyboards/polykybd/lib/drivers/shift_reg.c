#include "shift_reg.h"
#include QMK_KEYBOARD_H

#define NOP_WAIT(x)                                  \
    do {                                            \
        for (int i = 0; i < x; i++) { \
            __asm__ volatile("nop\n\t"              \
                             "nop\n\t"              \
                             "nop\n\t"              \
                             "nop\n\t"              \
                             "nop\n\t"              \
                             "nop\n\t");            \
        }                                           \
    } while (0)


void sr_hw_setup(void) {
    #if defined(SR_NMR_PIN)
        gpio_set_pin_output(SR_NMR_PIN);
    #endif
    gpio_set_pin_output(SR_CLK_PIN);
    gpio_set_pin_output(SR_DATA_PIN);
    gpio_set_pin_output(SR_LATCH_PIN);

    #if defined(SR_NMR_PIN)
        gpio_write_pin_high(SR_NMR_PIN);
    #endif
    gpio_write_pin_high(SR_CLK_PIN);
    gpio_write_pin_high(SR_DATA_PIN);
    gpio_write_pin_low(SR_LATCH_PIN);
 }

void sr_init(void) {
    #if defined(SR_NMR_PIN)
        gpio_set_pin_output(SR_NMR_PIN);
        gpio_write_pin_low(SR_NMR_PIN);
        NOP_WAIT(20);
        gpio_write_pin_high(SR_NMR_PIN);
        NOP_WAIT(2);
    #endif
}

static bool all_zeros=false;

void sr_shift_once(void) {
        gpio_write_pin_high(SR_DATA_PIN);
        NOP_WAIT(1);
        gpio_write_pin_low(SR_CLK_PIN);
        NOP_WAIT(1);
        gpio_write_pin_high(SR_CLK_PIN);
}

void sr_shift_once_latch(void) {
    sr_shift_once();
    gpio_write_pin_high(SR_LATCH_PIN);
    NOP_WAIT(1);
    gpio_write_pin_low(SR_LATCH_PIN);
    all_zeros=false;
}

void sr_shift_out(uint8_t val) {
    for (uint8_t i = 0; i < 8; i++) {
        gpio_write_pin(SR_DATA_PIN, !!(val & (1 << (7 - i))));
        NOP_WAIT(1);
        gpio_write_pin_low(SR_CLK_PIN);
        NOP_WAIT(1);
        gpio_write_pin_high(SR_CLK_PIN);
    }
}

void sr_shift_out_latch(uint8_t val) {
    sr_shift_out(val);
    gpio_write_pin_high(SR_LATCH_PIN);
    NOP_WAIT(1);
    gpio_write_pin_low(SR_LATCH_PIN);
    all_zeros=false;
}

void sr_shift_out_buffer_latch(const uint8_t* val, uint8_t len) {
    for(uint8_t i=0;i<len;++i) {
        sr_shift_out(val[i]);
    }
    gpio_write_pin_high(SR_LATCH_PIN);
    NOP_WAIT(1);
    gpio_write_pin_low(SR_LATCH_PIN);
    all_zeros=false;
}

void sr_shift_out_0_latch(uint8_t times) {
    if(!all_zeros) {
        for(uint8_t i=0;i<times;++i) {
            sr_shift_out(0);
        }
        gpio_write_pin_high(SR_LATCH_PIN);
        NOP_WAIT(1);
        gpio_write_pin_low(SR_LATCH_PIN);
        all_zeros = true;
    }
}
