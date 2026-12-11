#ifndef YSYX_TETRIS_TILES_H
#define YSYX_TETRIS_TILES_H

// 6x6 tile in physical LCD order. Right/bottom gaps distinguish each block.
// Repetition permits a single transfer for hot same-color run (1..4 cells).
#define TP(a,b) LCD_PACK(a,b)
#define TF UI_FIELD
#define TET_TILE(base,light,shade) \
    TP(TF,TF), TP(TF,TF), TP(TF,TF), \
    TP(TF,base), TP(base,base), TP(TF,TF), \
    TP(light,base), TP(base,base), TP(shade,TF), \
    TP(light,base), TP(base,base), TP(shade,TF), \
    TP(light,base), TP(base,base), TP(shade,TF), \
    TP(TF,base), TP(base,base), TP(TF,TF)
#define TET_TWO(b,l,s) TET_TILE(b,l,s), TET_TILE(b,l,s)
#define TET_FOUR(b,l,s) TET_TWO(b,l,s), TET_TWO(b,l,s)
static const uint32_t tet_tiles[7][72] = {
    {TET_FOUR(LCD_RGB565(36,191,218), LCD_RGB565(139,248,255), LCD_RGB565(20,126,160))},
    {TET_FOUR(LCD_RGB565(241,190,51), LCD_RGB565(255,234,140), LCD_RGB565(174,119,26))},
    {TET_FOUR(LCD_RGB565(164,104,237), LCD_RGB565(226,181,255), LCD_RGB565(111,61,176))},
    {TET_FOUR(LCD_RGB565(64,206,130), LCD_RGB565(151,250,185), LCD_RGB565(26,138,81))},
    {TET_FOUR(LCD_RGB565(240,96,113), LCD_RGB565(255,178,179), LCD_RGB565(170,46,64))},
    {TET_FOUR(LCD_RGB565(72,130,246), LCD_RGB565(158,196,255), LCD_RGB565(40,77,182))},
    {TET_FOUR(LCD_RGB565(250,146,64), LCD_RGB565(255,211,146), LCD_RGB565(182,88,30))}
};
#undef TET_FOUR
#undef TET_TWO
#undef TET_TILE
#undef TF
#undef TP

#endif
