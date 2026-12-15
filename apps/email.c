#include "app.h"
#include "smtp.h"
#include "wifi.h"
#include "lcd.h"
#include "ui.h"
#include "ui_scene.h"
#include "email_config.h"
#include "key.h"
#include "Vkeyboard.h"
#include "timer.h"
#include "ecos/log.h"
#include <string.h>

#pragma GCC optimize ("Os")

// Dark, compact card UI. All rendering uses bounded rectangular transfers.
#define BG       LCD_RGB565(17,21,31)
#define FIELD    LCD_RGB565(34,42,55)
#define LINE     LCD_RGB565(62,73,86)
#define ACCENT   LCD_RGB565(150,220,213)
#define MUTED    UI_MUTED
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
static uint32_t elapsed_ms,last_tick;
static smtp_provider_id_t provider;
static uint8_t outlines[4];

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

// Immutable prepacked column masks: no per-pixel shape calculation on RV32E.
static const uint32_t envelope_mask[11]={0x000000ffu,0x00000083u,0x00000085u,0x00000089u,0x00000091u,0x000000a1u,0x00000091u,0x00000089u,0x00000085u,0x00000083u,0x000000ffu};
static const uint32_t wifi_mask[14]={0x00000004u,0x00000004u,0x00000002u,0x00000022u,0x00000021u,0x00000011u,0x00000191u,0x00000191u,0x00000011u,0x00000021u,0x00000022u,0x00000002u,0x00000004u,0x00000004u};
static uint32_t text_len(const char *s,uint32_t limit) {uint32_t n=0;while(n<limit&&s[n])++n;return n;}
static bool header(const char *title,bool wifi) {
    return uis_begin(BG)&&uis_text(6u,2u,102u,title,ACCENT,BG,false)&&
           (!wifi||uis_mask(108u,2u,14u,10u,wifi_mask,wifi_link_cached()?GREEN:LINE))&&uis_rect(6u,14u,116u,1u,LINE);
}
static bool hints(const char *a,const char *b) {
    return uis_hint(105u,a,UI_MUTED,BG)&&uis_hint(117u,b,UI_MUTED,BG);
}
static bool center_at(uint32_t y,const char *s,uint16_t c) {return uis_text(4u,y,120u,s,c,BG,true);}
static bool label(uint32_t y,const char *s) {return uis_text(6u,y,116u,s,MUTED,BG,false);}
static bool provider_row(uint32_t i,bool selected) {
    const smtp_provider_t *p=smtp_provider_get((smtp_provider_id_t)i);
    if(!p)return false;
    uint32_t y=31u+i*18u;
    return uis_round(CARD_X,y,CARD_W,CARD_H,FIELD,FIELD)&&
           uis_mask(CARD_X+5u,y+4u,11u,8u,envelope_mask,MUTED)&&
           uis_glyphs(CARD_X+22u,y+5u,64u,p->name,UIS_NORMAL,UIS_LEFT,p->enabled?FG:MUTED,true)&&
           (p->enabled||uis_glyphs(CARD_X+88u,y+5u,26u,"SOON",UIS_NORMAL,UIS_LEFT,MUTED,true))&&
           uis_outline(CARD_X+1u,y+1u,CARD_W-2u,CARD_H-2u,selected?ACCENT:LINE,&outlines[i]);
}
static bool provider_page(uint32_t selected) {
    if(!header("EMAIL",true)||!center_at(18u,"SELECT PROVIDER",MUTED)||!hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT"))return false;
    for(uint32_t i=0;i<SMTP_PROVIDER_COUNT;++i)if(!provider_row(i,i==selected))return false;
    return uis_present();
}
static bool field(uint32_t slot,uint32_t y,uint32_t h,const char *value,bool selected,bool placeholder) {
    return uis_round(CARD_X,y,CARD_W,h,FIELD,FIELD)&&
           uis_glyphs(CARD_X+5u,y+(h-7u)/2u,106u,value,UIS_NORMAL,UIS_LEFT,placeholder?MUTED:FG,true)&&
           uis_outline(CARD_X+1u,y+1u,CARD_W-2u,h-2u,selected?ACCENT:LINE,&outlines[slot]);
}
static bool button(uint32_t slot,uint32_t y,const char *title,bool selected,bool ready) {
    uint16_t bg=ready?GREEN_BG:FIELD;
    return uis_round(CARD_X,y,CARD_W,CARD_H,bg,bg)&&
           uis_glyphs(CARD_X+4u,y+5u,108u,title,UIS_NORMAL,UIS_CENTER,ready?GREEN:MUTED,false)&&
           uis_outline(CARD_X+1u,y+1u,CARD_W-2u,CARD_H-2u,selected?ACCENT:LINE,&outlines[slot]);
}
static bool page_focus(uint32_t old,uint32_t selected) {
    return uis_recolor_outline(outlines[old],LINE)&&uis_recolor_outline(outlines[selected],ACCENT);
}
_Static_assert(sizeof(EMAIL_QQ_DEFAULT_AUTH_CODE)<=sizeof(draft.auth),"QQ default auth code exceeds buffer");
static void default_auth(void) {
    smtp_wipe(draft.auth,sizeof(draft.auth));
    if(provider==SMTP_PROVIDER_QQ)memcpy(draft.auth,EMAIL_QQ_DEFAULT_AUTH_CODE,sizeof(EMAIL_QQ_DEFAULT_AUTH_CODE));
}
static bool auth_ready(void) {return smtp_valid_from(provider,draft.from)&&draft.auth[0];}
static bool message_ready(void) {return smtp_valid_netease(draft.to)&&draft.subject[0]&&draft.body[0];}
static bool account_row(uint32_t selected,bool active) {
    if(selected==0u) return field(0u,29u,18u,draft.from[0]?draft.from:"Enter account",active,!draft.from[0]);
    if(selected==1u) return field(1u,64u,18u,draft.auth[0]?"************":"Enter auth code",active,!draft.auth[0]);
    return button(2u,88u,"CONTINUE",active,auth_ready());
}
static bool account_page(uint32_t selected) {
    const smtp_provider_t *p=smtp_provider_get(provider);
    if(!p||!header(p->name,false)||!label(18u,"ACCOUNT")||!label(53u,"AUTH CODE")||
        !hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT")) return false;
    for(uint32_t i=0;i<3u;++i) if(!account_row(i,i==selected)) return false;
    return uis_present();
}
static bool compose_row(uint32_t selected,bool active) {
    if(selected==3u) return button(3u,88u,"SEND MESSAGE",active,message_ready());
    const char *v=selected==0u?draft.to:selected==1u?draft.subject:draft.body;
    return field(selected,24u+24u*selected,14u,v[0]?v:selected==0u?"Enter 163 address":"Enter text",active,!v[0]);
}
static bool compose_page(uint32_t selected) {
    if(!header("NEW MESSAGE",false)||!label(15u,"TO")||!label(39u,"SUBJECT")||!label(63u,"MESSAGE")||
       !hints("K0 PREV K1 NEXT","K0 + K1 SELECT / EXIT")) return false;
    for(uint32_t i=0;i<4u;++i) if(!compose_row(i,i==selected)) return false;
    return uis_present();
}
static bool notice(const char *title,const char *detail) {
    return header("EMAIL",false)&&center_at(40u,title,GOLD)&&center_at(55u,detail,MUTED)&&
           ((!strcmp(title,"MISSING FIELDS")||!strcmp(title,"NOT ENABLED"))?uis_hint(117u,"K0 BACK  K1 MENU",UI_MUTED,BG):hints("K0 BACK K1 MENU","K0 + K1 HOLD EXIT"))&&uis_present();
}
static bool wrap_address(uint32_t y,const char *s) {
    char l[19];uint32_t n=text_len(s,18u);
    memcpy(l,s,n);l[n]=0;
    return uis_text(10u,y,108u,l,FG,BG,false)&&uis_text(10u,y+10u,108u,s+n,FG,BG,false);
}
static bool confirm(void) {
    if(!header("CONFIRM SEND",false)||!label(16u,"FROM")||!wrap_address(26u,draft.from)||
       !label(47u,"TO")||!wrap_address(57u,draft.to)||!uis_rect(6u,78u,116u,1u,LINE)) return false;
    return uis_glyphs(6u,81u,116u,draft.subject,UIS_NORMAL,UIS_LEFT,ACCENT,true)&&
           uis_text(6u,91u,72u,"BODY CHARS",MUTED,BG,false)&&
           uis_number(96u,91u,3u,(uint32_t)strlen(draft.body),FG,BG)&&
           hints("K0 BACK K1 BACK","K0 + K1 SEND / EXIT")&&uis_present();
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
static bool progress_update(smtp_stage_t s) {
    const smtp_provider_t *p=smtp_provider_get(provider);
    uint32_t n=(unsigned)s*104u/SMTP_DATA;if(n>104u)n=104u;
    return p&&header("SENDING MAIL",false)&&center_at(25u,p->name,FG)&&center_at(40u,"TLS / SMTP",MUTED)&&
           center_at(56u,stage_label(s),ACCENT)&&uis_rect(12u,72u,104u,5u,LINE)&&uis_rect(12u,72u,n,5u,ACCENT)&&
           center_at(112u,"PLEASE WAIT",MUTED)&&uis_present();
}
static void progress(smtp_stage_t s) {
    update_elapsed();(void)progress_update(s);ECOS_LOGI("EMAIL","Stage %u",(unsigned)s);
}
static const uint32_t circle_mask[28]={0x00000000u,0x0007fe00u,0x001fff80u,0x003fffc0u,0x00fffff0u,0x00fffff0u,0x01fffff8u,0x03fffffcu,0x03fffffcu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x07fffffeu,0x03fffffcu,0x03fffffcu,0x01fffff8u,0x00fffff0u,0x00fffff0u,0x003fffc0u,0x001fff80u,0x0007fe00u,0x00000000u};
static const uint32_t check_mask[28]={0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x0000e000u,0x0001c000u,0x00038000u,0x00070000u,0x000e0000u,0x001c0000u,0x000e0000u,0x00070000u,0x00038000u,0x0001c000u,0x0000e000u,0x00007000u,0x00003800u,0x00001c00u,0x00000e00u,0x00000700u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u};
static const uint32_t cross_mask[28]={0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x000e0380u,0x00070700u,0x00038e00u,0x0001dc00u,0x0000f800u,0x00007000u,0x0000f800u,0x0001dc00u,0x00038e00u,0x00070700u,0x000e0380u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u,0x00000000u};
static bool status_icon(bool accepted,bool uncertain) {
    uint16_t bg=accepted?GREEN_BG:uncertain?GOLD_BG:RED_BG,fg=accepted?GREEN:uncertain?GOLD:RED;
    return uis_mask(50u,20u,28u,28u,circle_mask,bg)&&
           (uncertain?uis_glyphs(52u,26u,24u,"?",UIS_LARGE,UIS_CENTER,fg,false):uis_mask(50u,20u,28u,28u,accepted?check_mask:cross_mask,fg));
}
static bool big_status(const char *s,uint16_t c) {return uis_glyphs(6u,54u,116u,s,UIS_LARGE,UIS_CENTER,c,false);}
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
    return center_at(97u,detail,r->close_failed?RED:MUTED)&&uis_hint(117u,"K0 NEW  K1 MENU",UI_MUTED,BG)&&uis_present();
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
    uis_invalidate();smtp_wipe(&draft,sizeof(draft));smtp_wipe(edit,sizeof(edit));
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
            if(!page_focus(old,selected)) break;
            continue;
        }
        if(a!=KG_BOTH) continue;
        if(page==PICK) {
            const smtp_provider_t *p=smtp_provider_get((smtp_provider_id_t)selected);
            if(!p||!p->enabled) {
                if(!back_notice(&g,"NOT ENABLED","GMAIL NOT SUPPORTED"))break;
                if(!provider_page(selected))break;
            } else {
                provider=(smtp_provider_id_t)selected;
                smtp_wipe(draft.from,sizeof(draft.from));default_auth();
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
        // Preserve non-secret draft and reload the configured default; no automatic resend.
        default_auth();page=ACCOUNT;selected=1u;
        if(!account_page(selected))break;
        key_gesture_reset(&g);
    }
end:
    smtp_wipe(edit,sizeof(edit));smtp_wipe(&draft,sizeof(draft));uis_invalidate();
}
