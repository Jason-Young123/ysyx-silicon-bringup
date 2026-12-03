#ifndef YSYX_SILICON_BRINGUP_TIMER_H
#define YSYX_SILICON_BRINGUP_TIMER_H

#include <stdint.h>

/* mtime runs at the CPU clock; default to the selected board Kconfig value. */
#ifndef TIMER_MTIME_FREQ_MHZ
#if defined(CONFIG_CPU_FREQ_MHZ)
#define TIMER_MTIME_FREQ_MHZ CONFIG_CPU_FREQ_MHZ
#else
#error "TIMER_MTIME_FREQ_MHZ or CONFIG_CPU_FREQ_MHZ must be defined"
#endif
#endif

#ifndef TIMER_MTIME_BASE
#define TIMER_MTIME_BASE 0x02000000u
#endif

#if TIMER_MTIME_FREQ_MHZ < 1 || TIMER_MTIME_FREQ_MHZ > 200
#error "TIMER_MTIME_FREQ_MHZ must be in the range 1..200"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Read the low 32 bits of CLINT mtime. The value wraps naturally. */
uint32_t timer_get_ticks(void);

/* Busy-wait using mtime ticks; long delays are split into safe intervals. */
void timer_delay_ticks(uint32_t ticks);
void timer_delay_us(uint32_t us);
void timer_delay_ms(uint32_t ms);
void timer_delay_s(uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif
