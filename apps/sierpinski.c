#include "app.h"
#include "lcd.h"
#include "key.h"
#include "timer.h"

/* Description:
    谢尔宾斯基三角形 (Sierpinski triangle)
*/

// Sierpinski triangle: 64 Pascal rows, adjacent cells merged.
void sierpinski(void) {
    key_init();
    if (!lcd_clear(LCD_BLACK)) return;

    for (uint32_t row = 0; row < 64u; ++row) {
        uint32_t tail = (row ^ (row + 1u)) >> 1;
        uint32_t mask = row & ~tail;
        uint32_t w = (tail + 1u) << 1;
        uint32_t y = 8u + row + (row >> 1) + (row >> 2);
        uint32_t n = row + 1u;
        uint32_t h = 8u + n + (n >> 1) + (n >> 2) - y;

        // Enumerate only odd Pascal coefficients, in contiguous runs.
        uint32_t col = mask;
        for (;;) {
            if (key_read_all()) return;
            uint32_t x = 63u - row + (col << 1);
            if (!lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, LCD_CYAN))
                return;
            if (!col) break;
            col = (col - 1u) & mask;
        }
    }

    while (!key_read_all()) timer_delay_ms(5u);
}
