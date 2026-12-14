#ifndef YSYX_VKEYBOARD_H
#define YSYX_VKEYBOARD_H
#include <stdbool.h>
#include <stdint.h>

typedef enum { VKEYBOARD_CANCEL, VKEYBOARD_OK, VKEYBOARD_DRAW_ERROR } vkeyboard_result_t;
// Blocking reusable ASCII keyboard. Caller supplies buffer capacity (including NUL),
// min_chars and masked mode. Edits buffer in place; cancellation clears the buffer.
// Existing NUL-terminated content is accepted. No heap or EEPROM. Owns LCD and keys.
vkeyboard_result_t vkeyboard_read(const char *title, char *buffer, uint32_t capacity, uint32_t min_chars, bool masked);
#endif
