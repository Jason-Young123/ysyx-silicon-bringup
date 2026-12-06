
#ifndef YSYX_SILICON_BRINGUP_LED_H
#define YSYX_SILICON_BRINGUP_LED_H

#include <stdint.h>
#include "ecos/bsp/led.h"
#include "ecos/error.h"


#define LED_GPIO1_OUT_ADDR  0x10101008u
#define LED0_PIN            5u
#define LED1_PIN            6u
#define LED0_MASK           (1u << LED0_PIN)
#define LED1_MASK           (1u << LED1_PIN)
#define LED_GPIO_MASK       (LED0_MASK | LED1_MASK)



static inline __attribute__((always_inline)) ecos_err_t led_init(void) {
    ECOS_RETURN_ON_ERROR(bsp_led_init());
    return ECOS_OK;
}



/******************************* led_read *******************************/
// Return packed logical states: bit0 = LED0, bit1 = LED1.
// 1 = ON, 0 = OFF. Both LEDs are active-low.
static inline __attribute__((always_inline)) uint8_t led_read(void) {
    uint32_t value;
    __asm__ volatile(
        "lui  %[v], 0x10101\n\t"
        "lw   %[v], 8(%[v])\n\t"
        "srli %[v], %[v], 5\n\t"
        "xori %[v], %[v], 3\n\t"
        "andi %[v], %[v], 3\n\t"
        : [v] "=&r"(value)
        :
        : "memory"
    );
    return (uint8_t)value;
}


/******************************* led_write *******************************/
// Write packed logical states: bit0 = LED0, bit1 = LED1.
// Preserve all other GPIO1 output bits.
static inline __attribute__((always_inline)) void led_write(uint8_t states) {
    uint32_t set_bits = ((uint32_t)((states & 3u) ^ 3u)) << 5;

    __asm__ volatile(
        "lui  t0, 0x10101\n\t"
        "lw   t1, 8(t0)\n\t"
        "andi t1, t1, -97\n\t"
        "or   t1, t1, %[set]\n\t"
        "sw   t1, 8(t0)\n\t"
        :
        : [set] "r"(set_bits)
        : "t0", "t1", "memory"
    );
}


/******************************* led_set *******************************/
// Set LED id (0 or 1) to state (0 = OFF, 1 = ON).
static inline __attribute__((always_inline)) void led_set(uint8_t id, uint8_t state) {
    if (id > 1u || state > 1u) return;

    uint32_t bit = 0x20u << id;
    uint32_t keep = ~bit;
    uint32_t set_bits = bit & (0u - (uint32_t)(state ^ 1u));

    __asm__ volatile(
        "lui t0, 0x10101\n\t"
        "lw  t1, 8(t0)\n\t"
        "and t1, t1, %[keep]\n\t"
        "or  t1, t1, %[set]\n\t"
        "sw  t1, 8(t0)\n\t"
        :
        : [keep] "r"(keep), [set] "r"(set_bits)
        : "t0", "t1", "memory"
    );
}


/******************************* led_set_both *******************************/
// Set both LEDs simultaneously.
static inline __attribute__((always_inline)) void led_set_both(
    uint8_t state1, uint8_t state2
) {
    if (state1 > 1u || state2 > 1u) return;
    led_write(state1 | (state2 << 1));
}

#endif

