#include "lcd.h"
#include "key.h"
#include "seg.h"
#include "timer.h"
#include "ui.h"

#define SNAKE_CELL_SIZE     5u
#define SNAKE_TILE_SIZE     4u
#define SNAKE_GRID_SIZE     21u
#define SNAKE_BOARD_SIZE    (SNAKE_GRID_SIZE * SNAKE_CELL_SIZE)
#define SNAKE_X             11u
#define SNAKE_Y             21u
#define SNAKE_BODY_COLOR    LCD_RGB565(54, 193, 131)
#define SNAKE_HEAD_COLOR    LCD_RGB565(129, 248, 175)
#define SNAKE_FOOD_COLOR    LCD_RGB565(255, 159, 93)
#define SNAKE_STRIDE_SHIFT  5u
#define SNAKE_STRIDE        (1u << SNAKE_STRIDE_SHIFT)
#define SNAKE_GRID_MASK     (SNAKE_STRIDE - 1u)
#define SNAKE_CELLS         (SNAKE_STRIDE * SNAKE_STRIDE)
#define SNAKE_CELL_MASK     (SNAKE_CELLS - 1u)
#define SNAKE_BODY_SIZE     512u
#define SNAKE_BODY_MASK     (SNAKE_BODY_SIZE - 1u)
#define SNAKE_POLL_TICKS    (5u * TICKS_PER_MS)
#define SNAKE_DEBOUNCE      3u
#define SNAKE_EXIT_TICKS    (2000u * TICKS_PER_MS)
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

// Same 19x19 playable grid; use 5px cells to leave room for the HUD.
// Each tile occupies 4x4, leaving a permanent one-pixel gutter.
static inline uint32_t snake_cell_pixel(uint32_t v) { return (v << 2) + v; }

static inline bool snake_draw_cell(uint16_t cell, uint16_t color) {
    return ui_fill(SNAKE_X + snake_cell_pixel(cell & SNAKE_GRID_MASK), SNAKE_Y + snake_cell_pixel(cell >> SNAKE_STRIDE_SHIFT), SNAKE_TILE_SIZE, SNAKE_TILE_SIZE, color);
}

// Prepacked 4x4 head sprites in physical order; two eyes point in the direction of travel.
#define H SNAKE_HEAD_COLOR
#define E UI_BG
#define P(a,b) LCD_PACK(a,b)
static const uint32_t head_tiles[4][8] = {
    {P(H,E), P(E,H), P(H,H), P(H,H), P(H,H), P(H,H), P(H,H), P(H,H)}, // R
    {P(H,H), P(H,H), P(H,H), P(H,E), P(H,H), P(H,E), P(H,H), P(H,H)}, // D
    {P(H,H), P(H,H), P(H,H), P(H,H), P(H,H), P(H,H), P(H,E), P(E,H)}, // L
    {P(H,H), P(H,H), P(E,H), P(H,H), P(E,H), P(H,H), P(H,H), P(H,H)}  // U
};
#undef H
#undef E
static const uint32_t food_tile[8] = {
    P(UI_FIELD,SNAKE_FOOD_COLOR), P(SNAKE_FOOD_COLOR,UI_FIELD),
    P(SNAKE_FOOD_COLOR,UI_TEXT), P(SNAKE_FOOD_COLOR,SNAKE_FOOD_COLOR),
    P(SNAKE_FOOD_COLOR,SNAKE_FOOD_COLOR), P(SNAKE_FOOD_COLOR,SNAKE_FOOD_COLOR),
    P(UI_FIELD,SNAKE_FOOD_COLOR), P(SNAKE_FOOD_COLOR,UI_FIELD)
};
#undef P

static inline bool snake_draw_tile(uint16_t cell, const uint32_t *tile) {
    uint32_t x = SNAKE_X + snake_cell_pixel(cell & SNAKE_GRID_MASK), y = SNAKE_Y + snake_cell_pixel(cell >> SNAKE_STRIDE_SHIFT);
    return lcd_draw_rect(y, LCD_HEIGHT - x - SNAKE_TILE_SIZE, SNAKE_TILE_SIZE, SNAKE_TILE_SIZE, tile);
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
    return snake_draw_tile(cell, food_tile);
}

static bool snake_hud(void) {
    return ui_fill(0u, 0u, 128u, 20u, UI_PANEL) &&
           ui_text(4u, 0u, 36u, "SNAKE", UI_ACCENT, UI_PANEL, false) &&
           ui_text(43u, 0u, 18u, "PTS", UI_MUTED, UI_PANEL, false) &&
           ui_text(89u, 0u, 12u, "LV", UI_MUTED, UI_PANEL, false) &&
           ui_text(4u, 10u, 120u, "K0 LEFT  K1 RIGHT", UI_MUTED, UI_PANEL, true);
}

// Cold initialization outside the movement loop.
static __attribute__((noinline, cold)) bool snake_frame(void) {
    return lcd_clear(UI_BG) && snake_hud() &&
           ui_number(64u, 0u, 3u, 0u, UI_TEXT, UI_PANEL) &&
           ui_number(108u, 0u, 2u, 1u, UI_ACCENT, UI_PANEL) &&
           ui_fill(SNAKE_X + 4u, SNAKE_Y + 4u, SNAKE_BOARD_SIZE - 8u, 1u, UI_LINE) &&
           ui_fill(SNAKE_X + 4u, SNAKE_Y + SNAKE_BOARD_SIZE - 5u, SNAKE_BOARD_SIZE - 8u, 1u, UI_LINE) &&
           ui_fill(SNAKE_X + 4u, SNAKE_Y + 5u, 1u, SNAKE_BOARD_SIZE - 10u, UI_LINE) &&
           ui_fill(SNAKE_X + SNAKE_BOARD_SIZE - 5u, SNAKE_Y + 5u, 1u, SNAKE_BOARD_SIZE - 10u, UI_LINE) &&
           ui_fill(SNAKE_X + SNAKE_CELL_SIZE, SNAKE_Y + SNAKE_CELL_SIZE, SNAKE_BOARD_SIZE - 2u * SNAKE_CELL_SIZE, SNAKE_BOARD_SIZE - 2u * SNAKE_CELL_SIZE, UI_FIELD);
}

void snake(void) {
    key_init();
    seg_init();
    seg_display_deci(0u);
    if (!lcd_init()) return; // lcd_init already clears to black.

    if (!snake_frame()) return;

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
    for (uint32_t i = 0; i < 3u; ++i) if (!snake_draw_cell(body[i], SNAKE_BODY_COLOR)) return;
    if (!snake_draw_tile(body[head], head_tiles[dir])) return;

    uint32_t rng = timer_rand_init(mtime_read());
    if (!snake_spawn_food(&rng, &food)) return;

    uint8_t stable = key_read_all(), candidate = stable, samples = SNAKE_DEBOUNCE;
    uint32_t deadline = mtime_read() + step_ticks, chord_at = 0u;
    bool chord = false;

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
                    if (!chord && !turned && (pressed == 1u || pressed == 2u)) {
                        dir = (uint8_t)((dir + (pressed == 1u ? 3u : 1u)) & 3u);
                        turned = true;
                    }
                }
            }
            if (keys == 3u) {
                uint32_t now = mtime_read();
                if (!chord) { chord = true; chord_at = now; }
                else if (now - chord_at >= SNAKE_EXIT_TICKS) goto game_over;
                // Keep the snake stationary during the exit gesture.
                deadline = now + step_ticks;
            } else if (chord) {
                chord = false;
                // Releasing just one key must not cause a turn.
                stable = candidate = keys; samples = SNAKE_DEBOUNCE;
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
            if (!snake_draw_cell(old, UI_FIELD)) return;
        }
        if (!snake_draw_cell(body[head], SNAKE_BODY_COLOR)) return;
        head = (uint16_t)((head + 1u) & SNAKE_BODY_MASK);
        body[head] = next;
        occupied[next] = 1u;
        if (!snake_draw_tile(next, head_tiles[dir])) return;

        if (ate) {
            seg_display_deci(++score);
            if (!ui_number(64u, 0u, 3u, score, UI_TEXT, UI_PANEL)) return;
            if (speed_level < SNAKE_SPEED_LEVELS && --food_to_speedup == 0u) {
                step_ticks = step_table[++speed_level];
                food_to_speedup = SNAKE_SPEED_FOOD;
                if (!ui_number(108u, 0u, 2u, speed_level + 1u, UI_ACCENT, UI_PANEL)) return;
            }
            if (++length == SNAKE_MAX_LENGTH) break; // Board full: stop successfully.
            if (!snake_spawn_food(&rng, &food)) return;
        }
        deadline = step_start + step_ticks;
    }

game_over:
    (void)ui_end_card(length == SNAKE_MAX_LENGTH ? "BOARD CLEAR" : "GAME OVER", score);
}
