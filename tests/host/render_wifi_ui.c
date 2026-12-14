// Host-only RGB565 LCD mock. Include private draw helpers, discard hardware paths.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../apps/wifi_manager.c"
#include "../../src/Vkeyboard.c"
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
    scan.count=12; scan.total=12;
    scan.ap[0]=(wifi_ap_t){.ssid="608",.rssi=-40,.channel=1,.auth=3,.bssid={1,2,3,4,5,6}};
    scan.ap[1]=(wifi_ap_t){.ssid="YSLWIFI_7231",.rssi=-56,.channel=1,.auth=3,.bssid={0x88,0x52,4,0xb5,0x72,0x31}};
    scan.ap[2]=(wifi_ap_t){.ssid="Anaya",.rssi=-59,.channel=6,.auth=3,.bssid={2,2,3,4,5,6}};
    link=(wifi_link_t){.connected=true,.ssid="YSLWIFI_7231",.rssi=-56,.channel=1,.ip="192.168.1.105",.bssid={0x88,0x52,4,0xb5,0x72,0x31}};
    sync_link_entry();
    assert(list_count()==12 && entry(0)==&scan.ap[1] && entry(1)==&scan.ap[0] && entry(2)==&scan.ap[2]);
    assert(list_frame(0,WIFI_OK)); output("/tmp/wifi-list.ppm");
    // Missing linked BSSID must be prepended without disturbing the existing order.
    wifi_link_t saved=link;
    link.bssid[0]=0x99; sync_link_entry();
    assert(list_count()==13 && entry(0)==&link_ap && entry(1)==&scan.ap[0] && entry(2)==&scan.ap[1]);
    link.connected=false; sync_link_entry();
    assert(list_count()==12 && entry(0)==&scan.ap[0] && entry(1)==&scan.ap[1]);
    link=saved; sync_link_entry();
    assert(draw("YSLWIFI_7231","test123",7,true,0,8)); output("/tmp/wifi-keyboard.ppm");
    assert(draw("YSLWIFI_7231","test123",7,true,2,17)); output("/tmp/wifi-symbols.ppm");
    assert(connection_frame(false)); output("/tmp/wifi-connected.ppm");
    assert(connection_frame(true)); output("/tmp/wifi-details.ppm");
    assert(error_frame("CONNECT FAIL","CHECK PASSWORD")); output("/tmp/wifi-error.ppm");
    assert(lcd_clear(UI_BG));
    assert(app_centered_text(1u,"YSYX / APPS",UI_TEXT,UI_BG));
    assert(menu_wifi_icon(true));
    unsigned lit=0;
    for (unsigned y=4;y<18;++y) for (unsigned x=1;x<11;++x) {
        uint16_t c=lcd[y][x]; if (c==LCD_RGB565(74,222,128)) ++lit;
    }
    assert(lit>0); output("/tmp/wifi-menu-icon.ppm");
    assert(menu_wifi_icon(false));
    for (unsigned y=4;y<18;++y) for (unsigned x=1;x<11;++x) assert(lcd[y][x]==UI_BG);
    puts("WiFi UI render PASS");
}
