#include "lcd.h"
#include "key.h"
#include "seg.h"
#include "led.h"
#include "timer.h"
#include "ui.h"
#include "tetris_tiles.h"

#define TET_W             10
#define TET_H             20
#define TET_FULL          0x03FFu
#define TET_CELL          6u
#define TET_X             4u
#define TET_Y             4u
#define TET_NEXT_X        87u
#define TET_NEXT_Y        26u
#define TET_MAX_LEVEL     15u
#define TET_LEVEL_LINES   10u
#define TET_SCORE_MAX     9999999u
#define TET_LINES_MAX     9999u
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
// Classic Nintendo-style line-clear points, multiplied by the displayed level
// (displayed level 1 corresponds to classic level 0). Line-clear-only variant; soft drop changes speed only.
static const uint16_t bonus[5] = {0u, 40u, 100u, 300u, 1200u};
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

static bool frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    return ui_fill(x - 2u, y - 2u, w + 4u, 2u, UI_LINE) &&
           ui_fill(x - 2u, y + h, w + 4u, 2u, UI_LINE) &&
           ui_fill(x - 2u, y, 2u, h, UI_LINE) &&
           ui_fill(x + w, y, 2u, h, UI_LINE) &&
           ui_fill(x, y, w, h, UI_FIELD);
}

// Empty runs retain the fast uniform-color path. Colored hot runs use prepacked
// strips: at most one LCD window for a run of an active tetromino (<=4 cells).
static bool paint_run(uint32_t x, uint32_t y, uint32_t n, uint8_t color) {
    if (!color) return ui_fill(x, y, px6(n), TET_CELL, UI_FIELD);
    const uint32_t *tile = tet_tiles[color - 1u];
    while (n) {
        uint32_t count = n > 4u ? 4u : n, w = px6(count);
        if (!lcd_draw_rect(y, LCD_HEIGHT - x - w, TET_CELL, w, tile)) return false;
        n -= count;
        x += w;
    }
    return true;
}

static bool paint_bits(uint32_t bits, uint32_t x0, uint32_t y, uint8_t color) {
    uint32_t x = 0u;
    while (bits) {
        if (!(bits & 1u)) { bits >>= 1; ++x; continue; }
        uint32_t start = x;
        do { bits >>= 1; ++x; } while (bits & 1u);
        if (!paint_run(x0 + px6(start), y, x - start, color)) return false;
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
    uint8_t color = p->kind + 1u;
    for (int y = lo; y < hi; ++y) {
        uint32_t a = mask_at(old, p->x, y - p->y), b = mask_at(next, nx, y - ny);
        if (a == b) continue;
        uint32_t py = TET_Y + px6((uint32_t)y);
        if (!paint_bits(a & ~b, TET_X, py, 0u) || !paint_bits(b & ~a, TET_X, py, color)) return false;
    }
    p->x = nx; p->y = ny; p->rot = nr;
    return true;
}

static __attribute__((noinline)) bool rotate_piece(Piece *p) {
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
    if (!ui_fill(TET_NEXT_X, TET_NEXT_Y, 24u, 24u, UI_FIELD)) return false;
    uint32_t shape = shapes[kind][0], x0 = TET_NEXT_X + (kind > 1u ? 3u : 0u), y0 = TET_NEXT_Y + (kind == 0u ? 3u : 6u);
    for (uint32_t y = 0; shape; shape >>= 4, ++y) {
        if (!paint_bits(shape & 15u, x0, y0 + px6(y), kind + 1u)) return false;
    }
    return true;
}

static bool draw_spawn(const Piece *p) {
    uint32_t shape = shapes[p->kind][0];
    for (int y = p->y; shape; shape >>= 4, ++y) {
        if (!paint_bits(shifted(shape & 15u, p->x), TET_X, TET_Y + px6((uint32_t)y), p->kind + 1u)) return false;
    }
    return true;
}

static __attribute__((noinline)) bool lock_piece(const Piece *p) {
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
        } while (x < TET_W && cells[dst][x] != color && (src < 0 ? 0u : cells[src][x]) == color);
        if (!paint_run(TET_X + px6(start), TET_Y + px6((uint32_t)dst), x - start, color)) return false;
    }
    rows[dst] = new_mask;
    return true;
}

static __attribute__((noinline)) bool clear_lines(uint8_t *count) {
    int dst = TET_H - 1;
    *count = 0u;
    for (int src = TET_H - 1; src >= 0; --src) {
        if (rows[src] == TET_FULL) { ++*count; continue; }
        if (!replace_row(dst--, src)) return false;
    }
    while (dst >= 0) if (!replace_row(dst--, -1)) return false;
    return true;
}

static __attribute__((noinline, cold)) bool hud_frame(void) {
    return ui_fill(70u, 2u, 56u, 124u, UI_PANEL) &&
           ui_text(72u, 3u, 52u, "TETRIS", UI_ACCENT, UI_PANEL, true) &&
           ui_text(72u, 15u, 52u, "NEXT", UI_MUTED, UI_PANEL, true) &&
           frame(TET_NEXT_X, TET_NEXT_Y, 24u, 24u) &&
           ui_fill(73u, 54u, 50u, 1u, UI_LINE) &&
           ui_text(74u, 56u, 48u, "SCORE", UI_MUTED, UI_PANEL, false) &&
           ui_fill(73u, 79u, 50u, 1u, UI_LINE) &&
           ui_text(74u, 82u, 30u, "LEVEL", UI_MUTED, UI_PANEL, false) &&
           ui_text(74u, 96u, 48u, "LINES", UI_MUTED, UI_PANEL, false);
}

// Update only changed counters. SEG displays total score, saturated at 9999.
static bool scoreboard(uint32_t level, uint32_t score, uint32_t lines, uint32_t *shown_score, uint32_t *shown_level, uint32_t *shown_lines) {
    if (score != *shown_score) {
        if (!ui_number(74u, 66u, 7u, score, UI_TEXT, UI_PANEL)) return false;
        *shown_score = score;
        seg_display_deci((uint16_t)(score > 9999u ? 9999u : score));
    }
    if (level != *shown_level) {
        if (!ui_number(110u, 82u, 2u, level, UI_ACCENT, UI_PANEL)) return false;
        *shown_level = level;
    }
    if (lines != *shown_lines) {
        if (!ui_number(74u, 107u, 4u, lines, UI_TEXT, UI_PANEL)) return false;
        *shown_lines = lines;
    }
    return true;
}

static inline void add_score(uint32_t *score, uint32_t points) {
    uint32_t updated = *score + points;
    *score = updated > TET_SCORE_MAX ? TET_SCORE_MAX : updated;
}

// Award at the old level, then promote every ten cleared lines. Score never resets.
static __attribute__((noinline)) bool score_clear(uint8_t *level, uint32_t *score, uint32_t *total_lines, uint8_t *level_lines, uint8_t cleared) {
    if (cleared == 0u || cleared > 4u) return false;
    uint32_t base = bonus[cleared], lv = *level;
    // Four-bit level multiplier, avoiding compiler-generated __mulsi3.
    uint32_t points = (lv & 1u ? base : 0u) + (lv & 2u ? base << 1 : 0u) + (lv & 4u ? base << 2 : 0u) + (lv & 8u ? base << 3 : 0u);
    add_score(score, points);
    uint32_t sum = *total_lines + cleared;
    *total_lines = sum > TET_LINES_MAX ? TET_LINES_MAX : sum;
    if (*level == TET_MAX_LEVEL) return false;
    *level_lines += cleared;
    if (*level_lines < TET_LEVEL_LINES) return false;
    *level_lines -= TET_LEVEL_LINES;
    ++*level;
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

void tetris(void) {
    key_init();
    seg_init();
    if (led_init() != ECOS_OK) return;
    led_set(0u, 0u);
    if (!lcd_init()) return;
    if (!lcd_clear(UI_BG) || !frame(TET_X, TET_Y, 60u, 120u) || !hud_frame()) return;
    for (uint32_t y = 0; y < TET_H; ++y) {
        rows[y] = 0u;
        for (uint32_t x = 0; x < TET_W; ++x) cells[y][x] = 0u;
    }

    uint8_t level = 1u, level_lines = 0u;
    uint32_t score = 0u, lines = 0u;
    uint32_t shown_score = UINT32_MAX, shown_level = UINT32_MAX, shown_lines = UINT32_MAX;
    uint8_t blink_edges = 0u;
    uint32_t blink_at = 0u;
    bool soft = false;
    Input input = {0};
    rng = timer_rand_init(mtime_read());
    bag_left = 0u;
    Piece p = {3, 0, next_kind(), 0u};
    uint8_t next = next_kind();
    if (!scoreboard(level, score, lines, &shown_score, &shown_level, &shown_lines)) return;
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
                    if (score_clear(&level, &score, &lines, &level_lines, cleared)) {
                        // Nonblocking three flashes (three ON/OFF pairs).
                        if (!blink_edges) blink_at = mtime_read();
                        blink_edges += 6u;
                    }
                    if (!scoreboard(level, score, lines, &shown_score, &shown_level, &shown_lines)) break;
                }

                p = (Piece){3, 0, next, 0u};
                if (!fits(shapes[p.kind][0], p.x, p.y)) {
                    (void)ui_end_card("GAME OVER", score);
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
