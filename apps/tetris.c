#include "lcd.h"
#include "key.h"
#include "seg.h"
#include "led.h"
#include "timer.h"

#define TET_W             10
#define TET_H             20
#define TET_FULL          0x03FFu
#define TET_CELL          6u
#define TET_X             10u
#define TET_Y             4u
#define TET_NEXT_X        88u
#define TET_NEXT_Y        8u
#define TET_MAX_LEVEL     15u
#define TET_LEVEL_LINES   10u
#define TET_POLL_MS       5u
#define TET_CHORD_MS      30u
#define TET_LONG_MS       250u
#define TET_REPEAT_FIRST  180u
#define TET_REPEAT_MS     85u
#define TET_SOFT_MS       60u
#define TET_BLINK_MS      100u
#define TET_TICKS(ms)     ((uint32_t)(ms) * TICKS_PER_MS)

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Requires 128x128 LCD");

// One nibble per row, LSB = leftmost cell. Order: I, O, T, S, Z, J, L.
static const uint16_t shapes[7][4] = {
    {0x00F0u, 0x4444u, 0x0F00u, 0x2222u},
    {0x0066u, 0x0066u, 0x0066u, 0x0066u},
    {0x0072u, 0x0262u, 0x0270u, 0x0232u},
    {0x0036u, 0x0462u, 0x0360u, 0x0231u},
    {0x0063u, 0x0264u, 0x0630u, 0x0132u},
    {0x0071u, 0x0226u, 0x0470u, 0x0322u},
    {0x0074u, 0x0622u, 0x0170u, 0x0223u}
};
static const uint16_t palette[8] = {
    LCD_BLACK, LCD_CYAN, LCD_YELLOW, LCD_PURPLE, LCD_GREEN, LCD_RED, LCD_BLUE, LCD_ORANGE
};
static const uint8_t bonus[5] = {0u, 1u, 3u, 5u, 8u};
static const uint32_t gravity[TET_MAX_LEVEL] = {
    TET_TICKS(800), TET_TICKS(700), TET_TICKS(600), TET_TICKS(520), TET_TICKS(450),
    TET_TICKS(390), TET_TICKS(340), TET_TICKS(290), TET_TICKS(250), TET_TICKS(210),
    TET_TICKS(175), TET_TICKS(145), TET_TICKS(120), TET_TICKS(100), TET_TICKS(80)
};

// Occupancy for collision; colors only for locked cells. 16-byte row stride.
static uint16_t rows[TET_H];
static uint8_t cells[TET_H][16];
static uint8_t bag[7], bag_left;
static uint32_t rng;

typedef struct {
    int x, y;
    uint8_t kind, rot;
} Piece;

typedef enum { ACT_NONE, ACT_LEFT, ACT_RIGHT, ACT_ROTATE, ACT_SOFT_ON, ACT_SOFT_OFF } Action;
typedef struct {
    uint8_t raw, stable, samples, mode;
    bool acted, soft;
    uint32_t at;
} Input;

static inline bool due(uint32_t now, uint32_t deadline) {
    return (int32_t)(now - deadline) >= 0;
}

static inline uint32_t px6(uint32_t n) {
    return (n << 2) + (n << 1);
}

// Same corrected LCD orientation as snake.c.
static inline bool fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - w, h, w, color);
}

static bool frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return fill(x - 2u, y - 2u, w + 4u, 2u, LCD_GRAY) &&
           fill(x - 2u, y + h, w + 4u, 2u, LCD_GRAY) &&
           fill(x - 2u, y, 2u, h, LCD_GRAY) &&
           fill(x + w, y, 2u, h, LCD_GRAY);
}

// Draw contiguous runs of equal-color cells with one LCD transaction per run.
static bool paint_bits(uint32_t bits, uint32_t x0, uint32_t y, uint16_t color) {
    uint32_t x = 0u;
    while (bits) {
        if (!(bits & 1u)) { bits >>= 1; ++x; continue; }
        uint32_t start = x;
        do { bits >>= 1; ++x; } while (bits & 1u);
        if (!fill(x0 + px6(start), y, px6(x - start), TET_CELL, color)) return false;
    }
    return true;
}

// Shift one local row into the board. Only call on a valid piece.
static inline uint32_t shifted(uint32_t bits, int x) {
    return x >= 0 ? bits << (uint32_t)x : bits >> (uint32_t)-x;
}

static bool fits(uint32_t shape, int x, int y) {
    if (x < -3 || x >= TET_W) return false;
    for (; shape; shape >>= 4, ++y) {
        uint32_t bits = shape & 15u;
        if (!bits) continue;
        if (y < 0 || y >= TET_H) return false;
        if (x < 0 && (bits & ((1u << (uint32_t)-x) - 1u))) return false;
        uint32_t mask = shifted(bits, x);
        if ((mask & ~TET_FULL) || (rows[y] & mask)) return false;
    }
    return true;
}

static inline uint32_t mask_at(uint32_t shape, int x, int rel_y) {
    if ((unsigned)rel_y >= 4u) return 0u;
    return shifted((shape >> ((uint32_t)rel_y << 2)) & 15u, x);
}

// Compare old/new masks, preserving overlap; no framebuffer or field redraw.
static bool move_piece(Piece *p, int nx, int ny, uint8_t nr) {
    uint32_t old = shapes[p->kind][p->rot], next = shapes[p->kind][nr];
    int lo = p->y < ny ? p->y : ny, hi = (p->y > ny ? p->y : ny) + 4;
    uint16_t color = palette[p->kind + 1u];
    for (int y = lo; y < hi; ++y) {
        uint32_t a = mask_at(old, p->x, y - p->y), b = mask_at(next, nx, y - ny);
        if (a == b) continue;
        uint32_t py = TET_Y + px6((uint32_t)y);
        if (!paint_bits(a & ~b, TET_X, py, LCD_BLACK) || !paint_bits(b & ~a, TET_X, py, color)) return false;
    }
    p->x = nx; p->y = ny; p->rot = nr;
    return true;
}

static bool rotate_piece(Piece *p) {
    if (p->kind == 1u) return true; // O does not rotate.
    uint8_t nr = (p->rot + 1u) & 3u;
    uint32_t shape = shapes[p->kind][nr];
    static const int8_t kick[] = {0, -1, 1, -2, 2};
    // Small horizontal kicks, then a one-cell floor kick. Not full SRS.
    for (uint32_t lift = 0; lift <= 1u; ++lift) {
        for (uint32_t k = 0; k < sizeof(kick); ++k) {
            int nx = p->x + kick[k], ny = p->y - (int)lift;
            if (fits(shape, nx, ny)) return move_piece(p, nx, ny, nr);
        }
    }
    return true;
}

// Seven-bag selection; bounded range by rejection rather than modulo/division.
static uint8_t next_kind(void) {
    if (!bag_left) {
        for (uint32_t i = 0; i < 7u; ++i) bag[i] = (uint8_t)i;
        bag_left = 7u;
    }
    uint32_t i;
    do { i = timer_rand(&rng) & 7u; } while (i >= bag_left);
    uint8_t kind = bag[i];
    bag[i] = bag[--bag_left];
    return kind;
}

static bool preview(uint8_t kind) {
    if (!fill(TET_NEXT_X, TET_NEXT_Y, 24u, 24u, LCD_BLACK)) return false;
    uint32_t shape = shapes[kind][0];
    for (uint32_t y = 0; shape; shape >>= 4, ++y) {
        if (!paint_bits(shape & 15u, TET_NEXT_X, TET_NEXT_Y + px6(y), palette[kind + 1u])) return false;
    }
    return true;
}

static bool draw_spawn(const Piece *p) {
    uint32_t shape = shapes[p->kind][0];
    for (int y = p->y; shape; shape >>= 4, ++y) {
        if (!paint_bits(shifted(shape & 15u, p->x), TET_X, TET_Y + px6((uint32_t)y), palette[p->kind + 1u])) return false;
    }
    return true;
}

static bool lock_piece(const Piece *p) {
    bool full = false;
    uint32_t shape = shapes[p->kind][p->rot];
    for (int y = p->y; shape; shape >>= 4, ++y) {
        uint32_t bits = shifted(shape & 15u, p->x);
        if (!bits) continue;
        rows[y] |= (uint16_t)bits;
        if (rows[y] == TET_FULL) full = true;
        for (uint32_t x = 0; bits; bits >>= 1, ++x) if (bits & 1u) cells[y][x] = p->kind + 1u;
    }
    return full;
}

// Copy a row down (or clear it), drawing only runs whose color changed.
static bool replace_row(int dst, int src) {
    if (dst == src) return true;
    uint16_t new_mask = src < 0 ? 0u : rows[src];
    if (!(rows[dst] | new_mask)) return true;
    uint32_t x = 0u;
    while (x < TET_W) {
        uint8_t color = src < 0 ? 0u : cells[src][x];
        if (cells[dst][x] == color) { ++x; continue; }
        uint32_t start = x;
        do {
            cells[dst][x++] = color;
        } while (x < TET_W && (src < 0 ? 0u : cells[src][x]) == color);
        if (!fill(TET_X + px6(start), TET_Y + px6((uint32_t)dst), px6(x - start), TET_CELL, palette[color])) return false;
    }
    rows[dst] = new_mask;
    return true;
}

static bool clear_lines(uint8_t *count) {
    int dst = TET_H - 1;
    *count = 0u;
    for (int src = TET_H - 1; src >= 0; --src) {
        if (rows[src] == TET_FULL) { ++*count; continue; }
        if (!replace_row(dst--, src)) return false;
    }
    while (dst >= 0) if (!replace_row(dst--, -1)) return false;
    return true;
}

// SEG3/2 = level, SEG1/0 = level score; display in decimal in one transaction group.
static void scoreboard(uint32_t level, uint32_t score) {
    seg_display_deci((uint16_t)((level << 6) + (level << 5) + (level << 2) + score));
}

// Score a clear at the old level; reset its points on promotion.
static bool score_clear(uint8_t *level, uint8_t *score, uint8_t *lines, uint8_t cleared) {
    uint32_t updated = (uint32_t)*score + bonus[cleared];
    *score = (uint8_t)(updated > 99u ? 99u : updated);
    if (*level == TET_MAX_LEVEL) return false;
    *lines += cleared;
    if (*lines < TET_LEVEL_LINES) return false;
    *lines -= TET_LEVEL_LINES;
    ++*level;
    *score = 0u;
    return true;
}

// Debounce and interpret one gesture at a time. After a chord, wait for BOTH keys to release.
static Action poll_input(Input *in, uint32_t now) {
    uint8_t raw = key_read_all();
    if (raw != in->raw) { in->raw = raw; in->samples = 1u; }
    else if (in->samples < 3u && ++in->samples == 3u) in->stable = raw;
    uint8_t keys = in->stable;
    if (in->mode == 4u) {
        if (!keys) in->mode = 0u;
        return ACT_NONE;
    }
    if (in->mode == 3u) {
        if (keys != 3u) {
            in->mode = keys ? 4u : 0u;
            return in->soft ? ACT_SOFT_OFF : ACT_ROTATE;
        }
        if (!in->soft && due(now, in->at)) { in->soft = true; return ACT_SOFT_ON; }
        return ACT_NONE;
    }
    if (keys == 3u) {
        in->mode = 3u; in->soft = false; in->at = now + TET_TICKS(TET_LONG_MS);
        return ACT_NONE;
    }
    if (keys != in->mode) {
        uint8_t old = in->mode;
        bool tap = old && !in->acted;
        in->mode = keys; in->acted = false; in->at = now + TET_TICKS(TET_CHORD_MS);
        if (tap) return old == 1u ? ACT_LEFT : ACT_RIGHT;
    }
    if (keys && in->raw == keys && due(now, in->at)) {
        in->at = now + (in->acted ? TET_TICKS(TET_REPEAT_MS) : TET_TICKS(TET_REPEAT_FIRST));
        in->acted = true;
        return keys == 1u ? ACT_LEFT : ACT_RIGHT;
    }
    return ACT_NONE;
}

static void blink_tick(uint8_t *edges, uint32_t *at, uint32_t now) {
    if (*edges && due(now, *at)) {
        led_set(0u, (uint8_t)((*edges & 1u) == 0u));
        --*edges;
        *at = now + TET_TICKS(TET_BLINK_MS);
    }
}

static void game_over(void) {
    static const char text[7][54] = {
        ".###...###..#...#.#####........###..#...#.#####.####.",
        "#...#.#...#.##.##.#...........#...#.#...#.#.....#...#",
        "#.....#...#.#.#.#.#...........#...#.#...#.#.....#...#",
        "#.###.#####.#.#.#.####........#...#.#...#.####..####.",
        "#...#.#...#.#...#.#...........#...#.#...#.#.....#.#..",
        "#...#.#...#.#...#.#...........#...#..#.#..#.....#..#.",
        ".###..#...#.#...#.#####........###....#...#####.#...#"
    };
    static uint32_t pixels[106];
    for (uint32_t y = 0; y < 7u; ++y) {
        for (uint32_t x = 0; x < 53u; ++x) {
            uint32_t color = text[y][x] == '#' ? LCD_PACK(LCD_RED, LCD_RED) : 0u;
            uint32_t offset = (52u - x) << 1;
            pixels[offset] = pixels[offset + 1u] = color;
        }
        if (!lcd_draw_rect(57u + (y << 1), 11u, 2u, 106u, pixels)) return;
    }
}

void tetris(void) {
    key_init();
    seg_init();
    if (led_init() != ECOS_OK) return;
    led_set(0u, 0u);
    if (!lcd_init()) return;
    if (!frame(TET_X, TET_Y, 60u, 120u) || !frame(TET_NEXT_X, TET_NEXT_Y, 24u, 24u)) return;
    for (uint32_t y = 0; y < TET_H; ++y) {
        rows[y] = 0u;
        for (uint32_t x = 0; x < TET_W; ++x) cells[y][x] = 0u;
    }

    uint8_t level = 1u, score = 0u, lines = 0u;
    uint8_t blink_edges = 0u;
    uint32_t blink_at = 0u;
    bool soft = false;
    Input input = {0};
    rng = timer_rand_init(mtime_read());
    bag_left = 0u;
    Piece p = {3, 0, next_kind(), 0u};
    uint8_t next = next_kind();
    scoreboard(level, score);
    if (!draw_spawn(&p) || !preview(next)) return;
    uint32_t fall_at = mtime_read() + gravity[0];

    for (;;) {
        uint32_t now = mtime_read();
        blink_tick(&blink_edges, &blink_at, now);

        Action action = poll_input(&input, now);
        if (action == ACT_LEFT || action == ACT_RIGHT) {
            int nx = p.x + (action == ACT_LEFT ? -1 : 1);
            if (fits(shapes[p.kind][p.rot], nx, p.y) && !move_piece(&p, nx, p.y, p.rot)) break;
        } else if (action == ACT_ROTATE) {
            if (!rotate_piece(&p)) break;
        } else if (action == ACT_SOFT_ON) {
            soft = true; fall_at = now;
        } else if (action == ACT_SOFT_OFF) {
            soft = false; fall_at = now + gravity[level - 1u];
        }

        now = mtime_read();
        if (due(now, fall_at)) {
            if (fits(shapes[p.kind][p.rot], p.x, p.y + 1)) {
                if (!move_piece(&p, p.x, p.y + 1, p.rot)) break;
            } else {
                if (lock_piece(&p)) {
                    uint8_t cleared;
                    if (!clear_lines(&cleared)) break;
                    if (score_clear(&level, &score, &lines, cleared)) {
                        // Nonblocking three flashes (three ON/OFF pairs).
                        if (!blink_edges) blink_at = mtime_read();
                        blink_edges += 6u;
                    }
                    scoreboard(level, score);
                }

                p = (Piece){3, 0, next, 0u};
                if (!fits(shapes[p.kind][0], p.x, p.y)) {
                    game_over();
                    // Finish a pending LED notification before returning.
                    while (blink_edges) {
                        blink_tick(&blink_edges, &blink_at, mtime_read());
                        timer_delay_ms(TET_POLL_MS);
                    }
                    return;
                }
                next = next_kind();
                if (!draw_spawn(&p) || !preview(next)) break;
            }
            // Restart after rendering; never catch up in a burst.
            fall_at = mtime_read() + (soft ? TET_TICKS(TET_SOFT_MS) : gravity[level - 1u]);
        }
        timer_delay_ms(TET_POLL_MS);
    }
    led_set(0u, 0u); // LCD transport failure.
}
