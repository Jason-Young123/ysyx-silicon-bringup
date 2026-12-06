#include "test.h"
#include "timer.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_TIMER"

void test_timer(void) {
    uint32_t tick0, tick1, tick2, tick3, tick4, tick5;

    tick0 = mtime_read();
    timer_delay_ticks(1894u);
    tick1 = mtime_read();
    timer_delay_ticks(19382u);
    tick2 = mtime_read();
    timer_delay_us(777);
    tick3 = mtime_read();
    timer_delay_ms(251);
    tick4 = mtime_read();
    timer_delay_s(3);
    tick5 = mtime_read();

    uint32_t delay1 = tick1 - tick0;
    uint32_t delay2 = tick2 - tick1;
    uint32_t delay3 = tick3 - tick2;
    uint32_t delay4 = tick4 - tick3;
    uint32_t delay5 = tick5 - tick4;

    ECOS_LOGI(LOG_TAG, "delay1: %u, delay2: %u, delay3: %u, delay4: %u, delay5: %u", delay1, delay2, delay3, delay4, delay5);

}




void test_timer_rand(void) {
    uint32_t rng_state = timer_rand_init(mtime_read());

    for (uint32_t i = 0; i < 10u; ++i) {
        uint32_t r = timer_rand(&rng_state);
        ECOS_LOGI(LOG_TAG, "Random: %u", r);
    }

    for (uint32_t i = 0; i < 10u; ++i) {
        uint32_t r = timer_rand_range(&rng_state, 0u, 100u);
        ECOS_LOGI(LOG_TAG, "Random: %u", r);
    }
}