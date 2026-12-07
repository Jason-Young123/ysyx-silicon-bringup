#include "lcd.h"
#include "key.h"
#include "timer.h"

/******************************* Application registry *******************************/
void snake(void);
void tetris(void);
void mario(void);

typedef struct {
    const char *name;
    void (*run)(void);
} MenuApp;

// Add new entries here and add their source files to ecos-example.yml.
// Use uppercase ASCII letters, digits, spaces, or '-'; max 18 chars.
static const MenuApp apps[] = {
    {"SNAKE",  snake},
    {"TETRIS", tetris},
    {"MARIO",  mario},
};

#define MENU_COUNT    ((uint32_t)(sizeof(apps) / sizeof(apps[0])))
#define MENU_VISIBLE  4u
#define MENU_X        4u
#define MENU_Y        26u
#define MENU_ROW_STEP 20u
#define MENU_ROW_H    18u
#define MENU_ROW_W    120u
#define MENU_POLL_MS  5u
#define MENU_DEBOUNCE 3u

_Static_assert(MENU_COUNT > 0u, "Empty app menu");
_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");

/******************************* LCD rendering *******************************/
// Minimal 5x7 column font, bit0 = top pixel. Sixth column is spacing.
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
static uint32_t pixels[864]; // One label: max 9 chars at 2x (108x16 pixels).

// Same orientation as the current snake.c and tetris.c.
static inline bool menu_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, color);
}

static inline uint8_t glyph_col(char c, uint32_t col) {
    if (col >= 5u) return 0u;
    if (c >= 'A' && c <= 'Z') return font[(unsigned)(c - 'A')][col];
    if (c >= '0' && c <= '9') return font[26u + (unsigned)(c - '0')][col];
    return c == '-' ? 0x08u : 0u;
}

static uint32_t text_len(const char *str) {
    uint32_t n = 0u;
    while (n < 18u && str[n]) ++n;
    return n;
}

// Pack the already-rotated text in LCD row-major order; one transfer per label.
static bool menu_text(uint32_t x, uint32_t y, const char *str, bool large, uint16_t fg, uint16_t bg) {
    uint32_t len = text_len(str);
    if (!len) return true;
    if (large && len > 9u) large = false;
    uint32_t w = (len << 2) + (len << 1), h = 8u;
    if (large) { w <<= 1; h <<= 1; }
    uint32_t *dst = pixels;
    uint32_t on = LCD_PACK(fg, fg), off = LCD_PACK(bg, bg);
    for (uint32_t i = len; i != 0u; --i) {
        for (int col = 5; col >= 0; --col) {
            uint32_t bits = glyph_col(str[i - 1u], (uint32_t)col);
            if (large) {
                for (uint32_t rep = 0; rep < 2u; ++rep) {
                    for (uint32_t bit = 0; bit < 8u; ++bit) *dst++ = (bits & (1u << bit)) ? on : off;
                }
            } else {
                for (uint32_t bit = 0; bit < 8u; bit += 2u) {
                    *dst++ = LCD_PACK((bits & (1u << bit)) ? fg : bg, (bits & (2u << bit)) ? fg : bg);
                }
            }
        }
    }
    return lcd_draw_rect(y, LCD_HEIGHT - x - w, h, w, pixels);
}

static bool menu_row(uint32_t slot, uint32_t index, uint32_t selected) {
    uint32_t y = MENU_Y + ((slot << 4) + (slot << 2));
    if (index >= MENU_COUNT) return menu_fill(MENU_X, y, MENU_ROW_W, MENU_ROW_H, LCD_BLACK);
    bool active = index == selected;
    uint16_t bg = active ? LCD_BLUE : LCD_DARK_GRAY;
    if (!menu_fill(MENU_X, y, MENU_ROW_W, MENU_ROW_H, bg)) return false;
    if (active && !menu_fill(MENU_X, y, 3u, MENU_ROW_H, LCD_YELLOW)) return false;
    bool large = text_len(apps[index].name) <= 9u;
    return menu_text(12u, y + (large ? 1u : 5u), apps[index].name, large, LCD_WHITE, bg);
}

static bool menu_rows(uint32_t top, uint32_t selected) {
    for (uint32_t slot = 0; slot < MENU_VISIBLE; ++slot) {
        if (!menu_row(slot, top + slot, selected)) return false;
    }
    return true;
}

static bool menu_frame(uint32_t top, uint32_t selected) {
    return menu_fill(0u, 0u, 128u, 22u, LCD_NAVY) &&
           menu_text(16u, 3u, "APP MENU", true, LCD_WHITE, LCD_NAVY) &&
           menu_rows(top, selected) &&
           menu_text(25u, 109u, "K0 UP K1 DOWN", false, LCD_LIGHT_GRAY, LCD_BLACK) &&
           menu_text(25u, 119u, "BOTH TO START", false, LCD_LIGHT_GRAY, LCD_BLACK);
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
