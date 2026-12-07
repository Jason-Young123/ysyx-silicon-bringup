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
#define PLAYER_SPEED   3
#define JUMP_V         (-152)
#define GRAVITY        10
#define FALL_MAX       128
#define SHORT_JUMP_V   (-86)
#define CAMERA_ANCHOR  40
#define MAX_COLS       112
#define MAX_ENEMIES    26
#define WORLD_COUNT    8u
#define STAGE_COUNT    4u
#define RESPAWN_GRACE  24u

_Static_assert(LCD_WIDTH == 128u && LCD_HEIGHT == 128u, "128x128 LCD required");
_Static_assert(MARIO_LIVES > 0 && MARIO_LIVES <= 99, "MARIO_LIVES must be in 1..99");

enum Tile { T_SKY, T_CLOUD, T_HILL, T_REEDS, T_GROUND, T_STONE, T_CRATE, T_POWER, T_SPENT, T_COLUMN, T_COIN, T_GEM, T_GOAL, T_HUD, T_COINHUD, T_LIFEHUD, T_GEMHUD, T_DIGIT0, T_DIGIT1, T_DIGIT2, T_DIGIT3, T_DIGIT4, T_DIGIT5, T_DIGIT6, T_DIGIT7, T_DIGIT8, T_DIGIT9, TILE_COUNT };
// 4-bit art indices, two words per logical row. Expanded only on world changes.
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
    { // POWER
        0xAAAAAAAAu, 0xAAAAAAAAu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xC7777BBAu, 0xABB7777Cu,
        0xCC777BBAu, 0xABB777CCu, 0xCCC77BBAu, 0xABB77CCCu, 0xCCCC7BBAu, 0xABB7CCCCu, 0xCCCCCBBAu, 0xABBCCCCCu,
        0xCCCCCBBAu, 0xABBCCCCCu, 0xCCCC7BBAu, 0xABB7CCCCu, 0xCCC77BBAu, 0xABB77CCCu, 0xCC777BBAu, 0xABB777CCu,
        0xC7777BBAu, 0xABB7777Cu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xBBBBBBBAu, 0xABBBBBBBu, 0xAAAAAAAAu, 0xAAAAAAAAu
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
};
static const uint32_t player_art[3][16] = {
    {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x05FFFE40u, 0x01BFFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00150140u, 0x00150150u, 0x00150150u},
    {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x05FFFE40u, 0x01BFFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00050540u, 0x00140150u, 0x00540054u},
    {0x00155400u, 0x005AA500u, 0x016AA940u, 0x01BFFA40u, 0x05FFFE40u, 0x01BFFA40u, 0x005AA500u, 0x005D5D40u, 0x015FFD50u, 0x01BFFF90u, 0x017FFF50u, 0x007FFF40u, 0x00555540u, 0x00155540u, 0x00050150u, 0x00540050u},
};
static const uint32_t enemy_art[2][16] = {
    {0x00000000u, 0x00000000u, 0x00140140u, 0x00050500u, 0x00015400u, 0x0016A940u, 0x005AAA50u, 0x016AAA94u, 0x01AFAFA4u, 0x01AFAFA4u, 0x016AAA94u, 0x00555550u, 0x00141450u, 0x00501414u, 0x01400505u, 0x00000000u},
    {0x00000000u, 0x00000000u, 0x00140140u, 0x00050500u, 0x00015400u, 0x0016A940u, 0x005AAA50u, 0x016AAA94u, 0x01AFAFA4u, 0x01AFAFA4u, 0x016AAA94u, 0x00555550u, 0x00501414u, 0x01400505u, 0x00050140u, 0x00000000u},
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
static const uint16_t player_colors[4] = {0, 0x1929, 0xFEC6, 0x15D8};
static const uint16_t enemy_colors[4] = {0, 0x3189, 0xB35F, 0xFFF2};

// Each map is a sequence of eight-column modules. Start/end padding is added automatically.
// Different combinations, gaps, obstacle heights, and enemy patrols in each course.
// 0 meadow, 1 crates, 2 ravine, 3 pillars, 4 steps, 5 low platform, 6 bridge, 7 gauntlet.
static const uint8_t courses[WORLD_COUNT][STAGE_COUNT][12] = {
    {{0,1,0,3,2,1,4,0,6,3,1,4},{1,0,5,2,3,1,6,0,4,2,5,3},{0,3,6,1,4,2,5,3,0,6,1,7},{4,1,2,3,6,5,0,7,2,4,1,6}},
    {{0,6,2,1,6,4,3,2,5,6,0,4},{2,5,6,0,3,2,6,1,4,5,2,7},{6,3,1,6,2,4,5,6,3,1,2,4},{3,2,6,5,4,6,2,7,1,6,5,7}},
    {{1,4,3,2,4,0,7,3,4,6,1,2},{3,4,5,7,1,4,2,3,7,0,4,6},{4,7,1,3,4,2,6,7,3,4,5,1},{7,4,2,5,3,7,4,6,1,2,7,4}},
    {{0,5,1,3,5,6,0,4,5,2,7,1},{5,3,0,7,5,2,4,1,6,5,3,7},{1,5,6,3,7,5,2,4,6,5,1,3},{5,7,3,2,5,6,4,7,2,3,5,7}},
    {{0,2,6,4,2,3,6,1,2,5,4,7},{6,2,4,3,6,2,5,7,4,2,6,3},{2,6,7,4,3,2,6,5,7,1,2,4},{4,2,7,6,5,2,4,7,6,2,3,7}},
    {{3,5,4,7,2,1,5,6,4,7,2,3},{7,3,2,5,6,4,7,1,5,3,2,6},{5,7,4,2,3,5,7,6,4,2,1,7},{7,2,4,5,7,3,6,2,5,7,4,3}},
    {{1,7,3,5,2,7,4,6,5,3,7,2},{7,5,2,4,7,6,3,5,7,2,4,7},{4,3,7,2,6,5,7,3,2,4,7,6},{7,6,5,7,2,4,3,7,6,5,2,7}},
    {{3,7,4,2,7,5,6,4,7,2,3,7},{7,2,5,7,4,6,7,3,2,5,7,4},{4,7,6,3,7,2,5,7,4,6,2,7},{7,4,7,2,6,7,5,3,7,2,4,7}}
};

typedef struct { int16_t x, y; uint8_t kind, frame; } Sprite;
typedef struct { int16_t x, lo, hi; int8_t dir; uint8_t state; } Enemy;
static uint8_t map[MAX_COLS][GRID], view[GRID][GRID], dirty[GRID];
static uint32_t tile_words[TILE_COUNT][128]; // Prepacked for the mounted LCD.
static uint32_t strip[1024];                // 128x16 RGB565, 4 KiB; no framebuffer.
static Sprite sprites[MAX_ENEMIES + 1], old_sprite[MAX_ENEMIES + 1];
static Enemy enemies[MAX_ENEMIES];
static uint8_t visible_ids[MAX_ENEMIES + 1], visible_count;
static unsigned world, stage, cols, enemy_count;
static int px, py, py_fp, vy, cam, safe_x, safe_y;
static uint8_t coins_hi, coins_lo, lives, life_hi, life_lo, shield, hurt, tick, walk, jump_buffer;
static bool grounded, won, lost;

static inline bool due(uint32_t now, uint32_t deadline) { return (int32_t)(now - deadline) >= 0; }
static inline bool solid(uint8_t t) { return t >= T_GROUND && t <= T_COLUMN; }
static inline uint8_t tile_at(int x, int y) {
    if (x < 0 || x >= (int)(cols << TILE_SHIFT) || y < TILE_SIZE) return T_STONE;
    if (y >= 128) return T_SKY;
    return map[(unsigned)x >> TILE_SHIFT][(unsigned)y >> TILE_SHIFT];
}
static inline bool solid_at(int x, int y) { return solid(tile_at(x, y)); }
static inline bool blocked_row(int x, int y) { return solid_at(x, y) || solid_at(x + PLAYER_W - 1, y); }
static inline bool blocked_col(int x, int y) { return solid_at(x, y) || solid_at(x, y + PLAYER_H - 1); }

static void prepare_tiles(void) {
    const uint16_t *pal = palettes[world];
    for (unsigned t = 0; t < TILE_COUNT; ++t) {
        uint32_t *dst = tile_words[t];
        for (int x = 15; x >= 0; --x) {
            unsigned w = (unsigned)x >> 3, shift = ((unsigned)x & 7u) << 2;
            for (unsigned y = 0; y < 16; y += 2) {
                unsigned a = (tile_art[t][(y << 1) + w] >> shift) & 15u;
                unsigned b = (tile_art[t][((y + 1u) << 1) + w] >> shift) & 15u;
                *dst++ = LCD_PACK(pal[a], pal[b]);
            }
        }
    }
}

static void spawn(unsigned lo, unsigned hi) {
    if (enemy_count == MAX_ENEMIES || lo > hi) return;
    Enemy *e = &enemies[enemy_count++];
    e->lo = (int16_t)(lo << TILE_SHIFT); e->hi = (int16_t)(hi << TILE_SHIFT);
    e->x = e->hi; e->dir = -1; e->state = 0;
}

static inline void put(unsigned c, unsigned r, uint8_t t) { map[c][r] = t; }

// Modules have clear entry/exit tiles; two-tile pits and obstacles <=32px.
static void build_module(unsigned b, unsigned kind) {
    switch (kind) {
    case 0:
        put(b+2,4,T_COIN); put(b+3,5,T_COIN); put(b+4,5,T_COIN);
        spawn(b+3,b+6); break;
    case 1:
        put(b+1,4,T_CRATE); put(b+2,4,T_POWER); put(b+3,4,T_CRATE);
        put(b+4,5,T_COIN); spawn(b+4,b+6); break;
    case 2:
        put(b+3,7,T_SKY); put(b+4,7,T_SKY);
        put(b+2,5,T_COIN); put(b+3,4,T_COIN); put(b+4,4,T_COIN); put(b+5,5,T_COIN); break;
    case 3:
        put(b+2,6,T_COLUMN); put(b+3,6,T_COLUMN);
        put(b+4,5,T_COIN); put(b+5,4,T_COIN); spawn(b+5,b+6); break;
    case 4:
        put(b+2,6,T_STONE); put(b+3,6,T_STONE); put(b+3,5,T_STONE);
        put(b+4,6,T_STONE); put(b+4,5,T_STONE); put(b+5,6,T_STONE); put(b+4,3,T_COIN); break;
    case 5:
        put(b+2,4,T_STONE); put(b+3,4,T_CRATE); put(b+4,4,T_POWER);
        put(b+2,3,T_COIN); put(b+4,3,T_COIN); spawn(b+4,b+6); break;
    case 6:
        put(b+3,7,T_SKY); put(b+4,7,T_SKY);
        put(b+3,5,T_STONE); put(b+4,5,T_STONE); put(b+3,3,T_COIN); put(b+4,3,T_COIN); break;
    case 7:
        put(b+2,6,T_COLUMN); put(b+3,6,T_COLUMN); put(b+3,5,T_COLUMN);
        put(b+4,3,T_COIN); put(b+5,4,T_COIN); spawn(b+5,b+6); break;
    }
}

static void init_map(void) {
    cols = 112u; // 8 columns of entry, 12*8 modules, 8 columns of exit.
    enemy_count = 0;
    for (unsigned c = 0; c < cols; ++c) {
        for (unsigned r = 0; r < GRID; ++r) map[c][r] = T_SKY;
        map[c][7] = T_GROUND;
        // Broad scenery closer to the action. Avoid the HUD and collision terrain.
        if ((c & 7u) == 1u || (c & 7u) == 2u) put(c,2,T_CLOUD);
        if ((c & 3u) == 0u || (c & 3u) == 1u) put(c,5,T_HILL);
        if ((c & 3u) == 2u) put(c,6,T_REEDS);
    }
    put(3,5,T_COIN); put(4,4,T_COIN); put(5,4,T_CRATE); put(6,4,T_POWER);
    for (unsigned i = 0; i < 12u; ++i) build_module(8u + (i << 3), courses[world][stage][i]);
    put(109,6,T_GOAL); // Original exit portal; not a flagpole.
}

static inline void set_view(unsigned c, unsigned r, uint8_t id) {
    if (view[r][c] == id) return;
    view[r][c] = id; dirty[r] |= (uint8_t)(1u << c);
}

static void set_tile(unsigned c, unsigned r, uint8_t id) {
    map[c][r] = id;
    unsigned sx = c - ((unsigned)cam >> TILE_SHIFT);
    if (sx < GRID && r != 0u) set_view(sx,r,id);
}

static void update_life_digits(void) {
    unsigned n = lives, tens = 0;
    while (n >= 10u) { n -= 10u; ++tens; }
    life_hi = (uint8_t)tens; life_lo = (uint8_t)n;
}

static void sync_hud(void) {
    set_view(0,0,T_COINHUD); set_view(1,0,T_DIGIT0 + coins_hi); set_view(2,0,T_DIGIT0 + coins_lo);
    set_view(3,0,T_HUD); set_view(4,0,shield ? T_GEMHUD : T_HUD);
    set_view(5,0,T_LIFEHUD); set_view(6,0,T_DIGIT0 + life_hi); set_view(7,0,T_DIGIT0 + life_lo);
}

static void sync_view(void) {
    unsigned base = (unsigned)cam >> TILE_SHIFT;
    for (unsigned r = 1; r < GRID; ++r)
        for (unsigned c = 0; c < GRID; ++c) set_view(c,r,map[base+c][r]);
    sync_hud();
}

static inline void coin_add(void) {
    if (coins_hi == 9u && coins_lo == 9u) return;
    if (++coins_lo == 10u) { coins_lo = 0; ++coins_hi; }
}

static void bump(int x, int y) {
    if ((unsigned)x >= (cols << TILE_SHIFT) || y < TILE_SIZE || y >= 128) return;
    unsigned c = (unsigned)x >> TILE_SHIFT, r = (unsigned)y >> TILE_SHIFT;
    uint8_t t = map[c][r];
    if (t == T_CRATE) { set_tile(c,r,T_SPENT); coin_add(); }
    else if (t == T_POWER) { set_tile(c,r,T_SPENT); shield = 1u; }
    else if (t == T_STONE && shield) set_tile(c,r,T_SKY);
}

static void collect(void) {
    int c0 = px >> TILE_SHIFT, c1 = (px + PLAYER_W - 1) >> TILE_SHIFT;
    int r0 = py >> TILE_SHIFT, r1 = (py + PLAYER_H - 1) >> TILE_SHIFT;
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

static void player_step(bool right, bool jump, bool held) {
    walk = 0;
    if (right) {
        for (unsigned i = 0; i < PLAYER_SPEED; ++i) {
            if (blocked_col(px + PLAYER_W,py)) break;
            ++px; walk = 1u;
        }
    }
    grounded = blocked_row(px,py + PLAYER_H);
    if (jump) jump_buffer = 4u;
    if (jump_buffer && grounded) { vy = JUMP_V; grounded = false; jump_buffer = 0; }
    else if (jump_buffer) --jump_buffer;
    if (!held && vy < SHORT_JUMP_V) vy = SHORT_JUMP_V;
    vy += GRAVITY;
    if (vy > FALL_MAX) vy = FALL_MAX;
    int target_fp = py_fp + vy, target = target_fp >> 4;
    while (py < target) {
        if (blocked_row(px,py + PLAYER_H)) { vy = 0; target_fp = py << 4; break; }
        ++py;
    }
    while (py > target) {
        if (blocked_row(px,py - 1)) {
            bump(px,py-1);
            if ((px >> TILE_SHIFT) != ((px + PLAYER_W - 1) >> TILE_SHIFT)) bump(px + PLAYER_W - 1,py-1);
            vy = 0; target_fp = py << 4; break;
        }
        --py;
    }
    py_fp = target_fp;
    grounded = blocked_row(px,py + PLAYER_H);
    if (grounded && vy >= 0) {
        vy = 0; py_fp = py << 4;
        if (solid_at(px,py + PLAYER_H) && solid_at(px + PLAYER_W - 1,py + PLAYER_H)) { safe_x = px; safe_y = py; }
    }
    if (py >= 128) { lost = true; return; }
    collect();
}

static void update_enemies(int old_bottom, bool falling) {
    if (hurt) --hurt;
    for (unsigned i = 0; i < enemy_count; ++i) {
        Enemy *e = &enemies[i];
        if (e->state == 2u) continue;
        if (e->state == 0u) {
            if (e->x >= cam + 144) continue;
            e->state = 1u;
        }
        if (e->x + 16 < cam - 16 || e->x >= cam + 144) continue;
        if (world >= 4u || !(tick & 1u)) {
            int nx = e->x + e->dir;
            if (nx < e->lo || nx > e->hi) e->dir = (int8_t)-e->dir;
            else e->x = (int16_t)nx;
        }
        if (px >= e->x + 16 || px + PLAYER_W <= e->x || py >= GROUND || py + PLAYER_H <= GROUND - 14) continue;
        if (falling && old_bottom <= GROUND - 12) {
            e->state = 2u; vy = -96; grounded = false;
        } else if (!hurt) {
            if (shield) { shield = 0; hurt = RESPAWN_GRACE; }
            else { lost = true; return; }
        }
    }
}

static void update_camera(void) {
    int next = px > CAMERA_ANCHOR ? (px - CAMERA_ANCHOR) & ~(TILE_SIZE - 1) : 0;
    int max_cam = (int)(cols << TILE_SHIFT) - 128;
    if (next > max_cam) next = max_cam;
    if (next != cam) { cam = next; sync_view(); }
}

static void mark_sprite(const Sprite *s) {
    if (!s->kind || s->x >= 128 || s->x + 16 <= 0 || s->y >= 128 || s->y + 16 <= TILE_SIZE) return;
    int x0 = s->x < 0 ? 0 : s->x, x1 = s->x + 15;
    int y0 = s->y < TILE_SIZE ? TILE_SIZE : s->y, y1 = s->y + 15;
    if (x1 > 127) x1 = 127;
    if (y1 > 127) y1 = 127;
    unsigned c0 = (unsigned)x0 >> TILE_SHIFT, c1 = (unsigned)x1 >> TILE_SHIFT;
    uint8_t mask = (uint8_t)(((1u << (c1 - c0 + 1u)) - 1u) << c0);
    for (unsigned r = (unsigned)y0 >> TILE_SHIFT; r <= (unsigned)y1 >> TILE_SHIFT; ++r) dirty[r] |= mask;
}

static void update_sprites(void) {
    visible_count = 0;
    sprites[0] = (Sprite){(int16_t)(px-cam),(int16_t)py,(uint8_t)(hurt && (tick & 2u) ? 0u : 1u),(uint8_t)(!grounded ? 2u : walk ? (tick >> 1) & 1u : 0u)};
    for (unsigned i = 0; i < enemy_count; ++i) {
        Enemy *e = &enemies[i];
        bool visible = e->state == 1u && e->x + 16 > cam && e->x < cam + 128;
        sprites[i+1] = (Sprite){(int16_t)(e->x-cam),GROUND-16,(uint8_t)(visible ? 2u : 0u),(uint8_t)((tick >> 2) & 1u)};
    }
    for (unsigned i = 0; i <= enemy_count; ++i) {
        Sprite *a = &old_sprite[i], *b = &sprites[i];
        if (b->kind) visible_ids[visible_count++] = (uint8_t)i;
        if (a->kind == b->kind && (!a->kind || (a->x == b->x && a->y == b->y && a->frame == b->frame))) continue;
        mark_sprite(a); mark_sprite(b); *a = *b;
    }
}

// Rotate logical pixels into the same physical direction as snake.c and the previous app.
static void overlay(const Sprite *s, int x0, int xend, int y0) {
    if (!s->kind || s->x >= xend || s->x + 16 <= x0 || s->y >= y0 + 16 || s->y + 16 <= y0) return;
    const uint32_t *art = s->kind == 1u ? player_art[s->frame] : enemy_art[s->frame];
    const uint16_t *pal = s->kind == 1u ? player_colors : enemy_colors;
    int ly0 = s->y > y0 ? s->y : y0, ly1 = s->y + 16 < y0 + 16 ? s->y + 16 : y0 + 16;
    int lx0 = s->x > x0 ? s->x : x0, lx1 = s->x + 16 < xend ? s->x + 16 : xend;
    for (int y = ly0; y < ly1; ++y) {
        uint32_t bits = art[y-s->y] >> ((unsigned)(lx0-s->x) << 1);
        unsigned row = (unsigned)(y-y0);
        uint32_t *dst = strip + (((unsigned)(xend-1-lx0)) << 3) + (row >> 1);
        for (int x = lx0; x < lx1; ++x, bits >>= 2) {
            unsigned color = bits & 3u;
            if (color) {
                if (row & 1u) *dst = (*dst & 0xFFFF0000u) | pal[color];
                else *dst = (*dst & 0x0000FFFFu) | ((uint32_t)pal[color] << 16);
            }
            if (x + 1 < lx1) dst -= 8;
        }
    }
}

static inline __attribute__((always_inline)) void copy_tile(uint32_t *dst, const uint32_t *src) {
#if defined(__riscv)
    uint32_t n = 128u;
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
    for (unsigned i = 0; i < 128u; ++i) dst[i] = src[i];
#endif
}

static inline bool overlaps_run(const Sprite *s, int x0, int xend, int y) {
    return s->kind && s->x < xend && s->x + 16 > x0 && s->y < y + 16 && s->y + 16 > y;
}

static bool draw_run(unsigned r, unsigned start, unsigned end) {
    unsigned x0 = start << TILE_SHIFT, xend = end << TILE_SHIFT, y = r << TILE_SHIFT;
    bool actors = false;
    if (r != 0u) for (unsigned i = 0; i < visible_count; ++i)
        if (overlaps_run(&sprites[visible_ids[i]],(int)x0,(int)xend,(int)y)) { actors = true; break; }
    unsigned id = view[r][start];
    if (!actors) {
        if (id == T_SKY || id == T_HUD) {
            unsigned c = start+1u;
            while (c < end && view[r][c] == id) ++c;
            if (c == end) return lcd_fill_rect(y,LCD_HEIGHT-xend,TILE_SIZE,xend-x0,(uint16_t)tile_words[id][0]);
        }
        // Send tiles straight from their packed cache; no strip copy required.
        for (unsigned c = start; c < end; ++c)
            if (!lcd_draw_rect(y,LCD_HEIGHT-((c+1u)<<TILE_SHIFT),TILE_SIZE,TILE_SIZE,tile_words[view[r][c]])) return false;
        return true;
    }
    uint32_t *dst = strip;
    for (unsigned c = end; c > start; --c,dst += 128) copy_tile(dst,tile_words[view[r][c-1u]]);
    for (unsigned i = 0; i < visible_count; ++i) overlay(&sprites[visible_ids[i]],(int)x0,(int)xend,(int)y);
    return lcd_draw_rect(y,LCD_HEIGHT-xend,TILE_SIZE,xend-x0,strip);
}

static bool render(void) {
    for (unsigned r = 0; r < GRID; ++r) {
        uint32_t bits = dirty[r], c = 0;
        while (bits) {
            while (!(bits & 1u)) { bits >>= 1; ++c; }
            unsigned start = c;
            do { bits >>= 1; ++c; } while (bits & 1u);
            if (!draw_run(r,start,c)) return false;
        }
        dirty[r] = 0;
    }
    return true;
}

static void enter_stage(void) {
    init_map();
    px = safe_x = 16; py = safe_y = GROUND-PLAYER_H; py_fp = py<<4;
    vy = cam = 0; hurt = tick = walk = jump_buffer = 0; grounded = true; won = lost = false;
    for (unsigned r = 0; r < GRID; ++r) {
        dirty[r] = 0;
        for (unsigned c = 0; c < GRID; ++c) view[r][c] = 0xFFu;
    }
    for (unsigned i = 0; i <= enemy_count; ++i) { sprites[i] = (Sprite){0}; old_sprite[i] = (Sprite){0}; }
    sync_view(); update_sprites();
    seg_write_char(SEG_DIGIT_2,(char)('1'+world));
    seg_write_char(SEG_DIGIT_0,(char)('1'+stage));
}

// Enemy death: same coordinates. Pit death: find the closest valid previous landing.
static void respawn(void) {
    if (py >= 128) { px = safe_x; py = safe_y; }
    py_fp = py << 4; vy = 0; lost = false; shield = 0; hurt = RESPAWN_GRACE; jump_buffer = 0;
    grounded = blocked_row(px,py+PLAYER_H);
    update_camera(); sync_hud(); update_sprites();
}

static void step(uint8_t keys, bool jump) {
    ++tick;
    int old_bottom = py+PLAYER_H;
    player_step((keys & 1u) != 0u,jump,(keys & 2u) != 0u);
    if (!lost) update_enemies(old_bottom,vy >= 0);
    if (lost) return;
    update_camera(); sync_hud(); update_sprites();
    if (px >= (109 << TILE_SHIFT)) won = true;
}

typedef struct { uint8_t raw, stable, samples; bool jump; } Input;
static inline void sample_keys(Input *in) {
    uint8_t k = key_read_all();
    if (k != in->raw) { in->raw = k; in->samples = 1; return; }
    if (in->samples < 2u && ++in->samples == 2u) {
        if ((k & 2u) && !(in->stable & 2u)) in->jump = true;
        in->stable = k;
    }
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
    key_init(); seg_init();
    seg_write_byte(SEG_DIGIT_3,0u);
    seg_write_byte(SEG_DIGIT_1,0x40u);
    if (!lcd_init()) return;
    world = stage = 0; lives = MARIO_LIVES; coins_hi = coins_lo = shield = 0;
    update_life_digits(); prepare_tiles(); enter_stage();
    if (!render()) return;
    // Don't consume the menu selection press as a game input.
    while (key_read_all()) timer_delay_ms(POLL_MS);
    Input in = {0};
    for (;;) {
        uint32_t start = mtime_read();
        sample_keys(&in);
        step(in.stable,in.jump); in.jump = false;
        if (lost) {
            --lives; update_life_digits(); sync_hud();
            if (!lives) { if (render()) show_result(false); return; }
            respawn();
        } else if (won) {
            if (++stage == STAGE_COUNT) {
                stage = 0;
                if (++world == WORLD_COUNT) { show_result(true); return; }
                prepare_tiles();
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
