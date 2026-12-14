#ifndef YSYX_SILICON_BRINGUP_TEST_H
#define YSYX_SILICON_BRINGUP_TEST_H

#include <stdint.h>

// test_id.c
void test_id(void);
// test_inst_alu.c
void test_inst_alu_icache_miss(void);
void test_inst_alu_icache_hit(uint32_t loops);

// test_timer.c
void test_timer(void);
void test_timer_rand(void);

// test_led.c
void test_led(void);

// test_seg.c
void test_seg(void);

// test_key.c
void test_key_with_led(void);
void test_key_with_seg(void);

// test_buzzer.c
void test_buzzer_notes(void);

// test_lcd.c
void test_lcd_fill_screen(void);


// test_http.c
void test_http(void);


// test_ntp.c
void test_ntp(void);



#endif