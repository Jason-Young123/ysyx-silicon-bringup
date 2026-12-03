
#ifndef MYPROJECT_LED_H
#define MYPROJECT_LED_H

#include <stdint.h>
#include <stdbool.h>
#include "ecos/bsp/led.h"
#include "ecos/error.h"

// Initialization
ecos_err_t led_init(void);

// Single LED control
ecos_err_t led_set(bsp_led_t led, bsp_led_state_t state);
ecos_err_t led_on(bsp_led_t led);
ecos_err_t led_off(bsp_led_t led);
ecos_err_t led_toggle(bsp_led_t led);
ecos_err_t led_get_state(bsp_led_t led, bsp_led_state_t *state);

// Multiple LED control
ecos_err_t led_all_on(void);
ecos_err_t led_all_off(void);
ecos_err_t led_all_toggle(void);
ecos_err_t led_set_mask(uint32_t mask);

// Timing and effects
ecos_err_t led_delay_ms(uint32_t ms);
ecos_err_t led_blink(bsp_led_t led, uint32_t on_ms, uint32_t off_ms, uint32_t times);
ecos_err_t led_all_blink(uint32_t on_ms, uint32_t off_ms, uint32_t times);
ecos_err_t led_chase(uint32_t interval_ms, uint32_t rounds, bool reverse);

#endif

