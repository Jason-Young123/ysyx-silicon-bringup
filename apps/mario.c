#include "lcd.h"
#include "key.h"
#include "timer.h"
#include "seg.h"

// Original retro platformer, 32 independent courses; physical LCD orientation preserved.
#define MARIO_LIVES    5u
#define FRAME_MS       65u
#define POLL_MS        5u
#define TILE_SHIFT     4
#define TILE_SIZE      (1 << TILE_SHIFT)
#define GRID           8
#define GROUND         112
#define PLAYER_W       16
#define PLAYER_H       16
#define BIG_H          24
#define DOUBLE_TAP_MS  280u
#define TAP_MAX_MS     180u
#define STAR_FRAMES    123u // Approx. 8s at the target frame rate.
#define MAX_ITEMS      8
#define MAX_SHOTS      4
#define SPRITE_COUNT   (1 + MAX_ENEMIES + MAX_ITEMS + MAX_SHOTS)
#define PLAYER_SPEED   3
#define JUMP_V         (-152)
#define GRAVITY        10
#define FALL_MAX       128
#define SHORT_JUMP_V   (-86)
#define CAMERA_ANCHOR  40
#define CAMERA_STEP    8 // Half a tile: 2-3 motion frames per background update.
#define CAMERA_MIN_MS  120u // Throttle background redraw independently of actor motion.
#define MAX_COLS       112
#define ENTRY_COLS     5u
#define EXIT_COLS      5u
#define MAX_ENEMIES    26
#define WORLD_COUNT    8u
#define STAGE_COUNT    4u
#define RESPAWN_GRACE  24u

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "128x128 LCD required");
_Static_assert(CAMERA_STEP == 8, "Half-tile renderer requires an 8px camera step");
_Static_assert(MARIO_LIVES > 0 && MARIO_LIVES <= 99, "MARIO_LIVES must be in 1..99");

enum Tile { T_SKY, T_CLOUD, T_HILL, T_REEDS, T_GROUND, T_STONE, T_CRATE, T_POWER, T_SPENT, T_COLUMN, T_COIN, T_GEM, T_GOAL, T_HUD, T_COINHUD, T_LIFEHUD, T_GEMHUD, T_DIGIT0, T_DIGIT1, T_DIGIT2, T_DIGIT3, T_DIGIT4, T_DIGIT5, T_DIGIT6, T_DIGIT7, T_DIGIT8, T_DIGIT9, T_ABYSS, TILE_COUNT };
// 4-bit art indices, two words per logical row. Expanded once per course.
static const uint32_t tile_art[TILE_COUNT][32] = {
    { // SKY
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u
    },
    { // CLOUD
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x11100000u, 0x00000011u, 0x11100000u, 0x00000011u,
        0x11100000u, 0x00000011u, 0xEEEEE000u, 0x000011EEu, 0xEEEEE000u, 0x011111EEu, 0x11111000u, 0x01111111u,
        0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u,
        0x11111111u, 0x11111111u, 0x11111111u, 0x11111111u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u
    },
    { // HILL
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x20000000u, 0x00000002u,
        0x22000000u, 0x00000022u, 0x32200000u, 0x00000223u, 0x33220000u, 0x00002233u, 0x33322000u, 0x00022333u,
        0x33332200u, 0x00223333u, 0x33333220u, 0x02233333u, 0x33333322u, 0x22333333u, 0x33333332u, 0x23333333u
    },
    { // REEDS
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000330u, 0x00000330u, 0x00000330u, 0x00000330u, 0x00002222u, 0x00002222u, 0x00002222u, 0x00002222u,
        0x03300330u, 0x03300330u, 0x03300330u, 0x03300330u, 0x22220330u, 0x22220330u, 0x22220330u, 0x22220330u
    },
    { // GROUND
        0x22222222u, 0x22222222u, 0x22222222u, 0x22222222u, 0x33333333u, 0x33333333u, 0x33333333u, 0x33333333u,
        0x44444455u, 0x44444455u, 0x44444455u, 0x44444455u, 0x44444444u, 0x44444444u, 0x44444444u, 0x44444444u,
        0x66554444u, 0x66554444u, 0x66554444u, 0x66554444u, 0x44444444u, 0x44444444u, 0x44444444u, 0x44444444u,
        0x44446644u, 0x44446644u, 0x44446644u, 0x44446644u, 0x44444444u, 0x44444444u, 0x66666666u, 0x66666666u
    },
    { // STONE
        0x66666666u, 0x66666666u, 0x11111116u, 0x61111111u, 0x11111116u, 0x61111111u, 0x77777116u, 0x67766777u,
        0x77777116u, 0x67766677u, 0x77777116u, 0x67776667u, 0x77777116u, 0x67777666u, 0x67777116u, 0x67777766u,
        0x66777116u, 0x67777776u, 0x66677116u, 0x67777777u, 0x76667116u, 0x67777777u, 0x77666116u, 0x67666777u,
        0x77766116u, 0x67666777u, 0x77777116u, 0x67666777u, 0x77777116u, 0x67777777u, 0x66666666u, 0x66666666u
    },
    { // CRATE
        0xAAAAAAAAu, 0xAAAAAAAAu, 0x5555599Au, 0xA9955555u, 0x5555599Au, 0xA9955555u, 0x4444455Au, 0xA5544444u,
        0x4455455Au, 0xA5555444u, 0x4555455Au, 0xA5555544u, 0x5554455Au, 0xA5545554u, 0x5544455Au, 0xA5544555u,
        0x5444455Au, 0xA5544455u, 0x5544455Au, 0xA5544555u, 0x5554455Au, 0xA5545554u, 0x4555455Au, 0xA5555544u,
        0x4455455Au, 0xA5555444u, 0x5555599Au, 0xA9955555u, 0x5555599Au, 0xA9955555u, 0xAAAAAAAAu, 0xAAAAAAAAu
    },
    { // POWER: question block
        0xAAAAAAAAu, 0xAAAAAAAAu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xEEBBBBBAu, 0xABBBBBEEu,
        0xBEEBBBBAu, 0xABBBBEEBu, 0xBBBBBBBAu, 0xABBBBEEBu, 0xBBBBBBBAu, 0xABBBBBEEu, 0xEBBBBBBAu, 0xABBBBBBEu,
        0xEBBBBBBAu, 0xABBBBBBEu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xEBBBBBBAu, 0xABBBBBBEu, 0xBBBBBBBAu, 0xABBBBBBBu,
        0xBBBBBBBAu, 0xABBBBBBBu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xAAAAAAAAu, 0xAAAAAAAAu,
    },
    { // SPENT
        0x66666666u, 0x66666666u, 0x77777776u, 0x67777777u, 0x77777776u, 0x67777777u, 0x66666776u, 0x67766666u,
        0x66666776u, 0x67766666u, 0x66666776u, 0x67766666u, 0x77666776u, 0x67766677u, 0x77666776u, 0x67766677u,
        0x77666776u, 0x67766677u, 0x77666776u, 0x67766677u, 0x66666776u, 0x67766666u, 0x66666776u, 0x67766666u,
        0x66666776u, 0x67766666u, 0x77777776u, 0x67777777u, 0x77777776u, 0x67777777u, 0x66666666u, 0x66666666u
    },
    { // COLUMN
        0x77777777u, 0x77777777u, 0x77777777u, 0x77777777u, 0x77777777u, 0x77777777u, 0x3322233Au, 0xA3663333u,
        0xAAAAAA3Au, 0xA3AAAAAAu, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u,
        0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u,
        0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u, 0x3322233Au, 0xA3663333u
    },
    { // COIN
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x88000000u, 0x00000088u, 0x88880000u, 0x00008888u,
        0x99880000u, 0x00008899u, 0x89880000u, 0x00008898u, 0x89880000u, 0x00008898u, 0x89880000u, 0x00008898u,
        0x89880000u, 0x00008898u, 0x89880000u, 0x00008898u, 0x89880000u, 0x00008898u, 0x99880000u, 0x00008899u,
        0x88880000u, 0x00008888u, 0x88000000u, 0x00000088u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u
    },
    { // GEM
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0xC0000000u, 0x0000000Cu, 0xCB000000u, 0x000000BCu,
        0xCBB00000u, 0x00000BBCu, 0xCBBB0000u, 0x0000BBBCu, 0xCBBBB000u, 0x000BBBBCu, 0xCBBBBB00u, 0x00BBBBBCu,
        0xCBBBBB00u, 0x00BBBBBCu, 0xCBBBB000u, 0x000BBBBCu, 0xCBBB0000u, 0x0000BBBCu, 0xCBB00000u, 0x00000BBCu,
        0xCB000000u, 0x000000BCu, 0xC0000000u, 0x0000000Cu, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u
    },
    { // GOAL
        0x00000000u, 0x00000000u, 0xAAAAAAA0u, 0x0AAAAAAAu, 0xAAAAAAA0u, 0x0AAAAAAAu, 0xBBBBBAA0u, 0x0AABBBBBu,
        0xBBBBBAA0u, 0x0AABBBBBu, 0xDDDBBAA0u, 0x0AABBDDDu, 0xCDDBBAA0u, 0x0AABBDDCu, 0xCDDBBAA0u, 0x0AABBDDCu,
        0xCDDBBAA0u, 0x0AABBDDCu, 0xCDDBBAA0u, 0x0AABBDDCu, 0xDDDBBAA0u, 0x0AABBDDDu, 0xDDDBBAA0u, 0x0AABBDDDu,
        0xDDDBBAA0u, 0x0AABBDDDu, 0xDDDBBAA0u, 0x0AABBDDDu, 0xDDDBBAA0u, 0x0AABBDDDu, 0xDDDBBAA0u, 0x0AABBDDDu
    },
    { // HUD
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu,
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu,
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu,
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // COINHUD
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0x8888DDDDu, 0xDDDD8888u, 0x8888DDDDu, 0xDDDD8888u,
        0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u,
        0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u, 0x9988DDDDu, 0xDDDD8899u,
        0x8888DDDDu, 0xDDDD8888u, 0x8888DDDDu, 0xDDDD8888u, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // LIFEHUD
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDFFFFDDDu, 0xDDDFFFFDu, 0xDFFFFDDDu, 0xDDDFFFFDu,
        0xFFFFFFFDu, 0xDFFFFFFFu, 0xFFFFFFFDu, 0xDFFFFFFFu, 0xFFFFFFFDu, 0xDFFFFFFFu, 0xFFFFFFFDu, 0xDFFFFFFFu,
        0xFFFFFDDDu, 0xDDDFFFFFu, 0xFFFFFDDDu, 0xDDDFFFFFu, 0xFFFDDDDDu, 0xDDDDDFFFu, 0xFFFDDDDDu, 0xDDDDDFFFu,
        0xFDDDDDDDu, 0xDDDDDDDFu, 0xFDDDDDDDu, 0xDDDDDDDFu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // GEMHUD
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xCCCDDDDDu, 0xDDDDDCCCu, 0xCCCDDDDDu, 0xDDDDDCCCu,
        0xCCCCCDDDu, 0xDDDCCCCCu, 0xCCCCCDDDu, 0xDDDCCCCCu, 0xCCCCCDDDu, 0xDDDCCCCCu, 0xCCCCCDDDu, 0xDDDCCCCCu,
        0xCCCCCDDDu, 0xDDDCCCCCu, 0xCCCCCDDDu, 0xDDDCCCCCu, 0xCCCDDDDDu, 0xDDDDDCCCu, 0xCCCDDDDDu, 0xDDDDDCCCu,
        0xCDDDDDDDu, 0xDDDDDDDCu, 0xCDDDDDDDu, 0xDDDDDDDCu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT0
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu,
        0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT1
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEDDDDDDDu, 0xDDDDDDDEu,
        0xEDDDDDDDu, 0xDDDDDDDEu, 0xEEEDDDDDu, 0xDDDDDDDEu, 0xEEEDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu,
        0xEDDDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT2
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT3
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT4
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDEEDDDDDu, 0xDDDDDEEDu,
        0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu,
        0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT5
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT6
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xDEEDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT7
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEDDDDDDDu, 0xDDDDDDDEu,
        0xEDDDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu, 0xEDDDDDDDu, 0xDDDDDDDEu,
        0xEDDDDDDDu, 0xDDDDDDDEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT8
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // DIGIT9
        0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xDEEDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xDDDDDDDDu, 0xDDDDDEEDu, 0xEEEDDDDDu, 0xDDDDDEEEu,
        0xEEEDDDDDu, 0xDDDDDEEEu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu, 0xDDDDDDDDu
    },
    { // ABYSS: themed water, ice, crystal pools, or heat shimmer; non-solid.
        0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x0C000C00u, 0x0C000C00u, 0xCBCCCBCCu, 0xCBCCCBCCu,
        0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBCBBBBBu, 0xBBCBBBBBu,
        0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xCBBBBBCBu, 0xCBBBBBCBu, 0xBBBBBBBBu, 0xBBBBBBBBu,
        0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu, 0xBBBBBBBBu
    }
};
enum EnemyType { E_WALKER, E_RUNNER, E_HOPPER, E_FLYER, E_ARMOR, E_SPIKE, E_CHARGER, E_SENTRY, E_WISP, E_GUARDIAN, E_COUNT };
enum ItemType { I_MUSHROOM, I_STAR, I_HEART, I_COUNT };
enum SpriteKind { S_NONE, S_PLAYER, S_BIG, S_ENEMY, S_ITEM = S_ENEMY + E_COUNT, S_SHOT = S_ITEM + I_COUNT };
static const uint32_t player_art[2][3][16] = {
    {
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00150140u, 0x00150150u, 0x00150150u},
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00050540u, 0x00140150u, 0x00540054u},
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00155540u, 0x00050150u, 0x00540050u},
    },
    {
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01405400u, 0x05405400u, 0x05405400u},
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01505000u, 0x05401400u, 0x15001500u},
        {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01555400u, 0x05405000u, 0x05001500u},
    },
};
static const uint32_t big_art[2][3][24] = {
    {
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00555540u, 0x00150140u, 0x00150150u, 0x00150150u, 0x00150150u},
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00555540u, 0x00050540u, 0x00140150u, 0x00140150u, 0x00540054u},
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01BFFA40u, 0x057FFE40u, 0x057FFE40u, 0x017FFA40u, 0x005AA500u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00555540u, 0x00155540u, 0x00050150u, 0x00050150u, 0x00540050u},
    },
    {
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01555500u, 0x01405400u, 0x05405400u, 0x05405400u, 0x05405400u},
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01555500u, 0x01505000u, 0x05401400u, 0x05401400u, 0x15001500u},
        {0x00155400u, 0x00155400u, 0x005AA500u, 0x016AA940u, 0x016AA940u, 0x01AFFE40u, 0x01BFFD50u, 0x01BFFD50u, 0x01AFFD40u, 0x005AA500u, 0x005AA500u, 0x01757500u, 0x057FF540u, 0x057FF540u, 0x06FFFE40u, 0x05FFFD40u, 0x05FFFD40u, 0x01FFFD00u, 0x01555500u, 0x01555500u, 0x01555400u, 0x05405000u, 0x05405000u, 0x05001500u},
    },
};
static const uint32_t actor_art[E_COUNT + I_COUNT + 1][2][16] = {
    { // WALKER
        {0x00000000u, 0x00000000u, 0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u},
        {0x00000000u, 0x00000000u, 0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u},
    },
    { // RUNNER
        {0x05000000u, 0x05000000u, 0x0A555500u, 0x0A555500u, 0x5FAAAA50u, 0x5FAAAA50u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AFFF50u, 0x05AFFF50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u, 0x55000055u, 0x55000055u},
        {0x00000050u, 0x00000050u, 0x005555A0u, 0x005555A0u, 0x05AAAAF5u, 0x05AAAAF5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05FFFA50u, 0x05FFFA50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u, 0x55000055u, 0x55000055u},
    },
    { // HOPPER
        {0x00500500u, 0x00500500u, 0x005FF500u, 0x005FF500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x55000055u, 0x55000055u},
        {0x00500500u, 0x00500500u, 0x005FF500u, 0x005FF500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x55000055u, 0x55000055u},
    },
    { // FLYER
        {0x00000000u, 0x00000000u, 0x50000005u, 0x50000005u, 0x55500555u, 0x55500555u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x00055000u, 0x00055000u},
        {0x00000000u, 0x00000000u, 0x50000005u, 0x50000005u, 0x55500555u, 0x55500555u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x00055000u, 0x00055000u},
    },
    { // ARMOR
        {0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x55555555u, 0x55555555u, 0x05AAAA50u, 0x05AAAA50u, 0x00500500u, 0x00500500u},
        {0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x55555555u, 0x55555555u, 0x05AAAA50u, 0x05AAAA50u, 0x00500500u, 0x00500500u},
    },
    { // SPIKE
        {0x00505050u, 0x00505050u, 0x05A5A5A5u, 0x05A5A5A5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u},
        {0x05050500u, 0x05050500u, 0x5A5A5A50u, 0x5A5A5A50u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x05500550u, 0x05500550u},
    },
    { // CHARGER
        {0x05500000u, 0x05500000u, 0x0FA55500u, 0x0FA55500u, 0x5AAAAA50u, 0x5AAAAA50u, 0x5AFFFAA5u, 0x5AFFFAA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x05500550u, 0x05500550u, 0x55000055u, 0x55000055u},
        {0x00000550u, 0x00000550u, 0x00555AF0u, 0x00555AF0u, 0x05AAAAA5u, 0x05AAAAA5u, 0x5AAFFFA5u, 0x5AAFFFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x05500550u, 0x05500550u, 0x55000055u, 0x55000055u},
    },
    { // SENTRY
        {0x00055500u, 0x00055500u, 0x005AAA50u, 0x005AAA50u, 0x55AAAFA5u, 0x55AAAFA5u, 0x5FFAAAA5u, 0x5FFAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x005AA500u, 0x005AA500u, 0x05555550u, 0x05555550u},
        {0x00555000u, 0x00555000u, 0x05AAA500u, 0x05AAA500u, 0x5AFAAA55u, 0x5AFAAA55u, 0x5AAAAFF5u, 0x5AAAAFF5u, 0x05AAAA50u, 0x05AAAA50u, 0x00555500u, 0x00555500u, 0x005AA500u, 0x005AA500u, 0x05555550u, 0x05555550u},
    },
    { // WISP
        {0x00055000u, 0x00055000u, 0x005AA500u, 0x005AA500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x00A5A500u, 0x00A5A500u, 0x00050050u, 0x00050050u},
        {0x00055000u, 0x00055000u, 0x005AA500u, 0x005AA500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x005A5A00u, 0x005A5A00u, 0x05005000u, 0x05005000u},
    },
    { // GUARDIAN
        {0x05500550u, 0x05500550u, 0x5AF55FA5u, 0x5AF55FA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x55555555u, 0x55555555u, 0x05AAAA50u, 0x05AAAA50u, 0x55000055u, 0x55000055u},
        {0x05500550u, 0x05500550u, 0x5AF55FA5u, 0x5AF55FA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAFFAA5u, 0x5AAFFAA5u, 0x55555555u, 0x55555555u, 0x05AAAA50u, 0x05AAAA50u, 0x55000055u, 0x55000055u},
    },
    { // MUSHROOM
        {0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x55555555u, 0x55555555u, 0x005FF500u, 0x005FF500u, 0x005FF500u, 0x005FF500u, 0x00555500u, 0x00555500u},
        {0x00555500u, 0x00555500u, 0x05AAAA50u, 0x05AAAA50u, 0x5AFAAFA5u, 0x5AFAAFA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x55555555u, 0x55555555u, 0x005FF500u, 0x005FF500u, 0x005FF500u, 0x005FF500u, 0x00555500u, 0x00555500u},
    },
    { // STAR
        {0x00055000u, 0x00055000u, 0x0005A000u, 0x0005A000u, 0x555AAA55u, 0x555AAA55u, 0x0AAAAAA0u, 0x0AAAAAA0u, 0x00AAAA00u, 0x00AAAA00u, 0x0AAAAAA0u, 0x0AAAAAA0u, 0x0A5005A0u, 0x0A5005A0u, 0x55000055u, 0x55000055u},
        {0x00055000u, 0x00055000u, 0x000A5000u, 0x000A5000u, 0x55AAA555u, 0x55AAA555u, 0x0AAAAAA0u, 0x0AAAAAA0u, 0x00AAAA00u, 0x00AAAA00u, 0x0AAAAAA0u, 0x0AAAAAA0u, 0x0A5005A0u, 0x0A5005A0u, 0x55000055u, 0x55000055u},
    },
    { // HEART
        {0x05500550u, 0x05500550u, 0x5AA55AA5u, 0x5AA55AA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x005AA500u, 0x005AA500u, 0x00055000u, 0x00055000u, 0x00000000u, 0x00000000u},
        {0x05500550u, 0x05500550u, 0x5AA55AA5u, 0x5AA55AA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x5AAAAAA5u, 0x05AAAA50u, 0x05AAAA50u, 0x005AA500u, 0x005AA500u, 0x00055000u, 0x00055000u, 0x00000000u, 0x00000000u},
    },
    { // SHOT
        {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00055000u, 0x00055000u, 0x005FF500u, 0x005FF500u, 0x005AF500u, 0x005AF500u, 0x00055000u, 0x00055000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},
        {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00055000u, 0x00055000u, 0x005FF500u, 0x005FF500u, 0x005FA500u, 0x005FA500u, 0x00055000u, 0x00055000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},
    },
};

// Eight original environments: meadow, coast, canyon, grove, ice, dusk, cavern, citadel.
static const uint16_t palettes[WORLD_COUNT][16] = {
    {0x54DF,0xDFFF,0x87E0,0x34A5,0x9AC4,0xE4EB,0x5983,0x9495,0xFCE0,0xFFE9,0x212B,0x259A,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0x5E7D,0xEFFF,0x9FDE,0x24DA,0xB56C,0xFE77,0x5B8D,0x8E5E,0xFCE0,0xFFE9,0x212B,0x237F,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0xFDCA,0xFF79,0xD6A6,0xA4C3,0xB2E3,0xF50C,0x69A3,0xCB49,0xFCE0,0xFFE9,0x212B,0xA2D9,0xFFFF,0x18E4,0xFFFF,0xFBAE},
    {0x7673,0xDFD3,0xAFE4,0x2385,0x6A86,0xB4C8,0x39A4,0x5C8C,0xFCE0,0xFFE9,0x212B,0x28CE,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0x9E9F,0xFFFF,0xEFFF,0x4DDC,0x5C15,0xA73F,0x2B2F,0xB6DD,0xFCE0,0xFFE9,0x212B,0x24DF,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0x528E,0xE596,0xDDAC,0x7A86,0x6A46,0xBD0D,0x3167,0x8C35,0xFCE0,0xFFE9,0x212B,0x925D,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0x212B,0x6355,0x5D7B,0x3152,0x39CB,0x8474,0x1086,0x6A91,0xFCE0,0xFFE9,0x212B,0xB3BF,0x7FFF,0x18E4,0xFFFF,0xFBAE},
    {0x39D0,0xA537,0xC61D,0x6331,0x4A09,0xA4F3,0x2108,0x8C92,0xFCE0,0xFFE9,0x212B,0xD29F,0x7FFF,0x18E4,0xFFFF,0xFBAE},
};
// Each course has its own sky tone, even within a shared world theme.
static const uint16_t stage_sky[WORLD_COUNT][STAGE_COUNT] = {
    {0x54DF,0x65BE,0x8E9F,0x4C9D}, // meadow: morning, orchard, windy sky, gate
    {0x5E7D,0x4D77,0x7E9E,0x4BFA}, // coast: shore, tide, reef, ruins
    {0xFDCA,0xECCA,0xDE11,0xD3E7}, // canyon: ochre, mesa, quarry, rift
    {0x7673,0x65D0,0x344D,0x4CAF}, // grove: fern, canopy, roots, ancient
    {0x9E9F,0x85BC,0xB71F,0x5D39}, // ice: snow, glacier, lake, fortress
    {0x528E,0x796E,0x5293,0x3170}, // dusk: ridge, lanterns, aqueduct, citadel
    {0x212B,0x19AF,0x30F1,0x18C9}, // cavern: crystal, river, prism, vault
    {0x39D0,0x52D3,0x294D,0x3911}, // citadel: entrance, ramparts, siege, crown
};
static const uint16_t player_colors[4] = {0, 0x1929, 0xFEC6, 0x15D8};
static const uint16_t star_colors[4] = {0, 0x8A20, 0xFFFF, 0xFFE0};
static const uint16_t actor_colors[E_COUNT + I_COUNT + 1][4] = {
    {0,0x3189,0xB35F,0xFFF2}, {0,0x7100,0xFD20,0xFFFF}, {0,0x2346,0x67C4,0xFFF2},
    {0,0x3210,0x6E7F,0xFFFF}, {0,0x3186,0x9CF3,0xFFFF}, {0,0x580C,0xE91F,0xFFF2},
    {0,0x7800,0xF980,0xFFE0}, {0,0x3189,0x05F7,0xFFDF}, {0,0x4012,0xC51F,0xFFFF},
    {0,0x4208,0xB220,0xFFE0}, {0,0x6000,0xFA08,0xFFD6}, {0,0xAB20,0xFFE0,0xFFFF},
    {0,0x7800,0xF98E,0xFFFF}, {0,0xA100,0xFBE0,0xFFFF}
};

// Original, individually authored courses. One symbol = one column, no repeated modules.
// . flat, u/v raised 1/2, U/V raised + coin, - pit, = bridge slab, e enemy,
// q/b reward/crate, + coin, g gem, s/h high platforms, H cave ceiling,
// p/P columns, W high ridge, ~ elevated bridge. Final portal appended.
static const char *const courses[WORLD_COUNT][STAGE_COUNT] = {
    {
        "....+bq..e.....uUu..--..+..e..bbbq..u..vvVv..u...+e.....--..=..+...q...e....", // Sunlit trail
        "..uUuuu...q..e.....uuvVvuu...--..u..+sqs+...e.......uu..vvv..uu..--...q...+..", // Terraced orchard
        "....--=--..+..uU..vvv...u...e....ssqss.....--..=--..u..vVvv...u....bq..e..", // Wind ledges
        "..q..e..uuvvvuu...hsh...e..--..uu....qbb...e.....u..vvVu..--..=..uu..vVv...", // Stone gate
    },
    {
        "....+..--=--...pUp...e....q..bbb...--..~..--...+..e...pp..PP..p..q...", // Dune shore
        "..p..--=~--..u...--..~..--..e...+q..pU...--==~--...e....u..+bq..--..p...", // Tidal bridges
        "...ppPvvuu..--..pUp..--~--....e..sqs..g....uu..PPVvv..uu..--..p..e....", // Reef terraces
        "..e..hsh..p...--=~--..q..e....ppPPu...--..~--..bqbb..e....vvVvuu...", // Harbor ruins
    },
    {
        "...uuu..vvWv...--..uUu...e....--..vvv...u...sqs..e.....u...vWWv..--..u...", // Ochre canyon
        "..uuvWWvuu..--...vVvv..uu...--..uU..vWVv..uu....e....qbb..--=--..e...", // Mesa switchback
        "..bqb..e...u..vWv..u....hshhh....e..--..u....sqs..uuvWWvvuu..--..e...", // Quarry
        "...--=~--..vVv..uu..--..uUu..--~=--..vWv..u...e..qbb..--=--..uuvv..", // Rift crossing
    },
    {
        "...+q..e...uu..vVv..uu...hsh....e...--..u...q...u..vv..u..e....+....", // Fern valley
        "..uU..vvv..--..vWWv..uu..--=~~--...uU..vvv..u..--..u.......bq..e..", // Canopy walk
        "..HHHh...e.....u...--..u...HHh..q...e....--=--...uu..vv..uu..e...", // Root tunnels
        "..ppPvuu...e..--..=--..bq..e...HHHhh....u..vVv..u..--=~--..p...e..", // Ancient grove
    },
    {
        "...e.....--..uU..vv..uu....q...e....--==--....uVvv..u..--.....e....", // Snowfield
        "..uu..vWWvvuu..--..vvvuu..--..u..vVv...--=~--..uu..vWv...u..e...", // Glacier steps
        "...--===--...--..~--...e..q..--..u..--==--..uU..vv..u....--..e....", // Frozen lake
        "..q..uuvvuu..hsh..e...--..vvVv..u....bqbb...--==--..vVvv..uu..e...", // Frost fortress
    },
    {
        "...uuvv..u....e...--..=--..uu..vvVv..u..hsh...e....--..vVv..uu...", // Twilight ridge
        "..hhh....e..qbb..p..PP..p..hHhhh...e.....--..p..bq..e..hsh...u...", // Lantern town
        "...--=~~--..PP..--..p...--~=--..vvVv..uu..--..~..--..e...q...p..", // Broken aqueduct
        "..e..u..vvvuu..--..vVv..u..hsh..e...bbq...--==--..uu..vvVvvuu..e..", // Dusk citadel
    },
    {
        "..HHHhh..e....u..vv..u...--..uUu...HHh...e....--~--..vv..u..q..e..", // Crystal hollow
        "...--=--..uU..--=~--..vv..u..--..~..--..e...q..uu..vv..--..u...", // Underground river
        "..HHh..e..u..vvVv..u...--..u...HHHhh..e...qbb..--=~--..vv..uu..e.", // Prism chambers
        "..e...uuvv..--..vvVv..uu..--~--..HHh..e...bqb..--..u..vWVv..u..e..", // Deep vault
    },
    {
        "..e..ppPPvuu...--..p...hsh....e...qbb...--=~--..PP..uu..--..p..e.", // Outer bastion
        "..pp..vWWv..--..PP..p..--..uUu..vWv..--~~--..vv..uu..--..vWVv..u..e.", // High ramparts
        "..e..HHh...e..bq..p..PP..p..--..u...q...e..HHHhh..--=~--..e....q..", // Siege corridor
        "..e..p..PvVv..u..--=~--..uU..vv..--..vWv..uu...HHh..e..qbb..--~--..uuvWWvuu...g.e....", // Crown approach
    },
};

typedef struct { int16_t x, y; uint8_t kind, frame; } Sprite;
typedef struct { int16_t x, lo, hi, y; int8_t dir, vy; uint8_t state, type, hp, phase, cooldown, stunned; } Enemy;
typedef struct { int16_t x, y; int8_t dir, vy; uint8_t kind, rise; } Item;
typedef struct { int16_t x, y; int8_t dir; uint8_t life; } Shot;
static uint8_t map[MAX_COLS][GRID], view[GRID][GRID], dirty[GRID];
static uint32_t tile_words[TILE_COUNT][128]; // Prepacked for the mounted LCD.
static uint8_t half_class[TILE_COUNT][2]; // Pixel-equivalent half tiles share an ID.
static uint32_t strip[1024];                // 128x16 RGB565, 4 KiB; no framebuffer.
static Sprite sprites[SPRITE_COUNT], old_sprite[SPRITE_COUNT];
static Enemy enemies[MAX_ENEMIES];
static Item items[MAX_ITEMS];
static Shot shots[MAX_SHOTS];
static uint8_t visible_ids[SPRITE_COUNT], visible_count;
static unsigned world, stage, cols, enemy_count, power_count;
static int px, py, py_fp, vy, cam, safe_x, safe_y, player_h;
static uint16_t star_ticks;
static uint32_t last_camera;
static uint8_t coins_hi, coins_lo, lives, life_hi, life_lo, shield, hurt, tick, walk, jump_buffer;
static bool grounded, won, lost, face_left;

static inline bool due(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }
static inline bool solid(uint8_t t) { return t >= T_GROUND && t <= T_COLUMN; }
static inline uint8_t tile_at(int x, int y) {
    if (x < 0 || x >= (int)(cols << TILE_SHIFT) || y < TILE_SIZE) return T_STONE;
    if (y >= 128) return T_SKY;
    return map[(unsigned)x >> TILE_SHIFT][(unsigned)y >> TILE_SHIFT];
}
static inline bool solid_at(int x, int y) { return solid(tile_at(x, y)); }
static inline bool blocked_row(int x, int y) { return solid_at(x, y) || solid_at(x + PLAYER_W - 1, y); }
static inline bool blocked_col(int x, int y) { return solid_at(x, y) || solid_at(x, y + player_h - 1); }

static void prepare_tiles(void) {
    const uint16_t *pal = palettes[world];
    uint16_t sky=stage_sky[world][stage];
    for (unsigned t = 0; t < TILE_COUNT; ++t) {
        uint32_t *dst = tile_words[t];
        for (int x = 15; x >= 0; --x) {
            unsigned w = (unsigned)x >> 3, shift = ((unsigned)x & 7u) << 2;
            for (unsigned y = 0; y < 16; y += 2) {
                unsigned a = (tile_art[t][(y << 1) + w] >> shift) & 15u;
                unsigned b = (tile_art[t][((y + 1u) << 1) + w] >> shift) & 15u;
                *dst++ = LCD_PACK(a?pal[a]:sky,b?pal[b]:sky);
            }
        }
    }
    // Most notably the two ground halves and sky match exactly. Cache equality
    // once, avoiding redundant SPI writes and 64-word comparisons during play.
    for (unsigned id=0;id<TILE_COUNT*2u;++id) {
        half_class[id>>1][id&1u]=(uint8_t)id;
        const uint32_t *a=tile_words[id>>1]+((id&1u)?0u:64u);
        for (unsigned prev=0;prev<id;++prev) {
            if (half_class[prev>>1][prev&1u]!=prev) continue;
            const uint32_t *b=tile_words[prev>>1]+((prev&1u)?0u:64u);
            unsigned k=0;
            while (k<64u && a[k]==b[k]) ++k;
            if (k==64u) { half_class[id>>1][id&1u]=(uint8_t)prev; break; }
        }
    }
}

static void spawn(unsigned lo, unsigned hi) {
    if (enemy_count == MAX_ENEMIES || lo > hi) return;
    // Unlock one or two distinct behaviors per world, culminating in all ten.
    unsigned limit = world < 7u ? world + 2u : E_COUNT;
    unsigned type = enemy_count + stage + world;
    while (type >= limit) type -= limit;
    if (world == 7u && enemy_count == 0u) type = E_GUARDIAN;
    Enemy *e = &enemies[enemy_count++];
    *e = (Enemy){.x=(int16_t)(hi << TILE_SHIFT), .lo=(int16_t)(lo << TILE_SHIFT), .hi=(int16_t)(hi << TILE_SHIFT), .y=GROUND-16, .dir=-1, .type=(uint8_t)type, .hp=(uint8_t)(type==E_ARMOR || type==E_GUARDIAN ? 2u : 1u)};
}

static inline void put(unsigned c, unsigned r, uint8_t t) { map[c][r] = t; }

// Generate only decoration; geometry is authored, deterministic and never recycled.
static void init_map(void) {
    const char *course=courses[world][stage];
    unsigned n=0;
    while (course[n]) ++n;
    cols=ENTRY_COLS+n+EXIT_COLS;
    enemy_count=0;
    uint32_t rng=0xB435A327u ^ ((world+1u)<<24) ^ ((stage+1u)<<16);
    for (unsigned c=0;c<cols;++c) {
        for (unsigned r=0;r<GRID;++r) map[c][r]=T_SKY;
        map[c][7]=T_GROUND;
        rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
        // Different scenery densities/heights per theme; no periodic column pattern.
        unsigned v=rng&31u;
        if (world==6u || world==7u) {
            if (v<6u+stage) put(c,1,T_HILL);
            if ((rng>>5&7u)<3u) put(c,6,T_REEDS);
        } else {
            if (v<3u+(stage<<1)) put(c,2,T_CLOUD);
            if ((rng>>5&15u)<5u) put(c,6,T_HILL);
            if ((rng>>9&7u)<2u) put(c,5,T_REEDS);
        }
    }
    for (unsigned i=0;i<n;++i) {
        unsigned c=ENTRY_COLS+i;
        switch (course[i]) {
        case 'u': case 'U':
            put(c,6,T_STONE); if (course[i]=='U') put(c,5,T_COIN); break;
        case 'v': case 'V':
            put(c,6,T_STONE); put(c,5,T_STONE); if (course[i]=='V') put(c,4,T_COIN); break;
        case 'p': case 'P':
            put(c,6,T_COLUMN); if (course[i]=='P') put(c,5,T_COLUMN); break;
        case 'W':
            put(c,6,T_STONE); put(c,5,T_STONE); put(c,4,T_STONE); break;
        case 'H': put(c,1,T_STONE); put(c,2,T_STONE); break;
        case '-': case '=': case '~':
            put(c,7,(world==1u || world==4u || world>=6u)?T_ABYSS:T_SKY); put(c,6,T_SKY);
            if (course[i]=='=') put(c,6,T_STONE);
            if (course[i]=='~') put(c,5,T_STONE);
            break;
        case 'q': put(c,4,T_POWER); break;
        case 'b': put(c,4,T_CRATE); break;
        case '+': put(c,5,T_COIN); break;
        case 'g': put(c,5,T_GEM); break;
        case 's': put(c,4,T_STONE); break;
        case 'h': put(c,3,T_STONE); break;
        }
    }
    // Explicit enemy markers: patrol on nearby flat ground, never over a pit.
    for (unsigned i=0;i<n;++i) if (course[i]=='e') {
        unsigned lo=i+ENTRY_COLS, hi=lo;
        while (lo>ENTRY_COLS && i+ENTRY_COLS-lo<2u && solid(map[lo-1u][7]) && !solid(map[lo-1u][6])) --lo;
        while (hi+1u<cols-EXIT_COLS && hi-i-ENTRY_COLS<2u && solid(map[hi+1u][7]) && !solid(map[hi+1u][6])) ++hi;
        spawn(lo,hi);
    }
    put(cols-3u,6,T_GOAL);
}

static inline void set_view(unsigned c, unsigned r, uint8_t id) {
    if (view[r][c] == id) return;
    view[r][c] = id; dirty[r] |= (uint8_t)(1u << c);
}

static void set_tile(unsigned c, unsigned r, uint8_t id) {
    if (map[c][r] == id) return;
    map[c][r] = id;
    int x = (int)(c << TILE_SHIFT) - cam;
    if (x >= 128 || x + TILE_SIZE <= 0 || !r) return;
    unsigned lo = (unsigned)(x < 0 ? 0 : x) >> TILE_SHIFT;
    unsigned hi = (unsigned)(x+15 > 127 ? 127 : x+15) >> TILE_SHIFT;
    dirty[r] |= (uint8_t)(((1u << (hi-lo+1u))-1u) << lo);
}

static void update_life_digits(void) {
    unsigned n = lives, tens = 0;
    while (n >= 10u) { n -= 10u; ++tens; }
    life_hi = (uint8_t)tens; life_lo = (uint8_t)n;
}

static void sync_hud(void) {
    set_view(0,0,T_COINHUD); set_view(1,0,T_DIGIT0 + coins_hi); set_view(2,0,T_DIGIT0 + coins_lo);
    set_view(3,0,T_HUD); set_view(4,0,(shield || star_ticks) ? T_GEMHUD : T_HUD);
    set_view(5,0,T_LIFEHUD); set_view(6,0,T_DIGIT0 + life_hi); set_view(7,0,T_DIGIT0 + life_lo);
}

static void sync_view(void) {
    for (unsigned r = 1; r < GRID; ++r) dirty[r] = 0xFFu;
    sync_hud();
}

static inline void coin_add(void) {
    if (coins_hi == 9u && coins_lo == 9u) return;
    if (++coins_lo == 10u) { coins_lo = 0; ++coins_hi; }
}

static bool spawn_item(unsigned c, unsigned r, unsigned kind) {
    for (unsigned i = 0; i < MAX_ITEMS; ++i) if (!items[i].kind) {
        int y = (int)(r << TILE_SHIFT);
        items[i] = (Item){.x=(int16_t)(c << TILE_SHIFT), .y=(int16_t)y, .dir=1, .kind=(uint8_t)(kind+1u), .rise=8};
        return true;
    }
    return false;
}

static void bump(int x, int y) {
    if ((unsigned)x >= (cols << TILE_SHIFT) || y < TILE_SIZE || y >= 128) return;
    unsigned c = (unsigned)x >> TILE_SHIFT, r = (unsigned)y >> TILE_SHIFT;
    uint8_t t = map[c][r];
    if (t == T_CRATE) { set_tile(c,r,T_SPENT); coin_add(); }
    else if (t == T_POWER) {
        // First box always mushroom, then alternate with star / extra life / coin.
        unsigned n = power_count & 7u, kind = n == 2u || n == 6u ? I_STAR : n == 5u ? I_HEART : I_MUSHROOM;
        if (n == 3u || n == 7u) coin_add();
        else if (!spawn_item(c,r,kind)) return; // Keep box available if all item slots occupied.
        ++power_count; set_tile(c,r,T_SPENT);
    }
    else if (t == T_STONE && shield) set_tile(c,r,T_SKY);
}

static void collect(void) {
    int c0 = px >> TILE_SHIFT, c1 = (px + PLAYER_W - 1) >> TILE_SHIFT;
    int r0 = py >> TILE_SHIFT, r1 = (py + player_h - 1) >> TILE_SHIFT;
    for (int r = r0; r <= r1; ++r) {
        if (r < 1 || r >= GRID) continue;
        for (int c = c0; c <= c1; ++c) {
            if ((unsigned)c >= cols) continue;
            uint8_t t = map[c][r];
            if (t == T_COIN || t == T_GEM) {
                set_tile((unsigned)c,(unsigned)r,T_SKY);
                if (t == T_COIN) coin_add(); else shield = 1u;
            }
        }
    }
}

static bool overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return ax < bx+bw && ax+aw > bx && ay < by+bh && ay+ah > by;
}

static void try_grow(void) {
    if (!shield || player_h == BIG_H) return;
    int y = py-(BIG_H-PLAYER_H);
    for (int r = y; r < py; ++r) if (blocked_row(px,r)) return;
    py = y; py_fp = py<<4; player_h = BIG_H;
}

static void shrink(void) {
    shield = 0;
    py += player_h-PLAYER_H; player_h = PLAYER_H; py_fp = py<<4;
}

static void player_step(bool moving, bool jump, bool held) {
    try_grow(); walk = 0;
    if (moving) {
        for (unsigned i = 0; i < PLAYER_SPEED; ++i) {
            if (face_left) {
                if (px <= cam || blocked_col(px-1,py)) break;
                --px;
            } else {
                if (px+PLAYER_W>=cam+128 || blocked_col(px+PLAYER_W,py)) break;
                ++px;
            }
            walk = 1u;
        }
    }
    grounded = blocked_row(px,py + player_h);
    if (jump) jump_buffer = 4u;
    if (jump_buffer && grounded) { vy = JUMP_V; grounded = false; jump_buffer = 0; }
    else if (jump_buffer) --jump_buffer;
    if (!held && vy < SHORT_JUMP_V) vy = SHORT_JUMP_V;
    vy += GRAVITY;
    if (vy > FALL_MAX) vy = FALL_MAX;
    int target_fp = py_fp + vy, target = target_fp >> 4;
    while (py < target) {
        if (blocked_row(px,py+player_h)) { vy = 0; target_fp = py<<4; break; }
        ++py;
    }
    while (py > target) {
        if (blocked_row(px,py-1)) {
            bump(px,py-1);
            if ((px >> TILE_SHIFT) != ((px+PLAYER_W-1) >> TILE_SHIFT)) bump(px+PLAYER_W-1,py-1);
            vy = 0; target_fp = py<<4; break;
        }
        --py;
    }
    py_fp = target_fp;
    grounded = blocked_row(px,py+player_h);
    if (grounded && vy >= 0) {
        vy = 0; py_fp = py<<4;
        if (solid_at(px,py+player_h) && solid_at(px+PLAYER_W-1,py+player_h)) { safe_x = px; safe_y = py+player_h-PLAYER_H; }
    }
    if (py >= 128) { lost = true; return; }
    collect();
}

static void damage(void) {
    if (hurt || star_ticks) return;
    if (shield) { shrink(); hurt = RESPAWN_GRACE; }
    else lost = true;
}

static void fire_shot(const Enemy *e) {
    for (unsigned i=0;i<MAX_SHOTS;++i) if (!shots[i].life) {
        shots[i]=(Shot){.x=(int16_t)(e->x+4),.y=(int16_t)(e->y+4),.dir=(int8_t)(px<e->x?-1:1),.life=48};
        return;
    }
}

static void update_enemies(int old_bottom, bool falling) {
    if (hurt) --hurt;
    for (unsigned i = 0; i < enemy_count; ++i) {
        Enemy *e = &enemies[i];
        if (e->state == 2u || e->x+16 < cam-16 || e->x >= cam+144) continue;
        e->state = 1u;
        if (e->stunned) --e->stunned;
        else {
            unsigned speed = 1;
            int previous_y=e->y;
            int distance = px-e->x;
            switch (e->type) {
            case E_WALKER: speed = !(tick&1u) || world>=4u; break;
            case E_RUNNER: speed = 2; break;
            case E_HOPPER:
                if (e->y == GROUND-16 && !(e->phase&15u)) e->vy=-7;
                if (e->y < GROUND-16 || e->vy<0) {
                    e->y += e->vy; ++e->vy;
                    if (e->y>=GROUND-16) { e->y=GROUND-16; e->vy=0; }
                }
                break;
            case E_FLYER: {
                int target=GROUND-40-(int)((e->phase&16u)?31u-(e->phase&31u):e->phase&31u);
                e->y+=(int16_t)(e->y>target?-2:e->y<target?1:0); break;
            }
            case E_ARMOR: speed=!(tick&1u); break;
            case E_SPIKE: speed=1; break;
            case E_CHARGER:
                if (distance>-56 && distance<56) { e->dir=distance<0?-1:1; speed=3; }
                else speed=1;
                break;
            case E_SENTRY: speed=0; break;
            case E_WISP: {
                int target=GROUND-24-(int)((e->phase&8u)?15u-(e->phase&15u):e->phase&15u);
                e->y+=(int16_t)(e->y>target?-2:e->y<target?2:0); speed=2; break;
            }
            case E_GUARDIAN: speed=2; break;
            }
            if (e->y!=previous_y && (solid_at(e->x,e->y) || solid_at(e->x+15,e->y) ||
                solid_at(e->x,e->y+15) || solid_at(e->x+15,e->y+15))) {
                e->y=(int16_t)previous_y; e->vy=0;
            }
            ++e->phase;
            if (speed) {
                int nx=e->x+(e->dir<0?-(int)speed:(int)speed);
                if (nx<e->lo || nx>e->hi || solid_at(e->dir<0?nx:nx+15,e->y) || solid_at(e->dir<0?nx:nx+15,e->y+15)) e->dir=(int8_t)-e->dir;
                else e->x=(int16_t)nx;
            }
            if (e->type==E_SENTRY || e->type==E_GUARDIAN) {
                if (e->cooldown) --e->cooldown;
                else if (distance>-104 && distance<104) { fire_shot(e); e->cooldown=(uint8_t)(e->type==E_GUARDIAN?24:42); }
            }
        }
        if (!overlap(px,py,PLAYER_W,player_h,e->x+1,e->y+2,14,14)) continue;
        if (star_ticks) { e->state=2u; continue; }
        if (falling && old_bottom <= e->y+4 && e->type!=E_SPIKE) {
            py=e->y+2-player_h; py_fp=py<<4; vy=-96; grounded=false;
            if (!e->stunned) {
                if (--e->hp==0u) e->state=2u;
                else e->stunned=12u;
            }
        } else if (!e->stunned) damage();
        if (lost) return;
    }
}

static void update_shots(void) {
    for (unsigned i=0;i<MAX_SHOTS;++i) {
        Shot *s=&shots[i];
        if (!s->life) continue;
        --s->life; s->x+=(int16_t)(s->dir<0?-4:4);
        if (s->x+16<cam || s->x>=cam+128 || solid_at(s->x+8,s->y+8)) { s->life=0; continue; }
        if (overlap(px,py,PLAYER_W,player_h,s->x+4,s->y+4,8,8)) { s->life=0; damage(); }
    }
}

static void update_items(void) {
    for (unsigned i=0;i<MAX_ITEMS;++i) {
        Item *it=&items[i];
        if (!it->kind) continue;
        if (it->rise) { it->y-=2; --it->rise; continue; }
        if (it->x+16<cam || it->y>=128) { it->kind=0; continue; }
        if (it->kind!=I_HEART+1u) {
            int nx=it->x+it->dir;
            if (solid_at(it->dir<0?nx:nx+15,it->y+8)) it->dir=(int8_t)-it->dir;
            else it->x=(int16_t)nx;
            bool floor=solid_at(it->x+3,it->y+16)||solid_at(it->x+12,it->y+16);
            if (floor && it->vy>=0) it->vy=(int8_t)(it->kind==I_STAR+1u?-5:0);
            else if (it->vy<5) ++it->vy;
            for (int n=it->vy;n>0;--n) {
                if (solid_at(it->x+3,it->y+16)||solid_at(it->x+12,it->y+16)) { it->vy=0; break; }
                ++it->y;
            }
            for (int n=it->vy;n<0;++n) {
                if (solid_at(it->x+3,it->y-1)||solid_at(it->x+12,it->y-1)) { it->vy=0; break; }
                --it->y;
            }
        }
        if (!overlap(px,py,PLAYER_W,player_h,it->x+2,it->y+2,12,14)) continue;
        if (it->kind==I_MUSHROOM+1u) { shield=1; try_grow(); }
        else if (it->kind==I_STAR+1u) star_ticks=STAR_FRAMES;
        else if (lives<99u) { ++lives; update_life_digits(); }
        it->kind=0;
    }
}

static void update_camera(void) {
    int next=px>CAMERA_ANCHOR?(px-CAMERA_ANCHOR)&~(CAMERA_STEP-1):0;
    int max_cam=(int)(cols<<TILE_SHIFT)-128;
    if (next>max_cam) next=max_cam;
    if (next<=cam) return;
    uint32_t now=mtime_read();
    if ((uint32_t)(now-last_camera)<CAMERA_MIN_MS*TICKS_PER_MS) return;
    // Limit every visual shift to 8px, even after a slow frame.
    if (next>cam+CAMERA_STEP) next=cam+CAMERA_STEP;
    int old=cam; cam=next; last_camera=now;
    // Consecutive screen tiles share a border half. Compare a rolling
    // sequence of 17 half-tile IDs instead of loading 32 independent halves.
    unsigned first=(unsigned)old>>3;
    for (unsigned r=1;r<GRID;++r) {
        unsigned x=first, mask=0;
        unsigned h0=half_class[map[x>>1][r]][x&1u];
        for (unsigned c=0;c<GRID;++c) {
            ++x; unsigned h1=half_class[map[x>>1][r]][x&1u];
            ++x; unsigned h2=half_class[map[x>>1][r]][x&1u];
            if (h0!=h1 || h1!=h2) mask|=1u<<c;
            h0=h2;
        }
        dirty[r]|=(uint8_t)mask;
    }
}

static inline int sprite_h(const Sprite *s) {
    if (s->kind==S_BIG) return BIG_H;
    if (s->kind>=S_ITEM && s->kind<S_SHOT) return 16-((int)s->frame<<1); // Reveal only above the block.
    return 16;
}

static void mark_sprite(const Sprite *s) {
    int h=sprite_h(s);
    if (!s->kind || !h || s->x>=128 || s->x+16<=0 || s->y>=128 || s->y+h<=TILE_SIZE) return;
    int x0=s->x<0?0:s->x, x1=s->x+15, y0=s->y<TILE_SIZE?TILE_SIZE:s->y, y1=s->y+h-1;
    if (x1>127) x1=127;
    if (y1>127) y1=127;
    unsigned c0=(unsigned)x0>>TILE_SHIFT, c1=(unsigned)x1>>TILE_SHIFT;
    uint8_t mask=(uint8_t)(((1u<<(c1-c0+1u))-1u)<<c0);
    for (unsigned r=(unsigned)y0>>TILE_SHIFT;r<=(unsigned)y1>>TILE_SHIFT;++r) dirty[r]|=mask;
}

static void update_sprites(void) {
    visible_count=0;
    unsigned frame=(!grounded?2u:walk?(tick>>1)&1u:0u)|(face_left?4u:0u)|(star_ticks&&(tick&2u)?8u:0u);
    sprites[0]=(Sprite){(int16_t)(px-cam),(int16_t)py,(uint8_t)(hurt&&(tick&2u)?0u:player_h==BIG_H?S_BIG:S_PLAYER),(uint8_t)frame};
    for (unsigned i=0;i<MAX_ENEMIES;++i) {
        Enemy *e=&enemies[i];
        bool visible=i<enemy_count && e->state==1u && e->x+16>cam && e->x<cam+128 && !(e->stunned&&(tick&2u));
        sprites[i+1]=(Sprite){(int16_t)(e->x-cam),e->y,(uint8_t)(visible?(unsigned)S_ENEMY+e->type:0u),(uint8_t)(e->dir<0)};
    }
    for (unsigned i=0;i<MAX_ITEMS;++i) {
        Item *it=&items[i];
        sprites[1+MAX_ENEMIES+i]=(Sprite){(int16_t)(it->x-cam),it->y,(uint8_t)(it->kind?S_ITEM+it->kind-1:0),it->rise};
    }
    for (unsigned i=0;i<MAX_SHOTS;++i) {
        Shot *s=&shots[i];
        sprites[1+MAX_ENEMIES+MAX_ITEMS+i]=(Sprite){(int16_t)(s->x-cam),s->y,(uint8_t)(s->life?S_SHOT:0),0};
    }
    for (unsigned i=0;i<SPRITE_COUNT;++i) {
        Sprite *a=&old_sprite[i], *b=&sprites[i];
        if (b->kind && sprite_h(b)>0 && b->x<128 && b->x+16>0) visible_ids[visible_count++]=(uint8_t)i;
        if (a->kind==b->kind && (!a->kind || (a->x==b->x && a->y==b->y && a->frame==b->frame))) continue;
        mark_sprite(a); mark_sprite(b); *a=*b;
    }
}

static inline const uint32_t *sprite_art(const Sprite *s) {
    unsigned dir=(s->frame>>2)&1u, f=s->frame&3u;
    if (s->kind==S_PLAYER) return player_art[dir][f];
    if (s->kind==S_BIG) return big_art[dir][f];
    return actor_art[s->kind-S_ENEMY][s->kind<S_ITEM?s->frame&1u:0u];
}
static inline const uint16_t *sprite_palette(const Sprite *s) {
    return s->kind<=S_BIG ? (s->frame&8u?star_colors:player_colors) : actor_colors[s->kind-S_ENEMY];
}

// Rotate logical pixels into the physical direction used by the original app.
static void overlay(const Sprite *s, int x0, int xend, int y0) {
    int h=sprite_h(s);
    if (!s->kind || !h || s->x>=xend || s->x+16<=x0 || s->y>=y0+16 || s->y+h<=y0) return;
    const uint32_t *art=sprite_art(s);
    const uint16_t *pal=sprite_palette(s);
    int ly0=s->y>y0?s->y:y0, ly1=s->y+h<y0+16?s->y+h:y0+16;
    int lx0=s->x>x0?s->x:x0, lx1=s->x+16<xend?s->x+16:xend;
    for (int y=ly0;y<ly1;++y) {
        uint32_t bits=art[y-s->y]>>((unsigned)(lx0-s->x)<<1);
        unsigned row=(unsigned)(y-y0);
        uint32_t *dst=strip+(((unsigned)(xend-1-lx0))<<3)+(row>>1);
        for (int x=lx0;x<lx1;++x,bits>>=2) {
            unsigned color=bits&3u;
            if (color) {
                if (row&1u) *dst=(*dst&0xFFFF0000u)|pal[color];
                else *dst=(*dst&0x0000FFFFu)|((uint32_t)pal[color]<<16);
            }
            if (x+1<lx1) dst-=8;
        }
    }
}

static inline __attribute__((always_inline)) void copy_words(uint32_t *dst, const uint32_t *src, uint32_t n) {
#if defined(__riscv)
    __asm__ volatile(
        ".balign 8\n\t"
        "1: lw t0, 0(%[src])\n\t"
        "sw t0, 0(%[dst])\n\t"
        "addi %[src], %[src], 4\n\t"
        "addi %[dst], %[dst], 4\n\t"
        "addi %[n], %[n], -1\n\t"
        "bnez %[n], 1b\n\t"
        : [src] "+&r"(src), [dst] "+&r"(dst), [n] "+&r"(n)
        : : "t0", "memory"
    );
#else
    for (unsigned i = 0; i < n; ++i) dst[i] = src[i];
#endif
}

static inline bool overlaps_run(const Sprite *s, int x0, int xend, int y) {
    return s->kind && s->x<xend && s->x+16>x0 && s->y<y+16 && s->y+sprite_h(s)>y;
}

// A 16-pixel tile is stored as 16 contiguous 8-word physical rows.
// Arbitrary pixel scroll needs no per-pixel background composition.
static bool draw_run(unsigned r, unsigned start, unsigned end) {
    unsigned x0=start<<TILE_SHIFT, xend=end<<TILE_SHIFT, y=r<<TILE_SHIFT;
    if (!r) {
        for (unsigned c=start;c<end;++c)
            if (!lcd_draw_rect(y,128u-((c+1u)<<TILE_SHIFT),16u,16u,tile_words[view[r][c]])) return false;
        return true;
    }
    bool actors=false;
    for (unsigned i=0;i<visible_count;++i)
        if (overlaps_run(&sprites[visible_ids[i]],(int)x0,(int)xend,(int)y)) { actors=true; break; }
    // Draw without copying when no sprite overlaps. Coalesce consecutive sky slices.
    unsigned wx=(unsigned)cam+xend, stop=(unsigned)cam+x0;
    uint32_t *dst=strip;
    while (wx>stop) {
        unsigned c=(wx-1u)>>TILE_SHIFT, right=((wx-1u)&15u)+1u;
        unsigned n=right<wx-stop?right:wx-stop, id=map[c][r];
        const uint32_t *src=tile_words[id]+((16u-right)<<3);
        if (actors) { copy_words(dst,src,n<<3); dst+=n<<3; }
        else if (id==T_SKY) {
            unsigned total=n;
            while (wx-total>stop && !((wx-total)&15u) && map[((wx-total)>>4)-1u][r]==T_SKY) {
                unsigned left=wx-total-stop;
                total+=left<16u?left:16u;
            }
            n=total;
            if (!lcd_fill_rect(y,128u-(wx-(unsigned)cam),16u,n,(uint16_t)tile_words[id][0])) return false;
        } else if (!lcd_draw_rect(y,128u-(wx-(unsigned)cam),16u,n,src)) return false;
        wx-=n;
    }
    if (!actors) return true;
    for (unsigned i=0;i<visible_count;++i) overlay(&sprites[visible_ids[i]],(int)x0,(int)xend,(int)y);
    return lcd_draw_rect(y,128u-xend,16u,xend-x0,strip);
}

static void poll_during_render(void);
static bool render(void) {
    for (unsigned r=0;r<GRID;++r) {
        uint32_t bits=dirty[r], c=0, actor_mask=0;
        if (!bits) continue;
        if (r) for (unsigned i=0;i<visible_count;++i) {
            const Sprite *s=&sprites[visible_ids[i]];
            if (!overlaps_run(s,0,128,(int)(r<<TILE_SHIFT))) continue;
            unsigned lo=(unsigned)(s->x<0?0:s->x)>>TILE_SHIFT;
            unsigned hi=(unsigned)(s->x+15>127?127:s->x+15)>>TILE_SHIFT;
            actor_mask|=((1u<<(hi-lo+1u))-1u)<<lo;
        }
        // Copy/cache-compose only the sprite-covered part of a dirty band.
        while (bits) {
            while (!(bits&1u)) { bits>>=1; actor_mask>>=1; ++c; }
            unsigned start=c, actors=actor_mask&1u;
            do { bits>>=1; actor_mask>>=1; ++c; } while ((bits&1u) && (actor_mask&1u)==actors);
            if (!draw_run(r,start,c)) return false;
            poll_during_render();
        }
        dirty[r]=0;
    }
    return true;
}

static void enter_stage(void) {
    prepare_tiles(); init_map(); power_count=0;
    player_h=PLAYER_H; px=safe_x=16; py=safe_y=GROUND-PLAYER_H; py_fp=py<<4;
    vy=cam=0; last_camera=mtime_read()-CAMERA_MIN_MS*TICKS_PER_MS; hurt=tick=walk=jump_buffer=0; grounded=true; won=lost=face_left=false;
    for (unsigned r=0;r<GRID;++r) {
        dirty[r]=0;
        for (unsigned c=0;c<GRID;++c) view[r][c]=0xFFu;
    }
    for (unsigned i=0;i<SPRITE_COUNT;++i) sprites[i]=old_sprite[i]=(Sprite){0};
    for (unsigned i=0;i<MAX_ITEMS;++i) items[i]=(Item){0};
    for (unsigned i=0;i<MAX_SHOTS;++i) shots[i]=(Shot){0};
    try_grow(); sync_view(); update_sprites();
    seg_write_char(SEG_DIGIT_2,(char)('1'+world));
    seg_write_char(SEG_DIGIT_0,(char)('1'+stage));
}

// Pit death: return to the last valid grounding point. Other deaths retain location.
static void respawn(void) {
    if (py>=128) { px=safe_x; py=safe_y; player_h=PLAYER_H; shield=0; }
    else shrink();
    py_fp=py<<4; vy=0; lost=false; star_ticks=0; hurt=RESPAWN_GRACE; jump_buffer=0;
    grounded=blocked_row(px,py+player_h);
    if (px<cam) { cam=px>CAMERA_ANCHOR?(px-CAMERA_ANCHOR)&~(CAMERA_STEP-1):0; last_camera=mtime_read()-CAMERA_MIN_MS*TICKS_PER_MS; sync_view(); }
    update_camera(); sync_hud(); update_sprites();
}

static void step(uint8_t keys, bool jump) {
    ++tick;
    if (star_ticks) --star_ticks;
    int old_bottom=py+player_h;
    player_step((keys&1u)!=0u,jump,(keys&2u)!=0u);
    if (!lost) update_items();
    if (!lost) update_enemies(old_bottom,vy>=0);
    if (!lost) update_shots();
    if (lost) return;
    update_camera(); sync_hud(); update_sprites();
    if (px>=(int)((cols-3u)<<TILE_SHIFT)) won=true;
}

typedef struct { uint8_t raw, stable, samples; bool jump, turn, armed, consumed; uint32_t pressed, released; } Input;
static inline void sample_keys(Input *in) {
    uint8_t k=key_read_all();
    if (k!=in->raw) { in->raw=k; in->samples=1; return; }
    if (in->samples<2u && ++in->samples==2u) {
        if ((k&2u) && !(in->stable&2u)) in->jump=true;
        if ((k^in->stable)&1u) {
            uint32_t now=mtime_read();
            if (k&1u) {
                if (in->armed && (uint32_t)(now-in->released)<=DOUBLE_TAP_MS*TICKS_PER_MS) { in->turn=!in->turn; in->armed=false; in->consumed=true; in->pressed=now; }
                else { in->armed=false; in->consumed=false; in->pressed=now; }
            } else {
                in->armed=!in->consumed && (uint32_t)(now-in->pressed)<=TAP_MAX_MS*TICKS_PER_MS;
                in->released=now;
            }
        }
        in->stable=k;
    }
}

static Input *active_input;
static uint32_t last_poll;
static void poll_during_render(void) {
    if (!active_input) return;
    uint32_t now=mtime_read();
    if ((uint32_t)(now-last_poll)>=POLL_MS*TICKS_PER_MS) { last_poll=now; sample_keys(active_input); }
}
// Compact result glyphs, drawn only once; no dependency on the launcher.
static const uint8_t result_font[][5] = {
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x00,0x00,0x00,0x00,0x00}, // space
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x40,0x40,0x40,0x40}, // L
};

static void show_result(bool success) {
    static const uint8_t fail_msg[] = {0,1,2,3,4,5,6,3,7};
    static const uint8_t win_msg[] = {8,9,3,1,7};
    const uint8_t *msg = success ? win_msg : fail_msg;
    unsigned n = success ? sizeof(win_msg) : sizeof(fail_msg);
    unsigned x = success ? 34u : 10u;
    uint16_t color = success ? LCD_LIME : LCD_RED;
    if (!lcd_fill_rect(52u, 8u, 24u, 112u, LCD_BLACK)) return;
    for (unsigned i = 0; i < n; ++i, x += 12u) {
        uint32_t *dst = strip;
        for (int col = 5; col >= 0; --col) {
            uint8_t bits = col == 5 ? 0u : result_font[msg[i]][col];
            for (unsigned rep = 0; rep < 2u; ++rep)
                for (unsigned y = 0; y < 8u; ++y)
                    *dst++ = bits & (1u << y) ? LCD_PACK(color, color) : 0u;
        }
        if (!lcd_draw_rect(56u, LCD_HEIGHT - x - 12u, 16u, 12u, strip)) return;
    }
}

/******************************* Public entry *******************************/
void mario(void) {
    active_input=0; key_init(); seg_init();
    seg_write_byte(SEG_DIGIT_3,0u);
    seg_write_byte(SEG_DIGIT_1,0x40u);
    if (!lcd_init()) return;
    world = stage = 0; lives = MARIO_LIVES; coins_hi = coins_lo = shield = 0; star_ticks=0;
    update_life_digits(); enter_stage();
    if (!render()) return;
    // Don't consume the menu selection press as a game input.
    while (key_read_all()) timer_delay_ms(POLL_MS);
    static Input in; in=(Input){0}; active_input=&in; last_poll=mtime_read();
    for (;;) {
        uint32_t start = mtime_read();
        sample_keys(&in);
        if (in.turn) { face_left=!face_left; in.turn=false; }
        step(in.stable,in.jump); in.jump = false;
        if (lost) {
            --lives; update_life_digits(); sync_hud();
            if (!lives) { if (render()) show_result(false); return; }
            respawn();
        } else if (won) {
            if (++stage == STAGE_COUNT) {
                stage = 0;
                if (++world == WORLD_COUNT) { show_result(true); return; }
            }
            enter_stage();
        }
        if (!render()) return;
        // Rendering is counted in the frame budget. No simulated catch-up burst.
        uint32_t deadline = start + FRAME_MS*TICKS_PER_MS;
        do {
            sample_keys(&in);
            if (due(mtime_read(),deadline)) break;
            timer_delay_ms(POLL_MS);
        } while (!due(mtime_read(),deadline));
    }
}