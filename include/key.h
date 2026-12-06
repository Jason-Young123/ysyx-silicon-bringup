#ifndef YSYX_SILICON_BRINGUP_KEY_H
#define YSYX_SILICON_BRINGUP_KEY_H

#include <stdint.h>

#define KEY_GPIO1_DIR  (*(volatile uint32_t *)0x10101000u)
#define KEY_GPIO1_IN   (*(volatile const uint32_t *)0x10101004u)
#define KEY_GPIO1_FUNC (*(volatile uint32_t *)0x1010101Cu)

#define KEY0_PIN       7u
#define KEY1_PIN       8u
#define KEY_GPIO_MASK  ((1u << KEY0_PIN) | (1u << KEY1_PIN))

typedef enum {
    KEY_0 = 0,
    KEY_1 = 1,
    KEY_COUNT = 2
} key_id_t;


/******************************* key_init *******************************/
// Configure both keys as GPIO inputs; preserve other pins.
static inline __attribute__((always_inline)) void key_init(void) {
    KEY_GPIO1_DIR &= ~KEY_GPIO_MASK;
    KEY_GPIO1_FUNC &= ~KEY_GPIO_MASK;
}


/******************************* key_read *******************************/
// Active-low: 1 = pressed, 0 = released or invalid ID.
static inline __attribute__((always_inline)) uint8_t key_read(uint32_t id) {
    if (id >= KEY_COUNT) return 0u;
    return (uint8_t)((~KEY_GPIO1_IN >> (KEY0_PIN + id)) & 1u);
}


/******************************* key_read_all *******************************/
// Packed logical states: bit0 = KEY0, bit1 = KEY1. One MMIO read.
static inline __attribute__((always_inline)) uint8_t key_read_all(void) {
    return (uint8_t)((~KEY_GPIO1_IN >> KEY0_PIN) & 3u);
}

#endif