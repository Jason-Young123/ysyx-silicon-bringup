#include "app.h"
#include "lcd.h"
#include "seg.h"
#include "key.h"
#include "timer.h"

/* Description:
    Lissajous figures, 10 patterns.
*/

#define LIS_PATTERN_COUNT 10u
#define LIS_DELAY_MS 4u
#define KEY_RELEASE_TICKS (20u * TICKS_PER_MS)

typedef struct {
    uint8_t a, b, phase;
    uint16_t color;
} LisPattern;

typedef struct {
    uint32_t release_tick;
    bool locked, releasing;
} LisKey;

// x = 64 + 56 sin(a*t + phase), y = 64 + 56 sin(b*t).
// Phase unit: 2*pi/256.
static const LisPattern patterns[LIS_PATTERN_COUNT] = {
    {3,2,64,LCD_CYAN},     // P01: 3:2, 90 degrees (original)
    {1,1,64,LCD_GREEN},    // P02: circle
    {1,2,0,LCD_YELLOW},    // P03: figure eight
    {1,3,64,LCD_MAGENTA},  // P04: 1:3
    {3,4,0,LCD_ORANGE},    // P05: 3:4
    {3,5,64,LCD_WHITE},    // P06: 3:5
    {4,5,32,LCD_LIGHT_BLUE}, // P07: 4:5, 45 degrees
    {5,6,64,LCD_PINK},     // P08: 5:6
    {5,7,32,LCD_LIME},     // P09: 5:7
    {7,8,64,LCD_GOLD}      // P10: 7:8
};

// Quarter-wave sine table, amplitude 56, full cycle = 256 phases.
static const uint8_t sin_q[65] = {
    0, 1, 3, 4, 5, 7, 8, 10, 11, 12, 14, 15, 16, 18, 19, 20,
    21, 23, 24, 25, 26, 28, 29, 30, 31, 32, 33, 34, 36, 37, 38, 39,
    40, 41, 41, 42, 43, 44, 45, 46, 47, 47, 48, 49, 49, 50, 51, 51,
    52, 52, 53, 53, 54, 54, 54, 55, 55, 55, 55, 56, 56, 56, 56, 56,
    56,
};

static inline __attribute__((always_inline)) int32_t sin8(uint32_t p) {
    uint32_t i = p & 63u;
    if (p & 64u) i = 64u - i;
    int32_t v = sin_q[i];
    return (p & 128u) ? -v : v;
}

// KEY1 has priority; KEY0 triggers once, rearmed after stable release.
static uint8_t lis_keys(LisKey *k) {
    uint8_t state = key_read_all();
    if (state & 2u) return 2u;
    if (state & 1u) {
        k->releasing = false;
        if (!k->locked) { k->locked = true; return 1u; }
    } else if (k->locked) {
        uint32_t now = mtime_read();
        if (!k->releasing) { k->release_tick = now; k->releasing = true; }
        else if (now - k->release_tick >= KEY_RELEASE_TICKS) k->locked = false;
    }
    return 0u;
}

// Bresenham: connect samples; 0=done, 1=next, 2=exit, 3=LCD error.
static uint8_t trace(LisKey *keys, int32_t x, int32_t y, int32_t nx, int32_t ny, uint16_t color) {
    int32_t sx = x < nx ? 1 : -1, sy = y < ny ? 1 : -1;
    int32_t dx = nx - x, dy = ny - y;
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    int32_t err = dx - dy;

    while (x != nx || y != ny) {
        uint8_t action = lis_keys(keys);
        if (action) return action;
        int32_t e2 = err + err;
        if (e2 > -dy) { err -= dy; x += sx; }
        if (e2 <  dx) { err += dx; y += sy; }
        if (!lcd_draw_pixel((uint32_t)y, LCD_HEIGHT - 1u - (uint32_t)x, color)) return 3u;
    }
    return 0u;
}

// P01 ... P10. No integer division needed.
static void lis_label(uint32_t pattern) {
    seg_write_byte(SEG_DIGIT_3, 0u);
    seg_write_byte(SEG_DIGIT_2, 0x73u);
    seg_write_char(SEG_DIGIT_1, pattern == 9u ? '1' : '0');
    seg_write_char(SEG_DIGIT_0, pattern == 9u ? '0' : (char)('1' + pattern));
}

// DISPLAY OVER, same 5x7 font and rotated packing as Conway.
static void lis_over(void) {
    static const uint8_t glyph[11][5] = {
        {0x7F,0x41,0x41,0x22,0x1C}, {0,0x41,0x7F,0x41,0}, {0x46,0x49,0x49,0x49,0x31},
        {0x7F,0x09,0x09,0x09,0x06}, {0x7F,0x40,0x40,0x40,0x40}, {0x7E,0x11,0x11,0x11,0x7E},
        {0x07,0x08,0x70,0x08,0x07}, {0x3E,0x41,0x41,0x41,0x3E}, {0x1F,0x20,0x40,0x20,0x1F},
        {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x19,0x29,0x46}
    };
    uint32_t pixels[70];
    if (!lcd_fill_rect(40u, 12u, 48u, 104u, LCD_BLACK)) return;
    for (uint32_t i = 0; i < 11u; ++i) {
        uint32_t x = i < 7u ? 23u + (i << 3) + (i << 2) : 41u + ((i - 7u) << 3) + ((i - 7u) << 2);
        uint32_t y = i < 7u ? 46u : 68u, *p = pixels;
        for (uint32_t col = 5; col; --col) {
            for (uint32_t rep = 0; rep < 2; ++rep) {
                uint32_t bits = glyph[i][col - 1u];
                for (uint32_t r = 0; r < 7; ++r, bits >>= 1) *p++ = bits & 1u ? LCD_PACK(LCD_RED, LCD_RED) : 0u;
            }
        }
        if (!lcd_draw_rect(y, LCD_HEIGHT - x - 10u, 14u, 10u, pixels)) return;
    }
    timer_delay_ms(800u);
}

static uint8_t lis_draw(LisKey *keys, const LisPattern *pattern) {
    uint32_t a = pattern->a, b = pattern->b, px = pattern->phase, py = 0u;
    uint16_t color = pattern->color;
    int32_t x = 64 + sin8(px), y = 64;
    uint8_t action = lis_keys(keys);
    if (action) return action;
    if (!lcd_draw_pixel((uint32_t)y, LCD_HEIGHT - 1u - (uint32_t)x, color)) return 3u;

    // Increment phases instead of multiplying frequency by sample index.
    for (uint32_t p = 0; p < 256u; ++p) {
        action = lis_keys(keys);
        if (action) return action;
        px += a;
        py += b;
        int32_t nx = 64 + sin8(px), ny = 64 + sin8(py);
        action = trace(keys, x, y, nx, ny, color);
        if (action) return action;
        x = nx;
        y = ny;
        timer_delay_ms(LIS_DELAY_MS);
    }

    // A complete closed curve needs no further LCD refresh.
    while (!(action = lis_keys(keys))) timer_delay_ms(5u);
    return action;
}

void lissajous(void) {
    LisKey keys = {0u, false, false};
    uint32_t pattern = 0u;
    key_init();
    seg_init();

    for (;;) {
        lis_label(pattern);
        if (!lcd_clear(LCD_BLACK)) return;
        uint8_t action = lis_draw(&keys, &patterns[pattern]);
        if (action == 3u) return;
        if (action == 2u) { lis_over(); return; }
        if (++pattern == LIS_PATTERN_COUNT) pattern = 0u;
    }
}
