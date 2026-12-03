#ifndef YSYX_SILICON_BRINGUP_TIMER_H
#define YSYX_SILICON_BRINGUP_TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t timer_get_ticks(void);
void timer_delay_ticks(uint32_t ticks);
void timer_delay_us(uint32_t us);
void timer_delay_ms(uint32_t ms);
void timer_delay_s(uint32_t seconds);

#ifdef __cplusplus
}
#endif

#endif
