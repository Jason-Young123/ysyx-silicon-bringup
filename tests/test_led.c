#include "test.h"
#include "timer.h"
#include "led.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_LED"

void test_led(void) {
    led_init();
    ECOS_LOGI(LOG_TAG, "LED functional test started");

    ECOS_LOGI(LOG_TAG, "[1/6] LED0 blink");
    for (uint32_t i = 0; i < 10; ++i) {
        led_set(0u, 0u);//led0灭
        timer_delay_ms(200u);
        led_set(0u, 1u);//led1亮
        timer_delay_ms(200u);
    }

    ECOS_LOGI(LOG_TAG, "[2/6] LED1 blink");
    for (uint32_t i = 0; i < 10; ++i) {
        led_write(0b00000000);//led1灭
        timer_delay_ms(200u);
        led_write(0b00000010);//led1亮
        timer_delay_ms(200u);
    }

    ECOS_LOGI(LOG_TAG, "[3/6] Both LEDs blink");
    for (uint32_t i = 0; i < 10; ++i) {
        led_write(0b00000000);
        timer_delay_ms(300u);
        led_write(0b00000011);
        timer_delay_ms(300u);
    }

    ECOS_LOGI(LOG_TAG, "[4/6] Both LEDs blink in turn");
    for (uint32_t i = 0; i < 10; ++i) {
        led_write(0b00000001);
        timer_delay_ms(300u);
        led_write(0b00000010);
        timer_delay_ms(300u);
    }

    ECOS_LOGI(LOG_TAG, "[5/6] LED counter");
    for (uint32_t i = 0; i < 16u; ++i) {
        led_write(i & 0x03u);
        timer_delay_ms(300u);
    }
}
