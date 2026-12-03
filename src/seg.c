#include "seg.h"
#include "timer.h"

#include <stdbool.h>
#include "ecos/driver/gpio.h"

#define SEG_DAT_PORT            ECOS_GPIO_PORT_1
#define SEG_DAT_PIN             9u
#define SEG_CLK_PORT            ECOS_GPIO_PORT_1
#define SEG_CLK_PIN             10u
#define SEG_HALF_PERIOD_US      3u
#define SEG_BRIGHTNESS_MAX      8u
#define SEG_DEFAULT_BRIGHTNESS  5u
#define SEG_CMD_SYSTEM          0x48u
#define SEG_DIGIT_ADDR_BASE     0x68u
#define SEG_MODE_8               0x01u

#define SEG_TRY(expr) do { ecos_err_t result = (expr); if (result != ECOS_OK) return result; } while (0)

static bool s_initialized;
static const ecos_gpio_config_t s_gpio_output = {
    ECOS_GPIO_DIRECTION_OUTPUT, ECOS_GPIO_FUNCTION_GPIO
};
static const uint8_t s_font[16] = {
    0x3Fu, 0x06u, 0x5Bu, 0x4Fu,
    0x66u, 0x6Du, 0x7Du, 0x07u,
    0x7Fu, 0x6Fu, 0x77u, 0x7Cu,
    0x39u, 0x5Eu, 0x79u, 0x71u
};

static ecos_err_t seg_line_low(ecos_gpio_port_t port, uint8_t pin)
{
    return ecos_gpio_set_direction(port, pin, ECOS_GPIO_DIRECTION_OUTPUT);
}

static ecos_err_t seg_line_high(ecos_gpio_port_t port, uint8_t pin)
{
    return ecos_gpio_set_direction(port, pin, ECOS_GPIO_DIRECTION_INPUT);
}

static void seg_delay(void)
{
    timer_delay_us(SEG_HALF_PERIOD_US);
}

static ecos_err_t seg_start(void)
{
    seg_delay();
    SEG_TRY(seg_line_low(SEG_DAT_PORT, SEG_DAT_PIN));
    seg_delay();
    SEG_TRY(seg_line_low(SEG_CLK_PORT, SEG_CLK_PIN));
    seg_delay();
    return ECOS_OK;
}

static ecos_err_t seg_stop(void)
{
    SEG_TRY(seg_line_low(SEG_DAT_PORT, SEG_DAT_PIN));
    seg_delay();
    SEG_TRY(seg_line_high(SEG_CLK_PORT, SEG_CLK_PIN));
    seg_delay();
    SEG_TRY(seg_line_high(SEG_DAT_PORT, SEG_DAT_PIN));
    seg_delay();
    return ECOS_OK;
}

static ecos_err_t seg_write_byte(uint8_t byte)
{
    int ack_level;

    for (uint8_t bit = 0u; bit < 8u; ++bit) {
        SEG_TRY(seg_line_low(SEG_CLK_PORT, SEG_CLK_PIN));
        if (byte & 0x80u)
            SEG_TRY(seg_line_high(SEG_DAT_PORT, SEG_DAT_PIN));
        else
            SEG_TRY(seg_line_low(SEG_DAT_PORT, SEG_DAT_PIN));
        seg_delay();
        SEG_TRY(seg_line_high(SEG_CLK_PORT, SEG_CLK_PIN));
        seg_delay();
        byte <<= 1u;
    }

    SEG_TRY(seg_line_low(SEG_CLK_PORT, SEG_CLK_PIN));
    SEG_TRY(seg_line_high(SEG_DAT_PORT, SEG_DAT_PIN));
    seg_delay();
    SEG_TRY(seg_line_high(SEG_CLK_PORT, SEG_CLK_PIN));
    seg_delay();
    ack_level = ecos_gpio_get_level(SEG_DAT_PORT, SEG_DAT_PIN);
    if (ack_level < 0)
        return (ecos_err_t)ack_level;
    SEG_TRY(seg_line_low(SEG_CLK_PORT, SEG_CLK_PIN));
    return ack_level == (int)ECOS_GPIO_LEVEL_LOW ? ECOS_OK : ECOS_ERR_IO;
}

static ecos_err_t seg_write_command(uint8_t address, uint8_t data)
{
    SEG_TRY(seg_start());
    SEG_TRY(seg_write_byte(address));
    SEG_TRY(seg_write_byte(data));
    return seg_stop();
}

static bool seg_valid_id(seg_id_t id)
{
    return id >= SEG_DIGIT_1 && id < SEG_DIGIT_COUNT;
}

static ecos_err_t seg_check_ready(seg_id_t id)
{
    if (!s_initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (!seg_valid_id(id))
        return ECOS_ERR_INVALID_ARGUMENT;
    return ECOS_OK;
}

ecos_err_t seg_init(void)
{
    s_initialized = false;
    SEG_TRY(ecos_gpio_configure(SEG_CLK_PORT, SEG_CLK_PIN, &s_gpio_output));
    SEG_TRY(ecos_gpio_configure(SEG_DAT_PORT, SEG_DAT_PIN, &s_gpio_output));
    SEG_TRY(ecos_gpio_set_level(SEG_CLK_PORT, SEG_CLK_PIN, ECOS_GPIO_LEVEL_LOW));
    SEG_TRY(ecos_gpio_set_level(SEG_DAT_PORT, SEG_DAT_PIN, ECOS_GPIO_LEVEL_LOW));
    SEG_TRY(seg_line_high(SEG_CLK_PORT, SEG_CLK_PIN));
    SEG_TRY(seg_line_high(SEG_DAT_PORT, SEG_DAT_PIN));

    s_initialized = true;
    SEG_TRY(seg_clear());
    return seg_set_brightness(SEG_DEFAULT_BRIGHTNESS);
}

ecos_err_t seg_deinit(void)
{
    SEG_TRY(seg_set_brightness(0u));
    s_initialized = false;
    return ECOS_OK;
}

ecos_err_t seg_clear(void)
{
    if (!s_initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    for (uint8_t i = 0u; i < SEG_DIGIT_COUNT; ++i)
        SEG_TRY(seg_set_raw((seg_id_t)i, 0u));
    return ECOS_OK;
}

ecos_err_t seg_set_brightness(uint8_t level)
{
    uint8_t data;

    if (!s_initialized)
        return ECOS_ERR_NOT_INITIALIZED;
    if (level > SEG_BRIGHTNESS_MAX)
        return ECOS_ERR_INVALID_ARGUMENT;

    data = level == 0u ? 0u : (uint8_t)(((level - 1u) << 4u) | SEG_MODE_8);
    return seg_write_command(SEG_CMD_SYSTEM, data);
}

ecos_err_t seg_set_display(seg_id_t seg_id, char value)
{
    uint8_t digit;

    if (!seg_valid_id(seg_id))
        return ECOS_ERR_INVALID_ARGUMENT;
    if (value >= '0' && value <= '9')
        digit = (uint8_t)(value - '0');
    else if (value >= 'A' && value <= 'F')
        digit = (uint8_t)(value - 'A' + 10);
    else
        return ECOS_ERR_INVALID_ARGUMENT;

    return seg_set_raw(seg_id, s_font[digit]);
}

ecos_err_t seg_set_raw(seg_id_t seg_id, uint8_t segments)
{
    SEG_TRY(seg_check_ready(seg_id));
    return seg_write_command((uint8_t)(SEG_DIGIT_ADDR_BASE + (uint8_t)seg_id * 2u), segments);
}
