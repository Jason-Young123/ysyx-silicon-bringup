#include "lcd.h"
#include "key.h"
#include "seg.h"
#include "timer.h"

#define SNAKE_CELL_SIZE     6u
#define SNAKE_GRID_SIZE     21u
#define SNAKE_BOARD_SIZE    (SNAKE_GRID_SIZE * SNAKE_CELL_SIZE)
#define SNAKE_MARGIN        1u
#define SNAKE_STRIDE_SHIFT  5u
#define SNAKE_STRIDE        (1u << SNAKE_STRIDE_SHIFT)
#define SNAKE_GRID_MASK     (SNAKE_STRIDE - 1u)
#define SNAKE_CELLS         (SNAKE_STRIDE * SNAKE_STRIDE)
#define SNAKE_CELL_MASK     (SNAKE_CELLS - 1u)
#define SNAKE_BODY_SIZE     512u
#define SNAKE_BODY_MASK     (SNAKE_BODY_SIZE - 1u)
#define SNAKE_POLL_TICKS    (5u * TICKS_PER_MS)
#define SNAKE_DEBOUNCE      3u
#define SNAKE_MAX_LENGTH    ((SNAKE_GRID_SIZE - 2u) * (SNAKE_GRID_SIZE - 2u))
#define SNAKE_SPEED_LEVELS  10u
#define SNAKE_SPEED_FOOD    10u

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "Snake requires a 128x128 LCD");
_Static_assert(SNAKE_BODY_SIZE >= SNAKE_MAX_LENGTH, "Snake ring buffer too small");
_Static_assert(MTIME_HZ == 25000000u, "Speed table requires a 25 MHz timer");

// 250 ms / 1.1^level, in mtime ticks; no runtime division or multiplication.
static const uint32_t step_table[SNAKE_SPEED_LEVELS + 1u] = {
    6250000u, 5681818u, 5165289u, 4695718u, 4268834u, 3880758u,
    3527962u, 3207238u, 2915671u, 2650610u, 2409646u
};

// Encode cells using a 32-cell stride; unused cells and walls are occupied.
static uint16_t body[SNAKE_BODY_SIZE];
static uint8_t occupied[SNAKE_CELLS];
static const int8_t direction[4] = {1, (int8_t)SNAKE_STRIDE, -1, -(int8_t)SNAKE_STRIDE}; // R, D, L, U

// Board mounting requires this rotation (opposite to the previous version).
static inline bool snake_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint16_t color) {
    return lcd_fill_rect(y, LCD_HEIGHT - x - width, height, width, color);
}

static inline uint32_t snake_cell_pixel(uint32_t v) {
    return SNAKE_MARGIN + (v << 2) + (v << 1);
}

static inline bool snake_draw_cell(uint16_t cell, uint16_t color) {
    return snake_fill_rect(snake_cell_pixel(cell & SNAKE_GRID_MASK), snake_cell_pixel(cell >> SNAKE_STRIDE_SHIFT), SNAKE_CELL_SIZE, SNAKE_CELL_SIZE, color);
}

// Try random cells first; bounded scan guarantees termination near a full board.
static bool snake_spawn_food(uint32_t *rng, uint16_t *food) {
    uint16_t cell = 0u;
    for (uint32_t i = 0; i < 16u; ++i) {
        cell = (uint16_t)(timer_rand(rng) & SNAKE_CELL_MASK);
        if (!occupied[cell]) goto found;
    }
    for (uint32_t i = 0; i < SNAKE_CELLS; ++i, cell = (uint16_t)((cell + 1u) & SNAKE_CELL_MASK)) {
        if (!occupied[cell]) goto found;
    }
    return false;

found:
    *food = cell;
    return snake_draw_cell(cell, LCD_ORANGE);
}

// Original 5x7 bitmap font, scaled 2x; only rendered once, on game over.
static void snake_game_over(void) {
    static const char text[7][54] = {
        ".###...###..#...#.#####........###..#...#.#####.####.",
        "#...#.#...#.##.##.#...........#...#.#...#.#.....#...#",
        "#.....#...#.#.#.#.#...........#...#.#...#.#.....#...#",
        "#.###.#####.#.#.#.####........#...#.#...#.####..####.",
        "#...#.#...#.#...#.#...........#...#.#...#.#.....#.#..",
        "#...#.#...#.#...#.#...........#...#..#.#..#.....#..#.",
        ".###..#...#.#...#.#####........###....#...#####.#...#",
    };
    static uint32_t pixels[106]; // Rotated strip: 106 rows, 2 pixels per row.
    for (uint32_t y = 0; y < 7u; ++y) {
        for (uint32_t x = 0; x < 53u; ++x) {
            uint32_t color = text[y][x] == '#' ? LCD_PACK(LCD_RED, LCD_RED) : LCD_PACK(LCD_BLACK, LCD_BLACK);
            uint32_t offset = (52u - x) << 1;
            pixels[offset] = pixels[offset + 1u] = color;
        }
        if (!lcd_draw_rect(57u + (y << 1), 11u, 2u, 106u, pixels)) return;
    }
}

void snake(void) {
    key_init();
    seg_init();
    seg_display_deci(0u);
    if (!lcd_init()) return; // lcd_init already clears to black.

    // Center the 126x126 board, leaving a 1 px black margin on each side.
    const uint32_t lo = SNAKE_MARGIN, hi = SNAKE_MARGIN + SNAKE_BOARD_SIZE - SNAKE_CELL_SIZE;
    const uint32_t inner = SNAKE_BOARD_SIZE - 2u * SNAKE_CELL_SIZE;
    if (!snake_fill_rect(lo, lo, SNAKE_BOARD_SIZE, SNAKE_CELL_SIZE, LCD_BLUE) ||
        !snake_fill_rect(lo, hi, SNAKE_BOARD_SIZE, SNAKE_CELL_SIZE, LCD_BLUE) ||
        !snake_fill_rect(lo, lo + SNAKE_CELL_SIZE, SNAKE_CELL_SIZE, inner, LCD_BLUE) ||
        !snake_fill_rect(hi, lo + SNAKE_CELL_SIZE, SNAKE_CELL_SIZE, inner, LCD_BLUE)) return;

    for (uint32_t i = 0; i < SNAKE_CELLS; ++i) {
        uint32_t x = i & SNAKE_GRID_MASK, y = i >> SNAKE_STRIDE_SHIFT;
        occupied[i] = (uint8_t)(x == 0u || x >= SNAKE_GRID_SIZE - 1u || y == 0u || y >= SNAKE_GRID_SIZE - 1u);
    }

    // Initial snake: four cells, moving right in logical coordinates.
    const uint32_t start_x = SNAKE_GRID_SIZE / 2u - 4u, start_y = SNAKE_GRID_SIZE / 2u;
    uint16_t tail = 0u, head = 3u, food;
    uint8_t dir = 0u, speed_level = 0u, food_to_speedup = SNAKE_SPEED_FOOD;
    uint16_t length = 4u, score = 0u;
    uint32_t step_ticks = step_table[0];
    for (uint32_t i = 0; i < 4u; ++i) {
        body[i] = (uint16_t)((start_y << SNAKE_STRIDE_SHIFT) | (start_x + i));
        occupied[body[i]] = 1u;
    }
    if (!snake_fill_rect(snake_cell_pixel(start_x), snake_cell_pixel(start_y), 4u * SNAKE_CELL_SIZE, SNAKE_CELL_SIZE, LCD_GREEN)) return;

    uint32_t rng = timer_rand_init(mtime_read());
    if (!snake_spawn_food(&rng, &food)) return;

    uint8_t stable = key_read_all(), candidate = stable, samples = SNAKE_DEBOUNCE;
    uint32_t deadline = mtime_read() + step_ticks;

    for (;;) {
        // Poll both keys with one MMIO read. Debounce; at most one turn per step.
        bool turned = false;
        int32_t remaining;
        while ((remaining = (int32_t)(deadline - mtime_read())) > 0) {
            uint8_t keys = key_read_all();
            if (keys != candidate) {
                candidate = keys;
                samples = 1u;
            } else if (samples < SNAKE_DEBOUNCE) {
                if (++samples == SNAKE_DEBOUNCE) {
                    uint8_t pressed = candidate & (uint8_t)~stable;
                    stable = candidate;
                    if (!turned && (pressed == 1u || pressed == 2u)) {
                        dir = (uint8_t)((dir + (pressed == 1u ? 3u : 1u)) & 3u);
                        turned = true;
                    }
                }
            }
            timer_delay_ticks((uint32_t)remaining < SNAKE_POLL_TICKS ? (uint32_t)remaining : SNAKE_POLL_TICKS);
        }
        // Include rendering in the next step interval; avoid catch-up bursts.
        uint32_t step_start = mtime_read();

        uint16_t next = (uint16_t)(body[head] + direction[dir]);
        if (occupied[next]) break; // Strict collision: walls or any current body cell.

        bool ate = next == food;
        if (!ate) {
            uint16_t old = body[tail];
            tail = (uint16_t)((tail + 1u) & SNAKE_BODY_MASK);
            occupied[old] = 0u;
            if (!snake_draw_cell(old, LCD_BLACK)) return;
        }
        head = (uint16_t)((head + 1u) & SNAKE_BODY_MASK);
        body[head] = next;
        occupied[next] = 1u;
        if (!snake_draw_cell(next, LCD_GREEN)) return;

        if (ate) {
            seg_display_deci(++score);
            if (speed_level < SNAKE_SPEED_LEVELS && --food_to_speedup == 0u) {
                step_ticks = step_table[++speed_level];
                food_to_speedup = SNAKE_SPEED_FOOD;
            }
            if (++length == SNAKE_MAX_LENGTH) break; // Board full: stop successfully.
            if (!snake_spawn_food(&rng, &food)) return;
        }
        deadline = step_start + step_ticks;
    }

    snake_game_over();
}
