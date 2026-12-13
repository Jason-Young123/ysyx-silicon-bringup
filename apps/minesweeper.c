#include "app.h"
#include "key.h"
#include "timer.h"
#include "seg.h"
#include "ui.h"
#include "minesweeper_tiles.h"

// Beginner board, using the entire 108x108 playfield below the 20px HUD.
#define MS_SIDE          9u
#define MS_CELLS         81u
#define MS_MINES         10u
#define MS_SAFE          (MS_CELLS - MS_MINES)
#define MS_SIZE          12u
#define MS_X             10u
#define MS_Y             20u
#define MS_MINE          0x80u
#define MS_FLAG          0x40u
#define MS_OPEN          0x20u
#define MS_COUNT         0x0Fu
#define MS_POLL_MS       5u
#define MS_CHORD_MS      60u
#define MS_REPEAT_FIRST  250u
#define MS_REPEAT_MS     90u
#define MS_FLAG_MS       600u
#define MS_EXIT_MS       2000u
#define MS_TICKS(ms)     ((ms) * TICKS_PER_MS)

typedef enum { MS_NONE, MS_DOWN, MS_RIGHT, MS_REVEAL, MS_PLACE_FLAG, MS_EXIT } MsAction;
typedef enum { MS_PLAY, MS_WIN, MS_LOSE, MS_TERMINATED } MsResult;
typedef struct {
    uint8_t cells[MS_CELLS], opened, flags, x, y;
    bool generated;
} MsGame;
typedef struct {
    uint32_t at, chord_at;
    uint8_t raw, stable, samples, mode;
    bool acted;
    MsAction pending;
} MsInput;

static inline uint8_t ms_index(uint32_t x, uint32_t y) { return (uint8_t)((y << 3) + y + x); }
// Exact division by 9 for indices 0..80 using shifts/add/sub only (RV32E).
static inline uint32_t ms_row(uint32_t i) { return ((i << 6) - (i << 3) + i) >> 9; }
static inline uint32_t ms_col(uint32_t i, uint32_t y) { return i - (y << 3) - y; }
static inline uint32_t ms_px(uint32_t n) { return (n << 3) + (n << 2); }
static inline bool ms_due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

// Place mines at first reveal. Its entire 3x3 neighbourhood is safe.
static void ms_generate(MsGame *g, uint8_t first, uint32_t seed) {
    uint32_t rng = timer_rand_init(seed);
    int fy = (int)ms_row(first), fx = (int)ms_col(first, (uint32_t)fy);
    for (uint32_t placed = 0; placed < MS_MINES;) {
        uint32_t i = timer_rand(&rng) & 127u;
        if (i >= MS_CELLS || (g->cells[i] & MS_MINE)) continue;
        int y = (int)ms_row(i), x = (int)ms_col(i, (uint32_t)y);
        if (x >= fx - 1 && x <= fx + 1 && y >= fy - 1 && y <= fy + 1) continue;
        g->cells[i] |= MS_MINE;
        ++placed;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = x + dx, ny = y + dy;
                if ((unsigned)nx >= MS_SIDE || (unsigned)ny >= MS_SIDE || (!dx && !dy)) continue;
                ++g->cells[ms_index((unsigned)nx, (unsigned)ny)];
            }
        }
    }
    g->generated = true;
}

// Iterative flood fill. Mark on enqueue: each safe cell is queued at most once.
// The queue is also the dirty-cell list; no recursion, heap or second board.
static uint8_t ms_open(MsGame *g, uint8_t first, uint8_t queue[MS_CELLS]) {
    if (g->cells[first] & (MS_OPEN | MS_FLAG | MS_MINE)) return 0u;
    uint8_t tail = 1u;
    queue[0] = first;
    g->cells[first] |= MS_OPEN;
    for (uint8_t head = 0; head < tail; ++head) {
        uint8_t i = queue[head];
        if (g->cells[i] & MS_COUNT) continue;
        int y = (int)ms_row(i), x = (int)ms_col(i, (uint32_t)y);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = x + dx, ny = y + dy;
                if ((unsigned)nx >= MS_SIDE || (unsigned)ny >= MS_SIDE) continue;
                uint8_t n = ms_index((unsigned)nx, (unsigned)ny);
                if (g->cells[n] & (MS_OPEN | MS_FLAG | MS_MINE)) continue;
                g->cells[n] |= MS_OPEN;
                queue[tail++] = n;
            }
        }
    }
    g->opened += tail;
    return tail;
}

static bool ms_flag(MsGame *g, uint8_t i, bool place) {
    if (g->cells[i] & MS_OPEN) return false;
    if (place && !(g->cells[i] & MS_FLAG)) { g->cells[i] |= MS_FLAG; ++g->flags; return true; }
    if (!place && (g->cells[i] & MS_FLAG)) { g->cells[i] &= (uint8_t)~MS_FLAG; --g->flags; return true; }
    return false;
}

// A chord takes priority over a single-key tap. Flag/reveal commit on full
// release; crossing 3s exits immediately, with no preceding flag side-effect.
static MsAction ms_input(MsInput *in, uint8_t raw, uint32_t now) {
    if (raw != in->raw) { in->raw = raw; in->samples = 1u; }
    else if (in->samples < 3u && ++in->samples == 3u) in->stable = raw;
    uint8_t keys = in->stable;
    if (in->mode == 4u) {
        if (keys || raw) return MS_NONE;
        in->mode = 0u;
        return in->pending;
    }
    if (in->mode == 3u) {
        if (keys != 3u) {
            uint32_t duration = now - in->chord_at;
            in->pending = duration >= MS_TICKS(MS_EXIT_MS) ? MS_EXIT :
                          duration >= MS_TICKS(MS_FLAG_MS) ? MS_PLACE_FLAG : MS_REVEAL;
            if (keys || raw) { in->mode = 4u; return MS_NONE; }
            in->mode = 0u;
            return in->pending;
        }
        if (raw == 3u && now - in->chord_at >= MS_TICKS(MS_EXIT_MS)) return MS_EXIT;
        return MS_NONE;
    }
    if (keys == 3u) { in->mode = 3u; in->chord_at = now; return MS_NONE; }
    if (keys != in->mode) {
        uint8_t old = in->mode;
        bool tap = old && !in->acted && raw == keys;
        in->mode = keys; in->acted = false; in->at = now + MS_TICKS(MS_CHORD_MS);
        if (tap) return old == 1u ? MS_DOWN : MS_RIGHT;
    }
    if (keys && raw == keys && ms_due(now, in->at)) {
        in->at = now + MS_TICKS(in->acted ? MS_REPEAT_MS : MS_REPEAT_FIRST);
        in->acted = true;
        return keys == 1u ? MS_DOWN : MS_RIGHT;
    }
    return MS_NONE;
}

static void ms_move(MsGame *g, MsAction action) {
    if (action == MS_DOWN) { if (++g->y == MS_SIDE) g->y = 0u; }
    else if (action == MS_RIGHT) { if (++g->x == MS_SIDE) g->x = 0u; }
}

// Pre-rotated 12x12 RGB565 sprites: one synchronous LCD window per dirty cell.
static bool ms_tile(uint8_t i, uint8_t kind, bool selected) {
    uint32_t y = ms_row(i), x = ms_col(i, y);
    return lcd_draw_rect(MS_Y + ms_px(y), LCD_HEIGHT - MS_X - ms_px(x) - MS_SIZE,
                         MS_SIZE, MS_SIZE, ms_tiles[kind][selected]);
}

static bool ms_draw(const MsGame *g, uint8_t i, bool selected) {
    uint8_t c = g->cells[i];
    uint8_t tile = (c & MS_OPEN) ? (uint8_t)(MS_TILE_EMPTY + (c & MS_COUNT)) :
                   (c & MS_FLAG) ? MS_TILE_FLAG : MS_TILE_HIDDEN;
    return ms_tile(i, tile, selected);
}

static bool ms_hud(const MsGame *g) {
    char label[] = "F00/10";
    uint8_t n = g->flags;
    while (n >= 10u) { n -= 10u; ++label[1]; }
    label[2] += n;
    return ui_text(88u, 0u, 36u, label, UI_ACCENT, UI_BG, false);
}

static bool ms_frame(const MsGame *g) {
    if (!lcd_clear(UI_BG) || !ui_text(4u, 0u, 78u, "MINESWEEPER", UI_TEXT, UI_BG, false) ||
        !ui_text(4u, 10u, 120u, "K0 DOWN K1 RIGHT", UI_MUTED, UI_BG, true) || !ms_hud(g)) return false;
    for (uint8_t i = 0; i < MS_CELLS; ++i) if (!ms_draw(g, i, i == 0u)) return false;
    return true;
}

static void ms_result(const MsGame *g, MsResult result, uint8_t selected) {
    if (result == MS_LOSE || result == MS_WIN) {
        for (uint8_t i = 0; i < MS_CELLS; ++i) {
            uint8_t c = g->cells[i];
            if (c & MS_MINE) {
                uint8_t kind = result == MS_WIN || (c & MS_FLAG) ? MS_TILE_FLAG :
                               i == selected ? MS_TILE_EXPLODED : MS_TILE_MINE;
                if (!ms_tile(i, kind, false)) return;
            } else if (c & MS_FLAG) {
                if (!ms_tile(i, MS_TILE_WRONG, false)) return;
            }
        }
        // Briefly show the solution before overlaying the end card.
        timer_delay_ms(400u);
    }
    uint16_t accent = result == MS_WIN ? UI_ACCENT : result == MS_LOSE ? UI_ALERT : UI_MUTED;
    const char *detail = result == MS_WIN ? "YOU WIN" : result == MS_LOSE ? "YOU LOSE" : "MANUALLY TERMINATED";
    ui_fill(4u, 38u, 120u, 52u, UI_PANEL);
    ui_fill(4u, 38u, 120u, 2u, accent);
    ui_fill(4u, 89u, 120u, 1u, UI_LINE);
    ui_text(4u, 43u, 120u, "GAME OVER", accent, UI_PANEL, true);
    ui_text(4u, 58u, 120u, detail, UI_TEXT, UI_PANEL, true);
    ui_text(4u, 77u, 120u, "K0 REPLAY K1 MENU", UI_MUTED, UI_PANEL, true);
}

void minesweeper(void) {
    MsGame g = {0};
    MsInput in = {0};
    uint8_t queue[MS_CELLS];
    uint32_t second_at = 0u;
    uint16_t elapsed = 0u;
    key_init();
    seg_init();
    seg_display_deci(0u);
    if (!lcd_init() || !ms_frame(&g)) return;

    // The launcher consumes replay/menu gestures, but also guard standalone entry.
    while (key_read_all()) timer_delay_ms(MS_POLL_MS);
    for (;;) {
        uint32_t now = mtime_read();
        MsAction action = ms_input(&in, key_read_all(), now);
        uint8_t selected = ms_index(g.x, g.y);
        if (action == MS_EXIT) { ms_result(&g, MS_TERMINATED, selected); return; }
        if (action == MS_DOWN || action == MS_RIGHT) {
            ms_move(&g, action);
            if (!ms_draw(&g, selected, false) || !ms_draw(&g, ms_index(g.x, g.y), true)) return;
        } else if (action == MS_PLACE_FLAG) {
            if (ms_flag(&g, selected, true) && (!ms_draw(&g, selected, true) || !ms_hud(&g))) return;
        } else if (action == MS_REVEAL) {
            uint8_t c = g.cells[selected];
            if (c & MS_FLAG) {
                ms_flag(&g, selected, false);
                if (!ms_draw(&g, selected, true) || !ms_hud(&g)) return;
            } else if (!(c & MS_OPEN)) {
                if (!g.generated) {
                    uint32_t seed;
                    do { seed = mtime_read(); } while (!seed);
                    ms_generate(&g, selected, seed);
                    second_at = now + MTIME_HZ;
                }
                if (g.cells[selected] & MS_MINE) { ms_result(&g, MS_LOSE, selected); return; }
                uint8_t n = ms_open(&g, selected, queue);
                for (uint8_t i = 0; i < n; ++i) if (!ms_draw(&g, queue[i], queue[i] == selected)) return;
                if (g.opened == MS_SAFE) { ms_result(&g, MS_WIN, selected); return; }
            }
        }
        // Count elapsed seconds from the first reveal; unsigned MTIME wraps safely.
        now = mtime_read();
        if (g.generated && ms_due(now, second_at)) {
            do { second_at += MTIME_HZ; if (elapsed < 9999u) ++elapsed; } while (ms_due(now, second_at));
            seg_display_deci(elapsed);
        }
        timer_delay_ms(MS_POLL_MS);
    }
}
