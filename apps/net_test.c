#include "app.h"
#include "net.h"
#include "wifi.h"
#include "ui.h"
#include "key.h"
#include "timer.h"
#include "Vkeyboard.h"
#include "seg.h"
#include <string.h>

#pragma GCC optimize ("Os")

#define ROWS 5u
#define ROW_H 15u
#define RESULT_NONE 1
#define RESULT_BUSY 2
#define GREEN LCD_RGB565(74,222,128)
#define AMBER LCD_RGB565(255,192,92)
#define FOCUS LCD_RGB565(22,67,84)

static const char *const hosts[] = {
    "bing.com", "amazon.com", "baidu.com", "google.com", "github.com",
    "qq.com", "bilibili.com", "taobao.com", "jd.com", "163.com",
    "8.8.8.8", "1.1.1.1"
};
#define COUNT ((uint32_t)(sizeof(hosts)/sizeof(hosts[0])))
#define PAGES ((COUNT+ROWS-1u)/ROWS)
static struct { uint32_t ms; int status; } results[COUNT];

static void latency_text(char s[8], uint32_t ms) {
    if (ms>99999u) { memcpy(s,">99999",7u); return; }
    char buf[5]; uint32_t n=0, k=0;
    do { uint32_t q=ms/10u; buf[n++]=(char)('0'+ms-q*10u); ms=q; } while (ms);
    while (n) s[k++]=buf[--n];
    s[k++]='m'; s[k++]='s'; s[k]=0;
}

static bool row(uint32_t slot, uint32_t i, bool selected) {
    uint32_t y=24u+slot*ROW_H;
    if (i>=COUNT) return ui_fill(4u,y,120u,ROW_H,UI_BG);
    uint16_t bg=selected?FOCUS:UI_PANEL;
    char ms[8];
    const char *label="--"; uint16_t color=UI_MUTED;
    switch (results[i].status) {
        case NET_OK: latency_text(ms,results[i].ms); label=ms; color=GREEN; break;
        case RESULT_BUSY: label="PING..."; color=AMBER; break;
        case NET_ERR_TIMEOUT: label="TIMEOUT"; color=AMBER; break;
        case NET_ERR_UART: label="UARTERR"; color=UI_ALERT; break;
        case NET_ERR_AT: label="FAIL"; color=UI_ALERT; break;
        case NET_ERR_STATE: label="OFFLINE"; color=UI_ALERT; break;
        case RESULT_NONE: break;
        default: label="ERROR"; color=UI_ALERT; break;
    }
    return ui_fill(4u,y,120u,14u,bg) && ui_fill(4u,y,2u,14u,selected?UI_ACCENT:UI_LINE) &&
           ui_text(8u,y+2u,74u,hosts[i],selected?UI_ACCENT:UI_TEXT,bg,false) &&
           ui_text(82u,y+2u,42u,label,color,bg,true);
}

static bool status_line(uint32_t top, bool connected) {
    char page[]="1/3"; page[0]=(char)('1'+top/ROWS); page[2]=(char)('0'+PAGES);
    return ui_text(4u,12u,96u,connected?"WIFI ONLINE":"JOIN WIFI FIRST",connected?GREEN:AMBER,UI_BG,false) &&
           ui_text(104u,12u,20u,page,UI_MUTED,UI_BG,true);
}

static bool list(uint32_t top, uint32_t selected, bool connected) {
    if (!status_line(top,connected)) return false;
    for (uint32_t j=0;j<ROWS;++j) if (!row(j,top+j,top+j==selected)) return false;
    return true;
}

static bool check_link(void) {
    if (net_busy() && net_recover()!=NET_OK) return false;
    if (!wifi_link_cached() && wifi_prepare()!=WIFI_OK) return false;
    wifi_link_t link;
    return wifi_link_query(&link,true)==WIFI_OK && link.connected && link.ip[0];
}

void net_test(void) {
    for (uint32_t i=0;i<COUNT;++i) results[i].status=RESULT_NONE;
    uint32_t selected=0, top=0;
    key_gesture_t keys;
    key_init(); seg_display_deci(0);
    if (!lcd_clear(UI_BG) || !app_centered_text(1u,"NET TEST",UI_ACCENT,UI_BG) ||
        !ui_hint(104u,"K0 PREV  K1 NEXT",UI_MUTED,UI_BG) ||
        !ui_hint(116u,"K0 + K1  PING / EXIT",UI_MUTED,UI_BG) ||
        !ui_text(4u,12u,120u,"CHECKING WIFI...",UI_MUTED,UI_BG,false)) return;
    bool connected=check_link();
    if (!list(top,selected,connected)) return;
    key_gesture_reset(&keys);
    for (;;) {
        key_action_t action=key_gesture_wait(&keys,false);
        if (action==KG_BOTH_LONG) return;
        if (action==KG_BOTH) {
            if (!connected) connected=check_link();
            if (!connected) {
                results[selected].status=NET_ERR_STATE;
                if (!status_line(top,false) || !row(selected-top,selected,true)) return;
                key_gesture_reset(&keys); continue;
            }
            results[selected].status=RESULT_BUSY;
            if (!status_line(top,true) || !row(selected-top,selected,true)) return;
            // No LCD, console or key polling in the software-UART receive loop.
            results[selected].status=net_ping(hosts[selected],&results[selected].ms);
            if (results[selected].status!=NET_OK) {
                connected=check_link();
                if (!connected && !status_line(top,false)) return;
            }
            if (!row(selected-top,selected,true)) return;
            // A fresh held chord can still exit after the synchronous receive.
            // Block a lone held key from causing an accidental move.
            keys=(key_gesture_t){0};
            uint8_t raw=key_read_all();
            keys.blocked=raw!=0u && raw!=3u;
            keys.candidate=keys.stable=raw; keys.changed=mtime_read();
            continue;
        }
        uint32_t old=selected, old_top=top;
        if (action==KG_K0) selected=selected?selected-1u:COUNT-1u;
        else if (action==KG_K1) selected=selected+1u==COUNT?0u:selected+1u;
        else continue;
        top=(selected/ROWS)*ROWS;
        if (top!=old_top) { if (!list(top,selected,connected)) return; }
        else if (!row(old-top,old,false) || !row(selected-top,selected,true)) return;
    }
}
