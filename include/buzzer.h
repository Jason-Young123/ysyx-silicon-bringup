#ifndef YSYX_SILICON_BRINGUP_BUZZER_H
#define YSYX_SILICON_BRINGUP_BUZZER_H

#include <stdint.h>

#define BUZZER_GPIO_DIR  (*(volatile uint32_t *)0x10101000u)
#define BUZZER_GPIO_OUT  (*(volatile uint32_t *)0x10101008u)
#define BUZZER_GPIO_FUNC (*(volatile uint32_t *)0x1010101Cu)
#define BUZZER_GPIO_MUX  (*(volatile uint32_t *)0x10101020u)
#define BUZZER_PIN_MASK  (1u << 14)

#define BUZZER_PWM_CTRL  (*(volatile uint32_t *)0x10106000u)
#define BUZZER_PWM_PSCR  (*(volatile uint32_t *)0x10106004u)
#define BUZZER_PWM_CMP   (*(volatile uint32_t *)0x1010600Cu)
#define BUZZER_PWM_CR0   (*(volatile uint32_t *)0x10106010u)

#ifndef BUZZER_PWM_CLOCK_HZ
#define BUZZER_PWM_CLOCK_HZ 25000000u // 25MHz
#endif

#define BUZZER_MAX_PERIOD 4096u
#define BUZZER_MAX_HZ     (BUZZER_PWM_CLOCK_HZ >> 1) // 12.5MHz
#define BUZZER_PWM_STOP   0u
#define BUZZER_PWM_START  3u


/******************************* buzzer_init *******************************/
// Arm PWM0_CH0 (GPIO1[14], ALT0); stay silent until set_hz().
static inline __attribute__((always_inline)) void buzzer_init(void) {
    BUZZER_PWM_CTRL = BUZZER_PWM_STOP;
    BUZZER_PWM_CR0 = 0u;
    BUZZER_GPIO_OUT &= ~BUZZER_PIN_MASK;
    BUZZER_GPIO_DIR |= BUZZER_PIN_MASK;
    BUZZER_GPIO_MUX &= ~BUZZER_PIN_MASK;
    BUZZER_GPIO_FUNC |= BUZZER_PIN_MASK;
}


/******************************* buzzer_deinit *******************************/
// Disconnect PWM, drive GPIO low and stop the counter.
static inline __attribute__((always_inline)) void buzzer_deinit(void) {
    BUZZER_GPIO_OUT &= ~BUZZER_PIN_MASK;
    BUZZER_GPIO_DIR |= BUZZER_PIN_MASK;
    BUZZER_GPIO_FUNC &= ~BUZZER_PIN_MASK;
    BUZZER_PWM_CTRL = BUZZER_PWM_STOP;
    BUZZER_PWM_CR0 = 0u;
}



/******************************* buzzer_set_hz *******************************/
void buzzer_set_hz(uint32_t hz);


/******************************* buzzer_play_note *******************************/
typedef enum {
    NOTE_C = 0,
    NOTE_CS,
    NOTE_D,
    NOTE_DS,
    NOTE_E,
    NOTE_F,
    NOTE_FS,
    NOTE_G,
    NOTE_GS,
    NOTE_A,
    NOTE_AS,
    NOTE_B,
    NOTE_COUNT
} buzzer_note_t;

#define BUZZER_MIN_OCTAVE 3u
#define BUZZER_MAX_OCTAVE 5u

void buzzer_play_note(uint32_t octave, buzzer_note_t note);
void buzzer_play_note_ms(uint32_t octave, buzzer_note_t note, uint32_t ms);


#endif