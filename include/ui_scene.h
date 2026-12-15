#ifndef YSYX_UI_SCENE_H
#define YSYX_UI_SCENE_H
#include "ui.h"

// Single synchronous owner. Record a full logical scene, then present changed
// 16x16 tiles, merging neighboring tiles into one rotated LCD window.
// Invalidate after any direct LCD access by a different app.
enum { UIS_NORMAL=1, UIS_LARGE=2, UIS_COMPACT=3, UIS_HINT=4 };
enum { UIS_LEFT, UIS_CENTER, UIS_RIGHT };
void uis_invalidate(void);
bool uis_begin(uint16_t bg);
bool uis_present(void);
bool uis_rect(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color);
// One-pixel outline. The handle is valid after the scene is presented.
bool uis_outline(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color,uint8_t *handle);
// Change only the outline pixels, directly using solid-color LCD transfers;
// also update the retained command so a later scene diff stays correct.
bool uis_recolor_outline(uint8_t handle,uint16_t color);
bool uis_round(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t bg,uint16_t edge);
bool uis_text(uint32_t x,uint32_t y,uint32_t w,const char *s,uint16_t fg,uint16_t bg,bool center);
bool uis_hint(uint32_t y,const char *s,uint16_t fg,uint16_t bg);
bool uis_center(uint32_t y,const char *s,uint16_t fg,uint16_t bg);
bool uis_number(uint32_t x,uint32_t y,uint32_t digits,uint32_t value,uint16_t fg,uint16_t bg);
bool uis_message_card(const char *title,const char *detail,const char *hint,uint16_t accent);
bool uis_glyphs(uint32_t x,uint32_t y,uint32_t w,const char *s,uint32_t style,uint32_t align,uint16_t fg,bool ellipsis);
// masks are immutable column bitmaps, bit 0 = top. Up to 32px high.
bool uis_mask(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint32_t *columns,uint16_t fg);
#endif
