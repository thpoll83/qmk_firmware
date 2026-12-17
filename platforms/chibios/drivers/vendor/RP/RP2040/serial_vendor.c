// Copyright 2022 Stefan Kerkmann
// SPDX-License-Identifier: GPL-2.0-or-later

#include "serial_usart.h"
#include "serial_protocol.h"
#include "hardware/pio.h"
#include "hardware/clocks.h"
#include "pico/platform.h"
#include "wait.h"
#include "debug.h"

#if !defined(MCU_RP)
#    error PIO Driver is only available for Raspberry Pi 2040 MCUs!
#endif

static inline bool receive_impl(uint8_t* destination, const size_t size, sysinterval_t timeout);
static inline bool send_impl(const uint8_t* source, const size_t size);
static inline void pio_serve_interrupt(void);

#define MSG_PIO_ERROR ((msg_t)(-3))

#if defined(SERIAL_PIO_USE_PIO1)
static const PIO pio = pio1;

OSAL_IRQ_HANDLER(RP_PIO1_IRQ_0_HANDLER) {
    OSAL_IRQ_PROLOGUE();
    pio_serve_interrupt();
    OSAL_IRQ_EPILOGUE();
}
#else
static const PIO pio = pio0;

OSAL_IRQ_HANDLER(RP_PIO0_IRQ_0_HANDLER) {
    OSAL_IRQ_PROLOGUE();
    pio_serve_interrupt();
    OSAL_IRQ_EPILOGUE();
}
#endif

#define UART_TX_WRAP_TARGET 0
#define UART_TX_WRAP 3

// clang-format off
#if defined(SERIAL_USART_FULL_DUPLEX)
static const uint16_t uart_tx_program_instructions[] = {
            //     .wrap_target
    0x9fa0, //  0: pull   block           side 1 [7]
    0xf727, //  1: set    x, 7            side 0 [7]
    0x6001, //  2: out    pins, 1
    0x0642, //  3: jmp    x--, 2                 [6]
            //     .wrap
};
#else
static const uint16_t uart_tx_program_instructions[] = {
            //     .wrap_target
    0x9fa0, //  0: pull   block           side 1 [7]
    0xf727, //  1: set    x, 7            side 0 [7]
    0x6081, //  2: out    pindirs, 1
    0x0642, //  3: jmp    x--, 2                 [6]
            //     .wrap
};
#endif
// clang-format on

static const pio_program_t uart_tx_program = {
    .instructions = uart_tx_program_instructions,
    .length       = 4,
    .origin       = -1,
};

#define UART_RX_WRAP_TARGET 0
#define UART_RX_WRAP 8

// clang-format off
static const uint16_t uart_rx_program_instructions[] = {
            //     .wrap_target
    0x2020, //  0: wait   0 pin, 0
    0xea27, //  1: set    x, 7                   [10]
    0x4001, //  2: in     pins, 1
    0x0642, //  3: jmp    x--, 2                 [6]
    0x00c8, //  4: jmp    pin, 8
    0xc020, //  5: irq    wait 0
    0x20a0, //  6: wait   1 pin, 0
    0x0000, //  7: jmp    0
    0x8020, //  8: push   block
            //     .wrap
};
// clang-format on

static const pio_program_t uart_rx_program = {
    .instructions = uart_rx_program_instructions,
    .length       = 9,
    .origin       = -1,
};

#if defined(SERIAL_PIO_RX_DMA)
// The same program plus "irq nowait 1" after the push. DMA empties the FIFO
// within cycles, so "RX FIFO not empty" is no wake-up signal any more; IRQ flag 1
// is, because it stays set until software clears it. One extra cycle, inside the
// stop bit.
#    define UART_RX_DMA_WRAP 9
// clang-format off
static const uint16_t uart_rx_dma_program_instructions[] = {
            //     .wrap_target
    0x2020, //  0: wait   0 pin, 0
    0xea27, //  1: set    x, 7                   [10]
    0x4001, //  2: in     pins, 1
    0x0642, //  3: jmp    x--, 2                 [6]
    0x00c8, //  4: jmp    pin, 8
    0xc020, //  5: irq    wait 0
    0x20a0, //  6: wait   1 pin, 0
    0x0000, //  7: jmp    0
    0x8020, //  8: push   block
    0xc001, //  9: irq    nowait 1
            //     .wrap
};
// clang-format on

static const pio_program_t uart_rx_dma_program = {
    .instructions = uart_rx_dma_program_instructions,
    .length       = 10,
    .origin       = -1,
};
#endif

thread_reference_t rx_thread        = NULL;
static int         rx_state_machine = -1;

thread_reference_t tx_thread        = NULL;
static int         tx_state_machine = -1;

#if defined(SERIAL_PIO_RX_DMA)
// RX through DMA into a RAM ring (opt-in, keyboard config.h). Without it the
// receiving thread drains the 8-entry PIO RX FIFO itself: at 1843200 baud that is
// 43 us of slack, and a thread that wakes later loses bytes. The rest of the
// request is then read as new transaction ids, which desynchronises the link.
// With it, a DMA channel moves every byte into rx_ring the moment the state
// machine pushes it; the thread only has to keep up with the ring, not the FIFO.
// A master never has more than one transaction id plus one request buffer in flight
// (at most 1 + RPC_M2S_BUFFER_SIZE bytes; the next id waits for this half's
// handshake), so a 256-byte ring cannot be overrun. It is 256 and not larger
// because the DOOM monolith build has no RAM to spare, and the ring must be
// aligned to its own size for the DMA ring mode.
#    if !defined(RP_DMA_PRIORITY_SERIAL)
#        define RP_DMA_PRIORITY_SERIAL 3
#    endif
#    define RX_RING_BITS 8U
#    define RX_RING_SIZE (1U << RX_RING_BITS)
#    if defined(RPC_M2S_BUFFER_SIZE)
_Static_assert(1U + RPC_M2S_BUFFER_SIZE < RX_RING_SIZE, "a transaction id plus the largest request buffer must fit the RX ring");
#    endif
static uint8_t                 rx_ring[RX_RING_SIZE] __attribute__((aligned(RX_RING_SIZE)));
static uint32_t                rx_tail; // ring offset of the next unread byte
static const rp_dma_channel_t* rx_dma;
static const rp_dma_channel_t* rx_dma_reload;
static const uint32_t          rx_dma_count = 0xFFFFFFFFU;
// False when pio_init could not get both DMA channels: reception then falls back
// to the FIFO-drained path below, as without SERIAL_PIO_RX_DMA.
static bool rx_use_dma = false;

// keyboards/polykybd/rules.mk links with --require-defined for this symbol, so a
// QMK update that drops this patch fails to link instead of quietly shipping the
// FIFO-drained receive again (keyboards/polykybd/docs/build/upstream-patches.md).
const uint8_t serial_vendor_rx_dma_present = 1U;

static inline uint32_t rx_head(void) {
    return (rx_dma->channel->WRITE_ADDR - (uint32_t)rx_ring) & (RX_RING_SIZE - 1U);
}

static inline uint32_t rx_available(void) {
    return (rx_head() - rx_tail) & (RX_RING_SIZE - 1U);
}
#endif

void pio_serve_interrupt(void) {
    uint32_t irqs = pio->ints0;

    // The RX FIFO is not empty any more, therefore wake any sleeping rx thread
    if (irqs & (PIO_IRQ0_INTF_SM0_RXNEMPTY_BITS << rx_state_machine)) {
        // Disable rx not empty interrupt
        pio_set_irq0_source_enabled(pio, pis_sm0_rx_fifo_not_empty + rx_state_machine, false);

        osalSysLockFromISR();
        osalThreadResumeI(&rx_thread, MSG_OK);
        osalSysUnlockFromISR();
    }

    // The TX FIFO is not full any more, therefore wake any sleeping tx thread
    if (irqs & (PIO_IRQ0_INTF_SM0_TXNFULL_BITS << tx_state_machine)) {
        // Disable tx not full interrupt
        pio_set_irq0_source_enabled(pio, pis_sm0_tx_fifo_not_full + tx_state_machine, false);
        osalSysLockFromISR();
        osalThreadResumeI(&tx_thread, MSG_OK);
        osalSysUnlockFromISR();
    }

#if defined(SERIAL_PIO_RX_DMA)
    // IRQ flag 1: the rx state machine pushed a character (now in the ring).
    if (pio_interrupt_get(pio, 1UL)) {
        pio_interrupt_clear(pio, 1UL);
        pio_set_irq0_source_enabled(pio, pis_interrupt1, false);
        osalSysLockFromISR();
        osalThreadResumeI(&rx_thread, MSG_OK);
        osalSysUnlockFromISR();
    }
#endif

    // IRQ 0 is set on framing or break errors by the rx state machine
    if (pio_interrupt_get(pio, 0UL)) {
        pio_interrupt_clear(pio, 0UL);

        osalSysLockFromISR();
        osalThreadResumeI(&rx_thread, MSG_PIO_ERROR);
        osalSysUnlockFromISR();
    }
}

#if !defined(SERIAL_USART_FULL_DUPLEX)
// The internal pull-ups of the RP2040 are rather weakish with a range of 50k to
// 80k, which in turn do not provide enough current to guarantee fast signal rise
// times with a parasitic capacitance of greater than 100pf. In real world
// applications, like split keyboards which might have vias in the signal path
// or long PCB traces, this prevents a successful communication. The solution
// is to temporarily augment the weak pull ups from the receiving side by
// driving the tx pin high. On the receiving side the lowest possible drive
// strength is chosen because the transmitting side must still be able to drive
// the signal low. With this configuration the rise times are fast enough and
// the generated low level with 360mV will generate a logical zero.
static void __no_inline_not_in_flash_func(enter_rx_state)(void) {
    osalSysLock();
    // Wait for the transmitting state machines FIFO to run empty. At this point
    // the last byte has been pulled from the transmitting state machines FIFO
    // into the output shift register. We have to wait a tiny bit more until
    // this byte is transmitted, before we can turn on the receiving state
    // machine again.
    while (!pio_sm_is_tx_fifo_empty(pio, tx_state_machine)) {
    }
    // Wait for ~11 bits, 1 start bit + 8 data bits + 1 stop bit + 1 bit
    // headroom.
    wait_us(1000000U * 11U / SERIAL_USART_SPEED);
    // Disable tx state machine to not interfere with our tx pin manipulation
    pio_sm_set_enabled(pio, tx_state_machine, false);
    gpio_set_drive_strength(SERIAL_USART_TX_PIN, GPIO_DRIVE_STRENGTH_2MA);
    pio_sm_set_pins_with_mask(pio, tx_state_machine, 1U << SERIAL_USART_TX_PIN, 1U << SERIAL_USART_TX_PIN);
    pio_sm_set_consecutive_pindirs(pio, tx_state_machine, SERIAL_USART_TX_PIN, 1U, false);
    pio_sm_set_enabled(pio, rx_state_machine, true);
    osalSysUnlock();
}

static void __no_inline_not_in_flash_func(leave_rx_state)(void) {
    osalSysLock();
    // In Half-duplex operation the tx pin dual-functions as sender and
    // receiver. To not receive the data we will send, we disable the receiving
    // state machine.
    pio_sm_set_enabled(pio, rx_state_machine, false);
    pio_sm_set_consecutive_pindirs(pio, tx_state_machine, SERIAL_USART_TX_PIN, 1U, true);
    pio_sm_set_pins_with_mask(pio, tx_state_machine, 0U, 1U << SERIAL_USART_TX_PIN);
    gpio_set_drive_strength(SERIAL_USART_TX_PIN, GPIO_DRIVE_STRENGTH_12MA);
    pio_sm_restart(pio, tx_state_machine);
    pio_sm_set_enabled(pio, tx_state_machine, true);
    osalSysUnlock();
}
#else
// All this trickery is gladly not necessary for full-duplex.
static inline void enter_rx_state(void) {}
static inline void leave_rx_state(void) {}
#endif

/**
 * @brief Clear the FIFO of the RX state machine.
 */
inline void serial_transport_driver_clear(void) {
    osalSysLock();
    while (!pio_sm_is_rx_fifo_empty(pio, rx_state_machine)) {
        pio_sm_clear_fifos(pio, rx_state_machine);
    }
#if defined(SERIAL_PIO_RX_DMA)
    if (rx_use_dma) {
        rx_tail = rx_head();
    }
#endif
    osalSysUnlock();
}

static inline msg_t sync_tx(sysinterval_t timeout) {
    msg_t msg = MSG_OK;
    osalSysLock();
    while (pio_sm_is_tx_fifo_full(pio, tx_state_machine)) {
        pio_set_irq0_source_enabled(pio, pis_sm0_tx_fifo_not_full + tx_state_machine, true);
        msg = osalThreadSuspendTimeoutS(&tx_thread, timeout);
        if (msg < MSG_OK) {
            pio_set_irq0_source_enabled(pio, pis_sm0_tx_fifo_not_full + tx_state_machine, false);
            break;
        }
    }
    osalSysUnlock();
    return msg;
}

static inline bool send_impl(const uint8_t* source, const size_t size) {
    size_t send = 0;
    msg_t  msg;
    while (send < size) {
        msg = sync_tx(TIME_MS2I(SERIAL_USART_TIMEOUT));
        if (msg < MSG_OK) {
            return false;
        }

        osalSysLock();
        while (send < size) {
            if (pio_sm_is_tx_fifo_full(pio, tx_state_machine)) {
                break;
            }
            if (send >= size) {
                break;
            }
            pio_sm_put(pio, tx_state_machine, (uint32_t)(*source));
            source++;
            send++;
        }
        osalSysUnlock();
    }

    return send == size;
}

/**
 * @brief Blocking send of buffer with timeout.
 *
 * @return true Send success.
 * @return false Send failed.
 */
inline bool serial_transport_send(const uint8_t* source, const size_t size) {
    leave_rx_state();
    bool result = send_impl(source, size);
    enter_rx_state();

    return result;
}

#if defined(SERIAL_PIO_RX_DMA)
// Wait until the ring holds at least one byte. The wake-up is IRQ flag 1, which
// the rx program raises after every push: cleared first, then the ring checked,
// then the source enabled, so a character that arrives at any point after the
// check sets the flag and wakes the thread at once. The flag is raised a few
// cycles before the DMA has stored the character; a wake that still finds the
// ring empty while the FIFO holds data loops instead of sleeping again.
// A character the DMA has already read from the FIFO but not yet written to the
// ring is visible in neither place, and its flag may be the one just cleared.
// The wait of RX_DMA_SETTLE_CYCLES before the check lets such a write finish: a
// single DMA read-to-write takes a few bus cycles, and one character takes
// clk_sys / SERIAL_USART_SPEED * 10 cycles (about 1000 at 1843200 baud).
#    define RX_DMA_SETTLE_CYCLES 64U
static inline msg_t sync_rx_dma(sysinterval_t timeout) {
    msg_t msg = MSG_OK;
    osalSysLock();
    while (rx_available() == 0U) {
        pio_interrupt_clear(pio, 1UL);
        busy_wait_at_least_cycles(RX_DMA_SETTLE_CYCLES);
        if (rx_available() != 0U || !pio_sm_is_rx_fifo_empty(pio, rx_state_machine)) {
            continue;
        }
        pio_set_irq0_source_enabled(pio, pis_interrupt1, true);
        msg = osalThreadSuspendTimeoutS(&rx_thread, timeout);
        pio_set_irq0_source_enabled(pio, pis_interrupt1, false);
        if (msg < MSG_OK) {
            break; // timeout, framing / break error (MSG_PIO_ERROR) or a reset
        }
    }
    osalSysUnlock();
    return msg;
}

static inline bool receive_dma(uint8_t* destination, const size_t size, sysinterval_t timeout) {
    size_t read = 0U;

    while (read < size) {
        msg_t msg = sync_rx_dma(timeout);
        if (msg < MSG_OK) {
            return false;
        }
        osalSysLock();
        while (read < size && rx_available() != 0U) {
            *destination++ = rx_ring[rx_tail];
            rx_tail        = (rx_tail + 1U) & (RX_RING_SIZE - 1U);
            read++;
        }
        osalSysUnlock();
    }

    return read == size;
}
#endif

static inline msg_t sync_rx(sysinterval_t timeout) {
    msg_t msg = MSG_OK;
    osalSysLock();
    while (pio_sm_is_rx_fifo_empty(pio, rx_state_machine)) {
        pio_set_irq0_source_enabled(pio, pis_sm0_rx_fifo_not_empty + rx_state_machine, true);
        msg = osalThreadSuspendTimeoutS(&rx_thread, timeout);
        if (msg < MSG_OK) {
            pio_set_irq0_source_enabled(pio, pis_sm0_rx_fifo_not_empty + rx_state_machine, false);
            break;
        }
    }
    osalSysUnlock();
    return msg;
}

static inline bool receive_impl(uint8_t* destination, const size_t size, sysinterval_t timeout) {
#if defined(SERIAL_PIO_RX_DMA)
    if (rx_use_dma) {
        return receive_dma(destination, size, timeout);
    }
#endif
    size_t read = 0U;

    while (read < size) {
        msg_t msg = sync_rx(timeout);
        if (msg < MSG_OK) {
            return false;
        }
        osalSysLock();
        while (true) {
            if (pio_sm_is_rx_fifo_empty(pio, rx_state_machine)) {
                break;
            }
            if (read >= size) {
                break;
            }
            *destination++ = *((uint8_t*)&pio->rxf[rx_state_machine] + 3U);
            read++;
        }
        osalSysUnlock();
    }

    return read == size;
}

/**
 * @brief  Blocking receive of size * bytes with timeout.
 *
 * @return true Receive success.
 * @return false Receive failed, e.g. by timeout.
 */
inline bool serial_transport_receive(uint8_t* destination, const size_t size) {
    return receive_impl(destination, size, TIME_MS2I(SERIAL_USART_TIMEOUT));
}

/**
 * @brief  Blocking receive of size * bytes.
 *
 * @return true Receive success.
 * @return false Receive failed.
 */
inline bool serial_transport_receive_blocking(uint8_t* destination, const size_t size) {
    return receive_impl(destination, size, TIME_INFINITE);
}

static inline void pio_tx_init(pin_t tx_pin) {
    uint pio_idx = pio_get_index(pio);
    uint offset  = pio_add_program(pio, &uart_tx_program);

#if defined(SERIAL_USART_FULL_DUPLEX)
    // clang-format off
    iomode_t tx_pin_mode = PAL_RP_GPIO_OE |
                           PAL_RP_PAD_SLEWFAST |
                           PAL_RP_PAD_DRIVE4 |
                           (pio_idx == 0 ? PAL_MODE_ALTERNATE_PIO0 : PAL_MODE_ALTERNATE_PIO1);
    // clang-format on
    pio_sm_set_pins_with_mask(pio, tx_state_machine, 1U << tx_pin, 1U << tx_pin);
    pio_sm_set_consecutive_pindirs(pio, tx_state_machine, tx_pin, 1U, true);
#else
    // clang-format off
    iomode_t tx_pin_mode = PAL_RP_PAD_IE |
                           PAL_RP_GPIO_OE |
                           PAL_RP_PAD_SCHMITT |
                           PAL_RP_PAD_PUE |
                           PAL_RP_PAD_SLEWFAST |
                           PAL_RP_PAD_DRIVE12 |
                           PAL_RP_IOCTRL_OEOVER_DRVINVPERI |
                           (pio_idx == 0 ? PAL_MODE_ALTERNATE_PIO0 : PAL_MODE_ALTERNATE_PIO1);
    // clang-format on
    pio_sm_set_pins_with_mask(pio, tx_state_machine, 0U << tx_pin, 1U << tx_pin);
    pio_sm_set_consecutive_pindirs(pio, tx_state_machine, tx_pin, 1U, true);
#endif

    palSetLineMode(tx_pin, tx_pin_mode);

    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset + UART_TX_WRAP_TARGET, offset + UART_TX_WRAP);
#if defined(SERIAL_USART_FULL_DUPLEX)
    sm_config_set_sideset(&config, 2, true, false);
#else
    sm_config_set_sideset(&config, 2, true, true);
#endif
    // OUT shifts to right, no autopull
    sm_config_set_out_shift(&config, true, false, 32);
    // We are mapping both OUT and side-set to the same pin, because sometimes
    // we need to assert user data onto the pin (with OUT) and sometimes
    // assert constant values (start/stop bit)
    sm_config_set_out_pins(&config, tx_pin, 1);
    sm_config_set_sideset_pins(&config, tx_pin);
    // We only need TX, so get an 8-deep FIFO!
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_TX);
    // SM transmits 1 bit per 8 execution cycles.
    float div = (float)clock_get_hz(clk_sys) / (8 * SERIAL_USART_SPEED);
    sm_config_set_clkdiv(&config, div);
    pio_sm_init(pio, tx_state_machine, offset, &config);
    pio_sm_set_enabled(pio, tx_state_machine, true);
}

static inline void pio_rx_init(pin_t rx_pin, const pio_program_t* program, uint wrap) {
    uint offset = pio_add_program(pio, program);

#if defined(SERIAL_USART_FULL_DUPLEX)
    uint pio_idx = pio_get_index(pio);
    pio_sm_set_consecutive_pindirs(pio, rx_state_machine, rx_pin, 1, false);
    // clang-format off
    iomode_t rx_pin_mode = PAL_RP_PAD_IE |
                           PAL_RP_PAD_SCHMITT |
                           PAL_RP_PAD_PUE |
                           (pio_idx == 0 ? PAL_MODE_ALTERNATE_PIO0 : PAL_MODE_ALTERNATE_PIO1);
    // clang-format on
    palSetLineMode(rx_pin, rx_pin_mode);
#endif

    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset + UART_RX_WRAP_TARGET, offset + wrap);
    sm_config_set_in_pins(&config, rx_pin); // for WAIT, IN
    sm_config_set_jmp_pin(&config, rx_pin); // for JMP
    // Shift to right, autopush disabled
    sm_config_set_in_shift(&config, true, false, 32);
    // Deeper FIFO as we're not doing any TX
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_RX);
    // SM transmits 1 bit per 8 execution cycles.
    float div = (float)clock_get_hz(clk_sys) / (8 * SERIAL_USART_SPEED);
    sm_config_set_clkdiv(&config, div);
    pio_sm_init(pio, rx_state_machine, offset, &config);
    pio_sm_set_enabled(pio, rx_state_machine, true);
}

static inline void pio_init(pin_t tx_pin, pin_t rx_pin) {
    uint pio_idx = pio_get_index(pio);

    /* Get PIOx peripheral out of reset state. */
    hal_lld_peripheral_unreset(pio_idx == 0 ? RESETS_ALLREG_PIO0 : RESETS_ALLREG_PIO1);

    tx_state_machine = pio_claim_unused_sm(pio, true);
    if (tx_state_machine < 0) {
        dprintln("ERROR: Failed to acquire state machine for serial transmission!");
        return;
    }
    pio_tx_init(tx_pin);

    rx_state_machine = pio_claim_unused_sm(pio, true);
    if (rx_state_machine < 0) {
        dprintln("ERROR: Failed to acquire state machine for serial reception!");
        return;
    }

#if defined(SERIAL_PIO_RX_DMA)
    // Take both DMA channels before the rx program is chosen. Without them the
    // link still works, on the FIFO-drained receive path.
    rx_dma        = dmaChannelAlloc(RP_DMA_CHANNEL_ID_ANY, RP_DMA_PRIORITY_SERIAL, NULL, NULL);
    rx_dma_reload = dmaChannelAlloc(RP_DMA_CHANNEL_ID_ANY, RP_DMA_PRIORITY_SERIAL, NULL, NULL);
    rx_use_dma    = rx_dma != NULL && rx_dma_reload != NULL;
    if (!rx_use_dma) {
        if (rx_dma != NULL) {
            dmaChannelFree(rx_dma);
            rx_dma = NULL;
        }
        if (rx_dma_reload != NULL) {
            dmaChannelFree(rx_dma_reload);
            rx_dma_reload = NULL;
        }
        dprintln("WARNING: No DMA channels for serial reception, using the RX FIFO path!");
    }
    pio_rx_init(rx_pin, rx_use_dma ? &uart_rx_dma_program : &uart_rx_program, rx_use_dma ? UART_RX_DMA_WRAP : UART_RX_WRAP);
#else
    pio_rx_init(rx_pin, &uart_rx_program, UART_RX_WRAP);
#endif

    // Wake-up source for the rx thread: IRQ flag 1 with DMA (enabled in
    // sync_rx_dma), else RX FIFO not empty.
#if defined(SERIAL_PIO_RX_DMA)
    if (rx_use_dma) {
        rx_tail = 0U;
        // The reload channel rewrites the data channel's count (a triggering alias)
        // whenever the data channel finishes, so reception never stops. Configured
        // through the non-triggering AL1_CTRL alias; the data channel starts it.
        rx_dma_reload->channel->READ_ADDR   = (uint32_t)&rx_dma_count;
        rx_dma_reload->channel->WRITE_ADDR  = (uint32_t)&rx_dma->channel->AL1_TRANSFER_COUNT_TRIG;
        rx_dma_reload->channel->TRANS_COUNT = 1U;
        rx_dma_reload->channel->AL1_CTRL    = DMA_CTRL_TRIG_EN | DMA_CTRL_TRIG_DATA_SIZE_WORD | DMA_CTRL_TRIG_TREQ_PERMANENT | DMA_CTRL_TRIG_CHAIN_TO(rx_dma_reload->chnidx) | DMA_CTRL_TRIG_IRQ_QUIET;
        // The data channel: one byte per RX DREQ from the state machine's FIFO (the
        // character is in the top byte, as the PIO program shifts right), into the
        // ring, wrapping the write address at RX_RING_SIZE.
        rx_dma->channel->READ_ADDR   = (uint32_t)((uint8_t*)&pio->rxf[rx_state_machine] + 3U);
        rx_dma->channel->WRITE_ADDR  = (uint32_t)rx_ring;
        rx_dma->channel->TRANS_COUNT = rx_dma_count;
        rx_dma->channel->CTRL_TRIG   = DMA_CTRL_TRIG_EN | DMA_CTRL_TRIG_DATA_SIZE_BYTE | DMA_CTRL_TRIG_INCR_WRITE | DMA_CTRL_TRIG_RING_SEL | DMA_CTRL_TRIG_RING_SIZE(RX_RING_BITS) | DMA_CTRL_TRIG_TREQ_SEL((pio_get_index(pio) * 8U) + 4U + (uint32_t)rx_state_machine) | DMA_CTRL_TRIG_CHAIN_TO(rx_dma_reload->chnidx) | DMA_CTRL_TRIG_IRQ_QUIET;
    } else {
        pio_set_irq0_source_enabled(pio, pis_sm0_rx_fifo_not_empty + rx_state_machine, true);
    }
#else
    pio_set_irq0_source_enabled(pio, pis_sm0_rx_fifo_not_empty + rx_state_machine, true);
#endif
    pio_set_irq0_source_enabled(pio, pis_sm0_tx_fifo_not_full + tx_state_machine, true);
    pio_set_irq0_source_enabled(pio, pis_interrupt0, true);

    // Enable PIO specific interrupt vector, as the pio implementation is timing
    // critical we use the highest possible priority.
#if defined(SERIAL_PIO_USE_PIO1)
    nvicEnableVector(RP_PIO1_IRQ_0_NUMBER, CORTEX_MAX_KERNEL_PRIORITY);
#else
    nvicEnableVector(RP_PIO0_IRQ_0_NUMBER, CORTEX_MAX_KERNEL_PRIORITY);
#endif

    enter_rx_state();
}

/**
 * @brief PIO driver specific initialization function for the master side.
 */
void serial_transport_driver_master_init(void) {
#if defined(SERIAL_USART_FULL_DUPLEX)
    pin_t tx_pin = SERIAL_USART_TX_PIN;
    pin_t rx_pin = SERIAL_USART_RX_PIN;
#else
    pin_t tx_pin = SERIAL_USART_TX_PIN;
    pin_t rx_pin = SERIAL_USART_TX_PIN;
#endif

#if defined(SERIAL_USART_PIN_SWAP)
    pio_init(rx_pin, tx_pin);
#else
    pio_init(tx_pin, rx_pin);
#endif
}

/**
 * @brief PIO driver specific initialization function for the slave side.
 */
void serial_transport_driver_slave_init(void) {
#if defined(SERIAL_USART_FULL_DUPLEX)
    pin_t tx_pin = SERIAL_USART_TX_PIN;
    pin_t rx_pin = SERIAL_USART_RX_PIN;
#else
    pin_t tx_pin = SERIAL_USART_TX_PIN;
    pin_t rx_pin = SERIAL_USART_TX_PIN;
#endif

    pio_init(tx_pin, rx_pin);
}
