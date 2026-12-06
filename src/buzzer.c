#include "buzzer.h"
#include "timer.h"


/******************************* buzzer_set_hz *******************************/
// 50% duty cycle; 0 = mute; ignored while deinitialized.
void buzzer_set_hz(uint32_t hz) {
    if (hz > BUZZER_MAX_HZ) return;
    if (!(BUZZER_GPIO_FUNC & BUZZER_PIN_MASK)) return;

    if (hz == 0u) {
        BUZZER_PWM_CR0 = 0u;
        BUZZER_PWM_CTRL = BUZZER_PWM_STOP;
        return;
    }

    uint32_t period = BUZZER_PWM_CLOCK_HZ / hz;
    uint32_t divider = 1u;

    while (period > BUZZER_MAX_PERIOD) {
        period >>= 1;
        divider <<= 1;
    }

    BUZZER_PWM_CTRL = BUZZER_PWM_STOP;
    BUZZER_PWM_PSCR = divider - 1u;
    BUZZER_PWM_CMP = period - 1u;
    BUZZER_PWM_CR0 = period >> 1;
    BUZZER_PWM_CTRL = BUZZER_PWM_START;
}




/******************************* Note frequency LUT *******************************/
// Equal temperament, A4 = 440 Hz, rounded to integer Hz.
// 覆盖范围: 中央八度(octave 4)及其上下两个八度(octave 3/5)
static const uint16_t buzzer_note_lut[3][12] = {
    // C    C#   D    D#   E    F    F#   G    G#   A    A#   B
    { 131, 139, 147, 156, 165, 175, 185, 196, 208, 220, 233, 247 }, // C3-B3
    { 262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494 }, // C4-B4
    { 523, 554, 587, 622, 659, 698, 740, 784, 831, 880, 932, 988 }  // C5-B5
};


/******************************* buzzer_play_note *******************************/
// Play a continuous note in octave 3-5.
void buzzer_play_note(uint32_t octave, buzzer_note_t note) {
    if (octave < BUZZER_MIN_OCTAVE || octave > BUZZER_MAX_OCTAVE) return;
    if ((uint32_t)note >= NOTE_COUNT) return;

    buzzer_set_hz(buzzer_note_lut[octave - BUZZER_MIN_OCTAVE][note]);
}


void buzzer_play_note_ms(uint32_t octave, buzzer_note_t note, uint32_t ms) {
    if (octave < BUZZER_MIN_OCTAVE || octave > BUZZER_MAX_OCTAVE) return;
    if ((uint32_t)note >= NOTE_COUNT) return;

    buzzer_set_hz(buzzer_note_lut[octave - BUZZER_MIN_OCTAVE][note]);
    timer_delay_ms(ms);
    buzzer_set_hz(0u);
}