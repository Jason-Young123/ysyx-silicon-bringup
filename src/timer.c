#include "timer.h"

#define MTIME_ADDR          ((uintptr_t)0x02000000u)
#define MTIME_HZ            25000000u
#define TICKS_PER_US        25u
#define TICKS_PER_MS        25000u
#define MAX_WAIT_TICKS      0x7FFFFFFFu

static inline __attribute__((always_inline)) uint32_t mtime_read(void)
{
    return *(volatile const uint32_t *)MTIME_ADDR;
}

static __attribute__((noinline, optimize("O2"))) void timer_wait_ticks(uint32_t ticks)
{
    uint32_t start = mtime_read();
    while ((uint32_t)(mtime_read() - start) < ticks)
        ;
}

__attribute__((optimize("O2"))) uint32_t timer_get_ticks(void)
{
    return mtime_read();
}

__attribute__((optimize("O2"))) void timer_delay_ticks(uint32_t ticks)
{
    while (ticks > MAX_WAIT_TICKS) {
        timer_wait_ticks(MAX_WAIT_TICKS);
        ticks -= MAX_WAIT_TICKS;
    }
    if (ticks != 0u)
        timer_wait_ticks(ticks);
}

__attribute__((optimize("O2"))) void timer_delay_us(uint32_t us)
{
    const uint32_t max_us = MAX_WAIT_TICKS / TICKS_PER_US;

    while (us > max_us) {
        timer_wait_ticks(max_us * TICKS_PER_US);
        us -= max_us;
    }
    if (us != 0u)
        timer_wait_ticks(us * TICKS_PER_US);
}

__attribute__((optimize("O2"))) void timer_delay_ms(uint32_t ms)
{
    const uint32_t max_ms = MAX_WAIT_TICKS / TICKS_PER_MS;

    while (ms > max_ms) {
        timer_wait_ticks(max_ms * TICKS_PER_MS);
        ms -= max_ms;
    }
    if (ms != 0u)
        timer_wait_ticks(ms * TICKS_PER_MS);
}

__attribute__((optimize("O2"))) void timer_delay_s(uint32_t seconds)
{
    const uint32_t max_seconds = MAX_WAIT_TICKS / MTIME_HZ;

    while (seconds > max_seconds) {
        timer_wait_ticks(max_seconds * MTIME_HZ);
        seconds -= max_seconds;
    }
    if (seconds != 0u)
        timer_wait_ticks(seconds * MTIME_HZ);
}
