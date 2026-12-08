#include "lcd.h"
#include "key.h"
#include "timer.h"
#include "app.h"
#include "seg.h"

/******************************* Application registry *******************************/

typedef struct {
    const char *name;
    void (*run)(void);
} MenuApp;

// Add entries here and their sources to ecos-example.yml.
// Names: A-Z, a-z, 0-9, space, '-' (max 15 chars displayed).
static const MenuApp apps[] = {
    {"Snake",       snake},                 // 贪食蛇
    {"Tetris",      tetris},                // 俄罗斯方块
    {"Mario",       mario},                 // 高仿超级玛丽
    {"Lissajous Fig.",   lissajous},        // 李萨如图形
    //{"Sierpinski Tri.", sierpinski},        // 谢尔宾斯基三角形  
    {"Langton Ant", ant},                   // 兰顿蚂蚁
    {"Game of Life", conway},               // 生命游戏
    {"Music Player", music},               // 音频播放器
    {"Environment", sensor},                // 温湿度检测
};

#define MENU_COUNT    ((uint32_t)(sizeof(apps) / sizeof(apps[0])))
#define MENU_VISIBLE  8u
#define MENU_X        4u
#define MENU_Y        24u
#define MENU_ROW_STEP 11u
#define MENU_ROW_H    10u
#define MENU_ROW_W    120u
#define MENU_POLL_MS  5u
#define MENU_DEBOUNCE 3u
#define MENU_NAME_MAX 15u

#define MENU_BG       LCD_RGB565(20, 29, 43)
#define MENU_HIGHLIGHT LCD_RGB565(49, 76, 123)
#define MENU_FG       LCD_RGB565(232, 239, 249)
#define MENU_MUTED    LCD_RGB565(157, 174, 195)
#define MENU_ACCENT   LCD_RGB565(166, 201, 250)
#define MENU_LINE     LCD_RGB565(57, 71, 91)

_Static_assert(MENU_COUNT > 0u && MENU_COUNT <= 99u, "1..99 applications");
_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");
_Static_assert(MENU_Y + (MENU_VISIBLE - 1u) * MENU_ROW_STEP + MENU_ROW_H <= 113u, "Menu rows overflow");

/******************************* LCD rendering *******************************/
// 5x7 column font, bit0 = top pixel. Sixth column is spacing.
static const uint8_t font[36][5] = {
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, // A B
    {0x3E,0x41,0x41,0x41,0x22}, {0x7F,0x41,0x41,0x22,0x1C}, // C D
    {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01}, // E F
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, // G H
    {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01}, // I J
    {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40}, // K L
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, // M N
    {0x3E,0x41,0x41,0x41,0x3E}, {0x7F,0x09,0x09,0x09,0x06}, // O P
    {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, // Q R
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, // S T
    {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F}, // U V
    {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63}, // W X
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}, // Y Z
    {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, // 0 1
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, // 2 3
    {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39}, // 4 5
    {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, // 6 7
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, // 8 9
};
static const uint8_t lower[26][5] = {
    {0x20,0x54,0x54,0x54,0x78}, {0x7F,0x48,0x44,0x44,0x38}, // a b
    {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F}, // c d
    {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, // e f
    {0x08,0x54,0x54,0x54,0x3C}, {0x7F,0x08,0x04,0x04,0x78}, // g h
    {0x00,0x44,0x7D,0x40,0x00}, {0x20,0x40,0x44,0x3D,0x00}, // i j
    {0x7F,0x10,0x28,0x44,0x00}, {0x00,0x41,0x7F,0x40,0x00}, // k l
    {0x7C,0x04,0x18,0x04,0x78}, {0x7C,0x08,0x04,0x04,0x78}, // m n
    {0x38,0x44,0x44,0x44,0x38}, {0x7C,0x14,0x14,0x14,0x08}, // o p
    {0x08,0x14,0x14,0x18,0x7C}, {0x7C,0x08,0x04,0x04,0x08}, // q r
    {0x48,0x54,0x54,0x54,0x20}, {0x04,0x3F,0x44,0x40,0x20}, // s t
    {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, // u v
    {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, // w x
    {0x0C,0x50,0x50,0x50,0x3C}, {0x44,0x64,0x54,0x4C,0x44}, // y z
};
static const uint8_t arrow[5] = {0x08,0x08,0x2A,0x1C,0x08};

// Single 120x10 RGB565 band, 2400 bytes (no full framebuffer).
static uint32_t pixels[MENU_ROW_W * MENU_ROW_H / 2u];

// Same mounted LCD orientation as snake/tetris.
static inline bool menu_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, color);
}

static inline uint8_t glyph_col(char c, uint32_t col) {
    if (col >= 5u) return 0u;
    if (c >= 'A' && c <= 'Z') return font[(unsigned)(c - 'A')][col];
    if (c >= 'a' && c <= 'z') return lower[(unsigned)(c - 'a')][col];
    if (c >= '0' && c <= '9') return font[26u + (unsigned)(c - '0')][col];
    if (c == '>') return arrow[col];
    if (c == '.') return col == 2u ? 0x60u : 0u;
    return c == '-' ? 0x08u : 0u;
}

static uint32_t text_len(const char *str, uint32_t limit) {
    uint32_t n = 0u;
    while (n < limit && str[n]) ++n;
    return n;
}

// Compose each band in physical LCD row-major order; one transfer per band.
static void band_fill(uint16_t bg) {
    uint32_t packed = LCD_PACK(bg, bg);
    for (uint32_t i = 0; i < sizeof(pixels) / sizeof(pixels[0]); ++i) pixels[i] = packed;
}

static void band_text(uint32_t x, const char *str, uint32_t len, uint16_t fg, uint16_t bg) {
    for (uint32_t i = 0; i < len; ++i, x += 6u) {
        if (x + 5u > MENU_ROW_W) break;
        for (uint32_t col = 0; col < 5u; ++col) {
            uint32_t bits = (uint32_t)glyph_col(str[i], col) << 1; // 1px top margin.
            uint32_t *dst = pixels + (MENU_ROW_W - 1u - x - col) * (MENU_ROW_H / 2u);
            for (uint32_t bit = 0; bit < MENU_ROW_H; bit += 2u) *dst++ = LCD_PACK((bits & (1u << bit)) ? fg : bg, (bits & (2u << bit)) ? fg : bg);
        }
    }
}

static bool band_draw(uint32_t y) {
    return lcd_draw_rect(y, LCD_HEIGHT - MENU_X - MENU_ROW_W, MENU_ROW_H, MENU_ROW_W, pixels);
}

bool app_centered_text(uint32_t y, const char *str, uint16_t fg, uint16_t bg) {
    uint32_t len = text_len(str, MENU_ROW_W / 6u);
    band_fill(bg);
    band_text((MENU_ROW_W - len * 6u) >> 1, str, len, fg, bg);
    return band_draw(y);
}

static bool menu_row(uint32_t slot, uint32_t index, uint32_t selected) {
    uint32_t y = MENU_Y + slot * MENU_ROW_STEP;
    if (index >= MENU_COUNT) return menu_fill(MENU_X, y, MENU_ROW_W, MENU_ROW_H, MENU_BG);
    bool active = index == selected;
    uint16_t bg = active ? MENU_HIGHLIGHT : MENU_BG;
    uint32_t num = index + 1u, tens = 0u;
    while (num >= 10u) { num -= 10u; ++tens; }
    char tag[3] = {(char)('0' + tens), (char)('0' + num), '.'};
    const char *name = apps[index].name;
    band_fill(bg);
    if (active) band_text(2u, ">", 1u, MENU_ACCENT, bg);
    band_text(10u, tag, 3u, active ? MENU_FG : MENU_MUTED, bg);
    band_text(29u, name, text_len(name, MENU_NAME_MAX), MENU_FG, bg);
    if (active) { // Cut four 1px corners for a softer highlight.
        pixels[0] = (pixels[0] & 0xFFFFu) | ((uint32_t)MENU_BG << 16);
        pixels[MENU_ROW_H / 2u - 1u] = (pixels[MENU_ROW_H / 2u - 1u] & 0xFFFF0000u) | MENU_BG;
        pixels[(MENU_ROW_W - 1u) * (MENU_ROW_H / 2u)] = (pixels[(MENU_ROW_W - 1u) * (MENU_ROW_H / 2u)] & 0xFFFFu) | ((uint32_t)MENU_BG << 16);
        pixels[MENU_ROW_W * MENU_ROW_H / 2u - 1u] = (pixels[MENU_ROW_W * MENU_ROW_H / 2u - 1u] & 0xFFFF0000u) | MENU_BG;
    }
    return band_draw(y);
}

static bool menu_rows(uint32_t top, uint32_t selected) {
    for (uint32_t slot = 0; slot < MENU_VISIBLE && top + slot < MENU_COUNT; ++slot) {
        if (!menu_row(slot, top + slot, selected)) return false;
    }
    return true;
}

static bool menu_frame(uint32_t top, uint32_t selected) {
    return lcd_clear(MENU_BG) &&
           app_centered_text(1u, "YSYX MICRO SYSTEM", MENU_ACCENT, MENU_BG) &&
           app_centered_text(11u, "RV32E 25MHz 8MB", MENU_MUTED, MENU_BG) &&
           menu_fill(MENU_X, 22u, MENU_ROW_W, 1u, MENU_LINE) &&
           menu_rows(top, selected) &&
           menu_fill(MENU_X, 114u, MENU_ROW_W, 1u, MENU_LINE) &&
           app_centered_text(117u, "K0 UP K1 DN BOTH OK", MENU_MUTED, MENU_BG);
}

static inline uint32_t visible_top(uint32_t top, uint32_t selected) {
    if (selected < top) return selected;
    if (selected >= top + MENU_VISIBLE) return selected - MENU_VISIBLE + 1u;
    return top;
}

/******************************* Key gestures *******************************/
// Read one stable state, with just one MMIO read per sample.
static uint8_t menu_keys(void) {
    uint8_t state = key_read_all(), count = 1u;
    while (count < MENU_DEBOUNCE) {
        timer_delay_ms(MENU_POLL_MS);
        uint8_t k = key_read_all();
        if (k != state) { state = k; count = 1u; }
        else ++count;
    }
    return state;
}

static void menu_release(void) {
    while (menu_keys() != 0u) {}
}

// Execute only upon full release. A simultaneous chord supersedes a single key.
static uint8_t menu_gesture(void) {
    uint8_t state;
    do { state = menu_keys(); } while (state == 0u);
    uint8_t action = state;
    while ((state = menu_keys()) != 0u) {
        if (state == 3u) action = 3u;
    }
    return action;
}

/******************************* Public application launcher *******************************/
void app_menu(void) {
    uint32_t selected = 0u, top = 0u;
    for (;;) {
        key_init();
        seg_init();
        if (!lcd_init()) return;
        if (!menu_frame(top, selected)) return;
        menu_release();

        for (;;) {
            uint8_t action = menu_gesture();
            if (action == 3u) break;
            uint32_t old = selected, old_top = top;
            if (action == 1u) selected = selected ? selected - 1u : MENU_COUNT - 1u;
            else selected = selected + 1u == MENU_COUNT ? 0u : selected + 1u;
            if (selected == old) continue;

            top = visible_top(top, selected);
            if (top != old_top) {
                if (!menu_rows(top, selected)) return;
            } else {
                if (!menu_row(old - top, old, selected) || !menu_row(selected - top, selected, selected)) return;
            }
        }

        // Gesture is already released: no menu-confirm key leaks into the app.
        if (!lcd_clear(LCD_BLACK)) return;
        apps[selected].run();

        // Leave the final screen visible until a fresh key press/release.
        key_init();
        menu_release();
        (void)menu_gesture();
    }
}
