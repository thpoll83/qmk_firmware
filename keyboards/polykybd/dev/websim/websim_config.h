// Force-included after every QMK config header (build.py).
#pragma once
#undef RP2040_BOOTLOADER_DOUBLE_TAP_RESET
// fw_staging.c without its RAM applier and the watchdog scratch registers.
#define FW_STAGING_HOST_TEST
extern unsigned int websim_scratch[3];
#define _WD_SCRATCH0 (websim_scratch[0])
#define _WD_SCRATCH1 (websim_scratch[1])
#define _WD_SCRATCH2 (websim_scratch[2])
// ARM barriers: `__asm volatile("dmb" ::: "memory")` expands to nothing.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <emscripten/emscripten.h>
#define __asm
#define __asm__
#define asm
#define volatile(...)
#define MAX_ENDPOINTS 15
