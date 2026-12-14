// Host-only RGB565 LCD mock. Include private draw helpers, discard hardware paths.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../apps/net_test.c"
#include "../../apps/app_menu.c"

static uint16_t lcd[128][128];
bool lcd_clear(uint16_t color) {
    for (unsigned y=0;y<128;++y) for (unsigned x=0;x<128;++x) lcd[y][x]=color;
    return true;
}
bool lcd_fill_rect(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t color) {
    assert(x+w<=128 && y+h<=128);
    for (uint32_t j=0;j<h;++j) for (uint32_t i=0;i<w;++i) lcd[y+j][x+i]=color;
    return true;
}
bool lcd_draw_rect(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint32_t *pixels) {
    assert(x+w<=128 && y+h<=128);
    for (uint32_t j=0;j<h;++j) for (uint32_t i=0;i<w;++i) {
        uint32_t p=j*w+i; lcd[y+j][x+i]=(uint16_t)(pixels[p/2]>>(p%2?0:16));
    }
    return true;
}
static void output(const char *path) {
    FILE *f=fopen(path,"wb"); assert(f);
    fprintf(f,"P6\n128 128\n255\n");
    for (unsigned y=0;y<128;++y) for (unsigned x=0;x<128;++x) {
        uint16_t c=lcd[127-x][y];
        fputc(((c>>11)&31u)*255u/31u,f); fputc(((c>>5)&63u)*255u/63u,f); fputc((c&31u)*255u/31u,f);
    }
    fclose(f);
}
int main(void) {
    assert(MENU_ICON_COUNT==13u && PAGES==3u);
    for (uint32_t i=0;i<COUNT;++i) results[i].status=RESULT_NONE;
    results[0].status=NET_OK; results[0].ms=42;
    results[1].status=NET_ERR_AT;
    results[2].status=NET_OK; results[2].ms=27;
    results[3].status=NET_ERR_TIMEOUT;
    results[4].status=RESULT_NONE;
    assert(lcd_clear(UI_BG));
    assert(app_centered_text(1u,"NET TEST",UI_ACCENT,UI_BG));
    assert(app_centered_text(104u,"BOTH: PING",UI_TEXT,UI_BG));
    assert(app_centered_text(116u,"HOLD BOTH 2S: MENU",UI_MUTED,UI_BG));
    assert(list(0,2,true)); output("/tmp/net-test-ui.ppm");
    assert(list(10,11,false)); // Partial last page, no access beyond host table.
    assert(row(1,11,true));
    assert(menu_icon(21,27,12)); // packed Net Test icon
    puts("Net Test UI bounds/render PASS");
    return 0;
}
