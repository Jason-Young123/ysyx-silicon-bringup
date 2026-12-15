#ifndef YSYX_SILICON_BRINGUP_UI_H
#define YSYX_SILICON_BRINGUP_UI_H

#include "lcd.h"

// Shared RGB565 theme. Logical screen coordinates follow the board mounting.
#define UI_BG      LCD_RGB565(12, 19, 31)
#define UI_PANEL   LCD_RGB565(29, 42, 59)
#define UI_FIELD   LCD_RGB565(18, 27, 40)
#define UI_LINE    LCD_RGB565(59, 79, 100)
#define UI_TEXT    LCD_RGB565(238, 246, 255)
#define UI_MUTED   LCD_RGB565(166, 185, 205)
#define UI_ACCENT  LCD_RGB565(91, 226, 214)
#define UI_ALERT   LCD_RGB565(255, 135, 126)

static inline bool ui_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, color);
}

// One 10px text band, width <= 120. No framebuffer, no printf/division.
bool ui_text(uint32_t x, uint32_t y, uint32_t w, const char *str, uint16_t fg, uint16_t bg, bool centered);
// Shared text primitives for narrow captions and app-local compositors.
uint8_t ui_glyph_col(char c, uint32_t col);
uint32_t ui_caption_glyph(char c, uint32_t *width);
uint32_t ui_caption_width(const char *s);
bool ui_caption(uint32_t x,uint32_t y,uint32_t w,const char *s,uint16_t fg,uint16_t bg);
// Control hints use the same 5x7 typeface; narrow spaces only when necessary.
uint32_t ui_hint_space(const char *s, uint32_t width);
bool ui_hint(uint32_t y, const char *s, uint16_t fg, uint16_t bg);
bool ui_number(uint32_t x, uint32_t y, uint32_t digits, uint32_t value, uint16_t fg, uint16_t bg);
bool ui_end_card(const char *title, uint32_t score);
bool ui_message_card(const char *title, const char *detail, const char *hint, uint16_t accent);
bool ui_demo_intro(const char *title, uint32_t pattern, uint16_t accent);

#endif
