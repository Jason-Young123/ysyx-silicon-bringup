#include "timer.h"
#include "buzzer.h"
#include "test.h"
#include "ecos/log.h"


#define LOG_TAG "TEST_BUZZER"

void test_buzzer_notes(void) {
    buzzer_init();
    ECOS_LOGI(LOG_TAG, "Buzzer chromatic scale test");

    for (uint32_t octave = 3u; octave <= 5u; ++octave) {
        for (uint32_t note = 0u; note < NOTE_COUNT; ++note) {
            buzzer_play_note(octave, (buzzer_note_t)note);
            timer_delay_ms(300u);
            buzzer_set_hz(0u);
            timer_delay_ms(50u);
        }
    }

    buzzer_deinit();
}