#include "led.h"
#include "ecos/driver/timer.h"

#define LED_COUNT BSP_LED_COUNT

// Software shadow states
static bsp_led_state_t led_states[LED_COUNT]; //状态寄存器
static bool initialized = false;

static bool led_valid(bsp_led_t led) {
    return (unsigned int)led < LED_COUNT;
}

/************************ Initialization ************************/

ecos_err_t led_init(void) {
    initialized = false;
    ECOS_RETURN_ON_ERROR(bsp_led_init());

    for (unsigned int i = 0; i < LED_COUNT; ++i)
        led_states[i] = BSP_LED_OFF;

    initialized = true;
    return ECOS_OK;
}

/************************ Single LED control ************************/

ecos_err_t led_set(bsp_led_t led, bsp_led_state_t state) {
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led))
        return ECOS_ERR_INVALID_ARGUMENT;
    if (state != BSP_LED_ON && state != BSP_LED_OFF)
        return ECOS_ERR_INVALID_ARGUMENT;

    ECOS_RETURN_ON_ERROR(bsp_led_set_state(led, state));
    led_states[led] = state;

    return ECOS_OK;
}

ecos_err_t led_on(bsp_led_t led) {
    return led_set(led, BSP_LED_ON);
}

ecos_err_t led_off(bsp_led_t led) {
    return led_set(led, BSP_LED_OFF);
}

ecos_err_t led_toggle(bsp_led_t led) {
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led))
        return ECOS_ERR_INVALID_ARGUMENT;

    return led_set(led, led_states[led] == BSP_LED_ON ? BSP_LED_OFF : BSP_LED_ON);
}

ecos_err_t led_get_state(bsp_led_t led, bsp_led_state_t *state) {
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led) || !state)
        return ECOS_ERR_INVALID_ARGUMENT;

    *state = led_states[led];
    return ECOS_OK;
}

/************************ Multiple LED control ************************/

ecos_err_t led_all_on(void) {
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_on((bsp_led_t)i));

    return ECOS_OK;
}

ecos_err_t led_all_off(void) {
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_off((bsp_led_t)i));

    return ECOS_OK;
}

ecos_err_t led_all_toggle(void) {
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_toggle((bsp_led_t)i));

    return ECOS_OK;
}

ecos_err_t led_set_mask(uint32_t mask) {
    for (unsigned int i = 0; i < LED_COUNT; ++i) {
        bsp_led_state_t state = (mask & (1u << i)) ? BSP_LED_ON : BSP_LED_OFF;
        ECOS_RETURN_ON_ERROR(led_set((bsp_led_t)i, state));
    }

    return ECOS_OK;
}

/************************ Timing and effects ************************/

ecos_err_t led_delay_ms(uint32_t ms) {
    if (ms == 0)
        return ECOS_OK;

    return ecos_timer_delay_ms(ECOS_TIMER_DEFAULT, ms);
}

ecos_err_t led_blink(bsp_led_t led, uint32_t on_ms, uint32_t off_ms, uint32_t times) {
    for (uint32_t i = 0; i < times; ++i) {
        ECOS_RETURN_ON_ERROR(led_on(led));
        ECOS_RETURN_ON_ERROR(led_delay_ms(on_ms));
        ECOS_RETURN_ON_ERROR(led_off(led));
        ECOS_RETURN_ON_ERROR(led_delay_ms(off_ms));
    }

    return ECOS_OK;
}

ecos_err_t led_all_blink(uint32_t on_ms, uint32_t off_ms, uint32_t times) {
    for (uint32_t i = 0; i < times; ++i) {
        ECOS_RETURN_ON_ERROR(led_all_on());
        ECOS_RETURN_ON_ERROR(led_delay_ms(on_ms));
        ECOS_RETURN_ON_ERROR(led_all_off());
        ECOS_RETURN_ON_ERROR(led_delay_ms(off_ms));
    }

    return ECOS_OK;
}

ecos_err_t led_chase(uint32_t interval_ms, uint32_t rounds, bool reverse) {
    for (uint32_t r = 0; r < rounds; ++r) {
        for (unsigned int i = 0; i < LED_COUNT; ++i) {
            unsigned int index = reverse ? LED_COUNT - 1 - i : i;
            ECOS_RETURN_ON_ERROR(led_set_mask(1u << index));
            ECOS_RETURN_ON_ERROR(led_delay_ms(interval_ms));
        }
    }

    return led_all_off();
}

