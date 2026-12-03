#ifndef YSYX_SEG_H
#define YSYX_SEG_H

#include <stdint.h>
#include "ecos/error.h"

// Display positions: 0 = DIG1, 3 = DIG4.
typedef enum {
    SEG_DIGIT_1 = 0,
    SEG_DIGIT_2,
    SEG_DIGIT_3,
    SEG_DIGIT_4,
    SEG_DIGIT_COUNT
} seg_id_t;

// Raw segment masks.
enum {
    SEG_A  = 1u << 0,
    SEG_B  = 1u << 1,
    SEG_C  = 1u << 2,
    SEG_D  = 1u << 3,
    SEG_E  = 1u << 4,
    SEG_F  = 1u << 5,
    SEG_G  = 1u << 6,
    SEG_DP = 1u << 7
};

// Initialize and release the display.
ecos_err_t seg_init(void);
ecos_err_t seg_deinit(void);

// Display control.
ecos_err_t seg_clear(void);
ecos_err_t seg_set_brightness(uint8_t level);

// Character display: '0'~'9', 'A'~'F'.
ecos_err_t seg_set_display(seg_id_t seg_id, char value);

// Raw segment control: all uint8_t values are valid.
ecos_err_t seg_set_raw(seg_id_t seg_id, uint8_t segments);

#endif
