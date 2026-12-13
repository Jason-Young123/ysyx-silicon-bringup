#include "app.h"
#include "lcd.h"
#include "seg.h"
#include "key.h"
#include "timer.h"
#include "ui.h"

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

// x = 64 + 48 sin(a*t + phase), y = 70 + 48 sin(b*t).
// Phase unit: 2*pi/256.
static const LisPattern patterns[LIS_PATTERN_COUNT] = {
    {3,2,64,LCD_RGB565(70,239,229)},     // P01: 3:2, 90 degrees (original)
    {1,1,64,LCD_RGB565(255,96,159)},    // P02: circle
    {1,2,0,LCD_RGB565(255,220,66)},    // P03: figure eight
    {1,3,64,LCD_RGB565(100,142,255)},  // P04: 1:3
    {3,4,0,LCD_RGB565(126,255,88)},    // P05: 3:4
    {3,5,64,LCD_RGB565(255,139,60)},    // P06: 3:5
    {4,5,32,LCD_RGB565(195,111,255)}, // P07: 4:5, 45 degrees
    {5,6,64,LCD_RGB565(240,246,255)},     // P08: 5:6
    {5,7,32,LCD_RGB565(255,77,77)},     // P09: 5:7
    {7,8,64,LCD_RGB565(81,174,255)}      // P10: 7:8
};

// Quarter-wave sine table, amplitude 48; no runtime scaling.
static const uint8_t sin_q[65] = {
    0, 1, 2, 4, 5, 6, 7, 8, 9, 11, 12, 13, 14, 15, 16, 17,
    18, 19, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 30, 31, 32, 33,
    34, 35, 36, 36, 37, 38, 39, 39, 40, 41, 41, 42, 42, 43, 43, 44,
    44, 45, 45, 46, 46, 46, 47, 47, 47, 47, 47, 48, 48, 48, 48, 48,
    48,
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

static bool lis_frame(uint32_t index) {
    const LisPattern *p = &patterns[index];
    char ratio[] = {(char)('0' + p->a), '/', (char)('0' + p->b), 0};
    char label[] = "P01";
    label[1] = index == 9u ? '1' : '0';
    label[2] = index == 9u ? '0' : (char)('1' + index);
    return lcd_clear(UI_BG) && ui_fill(0u, 0u, 128u, 20u, UI_PANEL) &&
           ui_text(4u, 0u, 54u, "LISSAJOUS", UI_ACCENT, UI_PANEL, false) &&
           ui_text(68u, 0u, 18u, ratio, UI_TEXT, UI_PANEL, false) &&
           ui_text(104u, 0u, 20u, label, UI_MUTED, UI_PANEL, true) &&
           ui_text(4u, 10u, 120u, "K0 NEXT  K1 EXIT", UI_MUTED, UI_PANEL, true) &&
           ui_fill(5u, 20u, 118u, 105u, UI_LINE) &&
           ui_fill(6u, 21u, 116u, 103u, UI_FIELD) &&
           ui_fill(64u, 21u, 1u, 103u, LCD_RGB565(35,49,65)) &&
           ui_fill(6u, 70u, 116u, 1u, LCD_RGB565(35,49,65));
}

static uint8_t lis_draw(LisKey *keys, const LisPattern *pattern) {
    uint32_t a = pattern->a, b = pattern->b, px = pattern->phase, py = 0u;
    uint16_t color = pattern->color;
    int32_t x = 64 + sin8(px), y = 70;
    uint8_t action = lis_keys(keys);
    if (action) return action;
    if (!lcd_draw_pixel((uint32_t)y, LCD_HEIGHT - 1u - (uint32_t)x, color)) return 3u;

    // Increment phases instead of multiplying frequency by sample index.
    for (uint32_t p = 0; p < 256u; ++p) {
        action = lis_keys(keys);
        if (action) return action;
        px += a;
        py += b;
        int32_t nx = 64 + sin8(px), ny = 70 + sin8(py);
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
        if (!lis_frame(pattern)) return;
        uint8_t action = lis_draw(&keys, &patterns[pattern]);
        if (action == 3u) return;
        if (action == 2u) { (void)ui_message_card("DISPLAY OVER", "LISSAJOUS", "K0 REPLAY K1 MENU", UI_ACCENT); return; }
        if (++pattern == LIS_PATTERN_COUNT) pattern = 0u;
    }
}
