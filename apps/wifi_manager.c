#include "app.h"
#include "wifi.h"
#include "net.h"
#include "lcd.h"
#include "ui.h"
#include "ui_scene.h"
#include "key.h"
#include "timer.h"
#include "seg.h"
#include "Vkeyboard.h"

#pragma GCC optimize ("Os")

#define ROWS 3u
#define ROW_H 26u
#define WIFI_GOOD UI_ACCENT
#define WIFI_FAIR LCD_RGB565(255, 192, 92)

static wifi_scan_result_t scan;

static wifi_link_t link;
static wifi_ap_t link_ap;
static bool extra_link;
static uint32_t connected_index;
#define WIFI_GREEN LCD_RGB565(74,222,128)
static uint8_t outlines[ROWS];

static bool same_bssid(const uint8_t *a, const uint8_t *b) {
    for (uint32_t i=0; i<6u; ++i) if (a[i]!=b[i]) return false;
    return true;
}
static bool is_connected(const wifi_ap_t *ap) { return link.connected && same_bssid(ap->bssid,link.bssid); }
static uint32_t list_count(void) { return scan.count + (extra_link ? 1u : 0u); }
// Logical first row is always the verified connected BSSID. Keep the underlying
// scan array RSSI sorted so disconnect/switch never disturbs the other rows.
static const wifi_ap_t *entry(uint32_t i) {
    if (link.connected) {
        if (!i) return extra_link ? &link_ap : &scan.ap[connected_index];
        if (extra_link || i <= connected_index) --i;
    }
    return &scan.ap[i];
}
static void sync_link_entry(void) {
    extra_link=false; connected_index=0;
    if (!link.connected) return;
    for (uint32_t i=0;i<scan.count;++i) {
        if (is_connected(&scan.ap[i])) { connected_index=i; return; }
    }
    // A connected AP may be absent in current scan (or below top 64).
    link_ap=(wifi_ap_t){0};
    for (uint32_t i=0;i<sizeof(link_ap.ssid);++i) link_ap.ssid[i]=link.ssid[i];
    for (uint32_t i=0;i<6u;++i) link_ap.bssid[i]=link.bssid[i];
    link_ap.channel=link.channel; link_ap.rssi=link.rssi; link_ap.auth=255u;
    extra_link=true;
}

static const char *error_name(wifi_status_t s) {
    switch (s) {
        case WIFI_AT_ERROR: return "ESP AT ERROR";
        case WIFI_TIMEOUT: return "NO AT RESPONSE";
        case WIFI_FRAMING: return "UART FRAME ERROR";
        case WIFI_OVERFLOW: return "RX BUFFER FULL";
        case WIFI_PROTOCOL: return "PARSE ERROR";
        default: return "";
    }
}

static const char *auth_name(uint8_t auth) {
    switch (auth) {
        case 0: return "OPEN";
        case 1: return "WEP";
        case 2: return "WPA";
        case 3: return "WPA2";
        case 4: return "MIXED";
        case 255: return "LINK";
        default: return "SEC";
    }
}

// Existing 5x7 font cannot render CJK. One '?' per unsupported character.
static void display_ssid(char out[17], const char *name) {
    uint32_t i = 0, n = 0;
    if (!name[0]) name = "HIDDEN";
    while (name[i] && n < 16u) {
        uint8_t c = (uint8_t)name[i++];
        if (c >= 0x80u) {
            while (((uint8_t)name[i] & 0xC0u) == 0x80u) ++i;
            out[n++] = '?';
        } else out[n++] = c >= 32u && c <= 126u ? (char)c : '?';
    }
    if (name[i] && n) out[n-1] = '>';
    out[n] = 0;
}

static void two_digits(char *s, uint32_t n) {
    uint32_t t = 0;
    while (n >= 10u) { n -= 10u; ++t; }
    s[0] = (char)('0' + t); s[1] = (char)('0' + n);
}

static bool bars(uint32_t y, int32_t rssi, uint16_t bg, bool connected) {
    uint32_t level=rssi>=-50?4u:rssi>=-65?3u:rssi>=-78?2u:1u;
    uint16_t fg=level>=3u?WIFI_GOOD:level==2u?WIFI_FAIR:UI_ALERT;
    uint32_t x=connected?94u:104u;
    for (uint32_t i=0;i<4u;++i) {
        uint32_t h=3u+(i<<1);
        if (!uis_rect(x+(i<<2),y+10u-h,3u,h,i<level?fg:UI_LINE)) return false;
    }
    // Mini green tick in the right-hand column (no font dependency).
    if (connected) {
        if (!uis_rect(112u,y+2u,10u,9u,bg)) return false;
        for (uint32_t i=0;i<3u;++i) if (!uis_rect(113u+i,y+5u+i,2u,2u,WIFI_GREEN)) return false;
        for (uint32_t i=0;i<5u;++i) if (!uis_rect(116u+i,y+7u-i,2u,2u,WIFI_GREEN)) return false;
    }
    return true;
}

static bool ap_row(uint32_t slot, const wifi_ap_t *ap, bool selected) {
    uint32_t y=24u+slot*ROW_H;
    char ssid[17]={0}, info[]="-000 dBm CH00      ";
    bool connected=is_connected(ap);
    display_ssid(ssid,ap->ssid);
    if (connected && ssid[14]) { ssid[13]='>'; ssid[14]=0; }
    uint32_t magnitude=(uint32_t)(-(int32_t)ap->rssi);
    if (magnitude<100u) { info[0]=' '; info[1]='-'; two_digits(info+2,magnitude); }
    else { info[1]='1'; two_digits(info+2,magnitude-100u); }
    two_digits(info+11,ap->channel);
    const char *auth=auth_name(ap->auth);
    for (uint32_t i=0;auth[i] && i<5u;++i) info[14+i]=auth[i];
    return uis_rect(4u,y,120u,24u,UI_PANEL) &&
           uis_text(8u,y+1u,connected?84u:96u,ssid,UI_TEXT,UI_PANEL,false) &&
           bars(y+1u,ap->rssi,UI_PANEL,connected) &&
           uis_text(8u,y+12u,114u,info,UI_MUTED,UI_PANEL,false) &&
           uis_outline(4u,y,120u,24u,selected?UI_ACCENT:UI_LINE,&outlines[slot]);
}

static bool list_page(uint32_t selected, wifi_status_t status) {
    uint32_t count=list_count(), page=selected/ROWS, pages=(count+ROWS-1u)/ROWS;
    char label[]="AP000 P00/00";
    uint32_t total=scan.total>999u?999u:scan.total, hundreds=0;
    while (total>=100u) { total-=100u; ++hundreds; }
    label[2]=(char)('0'+hundreds);
    two_digits(label+3,total); two_digits(label+7,page+1u); two_digits(label+10,pages?pages:1u);
    if (!uis_center(12u,label,UI_MUTED,UI_BG)) return false;
    for (uint32_t i=0;i<ROWS;++i) {
        uint32_t index=page*ROWS+i;
        if (index>=count) break;
        if (!ap_row(i,entry(index),index==selected)) return false;
    }
    if (!count && !uis_center(48u,status==WIFI_OK?"NO NETWORKS":error_name(status),status==WIFI_OK?UI_MUTED:UI_ALERT,UI_BG)) return false;
    return uis_hint(104u,"K0 PREV K1 NEXT",UI_MUTED,UI_BG) &&
           uis_hint(116u,"K0 + K1  SELECT / EXIT",UI_MUTED,UI_BG);
}

static bool list_frame(uint32_t selected,wifi_status_t status) {
    const char *title=status!=WIFI_OK && list_count()?"WiFi / Partial":scan.total>scan.count?"WiFi / Top 64":"WiFi Manager";
    return uis_begin(UI_BG) && uis_center(1u,title,UI_TEXT,UI_BG) && list_page(selected,status)&&uis_present();
}

// Same page: no scene reconstruction, pixel buffer, or text redraw.
static bool list_focus(uint32_t old,uint32_t selected) {
    return uis_recolor_outline(outlines[old%ROWS],UI_LINE) &&
           uis_recolor_outline(outlines[selected%ROWS],UI_ACCENT);
}

static bool wait_frame(const char *title,const char *detail) {
    return uis_begin(UI_BG) && uis_center(1u,"WiFi Manager",UI_TEXT,UI_BG) &&
           uis_message_card(title,detail,"PLEASE WAIT",UI_ACCENT)&&uis_present();
}

static bool refresh_link(bool ip) {
    wifi_status_t s=wifi_link_query(&link,ip);
    if (s!=WIFI_OK) link=(wifi_link_t){0};
    sync_link_entry();
    return s==WIFI_OK;
}

static bool connection_frame(bool details) {
    char ssid[17]; display_ssid(ssid,link.ssid);
    if (!uis_begin(UI_BG) || !uis_center(2u,"WiFi Manager",UI_TEXT,UI_BG)) return false;
    if (!uis_rect(4u,16u,120u,81u,UI_PANEL) || !uis_rect(4u,16u,120u,2u,WIFI_GREEN)) return false;
    if (!details) {
        // Green connection icon (three bars, compact pixel transfer).
        if (!uis_rect(50u,30u,6u,6u,WIFI_GREEN) || !uis_rect(60u,26u,6u,10u,WIFI_GREEN) || !uis_rect(70u,22u,6u,14u,WIFI_GREEN) ||
            !uis_center(39u,"CONNECTED",WIFI_GREEN,UI_PANEL) || !uis_center(57u,ssid,UI_TEXT,UI_PANEL) ||
            !uis_center(76u,link.ip[0]?link.ip:"IP PENDING",UI_MUTED,UI_PANEL)) return false;
    } else {
        static const char hex[]="0123456789ABCDEF";
        char mac[18], signal[]="RSSI -000 CH00";
        for (uint32_t i=0;i<6u;++i) {
            uint32_t j=i*3u; mac[j]=hex[link.bssid[i]>>4]; mac[j+1]=hex[link.bssid[i]&15u]; mac[j+2]=i==5u?0:':';
        }
        uint32_t magnitude=(uint32_t)(-(int32_t)link.rssi);
        signal[6]=magnitude>=100u?'1':'0'; two_digits(signal+7,magnitude>=100u?magnitude-100u:magnitude);
        two_digits(signal+12,link.channel);
        if (!uis_center(21u,"LINK DETAILS",WIFI_GREEN,UI_PANEL) || !uis_center(36u,ssid,UI_TEXT,UI_PANEL) ||
            !uis_center(49u,link.ip[0]?link.ip:"IP PENDING",UI_TEXT,UI_PANEL) ||
            !uis_center(62u,mac,UI_MUTED,UI_PANEL) || !uis_center(78u,signal,UI_MUTED,UI_PANEL)) return false;
    }
    return uis_hint(101u,details?"K0 STATUS K1 BACK":"K0 DETAILS K1 BACK",UI_MUTED,UI_BG) &&
           uis_hint(115u,"K0 + K1  DISCONNECT",UI_MUTED,UI_BG)&&uis_present();
}

static const char *join_error(wifi_status_t status,uint8_t reason) {
    if (status!=WIFI_AT_ERROR) return error_name(status);
    switch (reason) {
        case 1: return "CONNECT TIMEOUT";
        case 2: return "CHECK PASSWORD";
        case 3: return "AP NOT FOUND";
        case 4: return "CONNECT FAILED";
        default: return "ESP AT ERROR";
    }
}

static bool error_frame(const char *title,const char *detail) {
    return uis_begin(UI_BG) && uis_center(1u,"WiFi Manager",UI_TEXT,UI_BG) &&
           uis_message_card(title,detail,"K0 RETRY K1 BACK",UI_ALERT)&&uis_present();
}

// True means exit to menu, false means return to WiFi list.
static bool connected_screen(key_gesture_t *g) {
    bool details=false;
    if (!connection_frame(false)) return true;
    key_gesture_reset(g);
    for (;;) {
        key_action_t a=key_gesture_wait(g,false);
        if (a==KG_BOTH_LONG) continue; // Ignore held chord; never disconnect on release.
        if (a==KG_K1) {
            if (details) { details=false; if (!connection_frame(false)) return true; }
            else { (void)refresh_link(false); return false; }
        } else if (a==KG_K0) {
            details=!details;
            if (!refresh_link(true) || !link.connected) {
                (void)(uis_begin(UI_BG) && uis_message_card("LINK LOST","CHECK NETWORK","ANY KEY BACK",UI_ALERT)&&uis_present());
                key_gesture_reset(g); (void)key_gesture_wait(g,false); return false;
            }
            if (!connection_frame(details)) return true;
        } else if (a==KG_BOTH) {
            for (;;) {
                if (!wait_frame("DISCONNECT",link.ssid[0]?"PLEASE WAIT":"CHECK NETWORK")) return true;
                wifi_status_t s=wifi_disconnect();
                bool known=refresh_link(false);
                if (known && !link.connected) return false;
                if (!error_frame("DISCONNECT FAIL",s==WIFI_OK?"CHECK STATUS":error_name(s))) return true;
                key_gesture_reset(g);
                key_action_t retry;
                do { retry=key_gesture_wait(g,false); } while (retry==KG_BOTH_LONG);
                if (retry!=KG_K0) return false;
            }
        }
    }
}

static void clean_password(char *p,uint32_t n) { volatile char *q=p; while (n--) *q++=0; }

static bool select_ap(const wifi_ap_t *chosen,key_gesture_t *g) {
    // Copy: refresh_link() can overwrite the synthetic connected row.
    wifi_ap_t ap=*chosen;
    char ssid[17]; display_ssid(ssid,ap.ssid);
    if (is_connected(&ap)) {
        if (!wait_frame("LINK STATUS",ssid)) return true;
        if (refresh_link(true) && link.connected && is_connected(&ap)) return connected_screen(g);
        // Stale marker: do not show an incorrect connected state.
        if (!(uis_begin(UI_BG) && uis_message_card("LINK LOST","REOPEN WIFI MGR","ANY KEY BACK",UI_ALERT)&&uis_present())) return true;
        key_gesture_reset(g); (void)key_gesture_wait(g,false); return false;
    }
    if (!ap.ssid[0]) {
        if (!(uis_begin(UI_BG) && uis_message_card("HIDDEN SSID","SSID REQUIRED","ANY KEY BACK",UI_ALERT)&&uis_present())) return true;
        key_gesture_reset(g); (void)key_gesture_wait(g,false); return false;
    }
    for (;;) {
        char password[WIFI_PASSWORD_MAX+1u]={0};
        if (ap.auth!=0u) {
            // WEP uses different lengths; ESP validates its actual configured cipher.
            vkeyboard_result_t ret=vkeyboard_read(ssid,password,sizeof(password),ap.auth==1u?1u:8u,true);
            if (ret!=VKEYBOARD_OK) { clean_password(password,sizeof(password)); return ret==VKEYBOARD_DRAW_ERROR; }
        }
        if (!wait_frame("CONNECTING",ssid)) { clean_password(password,sizeof(password)); return true; }
        uint8_t reason=0;
        wifi_status_t status=wifi_join(&ap,password,&reason);
        clean_password(password,sizeof(password));
        bool known=refresh_link(true);
        if (known && is_connected(&ap)) return connected_screen(g);
        if (!error_frame("CONNECT FAIL",status==WIFI_OK?"CHECK LINK":join_error(status,reason))) return true;
        key_gesture_reset(g);
        key_action_t a=key_gesture_wait(g,false);
        if (a==KG_BOTH_LONG) return true;
        if (a!=KG_K0) return false;
        // Retry goes back to an empty password keyboard, not a saved credential.
    }
}

void wifi_manager(void) {
    uis_invalidate();key_init(); seg_init();
    key_gesture_t g; key_gesture_reset(&g);
    if (net_busy()) {
        if(!wait_frame("RECOVERING","SOCKET")) return;
        if(net_recover()!=NET_OK) {
            if(uis_begin(UI_BG)&&uis_message_card("POWER CYCLE ESP","SOCKET NOT CLOSED","ANY KEY: MENU",UI_ALERT)&&uis_present()) {
                key_gesture_reset(&g);(void)key_gesture_wait(&g,false);
            }
            return;
        }
    }
    link=(wifi_link_t){0}; extra_link=false;
    if (!wait_frame("SCANNING","ESP-01S AT")) return;
    wifi_status_t status=wifi_prepare();
    scan.count=scan.total=scan.invalid=0;
    bool prepared=status==WIFI_OK;
    if (prepared) status=wifi_scan(&scan);
    // Query even when the scan has failed, to retain a connected but unlisted AP.
    if (prepared || wifi_link_cached())
        (void)refresh_link(false);
    else sync_link_entry();
    seg_display_deci(scan.total);
    uint32_t selected=0;
    if (!list_frame(selected,status)) return;
    key_gesture_reset(&g);
    for (;;) {
        key_action_t a=key_gesture_wait(&g,true);
        uint32_t count=list_count();
        if (a==KG_BOTH_LONG) return; // Redraw menu now; its input gate waits for release.
        if (!count) continue;
        if (a==KG_BOTH) {
            wifi_ap_t chosen=*entry(selected);
            if (select_ap(&chosen,&g)) return;
            // Preserve the selected BSSID after moving the connected AP to row zero.
            selected=0;
            for (uint32_t i=0;i<list_count();++i) {
                if (same_bssid(entry(i)->bssid,chosen.bssid)) { selected=i; break; }
            }
            if (!list_frame(selected,status)) return;
            key_gesture_reset(&g); continue; // Gate input AFTER frame is visible.
        }
        if (a!=KG_K0 && a!=KG_K1) continue;
        uint32_t old=selected;
        selected=a==KG_K0?(selected?selected-1u:count-1u):(selected+1u==count?0u:selected+1u);
        if (old==selected) continue;
        if (old/ROWS==selected/ROWS) {
            if (!list_focus(old,selected)) return;
        } else if (!list_frame(selected,status)) return;
    }
}
