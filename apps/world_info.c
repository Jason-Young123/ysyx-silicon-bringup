#include "app.h"
#include "wifi.h"
#include "http.h"
#include "ntp.h"
#include "json.h"
#include "datetime.h"
#include "ui.h"
#include "Vkeyboard.h"
#include "timer.h"
#include "key.h"
#include "seg.h"
#include <string.h>
#ifndef WORLD_HOST_TEST
#include "ecos/log.h"
#define WORLD_LOG(...) ((void)ECOS_LOGI("WORLD", __VA_ARGS__))
#define world_now mtime_read
#define world_delay timer_delay_ms
#else
#define WORLD_LOG(...) ((void)0)
extern uint32_t world_test_now(void);
#define world_now world_test_now
#define world_delay(ms) ((void)(ms))
#endif

#pragma GCC optimize ("Os")

#define GREEN LCD_RGB565(74,222,128)
#define AMBER LCD_RGB565(255,192,92)
#define BLUE LCD_RGB565(124,181,255)
#define WORLD_BG LCD_RGB565(16,21,32)
#define WORLD_CARD LCD_RGB565(34,42,57)
#define V_LOC 1u
#define V_TIME 2u
#define V_WEATHER 4u
#define V_AIR 8u
#define J_LINK 16u
#define ALL (V_LOC|V_TIME|V_WEATHER|V_AIR)
#define RETRY 60u
#define WEATHER_INTERVAL 600u
#define AIR_INTERVAL 1800u
#define NTP_INTERVAL 1800u

enum {LINK_UNKNOWN, LINK_NO_IP, LINK_READY};
enum {DATA_HTTP_FAIL=1, DATA_INVALID, DATA_NEEDS_LOCATION, DATA_NOT_TRIED};

typedef struct {
    char city[40],country[40],zone[64],forecast_date[11];
    int32_t lat,lon,offset,temp,high,low,humidity,code,wind,aqi,pm25,pm10;
    bool offset_valid,online,fault;
    uint8_t link;
    int result[4];
    uint32_t valid,stale,pending,next_link,next_loc,next_time,next_weather,next_air;
    datetime_clock_t clock;
} world_state_t;
static world_state_t w, visible;
static bool batch_active,updating_screen;
static char body[2048],path[320];
static const char *const titles[]={"WORLD TIME","IP LOCATION","WEATHER","AIR QUALITY"};

static char *stradd(char *p,const char *s) {while(*s) *p++=*s++;*p=0;return p;}
static char *uintout(char *p,uint32_t n) {
    char t[10];uint32_t i=0;
    do {uint32_t q=n/10u;t[i++]=(char)('0'+n-q*10u);n=q;} while(n);
    while(i) *p++=t[--i];
    *p=0;return p;
}
static char *fixedout(char *p,int32_t n,uint32_t places) {
    if(n<0) {*p++='-';n=-n;}
    uint32_t scale=places==4u?10000u:places==1u?10u:1u;
    p=uintout(p,(uint32_t)n/scale);
    if(places) {*p++='.';uint32_t rem=(uint32_t)n%scale;while(scale>1u){scale/=10u;*p++=(char)('0'+rem/scale);rem%=scale;}}
    *p=0;return p;
}
static void coord_path(const char *prefix,const char *suffix) {
    char *p=stradd(path,prefix);p=fixedout(p,w.lat,4u);p=stradd(p,"&longitude=");p=fixedout(p,w.lon,4u);stradd(p,suffix);
}
static int last_result;
static void mark_online(void) {w.online=true;w.link=LINK_READY;}
static bool fetch(const char *host,const char *url,json_t *root) {
    http_response_t response={0};
    int rc=http_get(host,80u,url,body,sizeof(body),&response);
    WORLD_LOG("GET %s rc=%d HTTP=%u bytes=%u busy=%u",host,rc,(unsigned)response.status_code,(unsigned)response.body_length,(unsigned)net_busy());
    if(rc!=NET_OK) {last_result=rc;return false;}
    // A valid HTTP response is proof of network reachability even if the API errors.
    mark_online();
    if(response.status_code!=200u) {last_result=DATA_HTTP_FAIL;return false;}
    last_result=DATA_INVALID;
    return json_root(body,response.body_length,root);
}
static bool num(json_t obj,const char *key,uint32_t scale,int32_t min,int32_t max,int32_t *n) {
    json_t v;return json_get(obj,key,&v)&&json_fixed(v,scale,n)&&*n>=min&&*n<=max;
}
static bool string(json_t obj,const char *key,char *buf,uint32_t cap) {
    json_t v;return json_get(obj,key,&v)&&json_ascii(v,buf,cap)&&buf[0];
}
static bool firstnum(json_t obj,const char *key,int32_t *n) {
    json_t arr,v;return json_get(obj,key,&arr)&&json_index(arr,0,&v)&&json_fixed(v,1,n)&&*n>=-1000&&*n<=1000;
}
static bool get_location(void) {
    json_t r,v;char city[40],country[40],zone[64];int32_t lat,lon;
    if(!fetch("ip-api.com","/json/?fields=status,country,countryCode,city,lat,lon,timezone",&r)||
       !json_get(r,"status",&v)||!json_eq(v,"success")||
       !num(r,"lat",4,-900000,900000,&lat)||!num(r,"lon",4,-1800000,1800000,&lon)||
       !string(r,"city",city,sizeof(city))||!string(r,"country",country,sizeof(country))||!string(r,"timezone",zone,sizeof(zone))) return false;
    if(!(w.valid&V_LOC)||lat!=w.lat||lon!=w.lon||strcmp(w.zone,zone)) {w.valid&=~(V_WEATHER|V_AIR);w.offset_valid=false;}
    w.lat=lat;w.lon=lon;strcpy(w.city,city);strcpy(w.country,country);strcpy(w.zone,zone);return true;
}
static bool get_weather(void) {
    json_t r,c,d,a,v;int32_t temp,hi,lo,hum,code,wind,offset;char date[11];
    coord_path("/v1/forecast?latitude=","&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto");
    if(!fetch("api.open-meteo.com",path,&r)||!json_get(r,"current",&c)||!json_get(r,"daily",&d)||
       !num(c,"temperature_2m",1,-1000,1000,&temp)||!num(c,"relative_humidity_2m",0,0,100,&hum)||
       !num(c,"weather_code",0,0,99,&code)||!num(c,"wind_speed_10m",1,0,5000,&wind)||
       !num(r,"utc_offset_seconds",0,-64800,64800,&offset)||
       !firstnum(d,"temperature_2m_max",&hi)||!firstnum(d,"temperature_2m_min",&lo)||hi<lo||
       !json_get(d,"time",&a)||!json_index(a,0,&v)||!json_ascii(v,date,sizeof(date))||strlen(date)!=10u) return false;
    w.temp=temp;w.high=hi;w.low=lo;w.humidity=hum;w.code=code;w.wind=wind;w.offset=offset;w.offset_valid=true;
    strcpy(w.forecast_date,date);return true;
}
static bool get_air(void) {
    json_t r,c;int32_t a,b,d,offset;
    coord_path("/v1/air-quality?latitude=","&current=us_aqi,pm2_5,pm10&timezone=auto");
    if(!fetch("air-quality-api.open-meteo.com",path,&r)||!json_get(r,"current",&c)||
       !num(c,"us_aqi",0,0,10000,&a)||!num(c,"pm2_5",1,0,100000,&b)||!num(c,"pm10",1,0,100000,&d)) return false;
    w.aqi=a;w.pm25=b;w.pm10=d;
    // Weather has priority; air quality supplies a fallback if weather failed.
    if((!w.offset_valid||(w.stale&V_WEATHER))&&num(r,"utc_offset_seconds",0,-64800,64800,&offset)) {w.offset=offset;w.offset_valid=true;}
    return true;
}
static uint8_t check_link(void) {
    // World Info needs IP reachability, not the SSID/BSSID/RSSI metadata.
    // Probe twice on error; never interpret a damaged/missing reply as No AP.
    char ip[16];
    for(uint32_t i=0;i<2u;++i) {
        wifi_status_t rc=wifi_station_ip_query(ip);
        WORLD_LOG("IP probe %u status=%d address=%u",(unsigned)(i+1u),(int)rc,(unsigned)(ip[0]!=0));
        if(rc==WIFI_OK) return ip[0]?LINK_READY:LINK_NO_IP;
        if(!i) world_delay(100u);
    }
    // A failed read-only probe does not prove that the connection is down.
    // Try the real HTTP/NTP transactions and let them establish reachability.
    WORLD_LOG("IP probe inconclusive; trying HTTP/NTP");
    return LINK_UNKNOWN;
}
// Require both a synchronized UTC timestamp and a validated offset for this
// location. UTC+0 is a legitimate offset; unknown offset is never treated as 0.
static bool clock_ready(const world_state_t *s) {
    return s->clock.synced&&(s->valid&V_TIME)&&(s->valid&V_LOC)&&s->offset_valid&&
           s->clock.utc>=1577836800u&&s->clock.utc<4102444800u&&s->offset>=-64800&&s->offset<=64800;
}
static bool get_local(const world_state_t *s,datetime_t *d) {
    return clock_ready(s)&&datetime_local(s->clock.utc,s->offset,d);
}
static uint32_t local_minute(const world_state_t *s) {
    if(!clock_ready(s)) return UINT32_MAX;
    return (s->clock.utc+(uint32_t)s->offset)/60u;
}

// Tiny retained scene: exact command comparison, then composite only dirty
// 16-row strips. No full-screen framebuffer, no blank-screen clear on refresh.
#define STRIP_H 16u
#define SCENE_MAX 48u
enum {R_RECT,R_TEXT,R_ICON};
enum {ALIGN_LEFT,ALIGN_CENTER,ALIGN_RIGHT};
enum {FONT_NORMAL=1,FONT_LARGE=2,FONT_COMPACT=3,FONT_HINT=4};
enum {I_WIFI,I_GLOBE,I_SUN,I_CLOUD,I_PARTLY,I_RAIN,I_SNOW};
typedef struct {
    uint8_t type,x,y,w,h,style;
    uint16_t fg;
    char text[40];
} draw_cmd_t;
typedef struct {uint32_t n; draw_cmd_t c[SCENE_MAX];} scene_t;
static scene_t scene,previous;
static uint32_t strip[128u*STRIP_H/2u];
static uint32_t strip_y;
static bool scene_ok;
static draw_cmd_t *cmd(uint32_t t,uint32_t x,uint32_t y,uint32_t width,uint32_t height,uint32_t style,uint16_t fg) {
    if(scene.n==SCENE_MAX||!width||!height||x+width>128u||y+height>128u) {scene_ok=false;return 0;}
    draw_cmd_t *c=&scene.c[scene.n++];memset(c,0,sizeof(*c));
    c->type=t;c->x=x;c->y=y;c->w=width;c->h=height;c->style=style;c->fg=fg;return c;
}
static void rect(uint32_t x,uint32_t y,uint32_t width,uint32_t height,uint16_t fg) {(void)cmd(R_RECT,x,y,width,height,0,fg);}
static void rounded(uint32_t x,uint32_t y,uint32_t width,uint32_t height,uint16_t fg) {
    rect(x+2u,y,width-4u,height,fg);rect(x,y+2u,2u,height-4u,fg);rect(x+width-2u,y+2u,2u,height-4u,fg);
}
static void text_at(uint32_t x,uint32_t y,uint32_t width,const char *s,uint32_t style,uint32_t align,uint16_t fg) {
    uint32_t n=0,used=0,space=style==FONT_HINT?ui_hint_space(s,width):6u;
    while(s[n]&&n<39u) {
        uint32_t step=style==FONT_HINT?(s[n]==' '?space:6u):6u*style;
        if(style==FONT_COMPACT) { (void)ui_caption_glyph(s[n],&step); ++step; }
        if(used+step-1u>width) break;
        used+=step;++n;
    }
    if(!n) return;
    --used;
    if(align==ALIGN_CENTER) x+=(width-used)/2u;
    else if(align==ALIGN_RIGHT) x+=width-used;
    draw_cmd_t *c=cmd(R_TEXT,x,y,used,style==FONT_LARGE?14u:7u,style,fg);
    if(c) memcpy(c->text,s,n);
}
static void center(uint32_t y,const char *s,uint32_t style,uint16_t fg) {text_at(4u,y,120u,s,style,ALIGN_CENTER,fg);}
static void icon(uint32_t x,uint32_t y,uint32_t which,uint16_t fg) {(void)cmd(R_ICON,x,y,16u,16u,which,fg);}
static void field(uint32_t y,const char *label,const char *value,uint16_t fg) {
    text_at(6u,y,48u,label,FONT_NORMAL,ALIGN_LEFT,UI_MUTED);
    text_at(53u,y,69u,value,FONT_NORMAL,ALIGN_RIGHT,fg);
}

// Packed icon masks, bit 15 = left. Original small pixel illustrations.
static const uint16_t icons[][16]={
    {0x0000,0x0000,0x0000,0x0ff0,0x300c,0x4002,0x07e0,0x180c,0x0000,0x03c0,0x0420,0x0000,0x0180,0x0180,0x0000,0x0000},
    {0x0000,0x03c0,0x0e70,0x1428,0x2444,0x2444,0x4442,0x7ffe,0x4442,0x4442,0x2444,0x2444,0x1428,0x0e70,0x03c0,0x0000},
    {0x0180,0x0180,0x0000,0x23c4,0x4ff2,0x0810,0x1008,0xd00b,0xd00b,0x1008,0x0810,0x4ff2,0x23c4,0x0000,0x0180,0x0180},
    {0x0000,0x0000,0x0000,0x03c0,0x0420,0x0810,0x1818,0x2404,0x4002,0x4002,0x4002,0x3ffc,0x0000,0x0000,0x0000,0x0000},
    {0x0080,0x0080,0x0420,0x01c0,0x0226,0x0210,0x01c0,0x0780,0x0840,0x3020,0x4010,0x4008,0x4008,0x3ff0,0x0000,0x0000},
    {0x0000,0x03c0,0x0420,0x0810,0x1818,0x2404,0x4002,0x4002,0x3ffc,0x0000,0x1040,0x2080,0x0420,0x0840,0x0200,0x0400},
    {0x0000,0x03c0,0x0420,0x0810,0x1818,0x2404,0x4002,0x4002,0x3ffc,0x0000,0x0440,0x0ee0,0x0440,0x0020,0x0070,0x0020}
};
static void paint(uint32_t x,uint32_t y,uint32_t width,uint32_t height,uint16_t color) {
    uint32_t hi=y+height,limit=strip_y+STRIP_H;
    if(hi<=strip_y||y>=limit) return;
    uint32_t a=(y<strip_y?strip_y:y)-strip_y,b=(hi>limit?limit:hi)-strip_y;
    uint32_t pair=LCD_PACK(color,color);
    for(uint32_t px=x;px<x+width;++px) {
        uint32_t *p=strip+(127u-px)*(STRIP_H/2u);uint32_t i=a;
        if(i&1u) {p[i>>1]=(p[i>>1]&0xffff0000u)|color;++i;}
        for(;i+1u<b;i+=2u) p[i>>1]=pair;
        if(i<b) p[i>>1]=(p[i>>1]&0xffffu)|((uint32_t)color<<16);
    }
}
static void raster(const draw_cmd_t *c) {
    if(c->y+c->h<=strip_y||c->y>=strip_y+STRIP_H) return;
    if(c->type==R_RECT) {paint(c->x,c->y,c->w,c->h,c->fg);return;}
    if(c->type==R_ICON) {
        for(uint32_t y=0;y<16u;++y) {
            uint16_t row=icons[c->style][y];
            for(uint32_t x=0;row&&x<16u;++x,row<<=1) if(row&0x8000u) paint(c->x+x,c->y+y,1,1,c->fg);
        }
        return;
    }
    uint32_t x=c->x,scale=c->style==FONT_LARGE?2u:1u;
    uint32_t space=c->style==FONT_HINT?ui_hint_space(c->text,120u):6u;
    for(uint32_t i=0;c->text[i];++i) {
        if(c->style==FONT_HINT&&c->text[i]==' ') {x+=space;continue;}
        uint32_t cols=5u,bits=0;
        if(c->style==FONT_COMPACT) bits=ui_caption_glyph(c->text[i],&cols);
        for(uint32_t col=0;col<cols;++col) {
            uint8_t b=c->style==FONT_COMPACT?(uint8_t)(bits>>(8u*col)):ui_glyph_col(c->text[i],col);
            for(uint32_t y=0;b;++y,b>>=1) if(b&1u) paint(x+col*scale,c->y+y*scale,scale,scale,c->fg);
        }
        x+=(cols+1u)*scale;
    }
}
static uint32_t cmd_bands(const draw_cmd_t *c) {
    uint32_t first=c->y/STRIP_H,last=(c->y+c->h-1u)/STRIP_H;
    return ((2u<<last)-1u)&~((1u<<first)-1u);
}
static bool scene_present(void) {
    if(!scene_ok) return false;
    uint32_t dirty=previous.n?0u:0xffu;
    uint32_t n=scene.n>previous.n?scene.n:previous.n;
    for(uint32_t i=0;i<n;++i) {
        if(i<scene.n&&i<previous.n&&!memcmp(&scene.c[i],&previous.c[i],sizeof(draw_cmd_t))) continue;
        if(i<scene.n) dirty|=cmd_bands(&scene.c[i]);
        if(i<previous.n) dirty|=cmd_bands(&previous.c[i]);
    }
    for(uint32_t i=0;i<8u;++i) if(dirty&(1u<<i)) {
        strip_y=i*STRIP_H;
        for(uint32_t j=0;j<sizeof(strip)/sizeof(*strip);++j) strip[j]=LCD_PACK(WORLD_BG,WORLD_BG);
        for(uint32_t j=0;j<scene.n;++j) raster(&scene.c[j]);
        // LCD is rotated 90 degrees: logical 128x16 -> physical 16x128.
        if(!lcd_draw_rect(strip_y,0,STRIP_H,128u,strip)) return false;
    }
    previous.n=scene.n;memcpy(previous.c,scene.c,scene.n*sizeof(draw_cmd_t));return true;
}
static void two_digits(char *s,uint32_t n) {s[0]=(char)('0'+n/10u);s[1]=(char)('0'+n%10u);}
static void upper(char *s,const char *src,uint32_t cap) {
    uint32_t i=0;
    while(src[i]&&i+1u<cap) {char c=src[i];s[i++]=c>='a'&&c<='z'?(char)(c-'a'+'A'):c;}
    s[i]=0;
}
static char *decimal(char *p,int32_t n) {
    return n%10==0?fixedout(p,n/10,0):fixedout(p,n,1);
}
static const char *weather_name(int32_t c) {
    if(!c) return "CLEAR SKY";
    if(c<=2) return "PARTLY CLOUDY";
    if(c==3) return "OVERCAST";
    if(c<=48) return "FOG";
    if(c<=57) return "DRIZZLE";
    if(c<=67) return "RAIN";
    if(c<=77) return "SNOW";
    if(c<=82) return "RAIN SHOWERS";
    if(c<=86) return "SNOW SHOWERS";
    return "THUNDERSTORM";
}
static void empty_face(const char *message,const char *detail) {
    center(43u,message,FONT_NORMAL,UI_TEXT);
    if(detail) center(58u,detail,FONT_NORMAL,UI_MUTED);
}
static const char *issue(const world_state_t *s,uint32_t page) {
    if(s->fault) return "RESTART BOARD";
    if(s->link==LINK_NO_IP) return "NO STATION IP";
    if(page==0&&s->clock.synced) {
        if(!(s->valid&V_LOC)) return "LOCATION FAILED";
        if(!s->offset_valid) return "TIMEZONE FAILED";
    }
    switch(s->result[page]) {
        case NET_ERR_TIMEOUT: return "REQUEST TIMEOUT";
        case NET_ERR_UART: return "UART FRAME ERROR";
        case NET_ERR_AT: return "ESP AT ERROR";
        case NET_ERR_PROTOCOL: return "PROTOCOL ERROR";
        case NET_ERR_OVERFLOW: return "BUFFER OVERFLOW";
        case NET_ERR_STATE: return "SOCKET ERROR";
        case NET_ERR_UNSUPPORTED: return "HTTP UNSUPPORTED";
        case DATA_HTTP_FAIL: return "HTTP STATUS ERROR";
        case DATA_INVALID: return "INVALID DATA";
        case DATA_NEEDS_LOCATION: return "LOCATION FAILED";
        default: return s->online?"RETRY UPDATE":"LINK CHECK FAILED";
    }
}
static void clock_face(const world_state_t *s) {
    datetime_t d;
    if(!get_local(s,&d)) {
        empty_face(s->clock.synced?"TIMEZONE PENDING":"CLOCK NOT READY",issue(s,0));return;
    }
    char hhmm[6]="00:00",date[20],city[40],zone[12]="UTC +00:00";
    two_digits(hhmm,d.hour);two_digits(hhmm+3,d.minute);
    static const char *const weekdays[]={"SUN","MON","TUE","WED","THU","FRI","SAT"};
    static const char *const months[]={"JAN","FEB","MAR","APR","MAY","JUN","JUL","AUG","SEP","OCT","NOV","DEC"};
    uint32_t day=(s->clock.utc+(uint32_t)s->offset)/86400u;
    char *p=stradd(date,weekdays[(day+4u)%7u]);p=stradd(p,", ");p=stradd(p,months[d.month-1u]);p=stradd(p," ");two_digits(p,d.day);p[2]=0;
    upper(city,s->city,sizeof(city));
    uint32_t off=s->offset<0?(uint32_t)-s->offset:(uint32_t)s->offset;
    zone[4]=s->offset<0?'-':'+';two_digits(zone+5,off/3600u);two_digits(zone+8,off/60u%60u);
    center(25u,hhmm,FONT_LARGE,UI_TEXT);
    center(46u,date,FONT_NORMAL,UI_TEXT);
    rounded(5u,58u,118u,30u,WORLD_CARD);
    center(63u,city,FONT_NORMAL,UI_ACCENT);
    center(76u,zone,FONT_NORMAL,UI_TEXT);
}
static void location_face(const world_state_t *s) {
    if(!(s->valid&V_LOC)) {empty_face("NO LOCATION DATA",issue(s,1));return;}
    char country[40],v[24];upper(country,s->country,sizeof(country));
    icon(7,27,I_GLOBE,UI_ACCENT);
    text_at(28u,24u,94u,country,strlen(country)<=7u?FONT_LARGE:FONT_NORMAL,ALIGN_LEFT,UI_TEXT);
    text_at(28u,42u,94u,s->city,FONT_NORMAL,ALIGN_LEFT,UI_MUTED);
    char *p=fixedout(v,s->lat<0?-s->lat:s->lat,4u);stradd(p,s->lat<0?"\x7f S":"\x7f N");
    field(62u,"LAT",v,UI_ACCENT);
    p=fixedout(v,s->lon<0?-s->lon:s->lon,4u);stradd(p,s->lon<0?"\x7f W":"\x7f E");
    field(77u,"LON",v,UI_ACCENT);
}
static void weather_face(const world_state_t *s) {
    if(!(s->valid&V_WEATHER)) {empty_face("NO WEATHER DATA",issue(s,2));return;}
    char v[32];char *p=decimal(v,s->temp);stradd(p,"\x7f""C");
    uint32_t textw=(uint32_t)strlen(v)*12u-1u,group=textw+20u,x=(128u-group)/2u;
    uint32_t i=s->code==0?I_SUN:s->code<=2?I_PARTLY:s->code<=48?I_CLOUD:(s->code>=71&&s->code<=77)||(s->code>=85&&s->code<=86)?I_SNOW:I_RAIN;
    icon(x,23u,i,s->code<=2?AMBER:BLUE);
    text_at(x+20u,24u,textw,v,FONT_LARGE,ALIGN_LEFT,UI_TEXT);
    p=decimal(v,s->low);p=stradd(p," ~ ");p=decimal(p,s->high);stradd(p," \x7f""C");
    center(44u,v,FONT_NORMAL,UI_MUTED);
    center(56u,weather_name(s->code),FONT_NORMAL,UI_TEXT);
    p=uintout(v,(uint32_t)s->humidity);stradd(p,"%");field(72u,"Humidity",v,UI_TEXT);
    p=decimal(v,s->wind);stradd(p," km/h");field(84u,"Wind",v,UI_TEXT);
}
static void air_face(const world_state_t *s) {
    if(!(s->valid&V_AIR)) {empty_face("NO AIR DATA",issue(s,3));return;}
    int32_t a=s->aqi;
    static const uint16_t colors[]={LCD_RGB565(90,184,112),LCD_RGB565(220,191,76),LCD_RGB565(236,154,67),LCD_RGB565(220,86,83),LCD_RGB565(160,104,190),LCD_RGB565(132,57,82)};
    static const char *const category[]={"GOOD","MODERATE","SENSITIVE","UNHEALTHY","VERY UNHEALTHY","HAZARDOUS"};
    uint32_t level=a<=50?0u:a<=100?1u:a<=150?2u:a<=200?3u:a<=300?4u:5u;
    char v[24];uintout(v,(uint32_t)a);center(25u,v,FONT_LARGE,colors[level]);center(44u,category[level],FONT_NORMAL,colors[level]);
    for(uint32_t k=0;k<6u;++k) {
        uint32_t x=5u+k*20u;
        rect(x+1u,58u,15u,3u,colors[k]);rect(x,59u,1u,1u,colors[k]);rect(x+16u,59u,1u,1u,colors[k]);
        if(k==level) rect(x+5u,63u,7u,1u,UI_TEXT);
    }
    char *p=decimal(v,s->pm25);stradd(p," \x80""g/m\x81");field(72u,"PM2.5",v,UI_TEXT);
    p=decimal(v,s->pm10);stradd(p," \x80""g/m\x81");field(84u,"PM10",v,UI_TEXT);
}
static bool draw(uint32_t page,const char *message) {
    const world_state_t *s=&visible;
    const uint32_t mask=page==0?V_TIME:page==1?V_LOC:page==2?V_WEATHER:V_AIR;
    scene.n=0;scene_ok=true;
    text_at(5u,5u,105u,titles[page],FONT_NORMAL,ALIGN_LEFT,UI_ACCENT);
    if(s->online) icon(109u,0u,I_WIFI,GREEN);
    rect(5u,18u,118u,1u,UI_LINE);
    if(message) {
        // Static loading card; no animation or intermediate draws during UART RX.
        rounded(9u,34u,110u,40u,WORLD_CARD);
        rect(17u,34u,94u,2u,UI_ACCENT);
        center(45u,message,FONT_NORMAL,UI_ACCENT);
        center(59u,"PLEASE WAIT",FONT_NORMAL,UI_MUTED);
    }
    else if(page==0) clock_face(s);
    else if(page==1) location_face(s);
    else if(page==2) weather_face(s);
    else air_face(s);
    char indicator[]="1 / 4";indicator[0]=(char)('1'+page);
    bool stale=(s->stale&mask)||(page==0&&((s->stale&V_LOC)||((s->stale&V_WEATHER)&&(s->stale&V_AIR))));
    if(page==3&&!message&&!stale&&!s->fault) center(95u,"4 / 4 - US AQI",FONT_NORMAL,UI_MUTED);
    else {
        center(95u,indicator,FONT_NORMAL,UI_MUTED);
        if(page==3&&!message) text_at(82u,95u,40u,"US AQI",FONT_NORMAL,ALIGN_RIGHT,UI_MUTED);
    }
    if(!message&&s->fault) text_at(4u,95u,48u,"RESET",FONT_NORMAL,ALIGN_LEFT,UI_ALERT);
    else if(!message&&stale) text_at(4u,95u,44u,"STALE",FONT_NORMAL,ALIGN_LEFT,AMBER);
    rect(5u,104u,118u,1u,UI_LINE);
    center(107u,"K0 PREV  K1 NEXT",FONT_HINT,UI_MUTED);
    center(118u,"K0 + K1  UPDATE / EXIT",FONT_HINT,UI_MUTED);
    return scene_present();
}
static void complete(uint32_t job,bool ok,uint32_t *due,uint32_t interval) {
    if(ok) {w.valid|=job;w.stale&=~job;} else w.stale|=job;
    *due=w.clock.elapsed+(ok?interval:RETRY);
}
static void refresh(void) {
    WORLD_LOG("Refresh start");
    w.fault=false;w.pending=J_LINK|ALL;batch_active=true;updating_screen=true;
}
static bool draw_current(uint32_t page) {
    return draw(page,updating_screen?"UPDATING...":0);
}
static bool manual_refresh(uint32_t page) {
    // A repeated chord during an explicit refresh must not restart the batch.
    // If a background update is pending, promote it to a complete manual one.
    if(updating_screen&&batch_active) return true;
    refresh();
    return draw_current(page);
}
static void socket_fault(void) {
    int rc=net_recover();
    WORLD_LOG("Socket cleanup rc=%d busy=%u",rc,(unsigned)net_busy());
    datetime_update(&w.clock,world_now());
    if(rc==NET_OK&&!net_busy()) {w.fault=false;return;}
    // No proven close or raw command-mode synchronization: retain ownership.
    // Do NOT clear the owner blindly or mark association as disconnected.
    w.pending=0;w.fault=true;w.stale|=ALL;
    WORLD_LOG("Socket still owned; reset board/ESP before retry");
}
// Only copy the working state when EVERY scheduled request has completed or
// reached a terminal error. The former visible snapshot is never mutated by IO.
static bool publish_if_ready(void) {
    if(!batch_active||w.pending) return false;
    visible=w;batch_active=false;updating_screen=false;
    WORLD_LOG("Refresh done link=%u valid=0x%x stale=0x%x fault=%u",(unsigned)w.link,(unsigned)w.valid,(unsigned)w.stale,(unsigned)w.fault);return true;
}
static void collect_due(void) {
    if(batch_active||net_busy()) return;
    uint32_t now=w.clock.elapsed;
    if(!w.online) {if(now>=w.next_link) w.pending|=J_LINK;}
    else {
        if(now>=w.next_loc) w.pending|=V_LOC;
        if(now>=w.next_time) w.pending|=V_TIME;
        if(w.valid&V_LOC) {
            if(now>=w.next_weather) w.pending|=V_WEATHER;
            if(now>=w.next_air) w.pending|=V_AIR;
        }
    }
    if(w.pending) batch_active=true;
}
static void check_day(void) {
    datetime_t d;
    if((w.valid&V_WEATHER)&&!(w.stale&V_WEATHER)&&get_local(&w,&d)) {
        char date[11];datetime_date(&d,date);
        if(strcmp(date,w.forecast_date)) {w.pending|=V_WEATHER;batch_active=true;}
    }
}
static void run_job(void) {
    uint32_t j=w.pending&J_LINK?J_LINK:w.pending&V_LOC?V_LOC:w.pending&V_TIME?V_TIME:w.pending&V_WEATHER?V_WEATHER:V_AIR;
    w.pending&=~j;
    if(j==J_LINK) {
        w.link=check_link();w.online=w.link==LINK_READY;datetime_update(&w.clock,world_now());w.next_link=w.clock.elapsed+RETRY;
        if(w.link==LINK_NO_IP) {w.stale|=ALL;w.pending=0;} else w.pending|=ALL;
    } else if(j==V_LOC) {
        last_result=DATA_INVALID;bool ok=get_location();w.result[1]=ok?NET_OK:last_result;
        WORLD_LOG("Location result=%d",w.result[1]);
        datetime_update(&w.clock,world_now());complete(j,ok,&w.next_loc,3600u);
        if(ok) w.pending|=V_WEATHER|V_AIR;
    } else if(j==V_TIME) {
        uint32_t utc;int rc=ntp_sync("ntp.aliyun.com",&utc);
        WORLD_LOG("NTP aliyun rc=%d busy=%u",rc,(unsigned)net_busy());
        datetime_update(&w.clock,world_now());
        if(rc!=NET_OK&&!net_busy()) {
            rc=ntp_sync("time.cloudflare.com",&utc);
            WORLD_LOG("NTP cloudflare rc=%d busy=%u",rc,(unsigned)net_busy());
            datetime_update(&w.clock,world_now());
        }
        w.result[0]=rc;
        if(rc==NET_OK) {mark_online();datetime_set(&w.clock,utc,world_now());}
        complete(j,rc==NET_OK,&w.next_time,NTP_INTERVAL);
    } else if(j==V_WEATHER||j==V_AIR) {
        last_result=DATA_NEEDS_LOCATION;
        bool ok=(w.valid&V_LOC)&&(j==V_WEATHER?get_weather():get_air());
        w.result[j==V_WEATHER?2:3]=ok?NET_OK:last_result;
        WORLD_LOG("%s result=%d",j==V_WEATHER?"Weather":"Air",ok?NET_OK:last_result);
        datetime_update(&w.clock,world_now());complete(j,ok,j==V_WEATHER?&w.next_weather:&w.next_air,j==V_WEATHER?WEATHER_INTERVAL:AIR_INTERVAL);
    }
    if(net_busy()) socket_fault();
}
static void show_seg(uint32_t minute) {
    if(minute==UINT32_MAX) seg_display_deci(10000u);
    else {uint32_t m=minute%1440u;seg_display_deci((m/60u)*100u+m%60u);}
}
void world_info(void) {
    memset(&w,0,sizeof(w));memset(&visible,0,sizeof(visible));previous.n=0;
    for(uint32_t i=0;i<4u;++i) w.result[i]=DATA_NOT_TRIED;
    datetime_init(&w.clock,mtime_read());refresh();
    key_gesture_t keys;key_init();key_gesture_reset(&keys);seg_display_deci(10000u);
    uint32_t page=0,minute=UINT32_MAX,checked_utc=UINT32_MAX;
    if(!draw_current(page)) return;
    for(;;) {
        datetime_update(&w.clock,mtime_read());
        uint8_t raw=key_read_all();key_action_t action=key_gesture_step(&keys,raw,mtime_read(),false);
        if(action==KG_BOTH_LONG) {seg_display_deci(10000u);return;}
        if(action==KG_K0||action==KG_K1) {
            page=(page+(action==KG_K0?3u:1u))&3u;
            if(!draw_current(page)) return;
        }
        if(action==KG_BOTH&&!manual_refresh(page)) return; // show feedback before running any network job
        // No automatic display/segment writes between jobs. Manual refresh keeps
        // its loading card, background refresh keeps the last committed snapshot.
        // Explicit page changes can redraw the corresponding view.
        if(!batch_active) {
            visible.clock=w.clock;
            if(checked_utc!=w.clock.utc) {
                checked_utc=w.clock.utc;uint32_t current=local_minute(&visible);
                if(current!=minute) {minute=current;show_seg(minute);if(page==0&&!draw(page,0)) return;check_day();}
            }
            collect_due();
        }
        if(!raw&&!keys.stable&&batch_active&&w.pending) {
            if(net_busy()) socket_fault();
            else run_job();
        }
        if(publish_if_ready()) {
            checked_utc=w.clock.utc;uint32_t current=local_minute(&visible);
            if(current!=minute) {minute=current;show_seg(minute);}
            if(!draw(page,0)) return;
        }
        timer_delay_ms(5u);
    }
}
