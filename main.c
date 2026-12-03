#include "led.h"
#include "seg.h"
#include "timer.h"
#include "ecos/bsp/console.h"
#include "ecos/log.h"

#include "test.h"

#define LOG_TAG "MYTEST"
#define CHECK(expr) ECOS_PANIC_ON_ERROR(LOG_TAG, expr, #expr)

static void test_led(void)
{
    CHECK(led_init());
    (void)ECOS_LOGI(LOG_TAG, "LED functional test started");

    for (;;) {
        (void)ECOS_LOGI(LOG_TAG, "[1/6] Single LED blink");
        CHECK(led_blink(BSP_LED_0, 200u, 200u, 3u));
        CHECK(led_blink(BSP_LED_1, 200u, 200u, 3u));
        CHECK(led_delay_ms(500u));

        (void)ECOS_LOGI(LOG_TAG, "[2/6] All LEDs blink");
        CHECK(led_all_blink(300u, 300u, 3u));
        CHECK(led_delay_ms(500u));

        (void)ECOS_LOGI(LOG_TAG, "[3/6] Forward chase");
        CHECK(led_chase(150u, 10u, false));
        CHECK(led_delay_ms(500u));

        (void)ECOS_LOGI(LOG_TAG, "[4/6] Reverse chase");
        CHECK(led_chase(150u, 10u, true));
        CHECK(led_delay_ms(500u));

        (void)ECOS_LOGI(LOG_TAG, "[5/6] LED toggle");
        CHECK(led_all_off());
        CHECK(led_on(BSP_LED_0));
        for (uint32_t i = 0u; i < 10u; ++i) {
            CHECK(led_all_toggle());
            CHECK(led_delay_ms(200u));
        }
        CHECK(led_all_off());
        CHECK(led_delay_ms(500u));

        (void)ECOS_LOGI(LOG_TAG, "[6/6] Binary counter");
        for (uint32_t i = 0u; i < 16u; ++i) {
            CHECK(led_set_mask(i & 0x03u));
            CHECK(led_delay_ms(300u));
        }

        CHECK(led_all_off());
        (void)ECOS_LOGI(LOG_TAG, "LED test completed");
        CHECK(led_delay_ms(2000u));
    }
}

static void test_seg(void)
{
    CHECK(seg_init());
    CHECK(seg_set_brightness(0u));
    CHECK(seg_set_display(SEG_DIGIT_1, '2'));
    CHECK(seg_set_display(SEG_DIGIT_2, '0'));
    CHECK(seg_set_display(SEG_DIGIT_3, '2'));
    CHECK(seg_set_display(SEG_DIGIT_4, '6'));
    CHECK(seg_set_brightness(5u));
    (void)ECOS_LOGI(LOG_TAG, "Seven-segment test: 2026");
}


static void test_seg_timing(void)
{
    uint32_t t[5];

    CHECK(seg_init());

    t[0] = timer_get_ticks();
    CHECK(seg_set_display(SEG_DIGIT_1, '2'));
    t[1] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_2, '0'));
    t[2] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_3, '2'));
    t[3] = timer_get_ticks();

    CHECK(seg_set_display(SEG_DIGIT_4, '6'));
    t[4] = timer_get_ticks();

    for (uint32_t i = 0; i < 4u; ++i) {
        uint32_t dt = t[i + 1u] - t[i];
        (void)ECOS_LOGI(LOG_TAG, "DIG%u: %u ticks, %u us",
            (unsigned)(i + 1u), (unsigned)dt, (unsigned)(dt / 25u));
    }
}





#define MTIME_ADDR ((uintptr_t)0x02000000u)
#define READ_N     1000u
#define STORE_N    10000u
#define LOOP_N     100000u

static volatile uint32_t s_sink;

static inline __attribute__((always_inline)) uint32_t mtime_read_direct(void)
{
    return *(volatile const uint32_t *)MTIME_ADDR;
}

static void report(const char *name, uint32_t dt, uint32_t n)
{
    (void)ECOS_LOGI(LOG_TAG, "%s: %u ticks, %u us, N=%u",
        name, (unsigned)dt, (unsigned)(dt / 25u), (unsigned)n);
}

static void test_api_read(void)
{
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < READ_N; ++i)
        sum += timer_get_ticks();

    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("API READ", dt, READ_N);
}

static void test_direct_read(void)
{
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < READ_N; ++i)
        sum += mtime_read_direct();

    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("DIRECT READ", dt, READ_N);
}

static void test_volatile_store(void)
{
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < STORE_N; ++i)
        s_sink = i;

    uint32_t dt = timer_get_ticks() - t0;
    report("VOLATILE STORE", dt, STORE_N);
}

static void test_loop(void)
{
    uint32_t t0 = timer_get_ticks();

    for (uint32_t i = 0u; i < LOOP_N; ++i)
        __asm__ volatile("" ::: "memory");

    uint32_t dt = timer_get_ticks() - t0;
    report("EMPTY LOOP", dt, LOOP_N);
}


static __attribute__((noinline)) uint32_t test_empty_call(void)
{
    __asm__ volatile("" ::: "memory");
    return 1u;
}



static void test_function_call(void) {
    uint32_t sum = 0u;
    uint32_t t0 = timer_get_ticks();
    for (uint32_t i = 0u; i < 1000u; ++i)
        sum += test_empty_call();
    uint32_t dt = timer_get_ticks() - t0;
    s_sink = sum;
    report("EMPTY FUNCTION CALL", dt, 1000u);
}


/*int main(void) {
    CHECK(bsp_console_init());

    test_api_read();
    test_direct_read();
    test_volatile_store();
    test_loop();
    test_function_call();
    

    (void)ECOS_LOGI(LOG_TAG, "All tests completed");

    for (;;) __asm__ volatile("nop");
}*/


int main() {
    CHECK(bsp_console_init());
    test_id();
    return 0;
}