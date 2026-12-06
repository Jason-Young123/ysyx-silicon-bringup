#include "seg.h"
#include "timer.h"
#include "test.h"
#include "ecos/log.h"


#define LOG_TAG "TEST_SEG"



#include "seg.h"
#include "timer.h"
#include "test.h"
#include "ecos/log.h"

#define LOG_TAG "TEST_SEG"

void test_seg(void) {
    seg_init();
    ECOS_LOGI(LOG_TAG, "SEG functional test started");

    /******************************* 1. Hex counter *******************************/
    ECOS_LOGI(LOG_TAG, "[1/6] SEG hex counter");
    for (uint32_t i = 0; i < 100u; ++i) {
        seg_display_hex(i);
        timer_delay_ms(100);
    }

    /******************************* 2. Decimal counter *******************************/
    ECOS_LOGI(LOG_TAG, "[2/6] SEG decimal counter");
    for (uint32_t i = 0; i < 100u; ++i) {
        seg_display_deci(i);
        timer_delay_ms(100);
    }

    /******************************* 3. Brightness *******************************/
    ECOS_LOGI(LOG_TAG, "[3/6] SEG brightness test");
    seg_display_hex(0x8888);

    for (uint32_t i = 0; i <= 8u; ++i) {//逐渐变亮
        seg_set_brightness(i);
        timer_delay_ms(300);
    }
    for (int32_t i = 7; i >= 0; --i) {//逐渐变暗
        seg_set_brightness((uint32_t)i);
        timer_delay_ms(300);
    }
    seg_set_brightness(5u);

    /******************************* 4. Character display *******************************/
    ECOS_LOGI(LOG_TAG, "[4/6] SEG character display");

    static const char chars[] = "0123456789ABCDEF";

    // Test each digit independently.
    seg_display_hex(0x10000u);
    for (uint32_t id = 0; id < SEG_DIGIT_COUNT; ++id) {
        for (uint32_t i = 0; i < 16u; ++i) {
            seg_write_char(id, chars[i]);
            timer_delay_ms(100);
        }
        seg_write_char(id, ' ');
    }

    // Scroll characters across four digits.
    for (uint32_t i = 0; i < 32u; ++i) {
        seg_write_char(SEG_DIGIT_0, chars[(i + 0u) & 15u]);
        seg_write_char(SEG_DIGIT_1, chars[(i + 1u) & 15u]);
        seg_write_char(SEG_DIGIT_2, chars[(i + 2u) & 15u]);
        seg_write_char(SEG_DIGIT_3, chars[(i + 3u) & 15u]);
        timer_delay_ms(200);
    }

    /******************************* 5. Raw segment display *******************************/
    ECOS_LOGI(LOG_TAG, "[5/6] SEG raw segment test");

    // Chase all 32 independent segments.
    seg_display_hex(0x10000u);
    for (uint32_t id = 0; id < SEG_DIGIT_COUNT; ++id) {
        for (uint32_t bit = 0; bit < 8u; ++bit) {
            seg_write_byte(id, (uint8_t)(1u << bit));
            timer_delay_ms(100);
        }
        seg_write_byte(id, 0x00u);
    }

    // All segments blink, including decimal points.
    for (uint32_t round = 0; round < 5u; ++round) {
        for (uint32_t id = 0; id < SEG_DIGIT_COUNT; ++id)
            seg_write_byte(id, 0xFFu);
        timer_delay_ms(300);
        seg_display_hex(0x10000u);
        timer_delay_ms(300);
    }

    // Test all 256 possible raw data values.
    seg_display_hex(0x10000u);
    for (uint32_t i = 0; i < 256u; ++i) {
        seg_write_byte(SEG_DIGIT_0, (uint8_t)i);
        timer_delay_ms(100);
    }

    /******************************* 6. Boundary conditions *******************************/
    ECOS_LOGI(LOG_TAG, "[6/6] SEG boundary test");

    // Decimal boundaries.
    seg_display_deci(0u);           // 0000
    timer_delay_ms(1000);
    seg_display_deci(32u);          // 0032
    timer_delay_ms(1000);
    seg_display_deci(9999u);        // 9999
    timer_delay_ms(1000);
    seg_display_deci(10000u);       // Blank
    timer_delay_ms(1000);
    seg_display_deci(65535u);       // Blank
    timer_delay_ms(1000);

    // Hexadecimal boundaries.
    seg_display_hex(0u);           // 0000
    timer_delay_ms(1000);
    seg_display_hex(0xABu);        // 00Ab
    timer_delay_ms(1000);
    seg_display_hex(0xFFFFu);      // FFFF
    timer_delay_ms(1000);
    seg_display_hex(0x10000u);     // Blank
    timer_delay_ms(1000);
    seg_display_hex(0xFFFFFFFFu);  // Blank
    timer_delay_ms(1000);

    // Invalid digit IDs: display must remain unchanged.
    seg_display_hex(0x1234u);
    seg_write_char(4u, 'A');
    seg_write_char(255u, 'B');
    seg_write_byte(4u, 0xFFu);
    seg_write_byte(255u, 0x00u);
    timer_delay_ms(1000);

    // Invalid characters: blank only the corresponding digit.
    seg_write_char(SEG_DIGIT_0, 'G');
    timer_delay_ms(500);
    seg_write_char(SEG_DIGIT_1, 'a');
    timer_delay_ms(500);
    seg_write_char(SEG_DIGIT_2, '-');
    timer_delay_ms(500);
    seg_write_char(SEG_DIGIT_3, ' ');
    timer_delay_ms(500);

    // Invalid brightness: brightness must remain unchanged.
    seg_display_hex(0x8888u);
    seg_set_brightness(5u);
    seg_set_brightness(9u);
    seg_set_brightness(255u);
    timer_delay_ms(1000);

    // Brightness off/on: display data must be retained.
    seg_display_hex(0xCAFEu);
    timer_delay_ms(1000);
    seg_set_brightness(0u);
    timer_delay_ms(1000);
    seg_set_brightness(5u);
    timer_delay_ms(1000);

    // Final display.
    seg_display_deci(2026u);
    ECOS_LOGI(LOG_TAG, "SEG functional test completed");
}

