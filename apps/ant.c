#include "app.h"
#include "lcd.h"
#include "seg.h"
#include "key.h"
#include "timer.h"

#define ANT_CELL      2u
#define ANT_GRID      64u
#define ANT_MASK      (ANT_GRID - 1u)
#define ANT_WORDS     (ANT_GRID * ANT_GRID / 16u)
#define ANT_RELEASE   (20u * TICKS_PER_MS)
#define ANT_END_MS    800u

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");

// Bit i = 1: turn right on state i; otherwise turn left.
typedef struct {
    uint8_t right, states;
    uint16_t color;
} AntRule;

static const AntRule rules[] = {
    {0x1u, 2u, LCD_WHITE},   // P01: RL
    {0x5u, 3u, LCD_GREEN},   // P02: RLR
    {0xCu, 4u, LCD_YELLOW},  // P03: LLRR
    {0x6u, 4u, LCD_ORANGE},  // P04: LRRL
    {0x9u, 4u, LCD_MAGENTA}, // P05: RLLR
    {0x3u, 4u, LCD_CYAN},   // P06: RRLL
};

#define ANT_PATTERNS ((uint32_t)(sizeof(rules) / sizeof(rules[0])))

typedef struct {
    uint32_t release_tick;
    bool locked, releasing;
} AntKey;

// KEY1 has priority; KEY0 rearms after 20 ms of stable release.
static inline uint8_t ant_keys(AntKey *k) {
    uint8_t state = key_read_all();
    if (state & 2u) return 2u;

    if (state & 1u) {
        k->releasing = false;
        if (!k->locked) {
            k->locked = true;
            return 1u;
        }
    } else if (k->locked) {
        uint32_t now = mtime_read();
        if (!k->releasing) {
            k->release_tick = now;
            k->releasing = true;
        } else if (now - k->release_tick >= ANT_RELEASE) {
            k->locked = false;
        }
    }
    return 0u;
}

static void ant_label(uint32_t pattern) {
    seg_write_byte(SEG_DIGIT_3, 0u);
    seg_write_byte(SEG_DIGIT_2, 0x73u); // P
    seg_write_char(SEG_DIGIT_1, '0');
    seg_write_char(SEG_DIGIT_0, (char)('1' + pattern));
}

static void ant_over(void) {
    // DISPLAY / OVER: 5x7 column font at 2x scale.
    static const uint8_t glyph[11][5] = {
        {0x7F,0x41,0x41,0x22,0x1C}, {0,0x41,0x7F,0x41,0},
        {0x46,0x49,0x49,0x49,0x31}, {0x7F,0x09,0x09,0x09,0x06},
        {0x7F,0x40,0x40,0x40,0x40}, {0x7E,0x11,0x11,0x11,0x7E},
        {0x07,0x08,0x70,0x08,0x07}, {0x3E,0x41,0x41,0x41,0x3E},
        {0x1F,0x20,0x40,0x20,0x1F}, {0x7F,0x49,0x49,0x49,0x41},
        {0x7F,0x09,0x19,0x29,0x46}
    };
    uint32_t pixels[70];

    if (!lcd_fill_rect(40u, 12u, 48u, 104u, LCD_BLACK)) return;
    for (uint32_t i = 0u; i < 11u; ++i) {
        uint32_t n = i < 7u ? i : i - 7u;
        uint32_t x = (i < 7u ? 23u : 41u) + (n << 3) + (n << 2);
        uint32_t y = i < 7u ? 46u : 68u;
        uint32_t *p = pixels;

        for (uint32_t col = 5u; col; --col) {
            for (uint32_t rep = 0u; rep < 2u; ++rep) {
                uint32_t bits = glyph[i][col - 1u];
                for (uint32_t r = 0u; r < 7u; ++r, bits >>= 1)
                    *p++ = (bits & 1u) ? LCD_PACK(LCD_RED, LCD_RED) : 0u;
            }
        }
        if (!lcd_draw_rect(y, LCD_HEIGHT - x - 10u, 14u, 10u, pixels))
            return;
    }
    timer_delay_ms(ANT_END_MS);
}

void ant(void) {
    // 2 bits per cell, 16 cells per word; 1024 bytes, stack only.
    uint32_t board[ANT_WORDS];
    AntKey keys = {0u, false, false};
    uint32_t pattern = 0u;

    key_init();
    seg_init();

    for (;;) {
        // Reset the entire board without a memset call.
        for (uint32_t i = 0u; i < ANT_WORDS; ++i)
            ((volatile uint32_t *)board)[i] = 0u;

        uint32_t x = ANT_GRID / 2u, y = ANT_GRID / 2u, dir = 0u;
        uint32_t right = rules[pattern].right;
        uint32_t states = rules[pattern].states;
        uint16_t color = rules[pattern].color;

        ant_label(pattern);
        if (!lcd_clear(LCD_BLACK)) return;

        for (;;) {
            uint8_t action = ant_keys(&keys);
            if (action == 2u) {
                ant_over();
                return;
            }
            if (action == 1u) break;

            // Read the old cell state, turn, then advance its color.
            uint32_t *cell = &board[(y << 2) | (x >> 4)];
            uint32_t shift = (x & 15u) << 1;
            uint32_t word = *cell;
            uint32_t state = (word >> shift) & 3u;
            dir = (dir + ((right & (1u << state)) ? 1u : 3u)) & 3u;

            uint32_t next = state + 1u;
            if (next == states) next = 0u;
            *cell = (word & ~(3u << shift)) | (next << shift);

            // State 0 is black; all nonzero states share one visible color.
            // Skip LCD writes when the visible color does not change.
            if (state == 0u || next == 0u) {
                if (!lcd_fill_rect(y << 1, LCD_HEIGHT - ((x + 1u) << 1), ANT_CELL, ANT_CELL, next ? color : LCD_BLACK)) return;
            }

            // Periodic boundaries: modulo 64 via a bit mask.
            switch (dir) {
                case 0u: y = (y - 1u) & ANT_MASK; break;
                case 1u: x = (x + 1u) & ANT_MASK; break;
                case 2u: y = (y + 1u) & ANT_MASK; break;
                case 3u: x = (x - 1u) & ANT_MASK; break;
            }
        }

        if (++pattern == ANT_PATTERNS) pattern = 0u;
    }
}


/*#include "app.h"
#include "lcd.h"
#include "seg.h"
#include "key.h"
#include "timer.h"

#define ANT_CELL      2u
#define ANT_GRID      64u
#define ANT_MASK      (ANT_GRID - 1u)
#define ANT_WORDS     (ANT_GRID * ANT_GRID / 8u)
#define ANT_RELEASE   (20u * TICKS_PER_MS)
#define ANT_END_MS    800u

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");

// Bit i = 1: turn right on state i; otherwise turn left.
typedef struct {
    uint16_t right;
    uint8_t states;
} AntRule;

static const AntRule rules[] = {
    {0x001u, 2u}, // P01: RL
    {0x005u, 3u}, // P02: RLR
    {0x00Cu, 4u}, // P03: LLRR
    {0x13Eu, 9u}, // P04: LRRRRRLLR
};

#define ANT_PATTERNS ((uint32_t)(sizeof(rules) / sizeof(rules[0])))

static const uint16_t colors[] = {
    LCD_WHITE, LCD_BLACK, LCD_CYAN, LCD_GREEN, LCD_YELLOW,
    LCD_MAGENTA, LCD_ORANGE, LCD_BLUE, LCD_RED
};

typedef struct {
    uint32_t release_tick;
    bool locked, releasing;
} AntKey;

// KEY1 has priority; KEY0 rearms after 20 ms of stable release.
static inline uint8_t ant_keys(AntKey *k) {
    uint8_t state = key_read_all();
    if (state & 2u) return 2u;

    if (state & 1u) {
        k->releasing = false;
        if (!k->locked) {
            k->locked = true;
            return 1u;
        }
    } else if (k->locked) {
        uint32_t now = mtime_read();
        if (!k->releasing) {
            k->release_tick = now;
            k->releasing = true;
        } else if (now - k->release_tick >= ANT_RELEASE) {
            k->locked = false;
        }
    }
    return 0u;
}

static void ant_label(uint32_t pattern) {
    seg_write_byte(SEG_DIGIT_3, 0u);
    seg_write_byte(SEG_DIGIT_2, 0x73u); // P
    seg_write_char(SEG_DIGIT_1, '0');
    seg_write_char(SEG_DIGIT_0, (char)('1' + pattern));
}

static void ant_over(void) {
    // DISPLAY / OVER: 5x7 column font at 2x scale.
    static const uint8_t glyph[11][5] = {
        {0x7F,0x41,0x41,0x22,0x1C}, {0,0x41,0x7F,0x41,0},
        {0x46,0x49,0x49,0x49,0x31}, {0x7F,0x09,0x09,0x09,0x06},
        {0x7F,0x40,0x40,0x40,0x40}, {0x7E,0x11,0x11,0x11,0x7E},
        {0x07,0x08,0x70,0x08,0x07}, {0x3E,0x41,0x41,0x41,0x3E},
        {0x1F,0x20,0x40,0x20,0x1F}, {0x7F,0x49,0x49,0x49,0x41},
        {0x7F,0x09,0x19,0x29,0x46}
    };
    uint32_t pixels[70];

    if (!lcd_fill_rect(40u, 12u, 48u, 104u, LCD_BLACK)) return;
    for (uint32_t i = 0u; i < 11u; ++i) {
        uint32_t n = i < 7u ? i : i - 7u;
        uint32_t x = (i < 7u ? 23u : 41u) + (n << 3) + (n << 2);
        uint32_t y = i < 7u ? 46u : 68u;
        uint32_t *p = pixels;

        for (uint32_t col = 5u; col; --col) {
            for (uint32_t rep = 0u; rep < 2u; ++rep) {
                uint32_t bits = glyph[i][col - 1u];
                for (uint32_t r = 0u; r < 7u; ++r, bits >>= 1)
                    *p++ = (bits & 1u) ? LCD_PACK(LCD_RED, LCD_RED) : 0u;
            }
        }
        if (!lcd_draw_rect(y, LCD_HEIGHT - x - 10u, 14u, 10u, pixels))
            return;
    }
    timer_delay_ms(ANT_END_MS);
}

void ant(void) {
    // 4 bits per cell, 8 cells per word; 2048 bytes, stack only.
    uint32_t board[ANT_WORDS];
    AntKey keys = {0u, false, false};
    uint32_t pattern = 0u;

    key_init();
    seg_init();

    for (;;) {
        // Reset the entire board without a memset call.
        for (uint32_t i = 0u; i < ANT_WORDS; ++i)
            ((volatile uint32_t *)board)[i] = 0u;

        uint32_t x = ANT_GRID / 2u, y = ANT_GRID / 2u, dir = 0u;
        uint32_t right = rules[pattern].right;
        uint32_t states = rules[pattern].states;

        ant_label(pattern);
        if (!lcd_clear(LCD_WHITE)) return;

        for (;;) {
            uint8_t action = ant_keys(&keys);
            if (action == 2u) {
                ant_over();
                return;
            }
            if (action == 1u) break;

            // Read the old cell state, turn, then advance its color.
            uint32_t *cell = &board[(y << 3) | (x >> 3)];
            uint32_t shift = (x & 7u) << 2;
            uint32_t word = *cell;
            uint32_t state = (word >> shift) & 15u;
            dir = (dir + ((right & (1u << state)) ? 1u : 3u)) & 3u;

            uint32_t next = state + 1u;
            if (next == states) next = 0u;
            *cell = (word & ~(15u << shift)) | (next << shift);

            // Redraw only the changed cell, with the mounted LCD orientation.
            if (!lcd_fill_rect(y << 1, LCD_HEIGHT - ((x + 1u) << 1),
                               ANT_CELL, ANT_CELL, colors[next])) return;

            // Periodic boundaries: modulo 64 via a bit mask.
            switch (dir) {
                case 0u: y = (y - 1u) & ANT_MASK; break;
                case 1u: x = (x + 1u) & ANT_MASK; break;
                case 2u: y = (y + 1u) & ANT_MASK; break;
                case 3u: x = (x - 1u) & ANT_MASK; break;
            }
        }

        if (++pattern == ANT_PATTERNS) pattern = 0u;
    }
}*/



/*#include "app.h"
#include "lcd.h"
#include "key.h"

#define ANT_CELL    4u
#define ANT_GRID    (LCD_WIDTH / ANT_CELL)
#define ANT_OFFSET  ((LCD_WIDTH - ANT_GRID * ANT_CELL) / 2u)

_Static_assert(LCD_WIDTH == LCD_HEIGHT, "Square LCD required");
_Static_assert(ANT_CELL >= 4u && ANT_CELL <= LCD_WIDTH && ANT_GRID <= 32u, "Invalid ANT_CELL");

void ant(void) {
    uint32_t rows[ANT_GRID];
    for (uint32_t i = 0; i < ANT_GRID; ++i) ((volatile uint32_t *)rows)[i] = 0u;

    uint32_t x = ANT_GRID / 2u, y = ANT_GRID / 2u, dir = 0u;

    key_init();
    if (!lcd_clear(LCD_WHITE)) return;

    while (1) {
        if (key_read_all()) return;

        // Read old color, flip cell, and turn.
        uint32_t mask = 1u << x;
        uint32_t row = rows[y], black = row & mask;
        rows[y] = row ^ mask;
        dir = (dir + (black ? 3u : 1u)) & 3u;

        // Rotate logical coordinates to match the mounted LCD.
        if (!lcd_fill_rect(ANT_OFFSET + y * ANT_CELL, LCD_HEIGHT - ANT_OFFSET - (x + 1u) * ANT_CELL, ANT_CELL, ANT_CELL, black ? LCD_WHITE : LCD_BLACK)) return;

        // Periodic boundary conditions.
        switch (dir) {
            case 0: y = y == 0u ? ANT_GRID - 1u : y - 1u; break;
            case 1: x = x == ANT_GRID - 1u ? 0u : x + 1u; break;
            case 2: y = y == ANT_GRID - 1u ? 0u : y + 1u; break;
            case 3: x = x == 0u ? ANT_GRID - 1u : x - 1u; break;
        }
    }
}*/