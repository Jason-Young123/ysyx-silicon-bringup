#include "app.h"
#include "smtp.h"
#include "wifi.h"
#include "lcd.h"
#include "ui.h"
#include "key.h"
#include "Vkeyboard.h"
#include "timer.h"
#include "ecos/log.h"
#include <string.h>

#pragma GCC optimize ("Os")

// Dark, compact card UI. All rendering uses bounded rectangular transfers.
#define BG       LCD_RGB565(17,21,31)
#define FIELD    LCD_RGB565(34,42,55)
#define FOCUS    LCD_RGB565(43,63,75)
#define LINE     LCD_RGB565(62,73,86)
#define ACCENT   LCD_RGB565(150,220,213)
#define MUTED    LCD_RGB565(173,184,198)
#define FG       UI_TEXT
#define GREEN    LCD_RGB565(157,232,181)
#define GREEN_BG LCD_RGB565(45,78,66)
#define RED      LCD_RGB565(255,135,126)
#define RED_BG   LCD_RGB565(78,43,47)
#define GOLD     LCD_RGB565(255,192,92)
#define GOLD_BG  LCD_RGB565(76,61,37)
#define ADDR_CAP 37u
#define CARD_X 6u
#define CARD_W 116u
#define CARD_H 16u

enum {FROM, AUTH, TO, SUBJECT, BODY};
static struct {
    char from[ADDR_CAP],auth[SMTP_AUTH_MAX+1u],to[ADDR_CAP];
    char subject[SMTP_SUBJECT_MAX+1u],body[SMTP_BODY_MAX+1u];
} draft;
static char edit[SMTP_BODY_MAX+1u];
// 116x18 is the largest card/scale-2 text strip; not a framebuffer.
static uint32_t band[116u*18u/2u];
static uint32_t bw,bh;
static uint32_t elapsed_ms,last_tick;
static smtp_provider_id_t provider;

static const char *const stage_name[]={"Check fields","WiFi / socket","Sync UTC time","TLS / CA check","SMTP greeting","EHLO","Authenticate","Mail from","Recipient","Sending data","Accepted"};
static const char *stage_label(smtp_stage_t s) {return (unsigned)s<sizeof(stage_name)/sizeof(*stage_name)?stage_name[s]:"Unknown";}
static const char *net_error(int rc) {
    switch(rc) {
        case NET_ERR_ARGUMENT:return "CHECK FIELDS";
        case NET_ERR_TIMEOUT:return "TIMEOUT";
        case NET_ERR_AT:return "ESP AT ERROR";
        case NET_ERR_UART:return "UART FRAME ERROR";
        case NET_ERR_OVERFLOW:return "BUFFER FULL";
        case NET_ERR_PROTOCOL:return "PROTOCOL ERROR";
        case NET_ERR_STATE:return "CHECK WIFI/SOCKET";
        case NET_ERR_UNSUPPORTED:return "NOT ENABLED";
        default:return "NETWORK ERROR";
    }
}

// Logical x descends in physical LCD rows, logical y ascends in each row.
static void begin_band(uint32_t w,uint32_t h,uint16_t c) {
    bw=w;bh=h;
    for(uint32_t i=0;i<(w*h)/2u;++i) band[i]=LCD_PACK(c,c);
}
static inline void point(uint32_t x,uint32_t y,uint16_t c) {
    if(x>=bw||y>=bh) return;
    uint32_t idx=(bw-1u-x)*bh+y;
    uint32_t *p=band+(idx>>1);
    if(idx&1u) *p=(*p&0xffff0000u)|c;
    else *p=(*p&0x0000ffffu)|((uint32_t)c<<16);
}
static bool flush(uint32_t x,uint32_t y) {return lcd_draw_rect(y,LCD_HEIGHT-x-bw,bh,bw,band);}
static void box(uint32_t w,uint32_t h,uint16_t bg,uint16_t edge) {
    begin_band(w,h,BG);
    // Radius 2px corners and a single-pixel stroke, all in one LCD transfer.
    for(uint32_t x=0;x<w;++x) for(uint32_t y=0;y<h;++y) {
        uint32_t dx=x<w/2u?x:w-1u-x,dy=y<h/2u?y:h-1u-y;
        if(dx+dy<2u) continue;
        point(x,y,(dx==0u||dy==0u||dx+dy==2u)?edge:bg);
    }
}
static uint32_t text_len(const char *s,uint32_t limit) {
    uint32_t n=0;while(n<limit&&s[n]) ++n;return n;
}
static void band_text(uint32_t x,uint32_t y,uint32_t width,const char *s,uint16_t color,bool center,uint32_t scale) {
    uint32_t cap=width/(6u*scale),n=text_len(s,cap);
    if(center) x+=(width-n*6u*scale)/2u;
    for(uint32_t i=0;i<n;++i) {
        char c=(i+1u==cap&&s[n])?'>':s[i];
        for(uint32_t col=0;col<5u;++col) {
            uint32_t bits=ui_glyph_col(c,col);
            for(uint32_t row=0;row<7u;++row) if(bits&(1u<<row)) {
                for(uint32_t a=0;a<scale;++a) for(uint32_t b=0;b<scale;++b) point(x+col*scale+a,y+row*scale+b,color);
            }
        }
        x+=6u*scale;
    }
}
static void envelope(uint32_t x,uint32_t y,uint16_t c) {
    for(uint32_t i=0;i<11u;++i) {point(x+i,y,c);point(x+i,y+7u,c);}
    for(uint32_t i=0;i<8u;++i) {point(x,y+i,c);point(x+10u,y+i,c);}
    for(uint32_t i=0;i<5u;++i) {point(x+1u+i,y+1u+i,c);point(x+9u-i,y+1u+i,c);}
}
static bool wifi_icon(void) {
    static const uint16_t shape[10]={0x03f0u,0x0c0cu,0x3003u,0x0000u,0x01e0u,0x0618u,0x0000u,0x00c0u,0x00c0u,0};
    begin_band(14u,10u,BG);
    uint16_t c=wifi_link_cached()?GREEN:LINE;
    for(uint32_t y=0;y<10u;++y) for(uint32_t x=0;x<14u;++x) if(shape[y]&(1u<<x)) point(x,y,c);
    return flush(108u,2u);
}
static bool header(const char *title,bool wifi) {
    return lcd_clear(BG)&&ui_text(6u,2u,102u,title,ACCENT,BG,false)&&
           (!wifi||wifi_icon())&&ui_fill(6u,14u,116u,1u,LINE);
}
static bool hints(const char *a,const char *b) {
    return ui_hint(105u,a,MUTED,BG)&&ui_hint(117u,b,FG,BG);
}
static bool center_at(uint32_t y,const char *s,uint16_t c) {return ui_text(4u,y,120u,s,c,BG,true);}
static bool label(uint32_t y,const char *s) {return ui_text(6u,y,116u,s,MUTED,BG,false);}

static bool provider_row(uint32_t i,bool selected) {
    const smtp_provider_t *p=smtp_provider_get((smtp_provider_id_t)i);
    if(!p) return false;
    uint32_t y=31u+i*18u;
    box(CARD_W,CARD_H,selected?FOCUS:FIELD,selected?ACCENT:FIELD);
    envelope(5u,4u,selected?ACCENT:MUTED);
    band_text(22u,5u,64u,p->name,p->enabled||selected?FG:MUTED,false,1);
    if(!p->enabled) band_text(88u,5u,26u,"SOON",selected?ACCENT:MUTED,false,1);
    return flush(CARD_X,y);
}
static bool provider_page(uint32_t selected) {
    if(!header("EMAIL",true)||!center_at(18u,"SELECT PROVIDER",MUTED)||!hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT")) return false;
    for(uint32_t i=0;i<SMTP_PROVIDER_COUNT;++i) if(!provider_row(i,i==selected)) return false;
    return true;
}
static bool field(uint32_t y,uint32_t h,const char *value,bool selected,bool placeholder) {
    box(CARD_W,h,selected?FOCUS:FIELD,selected?ACCENT:FIELD);
    band_text(5u,(h-7u)/2u,106u,value,placeholder?MUTED:FG,false,1);
    return flush(CARD_X,y);
}
static bool button(uint32_t y,const char *title,bool selected,bool ready) {
    box(CARD_W,CARD_H,ready?GREEN_BG:FIELD,selected?ACCENT:ready?GREEN_BG:FIELD);
    band_text(4u,5u,108u,title,ready?GREEN:MUTED,true,1);
    return flush(CARD_X,y);
}
static bool auth_ready(void) {return smtp_valid_from(provider,draft.from)&&draft.auth[0];}
static bool message_ready(void) {return smtp_valid_netease(draft.to)&&draft.subject[0]&&draft.body[0];}
static bool account_row(uint32_t selected,bool active) {
    if(selected==0u) return field(29u,18u,draft.from[0]?draft.from:"Enter account",active,!draft.from[0]);
    if(selected==1u) return field(64u,18u,draft.auth[0]?"************":"Enter auth code",active,!draft.auth[0]);
    return button(88u,"CONTINUE",active,auth_ready());
}
static bool account_page(uint32_t selected) {
    const smtp_provider_t *p=smtp_provider_get(provider);
    if(!p||!header(p->name,false)||!label(18u,"ACCOUNT")||!label(53u,"AUTH CODE")||
        !hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT")) return false;
    for(uint32_t i=0;i<3u;++i) if(!account_row(i,i==selected)) return false;
    return true;
}
static bool compose_row(uint32_t selected,bool active) {
    if(selected==3u) return button(88u,"SEND MESSAGE",active,message_ready());
    const char *v=selected==0u?draft.to:selected==1u?draft.subject:draft.body;
    return field(24u+24u*selected,14u,v[0]?v:selected==0u?"Enter 163 address":"Enter text",active,!v[0]);
}
static bool compose_page(uint32_t selected) {
    if(!header("NEW MESSAGE",false)||!label(15u,"TO")||!label(39u,"SUBJECT")||!label(63u,"MESSAGE")||
       !hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT")) return false;
    for(uint32_t i=0;i<4u;++i) if(!compose_row(i,i==selected)) return false;
    return true;
}
static bool notice(const char *title,const char *detail) {
    return header("EMAIL",false)&&center_at(40u,title,GOLD)&&center_at(55u,detail,MUTED)&&hints("K0 BACK K1 MENU","K0 + K1 HOLD EXIT");
}
static bool wrap_address(uint32_t y,const char *s) {
    char l[19];uint32_t n=text_len(s,18u);
    memcpy(l,s,n);l[n]=0;
    return ui_text(10u,y,108u,l,FG,BG,false)&&ui_text(10u,y+10u,108u,s+n,FG,BG,false);
}
static bool confirm(void) {
    if(!header("CONFIRM SEND",false)||!label(16u,"FROM")||!wrap_address(26u,draft.from)||
       !label(47u,"TO")||!wrap_address(57u,draft.to)||!ui_fill(6u,78u,116u,1u,LINE)) return false;
    begin_band(116u,10u,BG);
    band_text(0u,1u,116u,draft.subject,ACCENT,false,1);
    return flush(6u,80u)&&
           ui_text(6u,91u,72u,"BODY CHARS",MUTED,BG,false)&&
           ui_number(96u,91u,3u,(uint32_t)strlen(draft.body),FG,BG)&&
           hints("K0 BACK K1 BACK","K0 + K1 SEND / EXIT");
}
static bool edit_field(uint32_t i) {
    char *value=i==FROM?draft.from:i==AUTH?draft.auth:i==TO?draft.to:i==SUBJECT?draft.subject:draft.body;
    uint32_t cap=i==FROM||i==TO?ADDR_CAP:i==AUTH?sizeof(draft.auth):i==SUBJECT?sizeof(draft.subject):sizeof(draft.body);
    memcpy(edit,value,cap);
    const smtp_provider_t *p=smtp_provider_get(provider);
    vkeyboard_result_t rv=i==AUTH?vkeyboard_read_secret("SMTP AUTH CODE",edit,cap,1u):
        vkeyboard_read(i==FROM?"ID / address":i==TO?"163 ID / address":i==SUBJECT?"Subject":"Message",edit,cap,1u,false);
    if(rv==VKEYBOARD_OK) {
        if((i==FROM||i==TO)&&!strchr(edit,'@')) {
            const char *domain=i==FROM?p->domain:"163.com";
            uint32_t n=(uint32_t)strlen(edit);
            if(n+1u+strlen(domain)>=cap) {smtp_wipe(edit,sizeof(edit));return false;}
            edit[n]='@';strcpy(edit+n+1u,domain);
        }
        bool valid=i==FROM?smtp_valid_from(provider,edit):i==TO?smtp_valid_netease(edit):true;
        if(i==AUTH) for(const char *q=edit;*q;++q) if(*q==' ') valid=false;
        if(!valid) {smtp_wipe(edit,sizeof(edit));return false;}
        smtp_wipe(value,cap);memcpy(value,edit,strlen(edit)+1u);
    }
    smtp_wipe(edit,sizeof(edit));return rv!=VKEYBOARD_DRAW_ERROR;
}

static void update_elapsed(void) {
    uint32_t now=mtime_read();elapsed_ms+=(now-last_tick)/TICKS_PER_MS;last_tick=now;
}
static bool progress_frame(void) {
    const smtp_provider_t *p=smtp_provider_get(provider);
    return p&&header("SENDING MAIL",false)&&center_at(25u,p->name,FG)&&center_at(40u,"TLS / SMTP",MUTED)&&
           ui_fill(12u,72u,104u,5u,LINE)&&center_at(112u,"PLEASE WAIT",MUTED);
}
static bool progress_update(smtp_stage_t s) {
    uint32_t n=(unsigned)s*104u/SMTP_DATA;if(n>104u)n=104u;
    return center_at(56u,stage_label(s),ACCENT)&&ui_fill(12u,72u,104u,5u,LINE)&&(!n||ui_fill(12u,72u,n,5u,ACCENT));
}
static void progress(smtp_stage_t s) {
    update_elapsed();
    if(s==SMTP_NETWORK) (void)progress_frame();
    (void)progress_update(s);
    ECOS_LOGI("EMAIL","Stage %u",(unsigned)s);
}
static bool status_icon(bool accepted,bool uncertain) {
    uint16_t bg=accepted?GREEN_BG:uncertain?GOLD_BG:RED_BG,fg=accepted?GREEN:uncertain?GOLD:RED;
    begin_band(28u,28u,BG);
    for(int32_t x=0;x<28;++x) for(int32_t y=0;y<28;++y) {
        int32_t dx=2*x-27,dy=2*y-27;
        if(dx*dx+dy*dy<=27*27) point((uint32_t)x,(uint32_t)y,bg);
    }
    if(accepted) {
        for(uint32_t i=0;i<6u;++i) for(uint32_t j=0;j<3u;++j) point(6u+i,13u+i+j,fg);
        for(uint32_t i=0;i<11u;++i) for(uint32_t j=0;j<3u;++j) point(11u+i,18u-i+j,fg);
    } else if(uncertain) {
        band_text(2u,6u,24u,"?",fg,true,2);
    } else {
        for(uint32_t i=0;i<11u;++i) for(uint32_t j=0;j<3u;++j) {point(8u+i,7u+i+j,fg);point(8u+i,17u-i+j,fg);}
    }
    return flush(50u,20u);
}
static bool big_status(const char *s,uint16_t c) {
    begin_band(116u,18u,BG);
    band_text(0u,2u,116u,s,c,true,2);
    return flush(6u,52u);
}
static bool elapsed_line(uint32_t ms) {
    char buf[21]="ELAPSED ",tmp[10];uint32_t n=ms/1000u,len=0,pos=8u;
    do {tmp[len++]=(char)('0'+n%10u);n/=10u;}while(n&&len<sizeof(tmp));
    while(len) buf[pos++]=tmp[--len];
    buf[pos++]='.';buf[pos++]=(char)('0'+ms/100u%10u);buf[pos++]='s';buf[pos]=0;
    return center_at(85u,buf,MUTED);
}
static bool result_frame(const smtp_result_t *r,uint32_t ms) {
    uint16_t c=r->accepted?GREEN:r->uncertain?GOLD:RED;
    // 2x glyphs fit up to 9 letters; shorter headings retain a clear hierarchy.
    if(!header("EMAIL",false)||!status_icon(r->accepted,r->uncertain)||
        !big_status(r->accepted?"MAIL SENT":r->uncertain?"UNKNOWN":"FAILED",c)) return false;
    if(r->accepted) {if(!center_at(72u,"SMTP 250 ACCEPTED",FG)) return false;}
    else if(r->reply) {
        char b[]="SMTP CODE 000";
        b[10]=(char)('0'+r->reply/100u%10u);b[11]=(char)('0'+r->reply/10u%10u);b[12]=(char)('0'+r->reply%10u);
        if(!center_at(72u,b,FG))return false;
    } else if(!center_at(72u,net_error(r->transport),FG)) return false;
    if(!elapsed_line(ms)) return false;
    const char *detail=r->close_failed?"RESET BOARD + ESP":r->uncertain?"CHECK INBOX FIRST":r->accepted?"CHECK YOUR INBOX":stage_label(r->stage);
    return center_at(97u,detail,r->close_failed?RED:MUTED)&&ui_hint(117u,"K0 NEW  K1 MENU",FG,BG);
}

static uint32_t nav(uint32_t i,uint32_t count,key_action_t a) {
    return a==KG_K0?(i?i-1u:count-1u):(i+1u==count?0u:i+1u);
}
static bool back_notice(key_gesture_t *g,const char *title,const char *detail) {
    if(!notice(title,detail))return false;
    key_gesture_reset(g); key_action_t a=key_gesture_wait(g,false);
    return a==KG_K0||a==KG_BOTH;
}
void email_app(void) {
    smtp_wipe(&draft,sizeof(draft));smtp_wipe(edit,sizeof(edit));
    strcpy(draft.subject,"YSYX Email Demo");strcpy(draft.body,"Hello from my YSYX RISC-V development board!");
    uint32_t selected=0u;enum {PICK, ACCOUNT, COMPOSE} page=PICK;
    provider=SMTP_PROVIDER_QQ;
    key_gesture_t g;key_init();
    if(!provider_page(selected)) goto end;
    key_gesture_reset(&g);
    for(;;) {
        key_action_t a=key_gesture_wait(&g,true);
        if(a==KG_BOTH_LONG) break;
        if(a==KG_K0||a==KG_K1) {
            uint32_t old=selected;
            selected=nav(selected,page==PICK?SMTP_PROVIDER_COUNT:page==ACCOUNT?3u:4u,a);
            bool ok=page==PICK?provider_row(old,false)&&provider_row(selected,true):
                    page==ACCOUNT?account_row(old,false)&&account_row(selected,true):
                    compose_row(old,false)&&compose_row(selected,true);
            if(!ok) break;
            continue;
        }
        if(a!=KG_BOTH) continue;
        if(page==PICK) {
            const smtp_provider_t *p=smtp_provider_get((smtp_provider_id_t)selected);
            if(!p||!p->enabled) {
                if(!back_notice(&g,"NOT ENABLED","QQ ONLY FOR NOW"))break;
                if(!provider_page(selected))break;
            } else {
                provider=(smtp_provider_id_t)selected;
                smtp_wipe(draft.from,sizeof(draft.from));smtp_wipe(draft.auth,sizeof(draft.auth));
                selected=0u;page=ACCOUNT;
                if(!account_page(selected))break;
            }
            key_gesture_reset(&g);continue;
        }
        if(page==ACCOUNT&&selected<2u) {
            if(!edit_field(selected==0u?FROM:AUTH)&&!back_notice(&g,"INVALID FIELD","CHECK INPUT"))break;
            if(!account_page(selected))break;
            key_gesture_reset(&g);continue;
        }
        if(page==ACCOUNT) {
            if(!auth_ready()) {
                if(!back_notice(&g,"MISSING FIELDS","ACCOUNT / AUTH CODE"))break;
                if(!account_page(selected))break;
            } else {page=COMPOSE;selected=0u;if(!compose_page(selected))break;}
            key_gesture_reset(&g);continue;
        }
        if(selected<3u) {
            if(!edit_field(selected==0u?TO:selected==1u?SUBJECT:BODY)&&!back_notice(&g,"INVALID FIELD","CHECK INPUT"))break;
            if(!compose_page(selected))break;
            key_gesture_reset(&g);continue;
        }
        if(!message_ready()) {
            if(!back_notice(&g,"MISSING FIELDS","TO / SUBJECT / BODY"))break;
            if(!compose_page(selected))break;
            key_gesture_reset(&g);continue;
        }
        if(!confirm())break;
        key_gesture_reset(&g);a=key_gesture_wait(&g,false);
        if(a==KG_BOTH_LONG)break;
        if(a!=KG_BOTH) {if(!compose_page(selected))break;key_gesture_reset(&g);continue;}
        elapsed_ms=0u;last_tick=mtime_read();
        smtp_result_t r=smtp_send_provider(provider,draft.from,draft.auth,draft.to,draft.subject,draft.body,progress);
        update_elapsed();smtp_wipe(draft.auth,sizeof(draft.auth));
        ECOS_LOGI("EMAIL","Stage %u net=%d smtp=%u accepted=%u uncertain=%u close=%u",(unsigned)r.stage,r.transport,(unsigned)r.reply,(unsigned)r.accepted,(unsigned)r.uncertain,(unsigned)r.close_failed);
        if(!result_frame(&r,elapsed_ms))break;
        key_gesture_reset(&g);
        do {a=key_gesture_wait(&g,false);}while(a==KG_BOTH);
        if(a!=KG_K0)break;
        // Preserve non-secret draft for editing or a different message, but
        // authentication must be re-entered. No automatic resend.
        page=ACCOUNT;selected=1u;
        if(!account_page(selected))break;
        key_gesture_reset(&g);
    }
end:
    smtp_wipe(edit,sizeof(edit));smtp_wipe(&draft,sizeof(draft));smtp_wipe(band,sizeof(band));
}
