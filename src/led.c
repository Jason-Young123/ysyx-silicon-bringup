#include "led.h"
#include "timer.h"

#include <stddef.h>

#define LED_COUNT BSP_LED_COUNT

static bsp_led_state_t led_states[LED_COUNT];
static bool initialized;

static bool led_valid(bsp_led_t led)
{
    return (unsigned int)led < LED_COUNT;
}

ecos_err_t led_init(void)
{
    initialized = false;
    ECOS_RETURN_ON_ERROR(bsp_led_init());

    for (unsigned int i = 0; i < LED_COUNT; ++i)
        led_states[i] = BSP_LED_OFF;

    initialized = true;
    return ECOS_OK;
}

ecos_err_t led_set(bsp_led_t led, bsp_led_state_t state)
{
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led) || (state != BSP_LED_ON && state != BSP_LED_OFF))
        return ECOS_ERR_INVALID_ARGUMENT;

    ECOS_RETURN_ON_ERROR(bsp_led_set_state(led, state));
    led_states[led] = state;
    return ECOS_OK;
}

ecos_err_t led_on(bsp_led_t led)
{
    return led_set(led, BSP_LED_ON);
}

ecos_err_t led_off(bsp_led_t led)
{
    return led_set(led, BSP_LED_OFF);
}

ecos_err_t led_toggle(bsp_led_t led)
{
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led))
        return ECOS_ERR_INVALID_ARGUMENT;

    return led_set(led, led_states[led] == BSP_LED_ON ? BSP_LED_OFF : BSP_LED_ON);
}

ecos_err_t led_get_state(bsp_led_t led, bsp_led_state_t *state)
{
    if (!initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!led_valid(led) || state == NULL)
        return ECOS_ERR_INVALID_ARGUMENT;

    *state = led_states[led];
    return ECOS_OK;
}

ecos_err_t led_all_on(void)
{
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_on((bsp_led_t)i));
    return ECOS_OK;
}

ecos_err_t led_all_off(void)
{
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_off((bsp_led_t)i));
    return ECOS_OK;
}

ecos_err_t led_all_toggle(void)
{
    for (unsigned int i = 0; i < LED_COUNT; ++i)
        ECOS_RETURN_ON_ERROR(led_toggle((bsp_led_t)i));
    return ECOS_OK;
}

ecos_err_t led_set_mask(uint32_t mask)
{
    for (unsigned int i = 0; i < LED_COUNT; ++i) {
        bsp_led_state_t state = (mask & (1u << i)) ? BSP_LED_ON : BSP_LED_OFF;
        ECOS_RETURN_ON_ERROR(led_set((bsp_led_t)i, state));
    }
    return ECOS_OK;
}

ecos_err_t led_delay_ms(uint32_t ms)
{
    timer_delay_ms(ms);
    return ECOS_OK;
}

ecos_err_t led_blink(bsp_led_t led, uint32_t on_ms, uint32_t off_ms, uint32_t times)
{
    for (uint32_t i = 0; i < times; ++i) {
        ECOS_RETURN_ON_ERROR(led_on(led));
        timer_delay_ms(on_ms);
        ECOS_RETURN_ON_ERROR(led_off(led));
        timer_delay_ms(off_ms);
    }
    return ECOS_OK;
}

ecos_err_t led_all_blink(uint32_t on_ms, uint32_t off_ms, uint32_t times)
{
    for (uint32_t i = 0; i < times; ++i) {
        ECOS_RETURN_ON_ERROR(led_all_on());
        timer_delay_ms(on_ms);
        ECOS_RETURN_ON_ERROR(led_all_off());
        timer_delay_ms(off_ms);
    }
    return ECOS_OK;
}

ecos_err_t led_chase(uint32_t interval_ms, uint32_t rounds, bool reverse)
{
    for (uint32_t r = 0; r < rounds; ++r) {
        for (unsigned int i = 0; i < LED_COUNT; ++i) {
            unsigned int index = reverse ? LED_COUNT - 1u - i : i;
            ECOS_RETURN_ON_ERROR(led_set_mask(1u << index));
            timer_delay_ms(interval_ms);
        }
    }
    return led_all_off();
}
