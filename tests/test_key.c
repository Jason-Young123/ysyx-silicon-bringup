#include "key.h"
#include "led.h"
#include "seg.h"
#include "timer.h"
#include "test.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_KEY"

void test_key_with_led(void) {
    key_init();
    led_init();
    ECOS_LOGI(LOG_TAG, "KEY functional (with LED) test started");

    uint8_t last = 0xFFu;

    while(1) {
        uint8_t states = key_read_all();

        if (states != last) {
            led_write(states);
            last = states;
        }

        timer_delay_ms(10u);
    }
}



// 功能: 每次按下一按钮便生成一个随机数并由数码管显示
void test_key_with_seg(void){
    key_init();
    seg_init();
    uint32_t rg = timer_rand_init(0x1234);

    ECOS_LOGI(LOG_TAG, "KEY functional test (with SEG) started");

    uint8_t last = 0;
    while(1){
        uint8_t state = key_read(KEY_0);
        if(state == 1 && last == 0) {//1 = pressed
            uint32_t rand = timer_rand_range(&rg, 0, 9999);
            seg_display_deci(rand);
        }
        last = state;
        timer_delay_ms(10);
    }
}