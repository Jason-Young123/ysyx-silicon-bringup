#include "lcd.h"
#include "timer.h"

void test_lcd_fill_screen(void) {
    static const uint16_t colors[] = {
        LCD_BLACK, LCD_WHITE, LCD_RED, LCD_GREEN,
        LCD_BLUE, LCD_YELLOW, LCD_CYAN, LCD_MAGENTA,
        LCD_ORANGE, LCD_PURPLE, LCD_PINK, LCD_BROWN,
        LCD_GRAY, LCD_LIGHT_GRAY, LCD_DARK_GRAY, LCD_GOLD,
        LCD_SKY_BLUE, LCD_DARK_GREEN, LCD_LIME, LCD_BEIGE
    };

    lcd_init();

    while (1) {
        for (uint32_t i = 0; i < sizeof(colors) / sizeof(colors[0]); ++i) {
            lcd_clear(colors[i]);
            timer_delay_ms(200u);
        }
    }
}