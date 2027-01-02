// wait_ms() moves the simulated clock forward; nothing sleeps (websim.c).
#pragma once
#include <stdint.h>
void websim_wait_us(uint32_t us);
#define wait_ms(ms) websim_wait_us((uint32_t)(ms) * 1000u)
#define wait_us(us) websim_wait_us(us)
#define wait_cpuclock(n) ((void)(n))
#define waitInputPinDelay()
#define waitOutputPinValid()
#define CPU_CLOCK 200000000u
