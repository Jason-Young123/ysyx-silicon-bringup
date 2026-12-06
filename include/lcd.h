#ifndef YSYX_SILICON_BRINGUP_LCD_H
#define YSYX_SILICON_BRINGUP_LCD_H

#include <stdint.h>
#include <stdbool.h>

#define LCD_WIDTH   128u
#define LCD_HEIGHT  128u

// RGB565: SDK color convention.
// Most commonly used
#define LCD_BLACK           0x0000u
#define LCD_WHITE           0xFFFFu
#define LCD_RED             0xF800u
#define LCD_GREEN           0x07E0u
#define LCD_BLUE            0x001Fu
#define LCD_YELLOW          0xFFE0u
#define LCD_CYAN            0x07FFu
#define LCD_MAGENTA         0xF81Fu
#define LCD_ORANGE          0xFC00u
#define LCD_PURPLE          0x8010u
#define LCD_PINK            0xFE19u
#define LCD_BROWN           0x8A22u
#define LCD_GRAY            0x8410u
#define LCD_LIGHT_GRAY      0xC618u
#define LCD_DARK_GRAY       0x4208u
#define LCD_GOLD            0xFEA0u
#define LCD_SKY_BLUE        0x5CBFu
#define LCD_DARK_GREEN      0x0320u
#define LCD_LIME            0x87E0u
#define LCD_BEIGE           0xF7BBu

// Others
#define LCD_DARK_RED        0x8000u
#define LCD_LIGHT_BLUE      0x867Fu
#define LCD_DARK_BLUE       0x0010u
#define LCD_NAVY            0x000Fu
#define LCD_TEAL            0x0410u
#define LCD_OLIVE           0x8400u
#define LCD_DARK_BROWN      0x5140u
#define LCD_LIGHT_BROWN     0xD50Cu
#define LCD_BRICK           0xC284u
#define LCD_SKIN            0xFE73u


#define LCD_RGB565(r, g, b) ((uint16_t)((((uint32_t)(r) & 0xF8u) << 8) | (((uint32_t)(g) & 0xFCu) << 3) | (((uint32_t)(b) & 0xF8u) >> 3)))

// First pixel occupies bits [31:16], second pixel occupies bits [15:0].
#define LCD_PACK(p0, p1) (((uint32_t)(uint16_t)(p0) << 16) | (uint16_t)(p1))

// Call lcd_init() first. Synchronous, single-owner APIs; no concurrent QSPI0/GPIO0 access.
// false = invalid arguments or SPI timeout. Reinitialize after a timeout.
bool lcd_init(void);
bool lcd_clear(uint16_t color);
bool lcd_draw_pixel(uint32_t x, uint32_t y, uint16_t color);
bool lcd_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint16_t color);

// Row-major, tightly packed RGB565 words, 4-byte aligned.
// Buffer contains ceil(width*height/2) words; odd last pixel is in bits [31:16].
bool lcd_draw_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint32_t *packed_pixels);

#endif
