// The second core, run as a task on the one thread (websim.c, "core1").
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifndef CORE1_STACK_SIZE
#    define CORE1_STACK_SIZE 512
#endif
// core0 calls dmb() in each loop that waits for core1, so this is where core1 gets to run.
void     websim_core1_run(void);
void     websim_core1_push(uint32_t word);
uint32_t websim_core1_pop(void);
#define SIO_FIFO_ST_VLD_BITS 1u
typedef struct { uint32_t fifo_st, fifo_rd, fifo_wr; } websim_sio_hw_t;
websim_sio_hw_t *websim_sio(void);
#define sio_hw websim_sio()
static inline void     dmb(void) { websim_core1_run(); }
static inline void     multicore_fifo_drain(void) {}
static inline bool     multicore_fifo_wready(void) { return true; }
static inline void     multicore_fifo_push_blocking(uint32_t w) { websim_core1_push(w); }
static inline uint32_t multicore_fifo_pop_blocking(void) { return websim_core1_pop(); }
void multicore_launch_core1(void);
void core1_entry(void);
