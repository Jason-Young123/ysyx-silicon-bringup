#ifndef YSYX_SILICON_BRINGUP_SEG_H
#define YSYX_SILICON_BRINGUP_SEG_H

#include <stdint.h>

typedef enum {
    SEG_DIGIT_0 = 0,
    SEG_DIGIT_1 = 1,
    SEG_DIGIT_2 = 2,
    SEG_DIGIT_3 = 3,
    SEG_DIGIT_COUNT = 4
} seg_id_t;

void seg_init(void);
void seg_set_brightness(uint32_t brightness);
void seg_write_char(uint32_t id, char ch);
void seg_write_byte(uint32_t id, uint8_t raw);
void seg_display_deci(uint16_t value);
void seg_display_hex(uint32_t value);

#endif
