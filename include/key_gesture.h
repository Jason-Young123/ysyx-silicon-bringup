#ifndef YSYX_KEY_GESTURE_H
#define YSYX_KEY_GESTURE_H
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    KG_NONE, KG_K0, KG_K1, KG_DOUBLE0, KG_DOUBLE1, KG_BOTH, KG_BOTH_LONG
} key_action_t;

typedef struct {
    uint32_t changed, pressed, pending_at, repeat_at, chord_at;
    uint8_t candidate, stable, held, pending;
    bool repeated, chord, blocked;
} key_gesture_t;

// Tick-driven debouncer, independent of LCD and GPIO (testable on host).
key_action_t key_gesture_step(key_gesture_t *s, uint8_t raw, uint32_t now, bool doubles, bool repeat);
// Wait until keys are released, clear all previous gestures.
void key_gesture_reset(key_gesture_t *s);
// Poll with 5ms delay. Long chord threshold 2s; hold starts repeating at 400ms.
key_action_t key_gesture_wait(key_gesture_t *s, bool doubles, bool repeat);
#endif
