#include "app.h"
#include "lcd.h"
#include "seg.h"
#include "key.h"
#include "timer.h"

#define LIFE_SIZE 64u
#define LIFE_CELL 2u
#define LIFE_DELAY_MS 100u
#define LIFE_PATTERN_COUNT 6u
#define KEY_RELEASE_TICKS (20u * TICKS_PER_MS)

typedef uint32_t LifeRow[2];
typedef struct {
    uint32_t release_tick;
    bool locked, releasing;
} LifeKey;

static const uint16_t colors[LIFE_PATTERN_COUNT] = {LCD_GREEN, LCD_CYAN, LCD_YELLOW, LCD_MAGENTA, LCD_ORANGE, LCD_WHITE};

// KEY1 has priority; KEY0 triggers once per press, rearmed after stable release.
static uint8_t life_keys(LifeKey *k) {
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

static inline __attribute__((always_inline)) void life_set(LifeRow *rows, uint32_t x, uint32_t y) {
    rows[y][x >> 5] |= 1u << (x & 31u);
}

static void life_seed(LifeRow *rows, uint32_t pattern) {
    for (uint32_t y = 0; y < LIFE_SIZE; ++y) {
        ((volatile uint32_t *)rows[y])[0] = 0u;
        ((volatile uint32_t *)rows[y])[1] = 0u;
    }

    if (pattern == 0u) { // Gosper glider gun: 36 cells, period 30.
        static const uint8_t gun[][2] = {
            {24,0},{22,1},{24,1},{12,2},{13,2},{20,2},{21,2},{34,2},{35,2},
            {11,3},{15,3},{20,3},{21,3},{34,3},{35,3},{0,4},{1,4},{10,4},{16,4},{20,4},{21,4},
            {0,5},{1,5},{10,5},{14,5},{16,5},{17,5},{22,5},{24,5},{10,6},{16,6},{24,6},{11,7},{15,7},{12,8},{13,8}
        };
        for (uint32_t i = 0; i < sizeof(gun) / sizeof(gun[0]); ++i) life_set(rows, gun[i][0] + 4u, gun[i][1] + 6u);
    } else if (pattern == 1u) { // Four pulsars, period 3.
        for (uint32_t cy = 16; cy < 64; cy += 32) {
            for (uint32_t cx = 16; cx < 64; cx += 32) {
                for (int32_t d = 2; d <= 4; ++d) {
                    for (int32_t s = -1; s <= 1; s += 2) {
                        for (int32_t t = -1; t <= 1; t += 2) {
                            life_set(rows, cx + s * d, cy + t * 6);
                            life_set(rows, cx + s * d, cy + t);
                            life_set(rows, cx + t * 6, cy + s * d);
                            life_set(rows, cx + t, cy + s * d);
                        }
                    }
                }
            }
        }
    } else if (pattern == 2u) { // R-pentomino.
        rows[30][0] = 1u << 31;
        rows[30][1] = 1u;
        rows[31][0] = 3u << 30;
        rows[32][0] = 1u << 31;
    } else if (pattern == 3u) { // Acorn, seven-cell methuselah.
        rows[30][0] = 1u << 28;
        rows[31][0] = 1u << 30;
        rows[32][0] = (3u << 27);
        rows[32][1] = 3u; // x=32,33
        rows[32][0] |= 1u << 31;
    } else if (pattern == 4u) { // Deterministic random soup, centered 32 x 32 patch.
        uint32_t rng = timer_rand_init(0x1234u);
        for (uint32_t y = 16; y < 48; ++y) {
            uint32_t a = timer_rand(&rng), b = timer_rand(&rng);
            uint32_t v = a & b; // approximately 25% live cells
            rows[y][0] = v << 16;
            rows[y][1] = v >> 16;
        }
    } else { // Diehard: 7 cells, extinction at generation 130.
        rows[24][1] = 1u << 2;       // (34,24)
        rows[25][0] = 3u << 28;      // (28,25), (29,25)
        rows[26][0] = 1u << 29;      // (29,26)
        rows[26][1] = 7u << 1;       // (33,26), (34,26), (35,26)
    }
}

// Eight bit-parallel neighbor masks; zero outside the board.
static inline __attribute__((always_inline)) uint32_t life_next(uint32_t a, uint32_t b, uint32_t c, uint32_t aa, uint32_t bb, uint32_t cc, bool high) {
    uint32_t ones = 0u, twos = 0u, fours = 0u;
#define ADD(v) do { uint32_t bits = (v), carry = ones & bits; ones ^= bits; fours ^= twos & carry; twos ^= carry; } while (0)
#define LEFT(v, other) (((v) << 1) | (high ? (other) >> 31 : 0u))
#define RIGHT(v, other) (((v) >> 1) | (high ? 0u : (other) << 31))
    ADD(LEFT(a, aa)); ADD(a); ADD(RIGHT(a, aa));
    ADD(LEFT(b, bb));         ADD(RIGHT(b, bb));
    ADD(LEFT(c, cc)); ADD(c); ADD(RIGHT(c, cc));
#undef RIGHT
#undef LEFT
#undef ADD
    return (twos & ~fours) & (ones | b);
}

static uint8_t life_step(LifeKey *keys, LifeRow *cur, LifeRow *dst) {
    static const uint32_t zero[2] = {0u, 0u};
    for (uint32_t y = 0; y < LIFE_SIZE; ++y) {
        uint8_t action = life_keys(keys);
        if (action) return action;
        const uint32_t *a = y ? cur[y - 1u] : zero, *b = cur[y], *c = y + 1u < LIFE_SIZE ? cur[y + 1u] : zero;
        dst[y][0] = life_next(a[0], b[0], c[0], a[1], b[1], c[1], false);
        dst[y][1] = life_next(a[1], b[1], c[1], a[0], b[0], c[0], true);
    }
    return 0u;
}

// Merge adjacent changed cells of the same color into one LCD write.
static uint8_t life_draw(LifeKey *keys, uint32_t y, uint32_t x, uint32_t old, uint32_t now, uint16_t color) {
    uint32_t diff = old ^ now;
    while (diff) {
        if (!(diff & 1u)) { ++x; diff >>= 1; now >>= 1; continue; }
        uint8_t action = life_keys(keys);
        if (action) return action;
        uint32_t run = 0u, on = now & 1u;
        do { ++run; diff >>= 1; now >>= 1; } while ((diff & 1u) && (now & 1u) == on);
        if (!lcd_fill_rect(y << 1, LCD_HEIGHT - ((x + run) << 1), LIFE_CELL, run << 1, on ? color : LCD_BLACK)) return 3u;
        x += run;
    }
    return 0u;
}

// P01 ... P06, digit 3 is blank; segment P = a,b,e,f,g.
static void life_label(uint32_t pattern) {
    seg_write_byte(SEG_DIGIT_3, 0u);
    seg_write_byte(SEG_DIGIT_2, 0x73u);
    seg_write_char(SEG_DIGIT_1, '0');
    seg_write_char(SEG_DIGIT_0, (char)('1' + pattern));
}

// Shared centered text renderer, 5x7 column font at 2x scale.
static bool life_text(const uint8_t *letters, uint32_t count, uint32_t y) {
    static const uint8_t glyph[15][5] = {
        {0x7F,0x41,0x41,0x22,0x1C}, {0,0x41,0x7F,0x41,0}, {0x46,0x49,0x49,0x49,0x31},
        {0x7F,0x09,0x09,0x09,0x06}, {0x7F,0x40,0x40,0x40,0x40}, {0x7E,0x11,0x11,0x11,0x7E},
        {0x07,0x08,0x70,0x08,0x07}, {0x3E,0x41,0x41,0x41,0x3E}, {0x1F,0x20,0x40,0x20,0x1F},
        {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x19,0x29,0x46},
        {0x63,0x14,0x08,0x14,0x63}, {0x01,0x01,0x7F,0x01,0x01}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x22}
    }; // D I S P L A Y O V E R X T N C
    uint32_t pixels[70], x = 65u - ((count << 2) + (count << 1));
    for (uint32_t i = 0; i < count; ++i, x += 12u) {
        uint32_t *p = pixels;
        for (uint32_t col = 5; col; --col) {
            for (uint32_t rep = 0; rep < 2; ++rep) {
                uint32_t bits = glyph[letters[i]][col - 1u];
                for (uint32_t r = 0; r < 7; ++r, bits >>= 1) *p++ = bits & 1u ? LCD_PACK(LCD_RED, LCD_RED) : 0u;
            }
        }
        if (!lcd_draw_rect(y, LCD_HEIGHT - x - 10u, 14u, 10u, pixels)) return false;
    }
    return true;
}

static void life_over(void) {
    static const uint8_t display[] = {0,1,2,3,4,5,6}, over[] = {7,8,9,10};
    if (!lcd_fill_rect(40u, 12u, 48u, 104u, LCD_BLACK)) return;
    if (!life_text(display, 7u, 46u) || !life_text(over, 4u, 68u)) return;
    timer_delay_ms(800u);
}

void conway(void) {
    LifeRow rows[LIFE_SIZE], next[LIFE_SIZE], *cur = rows, *dst = next;
    LifeKey keys = {0u, false, false};
    uint32_t pattern = 0u;
    uint8_t action;

    key_init();
    seg_init();

    for (;;) {
        life_seed(cur, pattern);
        life_label(pattern);
        if (!lcd_clear(LCD_BLACK)) return;
        bool initial = true;

        for (;;) {
            action = life_keys(&keys);
            if (action) break;
            if (!initial && (action = life_step(&keys, cur, dst))) break;

            uint32_t alive = 0u;
            for (uint32_t y = 0; y < LIFE_SIZE && !action; ++y) {
                action = life_keys(&keys);
                for (uint32_t w = 0; w < 2u && !action; ++w) {
                    uint32_t now = initial ? cur[y][w] : dst[y][w];
                    alive |= now;
                    action = life_draw(&keys, y, w << 5, initial ? 0u : cur[y][w], now, colors[pattern]);
                }
            }
            if (action) break;
            if (!initial) { LifeRow *tmp = cur; cur = dst; dst = tmp; }
            initial = false;

            if (!alive) { // All cells are dead: draw once, then wait for input.
                static const uint8_t extinct[] = {9,11,12,1,13,14,12};
                if (!life_text(extinct, 7u, 57u)) return;
                while (!(action = life_keys(&keys))) timer_delay_ms(5u);
                break;
            }

            for (uint32_t ms = 0; ms < LIFE_DELAY_MS; ms += 5u) {
                action = life_keys(&keys);
                if (action) break;
                timer_delay_ms(5u);
            }
            if (action) break;
        }

        if (action == 3u) return; // LCD timeout
        if (action == 2u) { life_over(); return; }
        if (++pattern == LIFE_PATTERN_COUNT) pattern = 0u;
    }
}
