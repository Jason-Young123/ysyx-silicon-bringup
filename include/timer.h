#ifndef YSYX_SILICON_BRINGUP_TIMER_H
#define YSYX_SILICON_BRINGUP_TIMER_H


/* note:
    为追求极限性能仅启用mtime[31:0], 最多支持半个计数周期, 即(2^31 - 1)个ticks, 约合85.89s;
    内联计时函数每个循环节包含一次lw(mtime_read)、一次sub和一次bnez;
    考虑lw和相应的准备逻辑, 一次函数调用约产生7us左右误差(~175 ticks)
*/

#include <stdint.h>
#include <stddef.h>

#define MTIME_ADDR          ((uintptr_t)0x02000000u)
#define MTIME_HZ            25000000u
#define TICKS_PER_US        25u
#define TICKS_PER_MS        25000u
#define TICKS_PER_S         25000000u

#define MAX_WAIT_TICKS      0x7FFFFFFFu
#define MAX_WAIT_US         (MAX_WAIT_TICKS / TICKS_PER_US)
#define MAX_WAIT_MS         (MAX_WAIT_TICKS / TICKS_PER_MS)
#define MAX_WAIT_S          (MAX_WAIT_TICKS / TICKS_PER_S)


/******************************* mtime_read *******************************/
// Read current 32-bit mtime. Always inline.
static inline __attribute__((always_inline)) uint32_t mtime_read(void) {
    return *(volatile const uint32_t *)MTIME_ADDR;
}


/******************************* timer_delay_ticks *******************************/
// Delay specified number of mtime ticks.
static inline __attribute__((always_inline)) void timer_delay_ticks(uint32_t ticks){
    if (ticks == 0u || ticks > MAX_WAIT_TICKS) return;
    uint32_t target = mtime_read() + ticks;
    while ((int32_t)(mtime_read() - target) < 0) ;
}



/******************************* timer_delay_us *******************************/
static inline __attribute__((always_inline)) void timer_delay_us(uint32_t us) {
    if (us > MAX_WAIT_US) return;
    timer_delay_ticks(us * TICKS_PER_US);
}


/******************************* timer_delay_ms *******************************/
static inline __attribute__((always_inline)) void timer_delay_ms(uint32_t ms) {
    if (ms > MAX_WAIT_MS) return;
    timer_delay_ticks(ms * TICKS_PER_MS);
}


/******************************* timer_delay_s *******************************/
static inline __attribute__((always_inline)) void timer_delay_s(uint32_t seconds) {
    if (seconds > MAX_WAIT_S) return;
    timer_delay_ticks(seconds * TICKS_PER_S);
}






/******************************* timer_rand *******************************/
// Initialize PRNG state. Zero is not a valid xorshift32 seed.
static inline __attribute__((always_inline)) uint32_t timer_rand_init(uint32_t seed) {
    return seed != 0u ? seed : 0x6D2B79F5u;
}

// Generate next 32-bit pseudo-random number.
static inline __attribute__((always_inline)) uint32_t timer_rand(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

// Generate a pseudo-random number in [lower, upper].
static inline __attribute__((always_inline)) uint32_t timer_rand_range(
    uint32_t *state, uint32_t lower, uint32_t upper
) {
    if (lower > upper) return lower;

    uint32_t r = timer_rand(state);
    uint32_t range = upper - lower + 1u;

    return range == 0u ? r : lower + r % range;
}



#endif