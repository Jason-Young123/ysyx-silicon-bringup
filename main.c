#include "led.h"
#include "seg.h"
#include "timer.h"
#include "ecos/bsp/console.h"
#include "ecos/log.h"
#include "test.h"
#include "app.h"

//#define CHECK(expr) ECOS_PANIC_ON_ERROR("", expr, #expr)

#define LOG_TAG "MYTEST"


/*static void test_seg(void)
{
    seg_init();
    seg_set_brightness(0u);
    seg_set_display(SEG_DIGIT_1, '2');
    seg_set_display(SEG_DIGIT_2, '0');
    seg_set_display(SEG_DIGIT_3, '2');
    seg_set_display(SEG_DIGIT_4, '6');
    seg_set_brightness(5u);
    (void)ECOS_LOGI(LOG_TAG, "Seven-segment test: 2026");
}*/


/*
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
}*/


int main(void) {
    bsp_console_init();

    //test_api_read();
    //test_direct_read();
    //test_volatile_store();
    //test_loop();
    //test_function_call();
    
    //test_timer();
    //test_timer_rand();

    //test_led();
    //test_seg();

    //test_key_with_seg();

    //test_buzzer_notes();

    //test_lcd_fill_screen();

    //snake();
    //tetris();

    app_menu();
    //ant();

    //ECOS_LOGI("ok", "All tests completed");

    for (;;) __asm__ volatile("nop");
}

