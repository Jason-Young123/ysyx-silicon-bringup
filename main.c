#include "led.h"
#include "ecos/bsp/console.h"
#include "ecos/log.h"

#define LOG_TAG "MYTEST"
#define CHECK(expr) ECOS_PANIC_ON_ERROR(LOG_TAG, expr, #expr)


int main(){
    CHECK(bsp_console_init());
    CHECK(led_init());

    (void)ECOS_LOGI(LOG_TAG, "LED functional test started");

    for (;;) {
        // 1. Single LED blink
        (void)ECOS_LOGI(LOG_TAG, "[1/6] Single LED blink");
        CHECK(led_blink(BSP_LED_0, 200, 200, 3));
        CHECK(led_blink(BSP_LED_1, 200, 200, 3));
        CHECK(led_delay_ms(500));

        // 2. All LEDs blink
        (void)ECOS_LOGI(LOG_TAG, "[2/6] All LEDs blink");
        CHECK(led_all_blink(300, 300, 3));
        CHECK(led_delay_ms(500));

        // 3. Forward chase
        (void)ECOS_LOGI(LOG_TAG, "[3/6] Forward chase");
        CHECK(led_chase(150, 10, false));
        CHECK(led_delay_ms(500));

        // 4. Reverse chase
        (void)ECOS_LOGI(LOG_TAG, "[4/6] Reverse chase");
        CHECK(led_chase(150, 10, true));
        CHECK(led_delay_ms(500));

        // 5. LED toggle
        (void)ECOS_LOGI(LOG_TAG, "[5/6] LED toggle");
        CHECK(led_all_off());
        CHECK(led_on(BSP_LED_0));
        for (int i = 0; i < 10; ++i) {
            CHECK(led_all_toggle());
            CHECK(led_delay_ms(200));
        }
        CHECK(led_all_off());
        CHECK(led_delay_ms(500));

        // 6. Binary counter
        (void)ECOS_LOGI(LOG_TAG, "[6/6] Binary counter");
        for (uint32_t i = 0; i < 16; ++i) {
            CHECK(led_set_mask(i & 0x03u));
            CHECK(led_delay_ms(300));
        }

        CHECK(led_all_off());
        (void)ECOS_LOGI(LOG_TAG, "LED test completed");
        CHECK(led_delay_ms(2000));
    }
    
    return 0;
}