#include "seg.h"
#include <stdbool.h>
#include "ecos/device/tm1650.h"
#include "ecos/driver/gpio.h"

static ecos_tm1650_t s_display;

static const ecos_tm1650_config_t s_config = {
    .dat_port = ECOS_GPIO_PORT_1,
    .dat_pin = 9u,
    .clk_port = ECOS_GPIO_PORT_1,
    .clk_pin = 10u,
};

static bool seg_valid_id(seg_id_t id) {
    return id >= SEG_DIGIT_1 && id < SEG_DIGIT_COUNT;
}

// Initialize display.
ecos_err_t seg_init(void) {
    return ecos_tm1650_init(&s_display, &s_config);
}

// Deinitialize display.
ecos_err_t seg_deinit(void) {
    return ecos_tm1650_deinit(&s_display);
}

// Clear all digits.
ecos_err_t seg_clear(void) {
    return ecos_tm1650_clear(&s_display);
}

// Set brightness: 0 = OFF, 1~8 = brightness level.
ecos_err_t seg_set_brightness(uint8_t level) {
    if (level > ECOS_TM1650_BRIGHTNESS_MAX) return ECOS_ERR_INVALID_ARGUMENT;
    return ecos_tm1650_set_brightness(&s_display, level);
}

// Display hexadecimal character: '0'~'9', 'A'~'F'.
ecos_err_t seg_set_display(seg_id_t id, char ch) {
    uint8_t value;

    if (!seg_valid_id(id)) return ECOS_ERR_INVALID_ARGUMENT;

    if (ch >= '0' && ch <= '9') value = (uint8_t)(ch - '0');
    else if (ch >= 'A' && ch <= 'F') value = (uint8_t)(ch - 'A' + 10);
    else return ECOS_ERR_INVALID_ARGUMENT;

    return ecos_tm1650_show_digit(&s_display, (uint8_t)id, value, false);
}

// Directly write the raw 8-bit segment pattern.
ecos_err_t seg_set_raw(seg_id_t id, uint8_t segments) {
    if (!seg_valid_id(id)) return ECOS_ERR_INVALID_ARGUMENT;
    return ecos_tm1650_set_segments(&s_display, (uint8_t)id, segments);
}