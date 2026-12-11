#include "app.h"
#include "key.h"
#include "timer.h"
#include "seg.h"
#include "ui.h"
#include "shooter_tiles.h"

// 16 x 14 cells, 8px each; 16px HUD. No framebuffer or floating point.
#define SH_W          16u
#define SH_H          14u
#define SH_BOTTOM     (SH_H - 1u)
#define SH_INACTIVE   255u
#define SH_PLAYER_MAX 6u
#define SH_ENEMY_MAX  7u
#define SH_HOSTILE_MAX 6u
#define SH_LEVEL_MAX  8u
#define SH_FRAME_MS   70u
#define SH_POLL_MS    5u
#define SH_EXIT_MS    1000u
#define SH_SCORE_MAX  99999u

typedef struct { uint8_t x, y; } ShCell;
typedef struct { uint8_t x, y, kind, reserved; } ShEnemy;
typedef struct {
    ShCell shots[SH_PLAYER_MAX], hostile[SH_HOSTILE_MAX];
    ShEnemy enemies[SH_ENEMY_MAX];
    uint32_t rng, score;
    uint8_t x, level, kills, shot_at, enemy_at, spawn_at, hostile_at, spawn_kind;
} ShGame;
typedef struct {
    uint32_t used[SH_H];
    uint8_t cells[SH_H][SH_W];
} ShView;
typedef struct {
    uint32_t chord_at;
    uint8_t raw, stable, samples, pending;
    bool chord;
} ShInput;

// In units of SH_FRAME_MS. Movement and spawns ramp independently.
static const uint8_t sh_enemy_period[SH_LEVEL_MAX] = {6,5,5,4,4,3,3,2};
static const uint8_t sh_spawn_period[SH_LEVEL_MAX] = {13,12,11,10,9,8,7,6};
static const uint8_t sh_hostile_period[SH_LEVEL_MAX] = {16,15,14,12,11,10,9,8};

static inline bool sh_due(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

// A short tap is retained until the next simulation tick; a held key repeats.
static bool sh_input(ShInput *in, uint32_t now) {
    uint8_t k = key_read_all();
    if (k != in->raw) { in->raw = k; in->samples = 1u; }
    else if (in->samples < 3u && ++in->samples == 3u) {
        in->stable = k;
        if (k == 1u || k == 2u) in->pending = k;
        if (k == 3u) in->pending = 0u;
    }
    if (in->stable != 3u || k != 3u) { in->chord = false; return false; }
    if (!in->chord) { in->chord = true; in->chord_at = now; }
    return now - in->chord_at >= SH_EXIT_MS * TICKS_PER_MS;
}

static void sh_init(ShGame *g, uint32_t seed) {
    g->rng = timer_rand_init(seed); g->score = 0u; g->x = 7u; g->level = 1u; g->kills = 0u;
    g->shot_at = 1u; g->enemy_at = 6u; g->spawn_at = 1u; g->hostile_at = 16u; g->spawn_kind = 0u;
    for (uint32_t i = 0; i < SH_PLAYER_MAX; ++i) g->shots[i] = (ShCell){0u, SH_INACTIVE};
    for (uint32_t i = 0; i < SH_HOSTILE_MAX; ++i) g->hostile[i] = (ShCell){0u, SH_INACTIVE};
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i) g->enemies[i] = (ShEnemy){0u, SH_INACTIVE, 0u, 0u};
}

static inline bool sh_player_hit(const ShGame *g) {
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i)
        if (g->enemies[i].y == SH_BOTTOM && g->enemies[i].x == g->x) return true;
    for (uint32_t i = 0; i < SH_HOSTILE_MAX; ++i)
        if (g->hostile[i].y == SH_BOTTOM && g->hostile[i].x == g->x) return true;
    return false;
}

static void sh_kill(ShGame *g) {
    if (g->score <= SH_SCORE_MAX - 100u) g->score += 100u;
    else g->score = SH_SCORE_MAX;
    if (g->level < SH_LEVEL_MAX && ++g->kills == 5u) { ++g->level; g->kills = 0u; }
}

// A player shot destroys an enemy; asteroids absorb shots and remain hazardous.
static bool sh_hit_enemy(ShGame *g, uint8_t x, uint8_t y) {
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i) {
        ShEnemy *e = &g->enemies[i];
        if (e->y != y || e->x != x) continue;
        if (e->kind == SH_TILE_ENEMY) { e->y = SH_INACTIVE; sh_kill(g); }
        return true;
    }
    return false;
}

static void sh_shoot(ShGame *g) {
    for (uint32_t i = 0; i < SH_PLAYER_MAX; ++i) {
        if (g->shots[i].y != SH_INACTIVE) continue;
        uint8_t y = SH_BOTTOM - 1u;
        if (!sh_hit_enemy(g, g->x, y)) g->shots[i] = (ShCell){g->x, y};
        return;
    }
}

static void sh_spawn(ShGame *g) {
    uint8_t x = (uint8_t)(timer_rand(&g->rng) & 15u);
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i)
        if (g->enemies[i].y == 0u && g->enemies[i].x == x) return;
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i) {
        if (g->enemies[i].y != SH_INACTIVE) continue;
        uint8_t kind = SH_TILE_ENEMY;
        if (++g->spawn_kind == 3u) { g->spawn_kind = 0u; kind = SH_TILE_ROCK; }
        // Can spawn directly into a shot on the top row.
        for (uint32_t j = 0; j < SH_PLAYER_MAX; ++j) {
            ShCell *b = &g->shots[j];
            if (b->y == 0u && b->x == x) {
                b->y = SH_INACTIVE;
                if (kind == SH_TILE_ENEMY) { sh_kill(g); return; }
                break;
            }
        }
        g->enemies[i] = (ShEnemy){x, 0u, kind, 0u};
        return;
    }
}

static void sh_enemy_fire(ShGame *g) {
    // Bounded cyclic scan, no modulo/division.
    uint32_t start = timer_rand(&g->rng) & 7u;
    if (start >= SH_ENEMY_MAX) start = 0u;
    for (uint32_t n = 0, i = start; n < SH_ENEMY_MAX; ++n, i = i + 1u == SH_ENEMY_MAX ? 0u : i + 1u) {
        ShEnemy *e = &g->enemies[i];
        if (e->y >= SH_BOTTOM || e->kind != SH_TILE_ENEMY) continue;
        for (uint32_t j = 0; j < SH_HOSTILE_MAX; ++j) {
            if (g->hostile[j].y != SH_INACTIVE) continue;
            g->hostile[j] = (ShCell){e->x, (uint8_t)(e->y + 1u)};
            return;
        }
        return;
    }
}

// Check collisions before and after each moving class so cells cannot pass through.
static bool sh_step(ShGame *g, uint8_t move) {
    if (move == 1u && g->x) --g->x;
    else if (move == 2u && g->x + 1u < SH_W) ++g->x;
    if (sh_player_hit(g)) return false;

    for (uint32_t i = 0; i < SH_PLAYER_MAX; ++i) {
        ShCell *b = &g->shots[i];
        if (b->y == SH_INACTIVE) continue;
        if (b->y == 0u) { b->y = SH_INACTIVE; continue; }
        --b->y;
        if (sh_hit_enemy(g, b->x, b->y)) b->y = SH_INACTIVE;
    }
    if (--g->shot_at == 0u) { g->shot_at = 3u; sh_shoot(g); }

    if (--g->enemy_at == 0u) {
        g->enemy_at = sh_enemy_period[g->level - 1u];
        for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i) {
            ShEnemy *e = &g->enemies[i];
            if (e->y == SH_INACTIVE) continue;
            if (e->y == SH_BOTTOM) { e->y = SH_INACTIVE; continue; }
            ++e->y;
            if (e->y == SH_BOTTOM && e->x == g->x) return false;
            for (uint32_t j = 0; j < SH_PLAYER_MAX; ++j) {
                ShCell *b = &g->shots[j];
                if (b->y != e->y || b->x != e->x) continue;
                b->y = SH_INACTIVE;
                if (e->kind == SH_TILE_ENEMY) { e->y = SH_INACTIVE; sh_kill(g); }
                break;
            }
        }
    }

    for (uint32_t i = 0; i < SH_HOSTILE_MAX; ++i) {
        ShCell *b = &g->hostile[i];
        if (b->y == SH_INACTIVE) continue;
        if (b->y == SH_BOTTOM) { b->y = SH_INACTIVE; continue; }
        ++b->y;
        if (b->y == SH_BOTTOM && b->x == g->x) return false;
    }
    if (--g->spawn_at == 0u) { g->spawn_at = sh_spawn_period[g->level - 1u]; sh_spawn(g); }
    if (--g->hostile_at == 0u) { g->hostile_at = sh_hostile_period[g->level - 1u]; sh_enemy_fire(g); }
    return !sh_player_hit(g);
}

static inline void sh_stamp(ShView *v, uint8_t x, uint8_t y, uint8_t kind) {
    if (y >= SH_H) return;
    v->used[y] |= 1u << x;
    v->cells[y][x] = kind;
}

static bool sh_render(const ShGame *g, const ShView *old, ShView *next) {
    for (uint32_t y = 0; y < SH_H; ++y) next->used[y] = 0u;
    for (uint32_t i = 0; i < SH_PLAYER_MAX; ++i) sh_stamp(next, g->shots[i].x, g->shots[i].y, SH_TILE_SHOT);
    for (uint32_t i = 0; i < SH_HOSTILE_MAX; ++i) sh_stamp(next, g->hostile[i].x, g->hostile[i].y, SH_TILE_HOSTILE);
    for (uint32_t i = 0; i < SH_ENEMY_MAX; ++i) sh_stamp(next, g->enemies[i].x, g->enemies[i].y, g->enemies[i].kind);
    sh_stamp(next, g->x, SH_BOTTOM, SH_TILE_SHIP);

    for (uint32_t y = 0; y < SH_H; ++y) {
        uint32_t a = old->used[y], b = next->used[y], bits = a | b;
        uint32_t py = 16u + (y << 3);
        for (uint32_t x = 0; bits; ++x, bits >>= 1, a >>= 1, b >>= 1) {
            if (!(bits & 1u)) continue;
            uint8_t kind = (b & 1u) ? next->cells[y][x] : 0u;
            if ((a & 1u) && old->cells[y][x] == kind) continue;
            if (!kind) { if (!ui_fill(x << 3, py, 8u, 8u, UI_FIELD)) return false; }
            else if (!lcd_draw_rect(py, LCD_HEIGHT - ((x + 1u) << 3), 8u, 8u, shooter_tiles[kind - 1u])) return false;
        }
    }
    return true;
}

static bool sh_hud(uint32_t score, uint8_t level, uint32_t *shown_score, uint8_t *shown_level) {
    if (*shown_score != score) {
        if (!ui_number(63u, 2u, 5u, score, UI_TEXT, UI_PANEL)) return false;
        seg_display_deci((uint16_t)(score > 9999u ? 9999u : score));
        *shown_score = score;
    }
    if (*shown_level != level) {
        if (!ui_number(116u, 2u, 1u, level, UI_ACCENT, UI_PANEL)) return false;
        *shown_level = level;
    }
    return true;
}

void space_shooter(void) {
    key_init(); seg_init();
    if (!lcd_init() || !lcd_clear(UI_FIELD) ||
        !ui_fill(0u, 0u, 128u, 15u, UI_PANEL) || !ui_fill(0u, 15u, 128u, 1u, UI_LINE) ||
        !ui_text(4u, 2u, 30u, "SPACE", UI_ACCENT, UI_PANEL, false) ||
        !ui_text(40u, 2u, 18u, "PTS", UI_MUTED, UI_PANEL, false) ||
        !ui_text(102u, 2u, 12u, "LV", UI_MUTED, UI_PANEL, false)) return;

    ShGame game;
    ShView views[2], *old = &views[0], *next = &views[1];
    ShInput in = {0};
    sh_init(&game, mtime_read());
    for (uint32_t y = 0; y < SH_H; ++y) old->used[y] = 0u;
    uint32_t shown_score = UINT32_MAX;
    uint8_t shown_level = 0u;
    if (!sh_hud(game.score, game.level, &shown_score, &shown_level) || !sh_render(&game, old, next)) return;
    ShView *tmp = old; old = next; next = tmp;
    uint32_t deadline = mtime_read() + SH_FRAME_MS * TICKS_PER_MS;

    for (;;) {
        uint32_t now = mtime_read();
        if (sh_input(&in, now)) break;
        if (!sh_due(now, deadline)) { timer_delay_ms(SH_POLL_MS); continue; }
        uint8_t move = in.stable == 3u ? 0u : (in.pending ? in.pending : in.stable);
        in.pending = 0u;
        if (!sh_step(&game, move)) break;
        if (!sh_render(&game, old, next) || !sh_hud(game.score, game.level, &shown_score, &shown_level)) return;
        tmp = old; old = next; next = tmp;
        // Include rendering time in the budget; no catch-up bursts.
        deadline = now + SH_FRAME_MS * TICKS_PER_MS;
        if (sh_due(mtime_read(), deadline)) deadline = mtime_read() + SH_POLL_MS * TICKS_PER_MS;
    }
    (void)ui_end_card("GAME OVER", game.score);
    // The shared launcher waits for release and one fresh key press.
}
