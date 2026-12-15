#ifndef YSYX_VKEYBOARD_H
#define YSYX_VKEYBOARD_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { VKEYBOARD_CANCEL, VKEYBOARD_OK, VKEYBOARD_DRAW_ERROR } vkeyboard_result_t;
// Blocking reusable ASCII keyboard. Caller supplies buffer capacity (including NUL),
// min_chars and masked mode. Edits buffer in place; cancellation clears the buffer.
// Existing NUL-terminated content is accepted. No heap or EEPROM. Owns LCD and keys.
vkeyboard_result_t vkeyboard_read(const char *title, char *buffer, uint32_t capacity, uint32_t min_chars, bool masked);
// Secret entry never reveals even the latest character.
vkeyboard_result_t vkeyboard_read_secret(const char *title,char *buffer,uint32_t capacity,uint32_t min_chars);
// Shared, MTIME-based gesture recognizer. No double-click mode.
typedef enum { KG_NONE, KG_K0, KG_K1, KG_BOTH, KG_BOTH_LONG } key_action_t;
typedef struct {
    uint32_t changed, repeat_at, chord_at;
    uint8_t candidate, stable, held;
    bool repeated, chord, blocked;
} key_gesture_t;

// 15 ms debounce; long chord fires once at 2 s, BEFORE release.
key_action_t key_gesture_step(key_gesture_t *s, uint8_t raw, uint32_t now, bool repeat);
void key_gesture_reset(key_gesture_t *s); // Wait for release at screen entry.
key_action_t key_gesture_wait(key_gesture_t *s, bool repeat);
#endif
