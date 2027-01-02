// Copyright 2027 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The RP2040 and ChibiOS names the firmware uses, for the browser build (README.md).
// Every shadow header in this folder includes this one. Registers are plain variables.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- flash (hardware/flash.h) ----
#define WEBSIM_FLASH_SIZE (8u * 1024u * 1024u)
extern uint8_t websim_flash[WEBSIM_FLASH_SIZE];
#define XIP_BASE ((uintptr_t)websim_flash)
#define XIP_NOCACHE_NOALLOC_BASE ((uintptr_t)websim_flash)
#define FLASH_PAGE_SIZE 256u
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_BLOCK_SIZE 65536u
#define FLASH_UNIQUE_ID_SIZE_BYTES 8
void flash_range_erase(uint32_t flash_offs, size_t count);
void flash_range_program(uint32_t flash_offs, const uint8_t *data, size_t count);
void flash_get_unique_id(uint8_t *id_out);

// ---- interrupts (hardware/sync.h) and the ChibiOS lock: one thread, nothing to lock ----
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t status) { (void)status; }
static inline void chSysLock(void) {}
static inline void chSysUnlock(void) {}
static inline void chSysLockFromISR(void) {}
static inline void chSysUnlockFromISR(void) {}
static inline void tight_loop_contents(void) {}
#define __no_inline_not_in_flash_func(f) f
#define __not_in_flash_func(f) f
#define __not_in_flash(g)
typedef unsigned int uint;

// ---- registers ----
typedef struct { uint32_t timerawl, timerawh; } websim_timer_hw_t;
websim_timer_hw_t *websim_timer_hw(void);   // refreshes timerawl from the simulated clock
#define timer_hw websim_timer_hw()

typedef struct { uint32_t inte, sof_rd; } websim_usb_hw_t;
extern websim_usb_hw_t websim_usb_hw;
#define usb_hw (&websim_usb_hw)
#define USB_INTE_DEV_SOF_BITS 0x00020000u
#define USB_SOF_RD_BITS 0x000007ffu

typedef struct { uint32_t vreg, chip_reset; } websim_vreg_hw_t;
extern websim_vreg_hw_t websim_vreg_hw;
#define vreg_and_chip_reset_hw (&websim_vreg_hw)
#define VREG_AND_CHIP_RESET_VREG_VSEL_BITS 0x000000f0u
#define VREG_AND_CHIP_RESET_VREG_VSEL_LSB 4u

typedef struct { uint32_t ctrl, reason, scratch[8]; } websim_watchdog_hw_t;
extern websim_watchdog_hw_t websim_watchdog_hw;
#define watchdog_hw (&websim_watchdog_hw)

enum clock_index { clk_ref = 4, clk_sys = 5, clk_peri = 6, clk_usb = 7 };
static inline uint32_t clock_get_hz(enum clock_index c) { (void)c; return 200000000u; }

// boot_diag.c reads the USB driver state.
extern struct { int state; } websim_usbd;
#define USBD1 websim_usbd
void watchdog_reboot(uint32_t pc, uint32_t sp, uint32_t delay_ms);
#define USB_DRIVER websim_usbd
static inline void osalSysLock(void) {}
static inline void osalSysUnlock(void) {}
#define usbGetTransmitStatusI(usb, ep) ((void)(usb), false)   // every report is fetched at once
