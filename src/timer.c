#include "timer.h"

#include <stdint.h>

#define TIMER_MAX_INTERVAL_TICKS 0x7FFFFFFFu
#define TIMER_FREQ_MHZ ((uint32_t)TIMER_MTIME_FREQ_MHZ)
#define TIMER_MAX_DELAY_US (TIMER_MAX_INTERVAL_TICKS / TIMER_FREQ_MHZ)
#define TIMER_TICKS_PER_MS (TIMER_FREQ_MHZ * 1000u)
#define TIMER_TICKS_PER_S (TIMER_FREQ_MHZ * 1000000u)
#define TIMER_MAX_DELAY_MS (TIMER_MAX_INTERVAL_TICKS / TIMER_TICKS_PER_MS)
#define TIMER_MAX_DELAY_S (TIMER_MAX_INTERVAL_TICKS / TIMER_TICKS_PER_S)

static inline __attribute__((always_inline)) uint32_t timer_mtime_read_low(void)
{
    return *(volatile const uint32_t *)(uintptr_t)TIMER_MTIME_BASE;
}

/* Keep the polling loop optimized even when the project is built with -O0. */
#if defined(__GNUC__) && !defined(__clang__)
#define TIMER_FAST_CODE __attribute__((optimize("O2"), noinline))
#else
#define TIMER_FAST_CODE __attribute__((noinline))
#endif

static TIMER_FAST_CODE void timer_wait_ticks_once(uint32_t ticks)
{
    uint32_t start = timer_mtime_read_low();
    while ((uint32_t)(timer_mtime_read_low() - start) < ticks)
        ;
}

static inline __attribute__((always_inline)) uint32_t timer_us_to_ticks(uint32_t us)
{
#if TIMER_MTIME_FREQ_MHZ == 50
    return (us << 5) + (us << 4) + (us << 1);
#elif TIMER_MTIME_FREQ_MHZ == 25
    return (us << 4) + (us << 3) + us;
#else
    uint32_t result = 0u;
    uint32_t value = us;
    uint32_t factor = TIMER_FREQ_MHZ;

    while (factor != 0u) {
        if ((factor & 1u) != 0u)
            result += value;
        factor >>= 1u;
        if (factor != 0u)
            value <<= 1u;
    }
    return result;
#endif
}

uint32_t timer_get_ticks(void)
{
    return timer_mtime_read_low();
}

void timer_delay_ticks(uint32_t ticks)
{
    while (ticks > TIMER_MAX_INTERVAL_TICKS) {
        timer_wait_ticks_once(TIMER_MAX_INTERVAL_TICKS);
        ticks -= TIMER_MAX_INTERVAL_TICKS;
    }
    if (ticks != 0u)
        timer_wait_ticks_once(ticks);
}

void timer_delay_us(uint32_t us)
{
    while (us > TIMER_MAX_DELAY_US) {
        timer_wait_ticks_once(timer_us_to_ticks(TIMER_MAX_DELAY_US));
        us -= TIMER_MAX_DELAY_US;
    }
    if (us != 0u)
        timer_wait_ticks_once(timer_us_to_ticks(us));
}

void timer_delay_ms(uint32_t ms)
{
    while (ms != 0u) {
        uint32_t chunk = ms > TIMER_MAX_DELAY_MS ? TIMER_MAX_DELAY_MS : ms;
        uint32_t us = (chunk << 10) - (chunk << 4) - (chunk << 3);
        timer_delay_us(us);
        ms -= chunk;
    }
}

void timer_delay_s(uint32_t seconds)
{
    while (seconds != 0u) {
        uint32_t chunk = seconds > TIMER_MAX_DELAY_S ? TIMER_MAX_DELAY_S : seconds;
        uint32_t ms = (chunk << 10) - (chunk << 4) - (chunk << 3);
        timer_delay_ms(ms);
        seconds -= chunk;
    }
}
